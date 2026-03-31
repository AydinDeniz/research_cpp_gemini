#include <iostream>
#include <string>
#include <queue>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <random>     // For random delays
#include <ctime>      // For std::time_t, std::localtime
#include <iomanip>    // For std::put_time

// Global mutex for thread-safe console output
std::mutex g_cout_mutex;

/**
 * @brief A thread-safe, in-memory, bounded message queue.
 *        Supports concurrent producers and consumers.
 */
class MessageQueue {
public:
    /**
     * @brief Constructor.
     * @param max_size The maximum number of messages the queue can hold. 0 for unbounded.
     */
    explicit MessageQueue(size_t max_size = 0) : max_size_(max_size) {
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Queue]: Initialized with max size: " << (max_size_ == 0 ? "unbounded" : std::to_string(max_size_)) << ".\n";
    }

    /**
     * @brief Pushes a message into the queue.
     *        Blocks if the queue is full (and bounded) until space becomes available.
     * @param message The message string to push.
     */
    void push(const std::string& message) {
        std::unique_lock<std::mutex> lock(mutex_);
        // Wait if queue is full and bounded
        if (max_size_ > 0) {
            // Predicate ensures we only wait if the queue is actually full
            cv_producer_.wait(lock, [this]{ return queue_.size() < max_size_; });
        }
        queue_.push(message);
        lock.unlock(); // Release lock before notifying to avoid contention
        cv_consumer_.notify_one(); // Notify a waiting consumer that a message is available
    }

    /**
     * @brief Pops a message from the queue.
     *        Blocks if the queue is empty until a message becomes available.
     * @return The message string popped from the queue.
     */
    std::string pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        // Wait if queue is empty
        // Predicate ensures we only wait if the queue is actually empty
        cv_consumer_.wait(lock, [this]{ return !queue_.empty(); });
        std::string message = queue_.front();
        queue_.pop();
        lock.unlock(); // Release lock before notifying
        cv_producer_.notify_one(); // Notify a waiting producer that space is now available (if queue was full)
        return message;
    }

    /**
     * @brief Attempts to pop a message from the queue without blocking.
     * @param message_out Reference to a string where the message will be stored if successful.
     * @return True if a message was successfully popped, false if the queue was empty.
     */
    bool try_pop(std::string& message_out) {
        std::unique_lock<std::mutex> lock(mutex_);
        if (queue_.empty()) {
            return false; // Queue is empty, no message to pop
        }
        message_out = queue_.front();
        queue_.pop();
        lock.unlock();
        cv_producer_.notify_one(); // Notify a producer that space is available
        return true;
    }

    /**
     * @brief Checks if the queue is empty.
     * @return True if the queue is empty, false otherwise.
     */
    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

    /**
     * @brief Returns the current number of messages in the queue.
     * @return The size of the queue.
     */
    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

    /**
     * @brief Notifies all waiting threads (producers and consumers) to wake up.
     *        Useful during shutdown to unblock threads that might be waiting indefinitely.
     */
    void notify_all_for_shutdown() {
        cv_producer_.notify_all();
        cv_consumer_.notify_all();
    }

private:
    std::queue<std::string> queue_;
    mutable std::mutex mutex_; // Protects access to queue_
    std::condition_variable cv_producer_; // For producers waiting for space
    std::condition_variable cv_consumer_; // For consumers waiting for messages
    size_t max_size_;
};

// --- Producer Function ---
// This function will be run by producer threads.
void producer_thread(int id, MessageQueue& mq, std::atomic<bool>& running) {
    // Initialize a random number generator for delays
    std::default_random_engine generator(std::chrono::system_clock::now().time_since_epoch().count() + id);
    std::uniform_int_distribution<int> distribution(50, 500); // Random delay between 50ms and 500ms

    while (running.load()) { // Continue as long as the 'running' flag is true
        // Create a unique message
        auto now = std::chrono::system_clock::now();
        std::time_t current_time = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;
        ss << std::put_time(std::localtime(&current_time), "%H:%M:%S");
        std::string message = "Msg-P" + std::to_string(id) + "-" + ss.str();

        mq.push(message); // Push message to the queue (might block if full)
        {
            std::lock_guard<std::mutex> lock(g_cout_mutex); // Protect console output
            std::cout << "[Producer " << id << "]: Pushed '" << message << "'. Current queue size: " << mq.size() << "\n";
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(distribution(generator))); // Simulate work
    }
    std::lock_guard<std::mutex> lock(g_cout_mutex);
    std::cout << "[Producer " << id << "]: Exiting.\n";
}

// --- Consumer Function ---
// This function will be run by consumer threads.
void consumer_thread(int id, MessageQueue& mq, std::atomic<bool>& running) {
    // Initialize a random number generator for delays
    std::default_random_engine generator(std::chrono::system_clock::now().time_since_epoch().count() + id + 1000); // Different seed
    std::uniform_int_distribution<int> distribution(100, 700); // Random delay between 100ms and 700ms

    while (running.load()) { // Continue as long as the 'running' flag is true
        std::string message;
        // Attempt to pop a message. This will block if the queue is empty.
        // It will unblock when a message is available or when notify_all_for_shutdown is called.
        message = mq.pop(); 
        
        // After popping, check if we should exit immediately (e.g., if shutdown was signaled while waiting)
        if (!running.load() && message.empty()) { // A check in case pop() returns empty string on shutdown
            break; 
        }

        {
            std::lock_guard<std::mutex> lock(g_cout_mutex); // Protect console output
            std::cout << "[Consumer " << id << "]: Popped '" << message << "'. Current queue size: " << mq.size() << "\n";
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(distribution(generator))); // Simulate work
    }
    std::lock_guard<std::mutex> lock(g_cout_mutex);
    std::cout << "[Consumer " << id << "]: Exiting.\n";
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Concurrent Message Queue ---\n\n";

    const size_t num_producers = 3;
    const size_t num_consumers = 2;
    const size_t queue_max_size = 5; // Example: Bounded queue size (set to 0 for unbounded)

    MessageQueue mq(queue_max_size); // Create the message queue
    std::atomic<bool> running(true); // Flag to control worker thread lifetimes

    // Create and start producer threads
    std::vector<std::thread> producer_threads;
    for (size_t i = 0; i < num_producers; ++i) {
        producer_threads.emplace_back(producer_thread, i + 1, std::ref(mq), std::ref(running));
    }

    // Create and start consumer threads
    std::vector<std::thread> consumer_threads;
    for (size_t i = 0; i < num_consumers; ++i) {
        consumer_threads.emplace_back(consumer_thread, i + 1, std::ref(mq), std::ref(running));
    }

    std::cout << "\n[Main]: Producers and Consumers started. Running for 10 seconds...\n";
    std::this_thread::sleep_for(std::chrono::seconds(10)); // Let the threads run for a duration

    std::cout << "\n[Main]: Stopping all threads...\n";
    running = false; // Signal all worker threads to stop
    mq.notify_all_for_shutdown(); // Wake up any threads blocked on condition variables

    // Join all producer threads to ensure they complete gracefully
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

    std::cout << "[Main]: All threads stopped.\n";
    std::cout << "[Main]: Final queue size: " << mq.size() << "\n";
    
    // Attempt to drain any remaining messages in the queue after threads have stopped
    std::string remaining_msg;
    while(mq.try_pop(remaining_msg)) {
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Main]: Drained remaining message: '" << remaining_msg << "'\n";
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}