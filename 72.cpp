#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string, std::to_string
#include <vector>    // For std::vector
#include <thread>    // For std::thread
#include <mutex>     // For std::mutex, std::lock_guard
#include <fstream>   // For std::ofstream
#include <atomic>    // For std::atomic<long long>
#include <chrono>    // For std::chrono::high_resolution_clock
#include <iomanip>   // For std::fixed, std::setprecision
#include <stdexcept> // For std::runtime_error, std::invalid_argument
#include <filesystem> // For C++17 filesystem operations (file_size, exists, resize_file, remove)
#include <sstream>   // For std::stringstream

// libcurl headers
#include <curl/curl.h>

// --- Global Mutex for Thread-Safe Console Output ---
std::mutex cout_mutex;

// --- Helper for formatting bytes into human-readable strings (e.g., KB, MB) ---
std::string format_bytes(long long bytes) {
    const char* suffixes[] = {"B", "KB", "MB", "GB", "TB"};
    int i = 0;
    double d_bytes = static_cast<double>(bytes);
    while (d_bytes >= 1024 && i < 4) {
        d_bytes /= 1024;
        i++;
    }
    std::stringstream ss;
    ss << std::fixed << std::setprecision(2) << d_bytes << " " << suffixes[i];
    return ss.str();
}

// --- Helper to trim whitespace from a string ---
std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\n\r\f\v");
    if (std::string::npos == first) {
        return str;
    }
    size_t last = str.find_last_not_of(" \t\n\r\f\v");
    return str.substr(first, (last - first + 1));
}

// --- Download Range Structure for each thread ---
struct DownloadRange {
    long long start_byte;
    long long end_byte; // Inclusive
    std::atomic<long long> downloaded_this_session; // Bytes downloaded by this thread in the current run
    int thread_id; // For identification in logs
};

// --- Custom Write Callback for libcurl ---
// This callback is called by libcurl whenever data is received.
// It needs to write data to a specific offset in the shared output file.
size_t curl_write_callback(void* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t total_bytes_received = size * nmemb;
    
    // Userdata is a pointer to a std::pair<DownloadRange*, std::ofstream*>
    auto data_pair = static_cast<std::pair<DownloadRange*, std::ofstream*>*>(userdata);
    DownloadRange* range = data_pair->first;
    std::ofstream* output_file = data_pair->second;

    // Use a static mutex to protect file writes from multiple threads.
    // This ensures that only one thread seeks and writes at a time.
    static std::mutex file_write_mutex; 
    std::lock_guard<std::mutex> lock(file_write_mutex);

    // Calculate the absolute position in the file where this chunk should be written.
    // This is the thread's original start_byte + how many bytes it has written so far in this session.
    long long write_pos = range->start_byte + range->downloaded_this_session.load();
    
    // Seek to the correct position in the output file
    output_file->seekp(write_pos);
    if (!output_file->good()) {
        std::lock_guard<std::mutex> clog_lock(cout_mutex);
        std::cerr << "\nError: Thread " << range->thread_id << " failed to seek to " << write_pos << ". Aborting write." << std::endl;
        return 0; // Indicate write error to libcurl
    }

    // Write the received data to the file
    output_file->write(static_cast<const char*>(ptr), total_bytes_received);
    if (!output_file->good()) {
        std::lock_guard<std::mutex> clog_lock(cout_mutex);
        std::cerr << "\nError: Thread " << range->thread_id << " failed to write " << total_bytes_received << " bytes at " << write_pos << ". Aborting write." << std::endl;
        return 0; // Indicate write error to libcurl
    }

    // Update the number of bytes downloaded by this specific thread
    range->downloaded_this_session += total_bytes_received;
    return total_bytes_received;
}

// --- Function executed by each download thread ---
void download_part(const std::string& url, DownloadRange& range, std::atomic<long long>& total_downloaded_bytes, std::ofstream& output_file) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cerr << "\nError: Failed to initialize CURL for thread " << range.thread_id << std::endl;
        return;
    }

    // Construct the HTTP Range header string (e.g., "0-1023", "1024-2047")
    std::string range_header = std::to_string(range.start_byte) + "-" + std::to_string(range.end_byte);
    
    // Create a temporary pair to pass both the DownloadRange and the ofstream to the callback
    std::pair<DownloadRange*, std::ofstream*> callback_data(&range, &output_file);

    // Configure libcurl options for this thread
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &callback_data);
    curl_easy_setopt(curl, CURLOPT_RANGE, range_header.c_str()); // Set the Range header
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // Follow HTTP redirects
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L); // Fail if HTTP code >= 400
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L); // Timeout after 30 seconds for the entire transfer

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cerr << "\nError: Thread " << range.thread_id << " failed to download range " << range_header 
                  << ": " << curl_easy_strerror(res) << std::endl;
    } else {
        // Atomically update the global counter for total bytes downloaded
        total_downloaded_bytes += range.downloaded_this_session.load(); 
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "\nThread " << range.thread_id << " finished downloading " 
                  << format_bytes(range.downloaded_this_session.load()) << " (range " << range_header << ")" << std::endl;
    }

    curl_easy_cleanup(curl); // Clean up libcurl handle for this thread
}

// --- Structure to hold information from the HEAD request ---
struct HeadInfo {
    long long content_length = -1;
    bool accepts_ranges = false;
    bool success = false;
};

// --- Callback for HEAD request to capture headers ---
size_t header_callback(char* buffer, size_t size, size_t nitems, void* userdata) {
    std::string header(buffer, size * nitems);
    HeadInfo* info = static_cast<HeadInfo*>(userdata);

    // Case-insensitive search for Content-Length
    if (header.size() >= 15 && (header.rfind("Content-Length:", 0) == 0 || header.rfind("content-length:", 0) == 0)) {
        try {
            info->content_length = std::stoll(trim(header.substr(header.find(':') + 1)));
        } catch (...) {
            // Ignore parsing errors, content_length remains -1
        }
    }
    // Case-insensitive search for Accept-Ranges
    else if (header.size() >= 14 && (header.rfind("Accept-Ranges:", 0) == 0 || header.rfind("accept-ranges:", 0) == 0)) {
        std::string value = trim(header.substr(header.find(':') + 1));
        if (value.find("bytes") != std::string::npos) {
            info->accepts_ranges = true;
        }
    }
    return size * nitems;
}

// --- Function to perform a HEAD request and get file metadata ---
HeadInfo get_file_info(const std::string& url) {
    CURL* curl = curl_easy_init();
    HeadInfo info;

    if (!curl) {
        std::cerr << "Error: Failed to initialize CURL for HEAD request." << std::endl;
        return info;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L); // Make a HEAD request (don't download body)
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_callback); // Use custom header callback
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &info); // Pass HeadInfo struct to callback
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // Follow redirects
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L); // Fail if HTTP code >= 400
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L); // Timeout for the HEAD request

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    if (res == CURLE_OK && (http_code >= 200 && http_code < 300)) {
        info.success = true;
    } else {
        std::cerr << "Error: HEAD request failed for " << url << ": " << curl_easy_strerror(res) 
                  << " (HTTP Code: " << http_code << ")" << std::endl;
    }

    curl_easy_cleanup(curl);
    return info;
}


// --- Main Downloader Class ---
class MultithreadedDownloader {
public:
    // Constructor: Initializes downloader with URL, output path, and number of threads.
    MultithreadedDownloader(const std::string& url, const std::string& output_path, int num_threads)
        : url_(url), output_path_(output_path), num_threads_(num_threads), total_downloaded_bytes_(0) {
        if (num_threads_ <= 0) {
            throw std::invalid_argument("Number of threads must be positive.");
        }
        // Initialize libcurl global resources (thread-safe, only needs to be called once)
        CURLcode res = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (res != CURLE_OK) {
            throw std::runtime_error("Failed to initialize libcurl: " + std::string(curl_easy_strerror(res)));
        }
    }

    // Destructor: Cleans up libcurl global resources.
    ~MultithreadedDownloader() {
        curl_global_cleanup();
    }

    // Main download method
    void download() {
        std::cout << "Starting download of: " << url_ << std::endl;
        std::cout << "To: " << output_path_ << std::endl;

        // 1. Get file info (Content-Length, Accept-Ranges) using a HEAD request
        HeadInfo file_info = get_file_info(url_);
        if (!file_info.success || file_info.content_length <= 0) {
            throw std::runtime_error("Could not get file size or server does not support HEAD requests properly. Cannot proceed with multithreaded download.");
        }
        long long total_file_size = file_info.content_length;
        std::cout << "Total file size: " << format_bytes(total_file_size) << std::endl;
        std::cout << "Server " << (file_info.accepts_ranges ? "supports" : "DOES NOT support") << " byte ranges." << std::endl;

        if (!file_info.accepts_ranges) {
            std::cerr << "Warning: Server does not support byte ranges. Multithreaded download and resuming might not work as expected. Proceeding with single-threaded approach (or first thread will download everything)." << std::endl;
            // For simplicity in this demo, we'll still attempt multithreading,
            // but in a real app, you'd fall back to a single-threaded download without ranges.
            num_threads_ = 1; 
        }

        // 2. Check for existing partial download and prepare the output file
        long long existing_file_size = 0;
        if (std::filesystem::exists(output_path_)) {
            existing_file_size = std::filesystem::file_size(output_path_);
            std::cout << "Existing file '" << output_path_ << "' found with size: " << format_bytes(existing_file_size) << std::endl;
        }

        // Determine if we need to start from scratch or resume
        if (existing_file_size == total_file_size) {
            std::cout << "File already fully downloaded. No action needed." << std::endl;
            return;
        } else if (existing_file_size > total_file_size || !file_info.accepts_ranges) {
            // If local file is larger than remote, or server doesn't support ranges,
            // we must start from scratch to ensure data integrity.
            if (existing_file_size > 0) { // Only remove if it actually exists
                std::cout << "Inconsistent local file or server does not support resuming. Starting new download." << std::endl;
                std::filesystem::remove(output_path_); // Delete partial file
                existing_file_size = 0;
            }
        }
        
        // Open the file for writing (binary mode, read/write access, create if not exists, don't truncate initially)
        // std::ios::ate positions the stream at the end upon opening.
        std::ofstream output_file(output_path_, std::ios::binary | std::ios::in | std::ios::out | std::ios::ate);
        if (!output_file.is_open()) {
            throw std::runtime_error("Failed to open output file: " + output_path_ + ". Check path and permissions.");
        }
        
        // Resize the file to the total size. This pre-allocates space.
        // This is crucial for concurrent writes to avoid race conditions and ensure correct offsets.
        if (existing_file_size < total_file_size) {
            std::cout << "Resizing file to " << format_bytes(total_file_size) << "..." << std::endl;
            try {
                std::filesystem::resize_file(output_path_, total_file_size);
            } catch (const std::filesystem::filesystem_error& e) {
                throw std::runtime_error("Failed to resize file: " + std::string(e.what()));
            }
        }
        
        // 3. Divide download into ranges for each thread
        std::vector<DownloadRange> ranges;
        long long chunk_size = total_file_size / num_threads_;
        long long current_start_byte = 0;

        for (int i = 0; i < num_threads_; ++i) {
            DownloadRange range;
            range.thread_id = i + 1;
            range.start_byte = current_start_byte;
            // The last thread gets all remaining bytes to cover any division remainder
            range.end_byte = (i == num_threads_ - 1) ? total_file_size - 1 : current_start_byte + chunk_size - 1;
            range.downloaded_this_session = 0; // Each thread starts with 0 bytes downloaded in the current session
            ranges.push_back(range);
            current_start_byte = range.end_byte + 1;
        }

        // Initialize total_downloaded_bytes_ for progress display, accounting for existing data
        total_downloaded_bytes_ = existing_file_size; 

        // 4. Spawn threads to download their respective parts
        std::vector<std::thread> threads;
        std::cout << "Spawning " << num_threads_ << " download threads..." << std::endl;
        auto start_time = std::chrono::high_resolution_clock::now();

        for (int i = 0; i < num_threads_; ++i) {
            threads.emplace_back(download_part, std::cref(url_), std::ref(ranges[i]), std::ref(total_downloaded_bytes_), std::ref(output_file));
        }

        // 5. Progress display loop in the main thread
        long long last_reported_downloaded = total_downloaded_bytes_.load();
        auto last_reported_time = std::chrono::high_resolution_clock::now();

        while (total_downloaded_bytes_.load() < total_file_size) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500)); // Update progress every 0.5 seconds

            long long current_total = total_downloaded_bytes_.load();
            double progress = static_cast<double>(current_total) / total_file_size * 100.0;

            auto now = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double> elapsed_since_last_report = now - last_reported_time;
            std::chrono::duration<double> total_elapsed = now - start_time;

            long long downloaded_since_last_report = current_total - last_reported_downloaded;
            double speed_instant = (elapsed_since_last_report.count() > 0) ? (downloaded_since_last_report / elapsed_since_last_report.count()) : 0;
            double speed_average = (total_elapsed.count() > 0) ? ((current_total - existing_file_size) / total_elapsed.count()) : 0;
            
            std::lock_guard<std::mutex> lock(cout_mutex); // Protect console output
            std::cout << "\rProgress: " << std::fixed << std::setprecision(2) << progress << "% "
                      << "(" << format_bytes(current_total) << " / " << format_bytes(total_file_size) << ") "
                      << "[Avg Speed: " << format_bytes(static_cast<long long>(speed_average)) << "/s]"
                      << std::flush;
            
            last_reported_downloaded = current_total;
            last_reported_time = now;
        }
        std::cout << std::endl; // Newline after final progress bar

        // 6. Join all download threads to ensure they complete their work
        for (auto& t : threads) {
            if (t.joinable()) {
                t.join();
            }
        }

        output_file.close(); // Close the output file
        std::cout << "Download complete! File saved to: " << output_path_ << std::endl;
    }

private:
    std::string url_;
    std::string output_path_;
    int num_threads_;
    std::atomic<long long> total_downloaded_bytes_; // Atomically tracks total bytes downloaded across all threads
};

// --- Main function for demonstration ---
int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Multithreaded HTTP File Downloader ---\n\n";

    if (argc < 3 || argc > 4) {
        std::cerr << "Usage: " << argv[0] << " <URL> <OutputFilePath> [NumThreads]\n";
        std::cerr << "Example: " << argv[0] << " https://speed.hetzner.de/100MB.bin my_download.bin 4\n";
        std::cerr << "Note: Use a URL that supports byte-range requests for optimal performance.\n";
        return 1;
    }

    std::string url = argv[1];
    std::string output_path = argv[2];
    int num_threads = 4; // Default number of threads
    if (argc == 4) {
        try {
            num_threads = std::stoi(argv[3]);
            if (num_threads <= 0) {
                throw std::invalid_argument("Number of threads must be positive.");
            }
        } catch (const std::exception& e) {
            std::cerr << "Invalid number of threads. Using default of 4. Error: " << e.what() << std::endl;
            num_threads = 4;
        }
    }

    try {
        MultithreadedDownloader downloader(url, output_path, num_threads);
        downloader.download();
    } catch (const std::exception& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}