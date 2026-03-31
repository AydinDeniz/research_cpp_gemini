#include <iostream>
#include <string>
#include <queue>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iomanip> // For std::put_time
#include <ctime>   // For std::localtime, std::time_t
#include <random>  // For random delays

// --- LogMessage Structure ---
enum class LogLevel {
    INFO,
    WARNING,
    ERROR,
    DEBUG
};

struct LogMessage {
    std::chrono::system_clock::time_point timestamp;
    std::thread::id thread_id;
    LogLevel level;
    std::string message;
};

// Helper to convert LogLevel to string
std::string to_string(LogLevel level) {
    switch (level) {
        case LogLevel::INFO: return "INFO";
        case LogLevel::WARNING: return "WARNING";
        case LogLevel::ERROR: return "ERROR";
        case LogLevel::DEBUG: return "DEBUG";
        default: return "UNKNOWN";
    }
}

// --- ConcurrentQueue Class ---
// A thread-safe queue for producer-consumer pattern
template <typename T>
class ConcurrentQueue {
public:
    ConcurrentQueue() : is_shutting_down_(false) {}

    void push(T value) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push(std::move(value));
        }
        cv_.notify_one(); // Notify one waiting consumer
    }

    // Blocks until an item is available or shutdown is signaled
    bool wait_and_pop(T& value) {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [this] { return !queue_.empty() || is_shutting_down_; });

        if (is_shutting_down_ && queue_.empty()) {
            return false; // Queue is empty and shutting down
        }

        value = std::move(queue_.front());
        queue_.pop();
        return true;
    }

    // Non-blocking pop
    bool try_pop(T& value) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
            return false;
        }
        value = std::move(queue_.front());
        queue_.pop();
        return true;
    }

    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

    // Signals all waiting threads to wake up and checks the shutdown flag
    void shutdown() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            is_shutting_down_ = true;
        }
        cv_.notify_all(); // Wake up all waiting threads
    }

    bool is_shutting_down() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return is_shutting_down_;
    }

private:
    std::queue<T> queue_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> is_shutting_down_;
};

// --- Logger Class (Singleton) ---
class Logger {
public:
    // Get the singleton instance
    static Logger& get_instance(const std::string& filename = "application.log") {
        static Logger instance(filename); // Guaranteed to be created once
        return instance;
    }

    // Delete copy constructor and assignment operator to enforce singleton
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    // Destructor ensures logging thread is joined and file is closed
    ~Logger() {
        shutdown();
    }

    // Public logging interface
    void log(LogLevel level, const std::string& message) {
        LogMessage msg;
        msg.timestamp = std::chrono::system_clock::now();
        msg.thread_id = std::this_thread::get_id();
        msg.level = level;
        msg.message = message;
        message_queue_.push(std::move(msg));
    }

    // Shuts down the logging system gracefully
    void shutdown() {
        if (!is_shutting_down_.exchange(true)) { // Only shutdown once
            message_queue_.shutdown(); // Signal the queue to stop blocking
            if (logging_thread_.joinable()) {
                logging_thread_.join(); // Wait for logging thread to finish
            }
            if (log_file_.is_open()) {
                log_file_.flush();
                log_file_.close();
            }
            std::cout << "[Logger]: Shut down complete. All messages processed.\n";
        }
    }

private:
    ConcurrentQueue<LogMessage> message_queue_;
    std::ofstream log_file_;
    std::thread logging_thread_;
    std::atomic<bool> is_shutting_down_;

    // Private constructor for singleton pattern
    Logger(const std::string& filename) : is_shutting_down_(false) {
        log_file_.open(filename, std::ios::out | std::ios::app);
        if (!log_file_.is_open()) {
            std::cerr << "[Logger]: ERROR: Failed to open log file: " << filename << std::endl;
            // Handle error, maybe log to console instead
        } else {
            std::cout << "[Logger]: Log file '" << filename << "' opened successfully.\n";
            logging_thread_ = std::thread(&Logger::_process_log_messages, this);
        }
    }

    // The dedicated logging thread's function
    void _process_log_messages() {
        LogMessage msg;
        while (message_queue_.wait_and_pop(msg)) { // Blocks until message or shutdown
            _write_log_entry(msg);
        }
        // After shutdown, process any remaining messages in the queue
        while (message_queue_.try_pop(msg)) {
            _write_log_entry(msg);
        }
        std::cout << "[Logger Thread]: Exiting.\n";
    }

    // Formats and writes a single log message to the file
    void _write_log_entry(const LogMessage& msg) {
        if (log_file_.is_open()) {
            std::time_t tt = std::chrono::system_clock::to_time_t(msg.timestamp);
            std::tm tm = *std::localtime(&tt); // Use localtime for local time, gmtime for UTC

            log_file_ << std::put_time(&tm, "%Y-%m-%d %H:%M:%S")
                      << " [" << std::this_thread::get_id() << "]"
                      << " [" << to_string(msg.level) << "] "
                      << msg.message << std::endl;
        } else {
            std::cerr << "[Logger]: ERROR: Log file not open, message lost: " << msg.message << std::endl;
        }
    }
};

// --- Worker Thread Function ---
void worker_function(int id, std::atomic<bool>& running) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> distrib(50, 500); // Random delay

    Logger& logger = Logger::get_instance(); // Get logger instance

    logger.log(LogLevel::INFO, "Worker " + std::to_string(id) + " started.");

    int count = 0;
    while (running.load()) {
        std::string msg = "Worker " + std::to_string(id) + " processing item " + std::to_string(++count);
        
        // Simulate different log levels
        if (count % 10 == 0) {
            logger.log(LogLevel::WARNING, msg + " - potential issue detected!");
        } else if (count % 25 == 0) {
            logger.log(LogLevel::ERROR, msg + " - critical failure!");
        } else {
            logger.log(LogLevel::INFO, msg);
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(distrib(gen)));
    }
    logger.log(LogLevel::INFO, "Worker " + std::to_string(id) + " finished.");
}

int main() {
    std::cout << "--- SiemensGPT Multithreaded Logging System ---\n\n";

    const int num_workers = 5;
    std::atomic<bool> running(true);
    std::vector<std::thread> worker_threads;

    // Initialize logger (optional: specify filename)
    Logger::get_instance("my_application.log");

    // Start worker threads
    for (int i = 0; i < num_workers; ++i) {
        worker_threads.emplace_back(worker_function, i + 1, std::ref(running));
    }

    std::cout << "\n[Main]: Worker threads started. Running for 10 seconds...\n";
    std::this_thread::sleep_for(std::chrono::seconds(10)); // Let workers log for a while

    std::cout << "\n[Main]: Signaling worker threads to stop...\n";
    running = false; // Signal workers to stop

    // Join worker threads
    for (auto& t : worker_threads) {
        if (t.joinable()) {
            t.join();
        }
    }

    std::cout << "[Main]: All worker threads joined.\n";
    std::cout << "[Main]: Shutting down logger (processing remaining messages)...\n";
    Logger::get_instance().shutdown(); // Ensure all logs are written

    std::cout << "\n--- Demo Complete ---\n";
    std::cout << "Check 'my_application.log' for output.\n";
    return 0;
}