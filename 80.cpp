#include <iostream>  // For std::cout
#include <string>    // For std::string
#include <map>       // For std::map
#include <mutex>     // For std::mutex, std::lock_guard
#include <thread>    // For std::thread, std::this_thread::sleep_for
#include <chrono>    // For std::chrono::steady_clock, std::chrono::seconds, etc.
#include <atomic>    // For std::atomic<bool>
#include <optional>  // For std::optional (C++17)
#include <vector>    // For std::vector (in main for worker threads)

// --- Cache Entry Structure ---
template<typename ValueType>
struct CacheEntry {
    ValueType value;
    std::chrono::steady_clock::time_point expiry_time;
};

/**
 * @brief A thread-safe key-value cache with automatic expiration.
 * @tparam KeyType The type of the keys in the cache.
 * @tparam ValueType The type of the values in the cache.
 */
template<typename KeyType, typename ValueType>
class ThreadSafeCache {
public:
    /**
     * @brief Constructor. Initializes the cache and starts the cleanup thread.
     * @param cleanup_interval The interval at which the cleanup thread checks for expired entries.
     */
    explicit ThreadSafeCache(std::chrono::seconds cleanup_interval = std::chrono::seconds(1))
        : running_(true), cleanup_interval_(cleanup_interval) {
        _cleanup_worker_thread_ = std::thread(&ThreadSafeCache::_cleanup_worker_loop, this);
        std::cout << "[Cache]: Initialized with cleanup interval " << cleanup_interval_.count() << "s.\n";
    }

    /**
     * @brief Destructor. Stops the cleanup thread and joins it.
     */
    ~ThreadSafeCache() {
        running_ = false; // Signal cleanup thread to stop
        if (_cleanup_worker_thread_.joinable()) {
            _cleanup_worker_thread_.join(); // Wait for it to finish
        }
        std::cout << "[Cache]: Shutting down.\n";
    }

    /**
     * @brief Puts a key-value pair into the cache with a specified time-to-live.
     * @param key The key for the entry.
     * @param value The value to store.
     * @param ttl The time-to-live for this entry (e.g., std::chrono::seconds(60)).
     */
    void put(const KeyType& key, const ValueType& value, std::chrono::seconds ttl) {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        cache_[key] = {value, std::chrono::steady_clock::now() + ttl};
        std::cout << "[Cache]: Put key '" << key << "' (expires in " << ttl.count() << "s).\n";
    }

    /**
     * @brief Retrieves a value from the cache.
     *        If the key is not found or the entry has expired, std::nullopt is returned.
     * @param key The key to retrieve.
     * @return An std::optional<ValueType> containing the value if found and not expired,
     *         otherwise std::nullopt.
     */
    std::optional<ValueType> get(const KeyType& key) {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        auto it = cache_.find(key);
        if (it != cache_.end()) {
            if (std::chrono::steady_clock::now() < it->second.expiry_time) {
                std::cout << "[Cache]: Get key '" << key << "' (HIT).\n";
                return it->second.value;
            } else {
                std::cout << "[Cache]: Get key '" << key << "' (EXPIRED, removing).\n";
                cache_.erase(it); // Remove expired entry on access
            }
        }
        std::cout << "[Cache]: Get key '" << key << "' (MISS).\n";
        return std::nullopt; // Not found or expired
    }

    /**
     * @brief Removes a key-value pair from the cache.
     * @param key The key to remove.
     */
    void remove(const KeyType& key) {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        if (cache_.erase(key)) {
            std::cout << "[Cache]: Removed key '" << key << "' explicitly.\n";
        } else {
            std::cout << "[Cache]: Attempted to remove non-existent key '" << key << "'.\n";
        }
    }

    /**
     * @brief Returns the current number of active entries in the cache.
     * @return The size of the cache.
     */
    size_t size() const {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        return cache_.size();
    }

    /**
     * @brief Clears all entries from the cache.
     */
    void clear() {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        cache_.clear();
        std::cout << "[Cache]: Cleared all entries.\n";
    }

private:
    std::map<KeyType, CacheEntry<ValueType>> cache_;
    mutable std::mutex cache_mutex_; // Mutex to protect cache_
    std::atomic<bool> running_;       // Flag to control cleanup thread lifecycle
    std::thread _cleanup_worker_thread_;
    std::chrono::seconds cleanup_interval_;

    /**
     * @brief The main loop for the background cleanup thread.
     *        Periodically calls _remove_expired_entries().
     */
    void _cleanup_worker_loop() {
        std::cout << "[Cleanup Thread]: Started.\n";
        while (running_.load()) {
            std::this_thread::sleep_for(cleanup_interval_);
            if (running_.load()) { // Check again after sleep in case destructor signaled stop
                _remove_expired_entries();
            }
        }
        std::cout << "[Cleanup Thread]: Stopped.\n";
    }

    /**
     * @brief Iterates through the cache and removes all expired entries.
     *        This method assumes the cache_mutex_ is already locked by the caller
     *        (e.g., by _cleanup_worker_loop()).
     */
    void _remove_expired_entries() {
        std::lock_guard<std::mutex> lock(cache_mutex_); // Lock for actual removal
        auto now = std::chrono::steady_clock::now();
        size_t removed_count = 0;
        
        // Iterate and remove expired entries
        auto it = cache_.begin();
        while (it != cache_.end()) {
            if (now >= it->second.expiry_time) {
                std::cout << "[Cleanup Thread]: Removing expired key '" << it->first << "'.\n";
                it = cache_.erase(it); // erase returns iterator to next element
                removed_count++;
            } else {
                ++it;
            }
        }
        if (removed_count > 0) {
            std::cout << "[Cleanup Thread]: Cleaned up " << removed_count << " expired entries. Current size: " << cache_.size() << ".\n";
        }
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Thread-Safe Expiring Cache ---\n\n";

    ThreadSafeCache<std::string, std::string> my_cache(std::chrono::seconds(1)); // Cleanup every 1 second

    // --- Scenario 1: Basic Put and Get ---
    std::cout << "\n--- Scenario 1: Basic Put and Get ---\n";
    my_cache.put("user_session_1", "data_for_user_1", std::chrono::seconds(5));
    my_cache.put("config_setting_A", "value_A", std::chrono::seconds(10));
    my_cache.put("temp_data_X", "some_temp_value", std::chrono::seconds(2));

    std::cout << "Cache size: " << my_cache.size() << std::endl;

    std::this_thread::sleep_for(std::chrono::milliseconds(500)); // Wait a bit

    std::optional<std::string> val1 = my_cache.get("user_session_1");
    if (val1) {
        std::cout << "Retrieved user_session_1: " << *val1 << std::endl;
    } else {
        std::cout << "user_session_1 not found or expired.\n";
    }

    std::this_thread::sleep_for(std::chrono::seconds(2)); // Wait for temp_data_X to expire

    std::cout << "\n--- Scenario 2: Expired Get and Explicit Remove ---\n";
    std::optional<std::string> valX = my_cache.get("temp_data_X"); // Should be expired
    if (valX) {
        std::cout << "Retrieved temp_data_X: " << *valX << std::endl;
    } else {
        std::cout << "temp_data_X not found or expired (as expected).\n";
    }
    std::cout << "Cache size after expired get: " << my_cache.size() << std::endl; // Size should decrease

    my_cache.remove("config_setting_A"); // Explicitly remove
    std::cout << "Cache size after explicit remove: " << my_cache.size() << std::endl;

    // --- Scenario 3: Concurrent Access ---
    std::cout << "\n--- Scenario 3: Concurrent Access ---\n";
    my_cache.put("concurrent_item_1", "value_c1", std::chrono::seconds(3));
    my_cache.put("concurrent_item_2", "value_c2", std::chrono::seconds(6));

    std::vector<std::thread> workers;
    for (int i = 0; i < 5; ++i) {
        workers.emplace_back([&my_cache, i]() {
            std::string key = "worker_item_" + std::to_string(i);
            my_cache.put(key, "data_from_worker_" + std::to_string(i), std::chrono::seconds(i + 2));
            std::this_thread::sleep_for(std::chrono::milliseconds(500 * i));
            std::optional<std::string> val = my_cache.get(key);
            if (val) {
                std::cout << "[Worker " << i << "]: Retrieved '" << key << "': " << *val << std::endl;
            } else {
                std::cout << "[Worker " << i << "]: '" << key << "' not found or expired.\n";
            }
        });
    }

    // Main thread also does some work
    my_cache.put("main_thread_item", "main_data", std::chrono::seconds(4));
    std::this_thread::sleep_for(std::chrono::seconds(1));
    std::optional<std::string> main_val = my_cache.get("concurrent_item_1");
    if (main_val) {
        std::cout << "[Main Thread]: Retrieved concurrent_item_1: " << *main_val << std::endl;
    }

    for (auto& worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    std::cout << "All worker threads finished.\n";
    std::cout << "Cache size after concurrent access: " << my_cache.size() << std::endl;

    std::this_thread::sleep_for(std::chrono::seconds(7)); // Wait for all items to expire

    std::cout << "\n--- Scenario 4: Final Check (all items should be expired) ---\n";
    std::optional<std::string> final_val = my_cache.get("user_session_1"); // Should be expired long ago
    if (final_val) {
        std::cout << "Retrieved user_session_1: " << *final_val << std::endl;
    } else {
        std::cout << "user_session_1 not found or expired (as expected).\n";
    }
    std::cout << "Final cache size: " << my_cache.size() << std::endl; // Should be 0

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}