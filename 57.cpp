#include <iostream>
#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <atomic>
#include <random> // For simulating work delay
#include <stdexcept> // For runtime_error

// --- BoundedBuffer Class ---
template <typename T>
class BoundedBuffer {
public:
    /**
     * @brief Constructs a BoundedBuffer with a specified capacity.
     * @param capacity The maximum number of items the buffer can hold.
     */
    BoundedBuffer(size_t capacity) : capacity_(capacity) {}

    /**
     * @brief Pushes an item into the buffer. Waits if the buffer is full.
     * @param item The item to push.
     */
    void push(const T& item) {
        std::unique_lock<std::mutex> lock(mutex_);
        // Wait until buffer has space OR stop_flag is set
        producer_cv_.wait(lock, [this] { return buffer_.size() < capacity_ || stop_flag_.load(); });
        if (stop_flag_) return; // If stopping, don't push

        buffer_.push(item);
        consumer_cv_.notify_one(); // Notify a consumer that an item is available
    }

    /**
     * @brief Pops an item from the buffer. Waits if the buffer is empty.
     * @return The popped item.
     * @throws std::runtime_error if buffer is empty and stopping.
     */
    T pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        // Wait until buffer has items OR stop_flag is set
        consumer_cv_.wait(lock, [this] { return !buffer_.empty() || stop_flag_.load(); });
        if (stop_flag_ && buffer_.empty()) {
            // If stopping and buffer is empty, this consumer should exit.
            // Throwing an exception is a way to signal this to the consumer_func.
            throw std::runtime_error("Buffer empty and stopping.");
        }

        T item = buffer_.front();
        buffer_.pop();
        producer_cv_.notify_one(); // Notify a producer that space is available
        return item;
    }

    /**
     * @brief Checks if the buffer is empty.
     * @return true if empty, false otherwise.
     */
    bool is_empty() const {
        std::unique_lock<std::mutex> lock(mutex_);
        return buffer_.empty();
    }

    /**
     * @brief Signals all waiting producers and consumers to stop.
     */
    void stop() {
        stop_flag_ = true;
        producer_cv_.notify_all(); // Wake up all producers
        consumer_cv_.notify_all(); // Wake up all consumers
    }

private:
    std::queue<T> buffer_;
    size_t capacity_;
    mutable std::mutex mutex_; // Mutable for const methods like is_empty()
    std::condition_variable producer_cv_;
    std::condition_variable consumer_cv_;
    std::atomic<bool> stop_flag_ = false; // Flag to signal threads to stop
};

// --- Producer Function ---
void producer_func(BoundedBuffer<int>& buffer, std::atomic<long long>& produced_count,
                   int producer_id) {
    std::random_device rd;
    std::mt19937 gen(rd() + producer_id);
    std::uniform_int_distribution<> distrib_delay(10, 100); // Simulate work delay

    long long local_produced = 0;
    while (true) {
        int item = producer_id * 1000 + local_produced; // Simulate generating an item
        try {
            buffer.push(item);
            if (buffer.is_empty() && buffer.stop_flag_.load()) break; // Check if buffer is stopping
            local_produced++;
            // std::cout << "Producer " << producer_id << " produced: " << item << "\n";
        } catch (const std::runtime_error& e) {
            // This catch block is primarily for the `stop_flag` check within push,
            // but for this simple push, it won't throw unless the buffer itself is stopping.
            if (buffer.stop_flag_.load()) break;
            std::cerr << "Producer " << producer_id << " error: " << e.what() << "\n";
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(distrib_delay(gen)));
        if (buffer.stop_flag_.load()) break; // Check stop flag after sleep
    }
    produced_count += local_produced;
    std::cout << "Producer " << producer_id << " finished. Produced " << local_produced << " items.\n";
}

// --- Consumer Function ---
void consumer_func(BoundedBuffer<int>& buffer, std::atomic<long long>& consumed_count,
                   int consumer_id) {
    std::random_device rd;
    std::mt19937 gen(rd() + consumer_id + 100); // Different seed
    std::uniform_int_distribution<> distrib_delay(20, 150); // Simulate work delay

    long long local_consumed = 0;
    while (true) {
        try {
            int item = buffer.pop();
            local_consumed++;
            // std::cout << "Consumer " << consumer_id << " consumed: " << item << "\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(distrib_delay(gen))); // Simulate processing
        } catch (const std::runtime_error& e) {
            // This exception is thrown by BoundedBuffer::pop() when it's stopping and empty.
            if (std::string(e.what()) == "Buffer empty and stopping.") {
                break; // Buffer is empty and stopping, so consumer can exit
            }
            std::cerr << "Consumer " << consumer_id << " error: " << e.what() << "\n";
        }
    }
    consumed_count += local_consumed;
    std::cout << "Consumer " << consumer_id << " finished. Consumed " << local_consumed << " items.\n";
}

int main() {
    std::cout << "--- SiemensGPT Producer-Consumer System ---\n\n";

    const size_t buffer_capacity = 10;
    const int num_producers = 3;
    const int num_consumers = 2;
    const std::chrono::seconds simulation_duration = std::chrono::seconds(10);

    BoundedBuffer<int> buffer(buffer_capacity);
    std::atomic<long long> total_produced(0);
    std::atomic<long long> total_consumed(0);

    std::vector<std::thread> producer_threads;
    std::vector<std::thread> consumer_threads;

    std::cout << "Starting simulation with:\n";
    std::cout << "  Buffer Capacity: " << buffer_capacity << "\n";
    std::cout << "  Producers: " << num_producers << "\n";
    std::cout << "  Consumers: " << num_consumers << "\n";
    std::cout << "  Duration: " << simulation_duration.count() << " seconds\n\n";

    // Start producer threads
    for (int i = 0; i < num_producers; ++i) {
        producer_threads.emplace_back(producer_func, std::ref(buffer), std::ref(total_produced), i + 1);
    }

    // Start consumer threads
    for (int i = 0; i < num_consumers; ++i) {
        consumer_threads.emplace_back(consumer_func, std::ref(buffer), std::ref(total_consumed), i + 1);
    }

    // Run simulation for a fixed duration
    auto start_time = std::chrono::high_resolution_clock::now();
    std::this_thread::sleep_for(simulation_duration);
    auto end_time = std::chrono::high_resolution_clock::now();

    // Signal all threads to stop
    buffer.stop();

    // Join all producer threads
    for (auto& t : producer_threads) {
        if (t.joinable()) {
            t.join();
        }
    }

    // Join all consumer threads
    for (auto& t : consumer_threads) {
        if (t.joinable()) {
            t.join();
        }
    }

    std::cout << "\n--- Simulation Results ---\n";
    std::cout << "Total items produced: " << total_produced.load() << "\n";
    std::cout << "Total items consumed: " << total_consumed.load() << "\n";

    std::chrono::duration<double> elapsed_seconds = end_time - start_time;
    double throughput = total_consumed.load() / elapsed_seconds.count();
    std::cout << "Simulation duration: " << elapsed_seconds.count() << " seconds\n";
    std::cout << "Consumer throughput: " << throughput << " items/second\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}