#include <iostream>
#include <vector>
#include <atomic>
#include <thread>
#include <chrono>
#include <random> // For simulating data generation/processing delays
#include <stdexcept>

// --- LockFreeSPSCQueue Class ---
template <typename T>
class LockFreeSPSCQueue {
public:
    /**
     * @brief Constructs a lock-free SPSC circular buffer.
     * @param capacity The maximum number of elements the buffer can hold.
     *                 The internal buffer size will be capacity + 1.
     */
    explicit LockFreeSPSCQueue(size_t capacity)
        : buffer_(capacity + 1), capacity_(capacity + 1), head_(0), tail_(0) {
        if (capacity == 0) {
            throw std::invalid_argument("Capacity must be greater than 0.");
        }
    }

    /**
     * @brief Attempts to push an item into the buffer.
     * @param item The item to push.
     * @return True if the item was pushed successfully, false if the buffer was full.
     */
    bool push(const T& item) {
        const size_t current_head = head_.load(std::memory_order_relaxed);
        const size_t next_head = (current_head + 1) % capacity_;

        // Check if the buffer is full by comparing next_head with tail
        if (next_head == tail_.load(std::memory_order_acquire)) {
            // Buffer is full, cannot push
            return false;
        }

        // Write the item to the buffer
        buffer_[current_head] = item;

        // Update head, making sure the item is visible before head moves
        head_.store(next_head, std::memory_order_release);
        return true;
    }

    /**
     * @brief Attempts to pop an item from the buffer.
     * @param item Reference to store the popped item.
     * @return True if an item was popped successfully, false if the buffer was empty.
     */
    bool pop(T& item) {
        const size_t current_tail = tail_.load(std::memory_order_relaxed);

        // Check if the buffer is empty by comparing tail with head
        if (current_tail == head_.load(std::memory_order_acquire)) {
            // Buffer is empty, cannot pop
            return false;
        }

        // Read the item from the buffer
        item = buffer_[current_tail];

        // Update tail, making sure the item is read before tail moves
        const size_t next_tail = (current_tail + 1) % capacity_;
        tail_.store(next_tail, std::memory_order_release);
        return true;
    }

    /**
     * @brief Checks if the queue is empty. (Approximate for concurrent access)
     * @return True if head_ == tail_, false otherwise.
     */
    bool empty() const {
        return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
    }

    /**
     * @brief Returns the approximate number of elements in the queue. (Approximate for concurrent access)
     * @return The number of elements.
     */
    size_t size() const {
        size_t h = head_.load(std::memory_order_acquire);
        size_t t = tail_.load(std::memory_order_acquire);
        return (h >= t) ? (h - t) : (capacity_ - t + h);
    }

private:
    // Internal buffer size is capacity_ + 1 to distinguish full/empty
    std::vector<T> buffer_;
    const size_t capacity_; // Actual internal buffer size (usable_capacity + 1)

    // Aligned to prevent false sharing (optional, but good practice for perf)
    alignas(64) std::atomic<size_t> head_; // Producer's pointer
    alignas(64) std::atomic<size_t> tail_; // Consumer's pointer
};

// --- Producer Function ---
void producer(LockFreeSPSCQueue<int>& queue, std::atomic<bool>& stop_flag,
              std::atomic<long long>& produced_count, int items_to_produce) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> distrib_delay(0, 50); // Simulate some work before pushing

    long long local_produced = 0;
    for (int i = 0; i < items_to_produce && !stop_flag.load(std::memory_order_relaxed); ++i) {
        int item = i;
        while (!queue.push(item)) {
            // Buffer is full, spin-wait a bit or yield
            std::this_thread::yield();
            if (stop_flag.load(std::memory_order_relaxed)) break;
        }
        if (stop_flag.load(std::memory_order_relaxed)) break;
        local_produced++;
        // std::this_thread::sleep_for(std::chrono::microseconds(distrib_delay(gen))); // Simulate production time
    }
    produced_count.fetch_add(local_produced, std::memory_order_relaxed);
    std::cout << "Producer finished. Produced " << local_produced << " items.\n";
}

// --- Consumer Function ---
void consumer(LockFreeSPSCQueue<int>& queue, std::atomic<bool>& stop_flag,
              std::atomic<long long>& consumed_count) {
    std::random_device rd;
    std::mt19937 gen(rd() + 1); // Different seed
    std::uniform_int_distribution<> distrib_delay(0, 50); // Simulate some work after popping

    long long local_consumed = 0;
    int item;
    while (!stop_flag.load(std::memory_order_relaxed) || !queue.empty()) {
        if (queue.pop(item)) {
            local_consumed++;
            // std::this_thread::sleep_for(std::chrono::microseconds(distrib_delay(gen))); // Simulate processing time
        } else {
            // Buffer is empty, spin-wait a bit or yield
            std::this_thread::yield();
        }
    }
    consumed_count.fetch_add(local_consumed, std::memory_order_relaxed);
    std::cout << "Consumer finished. Consumed " << local_consumed << " items.\n";
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Lock-Free SPSC Circular Buffer ---\n\n";

    const size_t buffer_capacity = 1024; // Usable capacity
    const int items_to_produce = 1000000; // Total items producer will attempt to push

    LockFreeSPSCQueue<int> queue(buffer_capacity);
    std::atomic<bool> stop_flag(false);
    std::atomic<long long> produced_count(0);
    std::atomic<long long> consumed_count(0);

    std::cout << "Buffer capacity: " << buffer_capacity << " items\n";
    std::cout << "Items to produce: " << items_to_produce << "\n\n";

    auto start_time = std::chrono::high_resolution_clock::now();

    // Launch producer and consumer threads
    std::thread producer_thread(producer, std::ref(queue), std::ref(stop_flag), std::ref(produced_count), items_to_produce);
    std::thread consumer_thread(consumer, std::ref(queue), std::ref(stop_flag), std::ref(consumed_count));

    // Wait for producer to finish
    producer_thread.join();
    std::cout << "Producer thread joined.\n";

    // Signal consumer to stop after the queue is empty
    // Give consumer a moment to clear any remaining items
    while (!queue.empty()) {
        std::this_thread::yield();
    }
    stop_flag.store(true, std::memory_order_release); // Signal consumer to stop
    consumer_thread.join();
    std::cout << "Consumer thread joined.\n";

    auto end_time = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double> elapsed_seconds = end_time - start_time;

    std::cout << "\n--- Simulation Results ---\n";
    std::cout << "Total items produced: " << produced_count.load() << "\n";
    std::cout << "Total items consumed: " << consumed_count.load() << "\n";
    std::cout << "Simulation duration: " << std::fixed << std::setprecision(4) << elapsed_seconds.count() << " seconds\n";
    std::cout << "Throughput: " << std::fixed << std::setprecision(0) << (consumed_count.load() / elapsed_seconds.count()) << " items/second\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}