#include <iostream>   // For standard input/output operations (std::cout, std::cerr)
#include <cstddef>    // For size_t, std::max_align_t
#include <stdexcept>  // For std::runtime_error
#include <algorithm>  // For std::max
#include <new>        // For std::bad_alloc (used by new char[])
#include <vector>     // For demonstration: to store allocated pointers
#include <cstring>    // For std::strncpy

/**
 * @brief A fixed-size memory pool allocator.
 *
 * This allocator pre-allocates a large chunk of memory and manages it
 * as a free list of fixed-size blocks. It's designed for fast allocation
 * and deallocation of objects of a specific size.
 */
class MemoryPool {
private:
    char* _pool_start;       // Pointer to the beginning of the pre-allocated memory block
    size_t _block_size;      // The user-requested fixed size of each memory block (in bytes)
    size_t _num_blocks;      // Total number of blocks the pool can hold
    size_t _pool_size;       // Total size of the allocated pool (_aligned_block_size * _num_blocks)
    void* _free_list_head;   // Pointer to the head of the free list (stores pointers to free blocks)

    // The actual size of each block, adjusted for pointer storage and alignment.
    // This is crucial because free blocks store pointers within themselves.
    size_t _aligned_block_size;

public:
    /**
     * @brief Constructs a MemoryPool.
     *
     * @param block_size The desired size of each memory block in bytes.
     *                   This will be adjusted internally to accommodate free list pointers
     *                   and proper memory alignment.
     * @param num_blocks The total number of fixed-size blocks this pool can manage.
     * @throws std::runtime_error if the main memory pool allocation fails.
     */
    MemoryPool(size_t block_size, size_t num_blocks)
        : _block_size(block_size), _num_blocks(num_blocks),
          _pool_start(nullptr), _free_list_head(nullptr) {

        // 1. Calculate _aligned_block_size:
        //    a. Ensure it's large enough to store a void* (for the free list pointer).
        //    b. Ensure it's aligned to std::max_align_t for general-purpose use.
        _aligned_block_size = std::max(block_size, sizeof(void*));
        _aligned_block_size = (_aligned_block_size + alignof(std::max_align_t) - 1) & ~(alignof(std::max_align_t) - 1);

        _pool_size = _aligned_block_size * _num_blocks;

        // 2. Allocate the main memory pool.
        try {
            _pool_start = new char[_pool_size];
        } catch (const std::bad_alloc& e) {
            throw std::runtime_error("MemoryPool: Failed to allocate main memory pool: " + std::string(e.what()));
        }

        // 3. Initialize the free list.
        //    Each block stores a pointer to the next free block.
        //    We build the list by making each block point to the current head,
        //    then making that block the new head. This results in the free list
        //    being ordered from highest memory address to lowest.
        for (size_t i = 0; i < _num_blocks; ++i) {
            char* current_block_ptr = _pool_start + i * _aligned_block_size;
            // Treat the start of the block as a pointer-to-pointer (void**)
            void** next_free_slot = reinterpret_cast<void**>(current_block_ptr);
            *next_free_slot = _free_list_head; // This block points to the current head
            _free_list_head = next_free_slot;  // This block becomes the new head
        }

        std::cout << "MemoryPool initialized: " << _num_blocks << " blocks of "
                  << _block_size << " bytes (aligned to " << _aligned_block_size << " bytes).\n";
        std::cout << "Total pool size: " << _pool_size << " bytes.\n";
    }

    /**
     * @brief Destroys the MemoryPool and deallocates the main memory block.
     */
    ~MemoryPool() {
        delete[] _pool_start;
        _pool_start = nullptr;
        _free_list_head = nullptr;
        std::cout << "MemoryPool destroyed.\n";
    }

    // Prevent copy construction and assignment for simplicity
    MemoryPool(const MemoryPool&) = delete;
    MemoryPool& operator=(const MemoryPool&) = delete;

    /**
     * @brief Allocates a fixed-size block of memory from the pool.
     *
     * @return A pointer to the allocated memory block, or `nullptr` if the pool is exhausted.
     */
    void* allocate() {
        if (_free_list_head == nullptr) {
            std::cerr << "MemoryPool: No free blocks available.\n";
            return nullptr; // Pool is exhausted
        }

        void* allocated_block = _free_list_head;
        // The current head points to the next free block.
        // Update _free_list_head to point to that next block.
        _free_list_head = *reinterpret_cast<void**>(_free_list_head);

        // Optional: Clear the allocated block for safety/debugging (performance cost)
        // std::memset(allocated_block, 0, _aligned_block_size);

        return allocated_block;
    }

    /**
     * @brief Deallocates a memory block back to the pool.
     *
     * The pointer `ptr` *must* have been obtained from a previous call to `allocate()`
     * on this same pool.
     *
     * @param ptr A pointer to the memory block to deallocate.
     */
    void deallocate(void* ptr) {
        if (ptr == nullptr) {
            return;
        }

        // Basic validation: Check if ptr is within the pool's bounds
        // and is aligned to a block start. This helps prevent accidental
        // deallocation of memory not managed by this pool.
        char* char_ptr = reinterpret_cast<char*>(ptr);
        if (char_ptr < _pool_start || char_ptr >= _pool_start + _pool_size ||
            (char_ptr - _pool_start) % _aligned_block_size != 0) {
            std::cerr << "MemoryPool: Warning: Attempted to deallocate invalid pointer (not from this pool or misaligned).\n";
            // Depending on requirements, could throw an exception or assert.
            return;
        }

        // Add the freed block back to the front of the free list.
        void** block_to_free = reinterpret_cast<void**>(ptr);
        *block_to_free = _free_list_head; // This block now points to the current head
        _free_list_head = block_to_free;  // This block becomes the new head
    }

    /**
     * @brief Returns the number of blocks currently available in the free list.
     * @return The count of free blocks.
     */
    size_t getFreeBlockCount() const {
        size_t count = 0;
        void* current = _free_list_head;
        while (current != nullptr) {
            count++;
            current = *reinterpret_cast<void**>(current);
        }
        return count;
    }

    // Getters for pool information (useful for debugging/monitoring)
    size_t getBlockSize() const { return _block_size; }
    size_t getAlignedBlockSize() const { return _aligned_block_size; }
    size_t getNumBlocks() const { return _num_blocks; }
    size_t getPoolSize() const { return _pool_size; }
};

// --- Demonstration ---

// A simple struct to test allocation from the memory pool
struct MyData {
    int id;
    double value;
    char name[16]; // Fixed-size char array

    // Constructor
    MyData(int i = 0, double v = 0.0, const char* n = "") : id(i), value(v) {
        // Use strncpy to safely copy string, ensuring null termination
        std::strncpy(name, n, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0'; // Explicitly null-terminate
        std::cout << "  MyData constructor called for id " << id << "\n";
    }

    // Destructor
    ~MyData() {
        std::cout << "  MyData destructor called for id " << id << "\n";
    }

    void print() const {
        std::cout << "  MyData { id: " << id << ", value: " << value << ", name: '" << name << "' }\n";
    }
};

int main() {
    std::cout << "--- Fixed-Size Memory Pool Allocator Demonstration ---\n\n";

    // Determine the size of the objects we want to store
    size_t data_block_size = sizeof(MyData);
    size_t pool_capacity = 5; // Pool for 5 MyData objects

    std::cout << "Size of MyData struct: " << data_block_size << " bytes.\n";

    try {
        // Create a memory pool for MyData objects
        MemoryPool dataPool(data_block_size, pool_capacity);
        std::cout << "Initial free blocks: " << dataPool.getFreeBlockCount() << "\n";

        std::cout << "\n--- Allocating objects ---\n";
        std::vector<MyData*> allocated_objects; // To keep track of allocated pointers

        // Allocate some objects, trying to exceed capacity
        for (int i = 0; i < pool_capacity + 2; ++i) {
            void* raw_ptr = dataPool.allocate(); // Get raw memory from the pool
            if (raw_ptr) {
                // Use placement new to construct MyData object in the allocated raw memory
                MyData* obj = new (raw_ptr) MyData(i + 1, (double)(i + 1) * 10.0, ("Item" + std::to_string(i + 1)).c_str());
                allocated_objects.push_back(obj);
                std::cout << "Allocated object " << i + 1 << " at " << raw_ptr << ". Free blocks: " << dataPool.getFreeBlockCount() << "\n";
            } else {
                std::cout << "Failed to allocate object " << i + 1 << " (pool exhausted).\n";
            }
        }

        std::cout << "\n--- Contents of allocated objects ---\n";
        for (const auto& obj_ptr : allocated_objects) {
            obj_ptr->print();
        }

        std::cout << "\n--- Deallocating objects ---\n";
        // Deallocate in reverse order for demonstration, but order doesn't matter for the free list
        for (int i = allocated_objects.size() - 1; i >= 0; --i) {
            MyData* obj = allocated_objects[i];
            std::cout << "About to deallocate object with id " << obj->id << " at " << (void*)obj << ". ";
            obj->~MyData(); // Explicitly call the destructor for objects created with placement new
            dataPool.deallocate(obj); // Return the raw memory to the pool
            std::cout << "Free blocks: " << dataPool.getFreeBlockCount() << "\n";
        }
        allocated_objects.clear(); // Clear the vector after deallocating all objects

        std::cout << "\n--- Re-allocating after deallocation ---\n";
        // Now we should be able to allocate again, up to the pool's capacity
        std::vector<MyData*> re_allocated_objects;
        for (int i = 0; i < 3; ++i) {
            void* raw_ptr = dataPool.allocate();
            if (raw_ptr) {
                MyData* obj = new (raw_ptr) MyData(100 + i, (double)(100 + i) / 2.0, ("ReItem" + std::to_string(i + 1)).c_str());
                re_allocated_objects.push_back(obj);
                std::cout << "Re-allocated object " << i + 1 << " at " << raw_ptr << ". Free blocks: " << dataPool.getFreeBlockCount() << "\n";
            }
        }

        std::cout << "\n--- Contents of re-allocated objects ---\n";
        for (const auto& obj_ptr : re_allocated_objects) {
            obj_ptr->print();
        }

        // Clean up re-allocated objects
        for (const auto& obj_ptr : re_allocated_objects) {
            obj->~MyData(); // Call destructor
            dataPool.deallocate(obj_ptr); // Return memory
        }
        std::cout << "All re-allocated objects deallocated. Free blocks: " << dataPool.getFreeBlockCount() << "\n";

        // Example of deallocating an invalid pointer (not from this pool)
        std::cout << "\n--- Testing invalid deallocation ---\n";
        int dummy_var;
        dataPool.deallocate(&dummy_var); // Should print a warning message

    } catch (const std::exception& e) {
        std::cerr << "An error occurred: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- End of Memory Pool Demonstration ---\n";

    return 0;
}