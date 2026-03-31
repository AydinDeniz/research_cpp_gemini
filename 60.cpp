#include <iostream>      // For std::cout, std::cerr
#include <string>        // For std::string
#include <vector>        // For std::vector
#include <queue>         // For std::queue
#include <thread>        // For std::thread, std::this_thread
#include <mutex>         // For std::mutex, std::unique_lock
#include <condition_variable> // For std::condition_variable
#include <fstream>       // For std::ofstream
#include <chrono>        // For std::chrono::system_clock, std::chrono::duration
#include <atomic>        // For std::atomic<bool>
#include <iomanip>       // For std::put_time
#include <cstdio>        // For std::remove (to clean up log file)

// --- LogEntry Structure ---
// Represents a single log message with its context.
struct LogEntry {
    std::string message;
    std::chrono::system_clock::time_point timestamp; // When the message was generated
    std::thread::id thread_id;                       // Which thread generated the message
};

// --- Logger Class ---
// Manages a shared log queue and a dedicated thread to write messages to a file.
class Logger {
public:
    /**
     * @brief Constructs a Logger instance and starts its dedicated logging thread.
     * @param filename The path to the log file.
     */
    Logger(const std::string& filename) : filename_(filename), stop_flag_(false) {
        // Launch the dedicated logging thread immediately.
        logger_thread_ = std::thread(&Logger::logger_thread_func, this);
        std::cout << "Logger: Dedicated logging thread started.\n";
    }

    /**
     * @brief Destructor. Ensures the logging thread is gracefully stopped and joined.
     */
    ~Logger() {
        stop(); // Signal the logging thread to stop
        std::cout << "Logger: Destructor called. Shutting down logging thread.\n";
    }

    /**
     * @brief Submits a log message to the queue for asynchronous writing.
     *        This method is thread-safe and can be called by multiple worker threads.
     * @param message The log message string.
     */
    void log(const std::string& message) {
        LogEntry entry;
        entry.message = message;
        entry.timestamp = std::chrono::system_clock::now(); // Capture generation time
        entry.thread_id = std::this_thread::get_id();       // Capture generating thread ID

        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            log_queue_.push(std::move(entry)); // Add message to the queue
        }
        queue_cv_.notify_one(); // Notify the logger thread that a new message is available
    }

private:
    std::string filename_;
    std::queue<LogEntry> log_queue_; // The shared queue for log entries
    std::mutex queue_mutex_;         // Mutex to protect access to the queue
    std::condition_variable queue_cv_; // Condition variable to signal the logger thread
    std::atomic<bool> stop_flag_;    // Atomic flag to signal the logger thread to stop
    std::thread logger_thread_;      // The dedicated thread for writing logs
    std::ofstream log_file_;         // The output stream for the log file

    /**
     * @brief The main function executed by the dedicated logging thread.
     *        It continuously pulls messages from the queue and writes them to the file.
     */
    void logger_thread_func() {
        log_file_.open(filename_, std::ios::app); // Open log file in append mode
        if (!log_file_.is_open()) {
            std::cerr << "Logger: ERROR: Failed to open log file: " << filename_ << std::endl;
            // In a real application, more robust error handling would be needed here.
            // For now, the logger thread simply terminates if it cannot open the file.
            return;
        }

        while (true) {
            LogEntry entry;
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                // Wait until there's a message in the queue OR the stop flag is set.
                // The lambda predicate prevents spurious wakeups from proceeding without a message.
                queue_cv_.wait(lock, [this] { return !log_queue_.empty() || stop_flag_.load(); });

                // If the stop flag is set AND the queue is empty, it's time to exit.
                if (stop_flag_.load() && log_queue_.empty()) {
                    break; // Exit the main logging loop
                }

                // If we woke up but the queue is empty (e.g., spurious wakeup, or another thread
                // took the message just before this thread acquired the lock), continue waiting.
                if (log_queue_.empty()) {
                    continue;
                }

                // Retrieve the next log entry from the front of the queue.
                entry = std::move(log_queue_.front());
                log_queue_.pop();
            } // The mutex lock is released here, allowing other threads to push messages.

            // Write the retrieved log entry to the file.
            write_log_entry(entry);
        }

        // After the main loop exits (due to stop_flag), process any remaining messages
        // that might have been pushed just before the stop signal.
        while (!log_queue_.empty()) {
            LogEntry entry;
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                if (log_queue_.empty()) break; // Double-check in case another thread cleared it
                entry = std::move(log_queue_.front());
                log_queue_.pop();
            }
            write_log_entry(entry);
        }

        log_file_.close(); // Close the log file
        std::cout << "Logger: Log file closed: " << filename_ << std::endl;
    }

    /**
     * @brief Formats a LogEntry and writes it to the log file.
     *        This method is only called by the single logger thread.
     * @param entry The LogEntry to write.
     */
    void write_log_entry(const LogEntry& entry) {
        // Convert std::chrono::system_clock::time_point to std::time_t
        std::time_t tt = std::chrono::system_clock::to_time_t(entry.timestamp);
        std::tm tm_buf; // Local tm struct for thread-safety with formatting functions

        // Use platform-specific thread-safe time conversion functions
        #ifdef _WIN32
            localtime_s(&tm_buf, &tt); // Windows specific
        #else
            localtime_r(&tt, &tm_buf); // POSIX specific
        #endif

        // Write to file using formatted time, thread ID, and message
        log_file_ << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S")
                  << " [Thread-" << entry.thread_id << "] "
                  << entry.message << std::endl;

        // Optional: Flush the file stream. Flushing frequently ensures data is written
        // to disk promptly but can impact performance. Flush less often for higher throughput,
        // or only after critical error messages. For this demo, we'll let it buffer.
        // log_file_.flush();
    }

    /**
     * @brief Signals the logger thread to stop and waits for it to finish.
     */
    void stop() {
        stop_flag_.store(true); // Set the atomic flag to true
        queue_cv_.notify_one(); // Notify the logger thread to check the flag
        if (logger_thread_.joinable()) {
            logger_thread_.join(); // Wait for the logger thread to complete its work and exit
        }
    }
};

// --- Worker Thread Function ---
// Simulates a worker thread generating log messages.
void worker_func(Logger& logger, int worker_id, int num_messages) {
    std::cout << "Worker " << worker_id << " started." << std::endl;
    for (int i = 0; i < num_messages; ++i) {
        std::string message = "Worker " + std::to_string(worker_id) + " says: Hello from message " + std::to_string(i + 1);
        logger.log(message); // Submit message to the logger
        // Simulate some work being done by the worker thread
        std::this_thread::sleep_for(std::chrono::milliseconds(10 + (worker_id * 5)));
    }
    std::cout << "Worker " << worker_id << " finished." << std::endl;
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Multi-threaded Log System with Ordered Output ---\n\n";

    const std::string log_filename = "application.log";
    const int num_workers = 5;         // Number of worker threads
    const int messages_per_worker = 20; // Number of messages each worker will generate

    // Remove any previous log file to ensure a clean run for the demo
    std::remove(log_filename.c_str());
    std::cout << "Previous log file '" << log_filename << "' removed (if existed).\n\n";

    // Create a Logger instance. This automatically starts the dedicated logging thread.
    Logger app_logger(log_filename);

    std::vector<std::thread> worker_threads;
    // Launch multiple worker threads
    for (int i = 0; i < num_workers; ++i) {
        worker_threads.emplace_back(worker_func, std::ref(app_logger), i + 1, messages_per_worker);
    }

    // Wait for all worker threads to complete their tasks
    for (auto& t : worker_threads) {
        if (t.joinable()) {
            t.join();
        }
    }

    std::cout << "\nAll worker threads have finished generating messages.\n";
    std::cout << "The logger thread will now process any remaining messages and then shut down.\n";
    // The Logger's destructor will automatically call stop() and join() its thread,
    // ensuring all messages are written to the file before the program exits.

    std::cout << "\n--- Demo Complete ---\n";
    std::cout << "You can now check the '" << log_filename << "' file to see the ordered log messages.\n";

    return 0;
}