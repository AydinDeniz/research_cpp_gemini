#include <iostream>
#include <vector>
#include <stack>
#include <stdexcept>
#include <cstdint> // For uintptr_t
#include <string>
#include <new>     // For std::align, std::bad_alloc
#include <cstddef> // For std::max_align_t, size_t

// --- Custom Fixed-Block Memory Allocator ---
class FixedBlockAllocator {
public:
    /**
     * @brief Constructs a FixedBlockAllocator.
     * @param total_size The total memory pool size in bytes.
     * @param block_size The size of each fixed-size block in bytes.
     * @param alignment The required alignment for each block (e.g., 8, 16).
     * @throws std::runtime_error if initialization fails (e.g., block_size too small, alignment issues).
     */
    FixedBlockAllocator(size_t total_size, size_t block_size, size_t alignment = alignof(std::max_align_t))
        : total_size_(total_size), block_size_(block_size), alignment_(alignment), memory_pool_(nullptr), num_blocks_(0) {

        if (block_size_ < sizeof(void*)) { // Blocks must be large enough to hold a pointer for the free list
            throw std::runtime_error("Block size must be at least sizeof(void*) for free list management.");
        }
        if (alignment_ == 0 || (alignment_ & (alignment_ - 1)) != 0) { // Check if alignment is a power of 2
            throw std::runtime_error("Alignment must be a power of 2.");
        }
        if (total_size_ < block_size_) {
            throw std::runtime_error("Total size must be greater than or equal to block size.");
        }

        // Allocate the raw memory pool using global new
        memory_pool_ = static_cast<char*>(::operator new(total_size_));
        if (!memory_pool_) {
            throw std::bad_alloc();
        }

        // Initialize free list by dividing the pool into aligned blocks
        char* current_pool_ptr = memory_pool_;
        size_t remaining_pool_space = total_size_;

        while (remaining_pool_space >= block_size_) {
            void* aligned_ptr = current_pool_ptr;
            size_t space_for_align = remaining_pool_space;

            // Attempt to align the pointer within the remaining space
            if (std::align(alignment_, block_size_, aligned_ptr, space_for_align)) {
                // Successfully aligned, add to free list
                free_blocks_.push(aligned_ptr);
                num_blocks_++;

                // Advance current_pool_ptr past the allocated block and update remaining space
                current_pool_ptr = static_cast<char*>(aligned_ptr) + block_size_;
                remaining_pool_space -= (static_cast<char*>(aligned_ptr) - (current_pool_ptr - block_size_)) + block_size_;
            } else {
                // No more space for an aligned block, stop
                break;
            }
        }

        if (num_blocks_ == 0) {
            ::operator delete(memory_pool_);
            memory_pool_ = nullptr;
            throw std::runtime_error("Failed to initialize any aligned blocks in the memory pool. "
                                     "Check total_size, block_size, and alignment settings.");
        }

        std::cout << "FixedBlockAllocator initialized: "
                  << total_size_ << " bytes total, "
                  << block_size_ << " bytes per block, "
                  << alignment_ << " bytes alignment. "
                  << num_blocks_ << " blocks available.\n";
    }

    /**
     * @brief Destroys the allocator and releases the memory pool.
     */
    ~FixedBlockAllocator() {
        if (memory_pool_) {
            ::operator delete(memory_pool_); // Use global delete for raw memory
            memory_pool_ = nullptr;
            std::cout << "FixedBlockAllocator destroyed, memory pool released.\n";
        }
    }

    // Delete copy constructor and assignment operator to prevent issues
    FixedBlockAllocator(const FixedBlockAllocator&) = delete;
    FixedBlockAllocator& operator=(const FixedBlockAllocator&) = delete;

    /**
     * @brief Allocates a fixed-size block of memory.
     * @return A pointer to the allocated block.
     * @throws std::bad_alloc if no free blocks are available.
     */
    void* allocate() {
        if (free_blocks_.empty()) {
            throw std::bad_alloc();
        }
        void* block = free_blocks_.top();
        free_blocks_.pop();
        std::cout << "  Allocated block at " << block << ". Remaining free blocks: " << free_blocks_.size() << "\n";
        return block;
    }

    /**
     * @brief Deallocates a previously allocated block of memory.
     * @param ptr A pointer to the block to deallocate.
     * @throws std::invalid_argument if the pointer is not within the allocator's pool.
     */
    void deallocate(void* ptr) {
        if (!ptr) return; // Deallocating nullptr is a no-op

        // Basic check if pointer belongs to this pool
        if (static_cast<char*>(ptr) < memory_pool_ || static_cast<char*>(ptr) >= (memory_pool_ + total_size_)) {
            throw std::invalid_argument("Attempted to deallocate memory not owned by this allocator.");
        }
        // More rigorous checks could verify alignment and block boundaries.

        free_blocks_.push(ptr);
        std::cout << "  Deallocated block at " << ptr << ". Total free blocks: " << free_blocks_.size() << "\n";
    }

    size_t get_available_blocks() const {
        return free_blocks_.size();
    }

    size_t get_total_blocks() const {
        return num_blocks_;
    }

    size_t block_size() const {
        return block_size_;
    }

private:
    size_t total_size_;
    size_t block_size_;
    size_t alignment_;
    char* memory_pool_;
    std::stack<void*> free_blocks_;
    size_t num_blocks_; // Actual number of blocks successfully initialized
};

// --- Example usage with a custom struct ---
struct MyData {
    int id;
    std::string name;
    double value;

    MyData(int i, const std::string& n, double v) : id(i), name(n), value(v) {
        std::cout << "    MyData constructed at " << this << " (id: " << id << ")\n";
    }
    ~MyData() {
        std::cout << "    MyData destructed at " << this << " (id: " << id << ")\n";
    }
};

// --- Custom new/delete operators for MyData using the allocator ---
// This is a "placement new" overload. It's called when you use 'new (allocator_instance) MyData(...)'
void* operator new(size_t size, FixedBlockAllocator& allocator) {
    if (size > allocator.block_size()) {
        // Requested size is larger than our allocator's fixed block size.
        // In a real scenario, you might fall back to global new or throw.
        throw std::bad_alloc();
    }
    return allocator.allocate();
}

// Corresponding "placement delete" overload.
// This is called when 'delete (allocator_instance) ptr;' is used,
// but it's not automatically invoked by regular 'delete ptr;'.
// It's primarily for symmetry and explicit cleanup.
void operator delete(void* ptr, FixedBlockAllocator& allocator) noexcept {
    allocator.deallocate(ptr);
}


// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Custom Fixed-Block Memory Allocator ---\n\n";

    const size_t total_pool_size = 1024 * 10; // 10 KB
    const size_t data_block_size = sizeof(MyData); // Size of objects we want to allocate
    const size_t required_alignment = alignof(MyData); // Alignment for MyData

    try {
        // Initialize the allocator
        FixedBlockAllocator my_allocator(total_pool_size, data_block_size, required_alignment);

        std::vector<MyData*> data_objects;
        
        std::cout << "\n--- Allocating MyData objects ---\n";
        for (int i = 0; i < 5; ++i) {
            // Use placement new syntax to allocate with our custom allocator
            // This calls our custom 'operator new(size_t, FixedBlockAllocator&)'
            MyData* obj = new (my_allocator) MyData(i + 1, "Item_" + std::to_string(i + 1), (i + 1) * 10.0);
            data_objects.push_back(obj);
        }

        std::cout << "\nAllocator has " << my_allocator.get_available_blocks() << " free blocks left.\n";

        std::cout << "\n--- Deallocating MyData objects ---\n";
        // Deallocate in reverse order (stack-like behavior of free list)
        for (auto it = data_objects.rbegin(); it != data_objects.rend(); ++it) {
            // Explicitly call the object's destructor first
            (*it)->~MyData();
            // Then deallocate the memory block using our custom allocator
            my_allocator.deallocate(*it);
            // If you had a custom 'delete (FixedBlockAllocator&) ptr' setup, you could use:
            // delete (my_allocator) *it;
        }
        data_objects.clear();

        std::cout << "\nAllocator has " << my_allocator.get_available_blocks() << " free blocks left.\n";

        // Demonstrate allocation failure when pool is exhausted
        std::cout << "\n--- Demonstrating allocation failure ---\n";
        std::vector<MyData*> temp_objects;
        try {
            // Try to allocate more objects than the allocator has blocks
            for (size_t i = 0; i < my_allocator.get_total_blocks() + 2; ++i) {
                temp_objects.push_back(new (my_allocator) MyData(i + 100, "Temp_" + std::to_string(i + 100), (i + 100) * 1.5));
            }
        } catch (const std::bad_alloc& e) {
            std::cerr << "Caught expected allocation error: " << e.what() << std::endl;
        }

        // Clean up any objects that were successfully allocated in the failure test
        for (MyData* obj : temp_objects) {
            obj->~MyData();
            my_allocator.deallocate(obj);
        }
        temp_objects.clear();

        std::cout << "\nAllocator has " << my_allocator.get_available_blocks() << " free blocks left (after cleanup).\n";

    } catch (const std::exception& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}