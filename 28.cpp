#include <iostream>     // For standard input/output (std::cout)
#include <list>         // For std::list (doubly linked list)
#include <unordered_map>// For std::unordered_map (hash map)
#include <optional>     // For std::optional (C++17, to indicate presence/absence of value)
#include <stdexcept>    // For std::invalid_argument

/**
 * @brief Implements a Least Recently Used (LRU) cache with a fixed capacity.
 *
 * This cache uses a combination of std::list and std::unordered_map to achieve
 * O(1) average time complexity for both get and put operations.
 *
 * @tparam Key The type of the keys in the cache. Must be hashable.
 * @tparam Value The type of the values stored in the cache.
 */
template <typename Key, typename Value>
class LRUCache {
private:
    // List to store key-value pairs in order of recentness (MRU at front, LRU at back)
    std::list<std::pair<Key, Value>> cache_list_;

    // Map to store key -> iterator to the corresponding element in cache_list_
    std::unordered_map<Key, typename std::list<std::pair<Key, Value>>::iterator> cache_map_;

    size_t capacity_; // Maximum number of items the cache can hold

public:
    /**
     * @brief Constructs an LRUCache with the specified capacity.
     * @param capacity The maximum number of key-value pairs the cache can store.
     * @throws std::invalid_argument if capacity is 0.
     */
    explicit LRUCache(size_t capacity) : capacity_(capacity) {
        if (capacity_ == 0) {
            throw std::invalid_argument("Cache capacity cannot be 0.");
        }
        std::cout << "LRUCache initialized with capacity: " << capacity_ << "\n";
    }

    // Deleted copy constructor and assignment operator to prevent accidental copying
    // as iterators would become invalid. Move semantics could be implemented if needed.
    LRUCache(const LRUCache&) = delete;
    LRUCache& operator=(const LRUCache&) = delete;

    /**
     * @brief Retrieves the value associated with the given key.
     *        If the key exists, the item becomes the Most Recently Used.
     * @param key The key to look up.
     * @return An std::optional containing the value if found, std::nullopt otherwise.
     */
    std::optional<Value> get(const Key& key) {
        auto it_map = cache_map_.find(key);

        if (it_map == cache_map_.end()) {
            // Key not found in cache
            return std::nullopt;
        }

        // Key found:
        // 1. Get the iterator to the element in the list
        auto it_list = it_map->second;

        // 2. Move this element to the front of the list (MRU)
        // std::list::splice moves elements without copying/allocating
        cache_list_.splice(cache_list_.begin(), cache_list_, it_list);

        // 3. Update the iterator in the map (it_list is still valid after splice)
        // Not strictly necessary as splice preserves iterator validity, but good practice
        // if other list operations might invalidate iterators. For splice, it's fine.
        // it_map->second = cache_list_.begin(); // This line is not needed for splice.

        std::cout << "GET: Key '" << key << "' found. Value: '" << it_list->second << "'. Moved to MRU.\n";
        return it_list->second;
    }

    /**
     * @brief Inserts or updates a key-value pair in the cache.
     *        If the key already exists, its value is updated and it becomes MRU.
     *        If the cache is full and the key is new, the LRU item is evicted.
     * @param key The key to insert or update.
     * @param value The value to associate with the key.
     */
    void put(const Key& key, const Value& value) {
        auto it_map = cache_map_.find(key);

        if (it_map != cache_map_.end()) {
            // Key already exists: update value and move to front
            auto it_list = it_map->second;
            it_list->second = value; // Update the value
            cache_list_.splice(cache_list_.begin(), cache_list_, it_list); // Move to front
            std::cout << "PUT: Key '" << key << "' updated. Value: '" << value << "'. Moved to MRU.\n";
        } else {
            // New key:
            // 1. Check if cache is full
            if (cache_list_.size() == capacity_) {
                // Evict LRU item (from the back of the list)
                Key lru_key = cache_list_.back().first;
                cache_map_.erase(lru_key);      // Remove from map
                cache_list_.pop_back();         // Remove from list
                std::cout << "PUT: Cache full. Evicted LRU item: Key '" << lru_key << "'.\n";
            }

            // 2. Add new item to the front of the list (MRU)
            cache_list_.emplace_front(key, value);

            // 3. Store the iterator to the new item in the map
            cache_map_[key] = cache_list_.begin();
            std::cout << "PUT: Key '" << key << "' added. Value: '" << value << "'.\n";
        }
        print_cache_state();
    }

    /**
     * @brief Returns the current number of elements in the cache.
     * @return The size of the cache.
     */
    size_t size() const {
        return cache_list_.size();
    }

    /**
     * @brief Returns the maximum capacity of the cache.
     * @return The capacity of the cache.
     */
    size_t capacity() const {
        return capacity_;
    }

    /**
     * @brief Clears all elements from the cache.
     */
    void clear() {
        cache_list_.clear();
        cache_map_.clear();
        std::cout << "Cache cleared.\n";
    }

    /**
     * @brief Prints the current state of the cache from MRU to LRU.
     */
    void print_cache_state() const {
        std::cout << "Cache State (MRU -> LRU): [";
        bool first = true;
        for (const auto& pair : cache_list_) {
            if (!first) {
                std::cout << ", ";
            }
            std::cout << pair.first << ":" << pair.second;
            first = false;
        }
        std::cout << "] (Size: " << size() << "/" << capacity() << ")\n";
    }
};

// --- Main Demonstration ---
int main() {
    std::cout << "--- LRU Cache Demonstration ---\n\n";

    // Create a cache with capacity 3
    LRUCache<int, std::string> cache(3);

    std::cout << "\n--- Adding items ---\n";
    cache.put(1, "Apple");  // Cache: [1:Apple]
    cache.put(2, "Banana"); // Cache: [2:Banana, 1:Apple]
    cache.put(3, "Cherry"); // Cache: [3:Cherry, 2:Banana, 1:Apple]

    std::cout << "\n--- Accessing items ---\n";
    auto val1 = cache.get(1); // Cache: [1:Apple, 3:Cherry, 2:Banana]
    if (val1) {
        std::cout << "Got 1: " << *val1 << "\n";
    }
    cache.print_cache_state();

    auto val4 = cache.get(4); // Cache: [1:Apple, 3:Cherry, 2:Banana]
    if (!val4) {
        std::cout << "Got 4: Not found.\n";
    }
    cache.print_cache_state();

    std::cout << "\n--- Adding more items (triggering eviction) ---\n";
    cache.put(4, "Date");   // Cache is full, 2:Banana is LRU, evict it.
                            // Cache: [4:Date, 1:Apple, 3:Cherry]
    cache.put(5, "Elderberry"); // Cache is full, 3:Cherry is LRU, evict it.
                                // Cache: [5:Elderberry, 4:Date, 1:Apple]

    std::cout << "\n--- Verifying state ---\n";
    auto val2_again = cache.get(2);
    if (!val2_again) {
        std::cout << "Got 2: Not found (correctly evicted).\n";
    }
    cache.print_cache_state();

    auto val1_again = cache.get(1); // 1 is now MRU
    if (val1_again) {
        std::cout << "Got 1: " << *val1_again << "\n";
    }
    cache.print_cache_state(); // Cache: [1:Apple, 5:Elderberry, 4:Date]

    std::cout << "\n--- Updating an existing item ---\n";
    cache.put(4, "Dragonfruit"); // Update 4, move to MRU
                                 // Cache: [4:Dragonfruit, 1:Apple, 5:Elderberry]
    cache.print_cache_state();

    std::cout << "\n--- Clearing cache ---\n";
    cache.clear();
    cache.print_cache_state();

    std::cout << "\n--- Testing with capacity 0 (should throw) ---\n";
    try {
        LRUCache<int, int> zero_capacity_cache(0);
    } catch (const std::invalid_argument& e) {
        std::cerr << "Caught expected error: " << e.what() << "\n";
    }

    std::cout << "\n--- End of Demonstration ---\n";

    return 0;
}