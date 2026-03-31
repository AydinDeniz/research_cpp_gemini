#include <iostream>         // For standard input/output (std::cout)
#include <thread>           // For std::thread
#include <queue>            // For std::queue (our shared buffer)
#include <mutex>            // For std::mutex
#include <condition_variable> // For std::condition_variable
#include <chrono>           // For std::chrono::milliseconds
#include <random>           // For std::mt199937, std::uniform_int_distribution

// --- Global Shared Resources ---
std::queue<int> shared_buffer;      // The buffer where producer puts and consumer takes
std::mutex mtx;                     // Mutex to protect access to the shared_buffer
std::condition_variable cv_producer; // Condition variable for the producer (waits if buffer is full)
std::condition_variable cv_consumer; // Condition variable for the consumer (waits if buffer is empty)
bool stop_threads = false;          // Flag to signal threads to stop
const int MAX_BUFFER_SIZE = 5;      // Maximum number of items the buffer can hold

// --- Producer Function ---
void producer(int num_items_to_produce) {
    std::random_device rd;
    std::mt199937 gen(rd());
    std::uniform_int_distribution<> distrib(1, 100); // Generate numbers between 1 and 100

    for (int i = 0; i < num_items_to_produce; ++i) {
        int item = distrib(gen); // Generate a random integer

        // Acquire lock to access shared_buffer
        std::unique_lock<std::mutex> lock(mtx);

        // Wait if the buffer is full
        // The lambda predicate prevents spurious wakeups and ensures the condition is met
        cv_producer.wait(lock, [&] {
            return shared_buffer.size() < MAX_BUFFER_SIZE || stop_threads;
        });

        // If stop_threads is true, it means main wants us to exit.
        // We might have been woken up by notify_all during shutdown.
        if (stop_threads) {
            std::cout << "Producer: Shutting down early.\n";
            break;
        }

        shared_buffer.push(item); // Add item to buffer
        std::cout << "Producer: Produced " << item << " (Buffer size: " << shared_buffer.size() << ")\n";

        lock.unlock(); // Release lock

        // Notify one consumer that an item is available
        cv_consumer.notify_one();

        // Simulate some work or delay before producing the next item
        std::this_thread::sleep_for(std::chrono::milliseconds(distrib(gen) * 10)); // Random sleep
    }

    std::cout << "Producer: Finished producing all items.\n";
    // Signal that the producer has finished.
    // This is important for the consumer to know when to stop.
    // We don't set stop_threads here directly, as the main thread will do it.
    // But we ensure any waiting consumer is notified one last time.
    cv_consumer.notify_all();
}

// --- Consumer Function ---
void consumer() {
    std::random_device rd;
    std::mt199937 gen(rd());
    std::uniform_int_distribution<> distrib(1, 50); // For random sleep

    while (true) {
        // Acquire lock to access shared_buffer
        std::unique_lock<std::mutex> lock(mtx);

        // Wait if the buffer is empty
        // The lambda predicate also checks stop_threads to allow graceful exit
        cv_consumer.wait(lock, [&] {
            return !shared_buffer.empty() || stop_threads;
        });

        // Check if we should stop (no more items AND stop_threads is true)
        if (stop_threads && shared_buffer.empty()) {
            std::cout << "Consumer: No more items and shutdown requested. Exiting.\n";
            break;
        }

        int item = shared_buffer.front(); // Get item from front of buffer
        shared_buffer.pop();             // Remove item from buffer
        std::cout << "Consumer: Consumed " << item << " (Buffer size: " << shared_buffer.size() << ")\n";

        lock.unlock(); // Release lock

        // Notify one producer that space is available in the buffer
        cv_producer.notify_one();

        // Simulate some work or delay after consuming an item
        std::this_thread::sleep_for(std::chrono::milliseconds(distrib(gen) * 5)); // Random sleep
    }

    std::cout << "Consumer: Finished.\n";
}

// --- Main Function ---
int main() {
    std::cout << "--- Producer-Consumer Multithreading Demonstration ---\n\n";

    const int NUM_ITEMS = 20; // Total items the producer will generate

    // Create and start the producer and consumer threads
    std::thread producer_thread(producer, NUM_ITEMS);
    std::thread consumer_thread(consumer);

    // Let the threads run for a while. In a real application,
    // this might be driven by user input, an event, or a fixed duration.
    // For this demo, we'll wait for a bit and then signal shutdown.
    std::cout << "\nMain: Threads started. Running for a while...\n";
    std::this_thread::sleep_for(std::chrono::seconds(5)); // Give them 5 seconds to work

    std::cout << "\nMain: Signalling threads to stop and joining...\n";

    // Signal threads to stop
    {
        std::lock_guard<std::mutex> lock(mtx); // Protect stop_threads flag
        stop_threads = true;
    }
    // Notify all waiting threads so they can check the stop_threads flag
    cv_producer.notify_all();
    cv_consumer.notify_all();

    // Wait for both threads to finish
    producer_thread.join();
    consumer_thread.join();

    std::cout << "\nMain: All threads have finished.\n";
    std::cout << "--- End of Demonstration ---\n";

    return 0;
}