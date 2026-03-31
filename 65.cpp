#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <list>
#include <chrono>
#include <iomanip> // For std::put_time
#include <sstream> // For std::ostringstream
#include <regex>   // For std::regex_search
#include <memory>  // For std::unique_ptr

// libcurl headers
#include <curl/curl.h>

// --- Helper Functions and Callbacks for libcurl ---

// Callback function for libcurl to write received data to a string
size_t curl_write_callback(void* contents, size_t size, size_t nmemb, void* userp) {
    ((std::string*)userp)->append((char*)contents, size * nmemb);
    return size * nmemb;
}

// Callback function for libcurl to capture response headers
size_t curl_header_callback(char* buffer, size_t size, size_t nitems, void* userdata) {
    std::string header(buffer, size * nitems);
    static_cast<std::vector<std::string>*>(userdata)->push_back(header);
    return size * nitems;
}

// --- CacheEntry: Represents a single item in the cache ---
struct CacheEntry {
    std::string response_body;
    std::string cache_control_header;
    std::string expires_header;
    std::string etag_header;
    std::string last_modified_header;
    std::chrono::system_clock::time_point cached_time;

    CacheEntry() : cached_time(std::chrono::system_clock::now()) {}

    // Checks if the cached entry is still fresh based on HTTP headers
    bool is_fresh() const {
        auto now = std::chrono::system_clock::now();

        // 1. Check Cache-Control: max-age
        std::regex max_age_regex("max-age=(\\d+)");
        std::smatch match;
        if (std::regex_search(cache_control_header, match, max_age_regex) && match.size() > 1) {
            long long max_age_seconds = std::stoll(match[1].str());
            auto expiry_time = cached_time + std::chrono::seconds(max_age_seconds);
            return now < expiry_time;
        }

        // 2. Check Expires header
        if (!expires_header.empty()) {
            // Parse Expires header (e.g., "Expires: Thu, 01 Dec 1994 16:00:00 GMT")
            // This is a simplified parsing. A robust solution would use a proper date parser.
            // For demo, we'll assume a specific format or skip complex parsing.
            // Let's just assume if it's present, we need to revalidate if max-age isn't there.
            // For simplicity, we'll assume if expires is present, it means it's stale if max-age not found.
            // In a real scenario, you'd parse the date and compare.
            // For now, if max-age is not present, and expires is, we consider it potentially stale for revalidation.
            return false; // Force revalidation if max-age not found and expires is present
        }

        // If no specific freshness directives, assume stale for revalidation
        return false;
    }
};

// --- LRUCache: Manages cache entries with an LRU eviction policy ---
class LRUCache {
public:
    LRUCache(size_t capacity) : capacity_(capacity) {}

    // Get an entry from the cache
    std::optional<CacheEntry> get(const std::string& key) {
        auto it = cache_map_.find(key);
        if (it == cache_map_.end()) {
            return std::nullopt; // Not found
        }

        // Move the accessed item to the front of the LRU list
        lru_list_.splice(lru_list_.begin(), lru_list_, it->second);
        return cache_data_[key];
    }

    // Put an entry into the cache
    void put(const std::string& key, const CacheEntry& value) {
        auto it = cache_map_.find(key);
        if (it != cache_map_.end()) {
            // Update existing entry
            lru_list_.erase(it->second);
            cache_data_[key] = value;
        } else {
            // Add new entry
            if (lru_list_.size() >= capacity_) {
                // Evict LRU item
                std::string lru_key = lru_list_.back();
                lru_list_.pop_back();
                cache_map_.erase(lru_key);
                cache_data_.erase(lru_key);
                std::cout << "[CACHE] Evicted LRU item: " << lru_key << std::endl;
            }
            cache_data_[key] = value;
        }
        lru_list_.push_front(key);
        cache_map_[key] = lru_list_.begin();
        std::cout << "[CACHE] Added/Updated item: " << key << std::endl;
    }

    // Get a mutable reference to a cached entry (for updating timestamp after 304)
    CacheEntry* get_mutable(const std::string& key) {
        auto it = cache_map_.find(key);
        if (it == cache_map_.end()) {
            return nullptr;
        }
        lru_list_.splice(lru_list_.begin(), lru_list_, it->second); // Update LRU
        return &cache_data_[key];
    }

    // Check if a key exists
    bool contains(const std::string& key) const {
        return cache_map_.count(key) > 0;
    }

    // Get the current number of items in the cache
    size_t size() const {
        return lru_list_.size();
    }

private:
    size_t capacity_;
    std::list<std::string> lru_list_; // Stores keys in LRU order (front is most recent)
    std::map<std::string, std::list<std::string>::iterator> cache_map_; // Maps key to iterator in lru_list_
    std::map<std::string, CacheEntry> cache_data_; // Stores the actual cached data
};

// --- CachingHttpClient: Fetches URLs and manages the cache ---
class CachingHttpClient {
public:
    CachingHttpClient(size_t cache_capacity) : cache_(cache_capacity) {
        CURLcode res = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (res != CURLE_OK) {
            throw std::runtime_error("Failed to initialize libcurl: " + std::string(curl_easy_strerror(res)));
        }
    }

    ~CachingHttpClient() {
        curl_global_cleanup();
    }

    std::string fetch(const std::string& url) {
        std::cout << "\n--- Fetching URL: " << url << " ---\n";
        
        // 1. Check cache
        if (cache_.contains(url)) {
            CacheEntry* cached_entry = cache_.get_mutable(url); // Get mutable to update timestamp if 304
            if (cached_entry->is_fresh()) {
                std::cout << "[CLIENT] Cache HIT (Fresh) for " << url << std::endl;
                return cached_entry->response_body;
            } else {
                std::cout << "[CLIENT] Cache HIT (Stale) for " << url << ". Attempting revalidation..." << std::endl;
                // Attempt revalidation with origin server
                if (revalidate_with_origin(url, *cached_entry)) {
                    std::cout << "[CLIENT] Revalidation successful (304 Not Modified). Serving from cache." << std::endl;
                    return cached_entry->response_body;
                } else {
                    std::cout << "[CLIENT] Revalidation failed or content changed (200 OK). Fetching new content." << std::endl;
                    // Fall through to full fetch
                }
            }
        } else {
            std::cout << "[CLIENT] Cache MISS for " << url << ". Fetching from origin." << std::endl;
        }

        // 2. Full fetch from origin
        return fetch_from_origin(url);
    }

private:
    LRUCache cache_;

    // Helper to parse cache-related headers from a vector of header strings
    CacheEntry parse_cache_headers(const std::vector<std::string>& headers) const {
        CacheEntry entry;
        for (const auto& header : headers) {
            if (header.rfind("Cache-Control:", 0) == 0) { // Starts with "Cache-Control:"
                entry.cache_control_header = header.substr(header.find(':') + 1);
            } else if (header.rfind("Expires:", 0) == 0) {
                entry.expires_header = header.substr(header.find(':') + 1);
            } else if (header.rfind("ETag:", 0) == 0) {
                entry.etag_header = header.substr(header.find(':') + 1);
            } else if (header.rfind("Last-Modified:", 0) == 0) {
                entry.last_modified_header = header.substr(header.find(':') + 1);
            }
        }
        return entry;
    }

    // Performs a full GET request to the origin server
    std::string fetch_from_origin(const std::string& url) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            throw std::runtime_error("Failed to initialize CURL easy handle.");
        }

        std::string response_body;
        std::vector<std::string> response_headers;
        long http_code = 0;

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, curl_header_callback);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &response_headers);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // Follow redirects
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L); // Timeout after 10 seconds

        CURLcode res = curl_easy_perform(curl);
        if (res != CURLE_OK) {
            std::cerr << "[CLIENT] CURL request failed for " << url << ": " << curl_easy_strerror(res) << std::endl;
            curl_easy_cleanup(curl);
            return "";
        }

        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_easy_cleanup(curl);

        if (http_code == 200) {
            CacheEntry new_entry = parse_cache_headers(response_headers);
            new_entry.response_body = response_body;
            cache_.put(url, new_entry);
            std::cout << "[CLIENT] Successfully fetched and cached " << url << std::endl;
            return response_body;
        } else {
            std::cerr << "[CLIENT] Failed to fetch " << url << ". HTTP Code: " << http_code << std::endl;
            return "";
        }
    }

    // Performs a conditional GET request to the origin server
    bool revalidate_with_origin(const std::string& url, CacheEntry& cached_entry) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            throw std::runtime_error("Failed to initialize CURL easy handle for revalidation.");
        }

        struct curl_slist* headers = nullptr;

        // Add If-None-Match header if ETag is present
        if (!cached_entry.etag_header.empty()) {
            std::string header_str = "If-None-Match: " + cached_entry.etag_header;
            headers = curl_slist_append(headers, header_str.c_str());
            std::cout << "[CLIENT] Adding header: " << header_str << std::endl;
        }
        // Add If-Modified-Since header if Last-Modified is present
        if (!cached_entry.last_modified_header.empty()) {
            std::string header_str = "If-Modified-Since: " + cached_entry.last_modified_header;
            headers = curl_slist_append(headers, header_str.c_str());
            std::cout << "[CLIENT] Adding header: " << header_str << std::endl;
        }

        std::string response_body;
        std::vector<std::string> response_headers;
        long http_code = 0;

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, curl_header_callback);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &response_headers);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

        CURLcode res = curl_easy_perform(curl);
        curl_slist_free_all(headers); // Clean up headers list
        
        if (res != CURLE_OK) {
            std::cerr << "[CLIENT] CURL revalidation request failed for " << url << ": " << curl_easy_strerror(res) << std::endl;
            curl_easy_cleanup(curl);
            return false;
        }

        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_easy_cleanup(curl);

        if (http_code == 304) {
            // Content not modified, update cached_time and return true
            cached_entry.cached_time = std::chrono::system_clock::now();
            return true;
        } else if (http_code == 200) {
            // Content modified, update cache entry completely
            CacheEntry new_entry_headers = parse_cache_headers(response_headers);
            cached_entry.response_body = response_body;
            cached_entry.cache_control_header = new_entry_headers.cache_control_header;
            cached_entry.expires_header = new_entry_headers.expires_header;
            cached_entry.etag_header = new_entry_headers.etag_header;
            cached_entry.last_modified_header = new_entry_headers.last_modified_header;
            cached_entry.cached_time = std::chrono::system_clock::now();
            cache_.put(url, cached_entry); // Re-add to update LRU and data
            return false; // Indicate that content was updated, so caller should use new body
        } else {
            std::cerr << "[CLIENT] Revalidation for " << url << " failed. HTTP Code: " << http_code << std::endl;
            return false; // Indicate revalidation failed
        }
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Caching HTTP Client Demo ---\n\n";

    // URLs for testing. Choose URLs that are likely to have cache-control headers.
    // GitHub raw files often have ETag and Last-Modified.
    // Some static content servers might have max-age.
    const std::string url1 = "https://raw.githubusercontent.com/nlohmann/json/master/README.md";
    const std::string url2 = "https://www.example.com/"; // Often has Cache-Control
    const std::string url3 = "https://httpbin.org/get"; // Dynamic, usually no-cache

    try {
        CachingHttpClient client(2); // Cache capacity of 2 items

        // --- First request for url1 (Cache MISS) ---
        std::cout << "Attempt 1: Fetching " << url1 << std::endl;
        std::string content1 = client.fetch(url1);
        std::cout << "Content size: " << content1.length() << " bytes\n";
        // std::cout << "Content preview: " << content1.substr(0, 100) << "...\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(500)); // Simulate some delay

        // --- Second request for url1 (Cache HIT - Fresh or Stale with Revalidation) ---
        std::cout << "\nAttempt 2: Fetching " << url1 << " again (should be from cache or revalidated)\n";
        std::string content1_again = client.fetch(url1);
        std::cout << "Content size: " << content1_again.length() << " bytes\n";
        if (content1 == content1_again) {
            std::cout << "Content matches previous fetch.\n";
        } else {
            std::cout << "Content differs from previous fetch.\n";
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // --- First request for url2 (Cache MISS) ---
        std::cout << "\nAttempt 3: Fetching " << url2 << std::endl;
        std::string content2 = client.fetch(url2);
        std::cout << "Content size: " << content2.length() << " bytes\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // --- Second request for url2 (Cache HIT) ---
        std::cout << "\nAttempt 4: Fetching " << url2 << " again (should be from cache)\n";
        std::string content2_again = client.fetch(url2);
        std::cout << "Content size: " << content2_again.length() << " bytes\n";
        if (content2 == content2_again) {
            std::cout << "Content matches previous fetch.\n";
        } else {
            std::cout << "Content differs from previous fetch.\n";
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // --- First request for url3 (Cache MISS, causes url1 eviction due to LRU) ---
        std::cout << "\nAttempt 5: Fetching " << url3 << " (should evict " << url1 << " from cache)\n";
        std::string content3 = client.fetch(url3);
        std::cout << "Content size: " << content3.length() << " bytes\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // --- Request url1 again (should be Cache MISS again due to eviction) ---
        std::cout << "\nAttempt 6: Fetching " << url1 << " again (should be cache MISS due to eviction)\n";
        std::string content1_third_time = client.fetch(url1);
        std::cout << "Content size: " << content1_third_time.length() << " bytes\n";

    } catch (const std::exception& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}