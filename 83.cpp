#include <iostream>
#include <string>
#include <map>
#include <set> // For ordered tasks
#include <functional> // For std::function
#include <chrono>     // For time management
#include <thread>     // For std::thread
#include <mutex>      // For std::mutex, std::unique_lock
#include <condition_variable> // For std::condition_variable
#include <atomic>     // For std::atomic<bool>
#include <vector>     // For main demo
#include <numeric>    // For std::iota
#include <ctime>      // For std::time_t, std::localtime
#include <iomanip>    // For std::put_time

// --- Task Structure ---
struct Task {
    std::string id;
    std::function<void()> func;
    std::chrono::steady_clock::time_point next_run_time;
    std::chrono::milliseconds interval; // 0 for non-recurring
    bool is_recurring;

    // Default constructor
    Task() : interval(std::chrono::milliseconds(0)), is_recurring(false) {}
};

/**
 * @brief A thread-safe task scheduler that executes functions at future times or intervals.
 */
class TaskScheduler {
public:
    /**
     * @brief Constructor. Initializes the scheduler and starts the background thread.
     */
    TaskScheduler() : running_(true) {
        scheduler_thread_ = std::thread(&TaskScheduler::_scheduler_loop, this);
        std::cout << "[Scheduler]: Initialized and background thread started.\n";
    }

    /**
     * @brief Destructor. Stops the background thread and joins it.
     */
    ~TaskScheduler() {
        running_ = false; // Signal the scheduler thread to stop
        cv_.notify_one(); // Wake up the thread if it's waiting
        if (scheduler_thread_.joinable()) {
            scheduler_thread_.join(); // Wait for the thread to finish
        }
        std::cout << "[Scheduler]: Shutting down.\n";
    }

    /**
     * @brief Schedules a function to run once after a specified delay.
     * @param id A unique identifier for the task.
     * @param func The function to execute.
     * @param delay The delay before the function executes.
     * @return True if scheduled successfully, false if ID already exists.
     */
    bool schedule_once(const std::string& id, std::function<void()> func, std::chrono::milliseconds delay) {
        std::unique_lock<std::mutex> lock(tasks_mutex_);
        if (tasks_by_id_.count(id)) {
            std::cerr << "[Scheduler]: Error: Task with ID '" << id << "' already exists. Cannot schedule_once.\n";
            return false;
        }

        Task new_task;
        new_task.id = id;
        new_task.func = std::move(func);
        new_task.next_run_time = std::chrono::steady_clock::now() + delay;
        new_task.is_recurring = false;
        new_task.interval = std::chrono::milliseconds(0);

        tasks_by_id_[id] = new_task;
        tasks_by_time_.insert({new_task.next_run_time, id});
        lock.unlock(); // Release lock before notifying to avoid contention
        cv_.notify_one(); // Notify scheduler thread about new task
        std::cout << "[Scheduler]: Scheduled one-shot task '" << id << "' to run in " << delay.count() << "ms.\n";
        return true;
    }

    /**
     * @brief Schedules a function to run repeatedly after an initial delay and then at regular intervals.
     * @param id A unique identifier for the task.
     * @param func The function to execute.
     * @param initial_delay The delay before the first execution.
     * @param interval The interval between subsequent executions.
     * @return True if scheduled successfully, false if ID already exists.
     */
    bool schedule_interval(const std::string& id, std::function<void()> func,
                           std::chrono::milliseconds initial_delay, std::chrono::milliseconds interval) {
        std::unique_lock<std::mutex> lock(tasks_mutex_);
        if (tasks_by_id_.count(id)) {
            std::cerr << "[Scheduler]: Error: Task with ID '" << id << "' already exists. Cannot schedule_interval.\n";
            return false;
        }

        Task new_task;
        new_task.id = id;
        new_task.func = std::move(func);
        new_task.next_run_time = std::chrono::steady_clock::now() + initial_delay;
        new_task.is_recurring = true;
        new_task.interval = interval;

        tasks_by_id_[id] = new_task;
        tasks_by_time_.insert({new_task.next_run_time, id});
        lock.unlock();
        cv_.notify_one();
        std::cout << "[Scheduler]: Scheduled recurring task '" << id << "' to run first in " << initial_delay.count()
                  << "ms, then every " << interval.count() << "ms.\n";
        return true;
    }

    /**
     * @brief Cancels a scheduled task.
     * @param id The ID of the task to cancel.
     * @return True if the task was found and cancelled, false otherwise.
     */
    bool cancel_task(const std::string& id) {
        std::unique_lock<std::mutex> lock(tasks_mutex_);
        auto it_id = tasks_by_id_.find(id);
        if (it_id == tasks_by_id_.end()) {
            std::cerr << "[Scheduler]: Error: Task with ID '" << id << "' not found for cancellation.\n";
            return false;
        }

        // Remove from tasks_by_time_ using its current next_run_time and id
        tasks_by_time_.erase({it_id->second.next_run_time, id});
        tasks_by_id_.erase(it_id);
        lock.unlock();
        cv_.notify_one(); // Notify scheduler in case the cancelled task was the next one
        std::cout << "[Scheduler]: Cancelled task '" << id << "'.\n";
        return true;
    }

private:
    std::map<std::string, Task> tasks_by_id_; // Stores Task objects by ID
    // Stores (next_run_time, task_id) pairs, ordered by time for efficient retrieval of next task
    std::set<std::pair<std::chrono::steady_clock::time_point, std::string>> tasks_by_time_;
    
    mutable std::mutex tasks_mutex_; // Protects access to tasks_by_id_ and tasks_by_time_
    std::condition_variable cv_;      // Used to signal the scheduler thread
    std::atomic<bool> running_;       // Flag to control the scheduler thread's lifecycle
    std::thread scheduler_thread_;    // The background thread that executes tasks

    /**
     * @brief The main loop for the background scheduler thread.
     *        It waits for tasks to become due and executes them.
     */
    void _scheduler_loop() {
        std::cout << "[Scheduler Thread]: Started.\n";
        while (running_.load()) {
            std::unique_lock<std::mutex> lock(tasks_mutex_);

            if (tasks_by_time_.empty()) {
                // If no tasks, wait indefinitely until a new task is added or shutdown
                cv_.wait(lock, [&]{ return !running_.load() || !tasks_by_time_.empty(); });
            } else {
                // Get the next task's run time
                auto next_task_entry = *tasks_by_time_.begin();
                auto next_run_time = next_task_entry.first;

                // Wait until the next task is due or a new task is added (or shutdown)
                // The predicate checks if we need to wake up for reasons other than time (e.g., shutdown)
                cv_.wait_until(lock, next_run_time, [&]{ return !running_.load(); });
            }

            if (!running_.load()) {
                break; // Exit loop if shutdown signaled
            }

            // Process tasks that are due or overdue
            auto now = std::chrono::steady_clock::now();
            std::vector<std::string> tasks_to_execute;

            // Collect IDs of tasks that are due
            // Iterate through tasks_by_time_ and move due tasks to a temporary list
            // This is done while holding the lock.
            for (auto it = tasks_by_time_.begin(); it != tasks_by_time_.end(); ) {
                if (it->first <= now) {
                    tasks_to_execute.push_back(it->second);
                    it = tasks_by_time_.erase(it); // Remove from ordered set
                } else {
                    break; // tasks_by_time_ is sorted, so subsequent tasks are not due yet
                }
            }
            
            // Execute tasks and update/remove them
            for (const std::string& task_id : tasks_to_execute) {
                auto it_task = tasks_by_id_.find(task_id);
                if (it_task != tasks_by_id_.end()) {
                    Task& task = it_task->second;
                    // Execute the task's function
                    lock.unlock(); // Release lock during execution to avoid deadlocks if func needs scheduler
                    std::cout << "[Scheduler Thread]: Executing task '" << task.id << "'...\n";
                    try {
                        task.func();
                    } catch (const std::exception& e) {
                        std::cerr << "[Scheduler Thread]: Error executing task '" << task.id << "': " << e.what() << std::endl;
                    }
                    lock.lock(); // Re-acquire lock

                    if (task.is_recurring) {
                        // Update next_run_time and re-insert into tasks_by_time_
                        // Schedule from 'now' + interval to avoid time drift
                        task.next_run_time = std::chrono::steady_clock::now() + task.interval; 
                        tasks_by_time_.insert({task.next_run_time, task.id});
                    } else {
                        // One-shot task, remove completely
                        tasks_by_id_.erase(it_task);
                    }
                }
            }
        }
        std::cout << "[Scheduler Thread]: Stopped.\n";
    }
};

// --- Example Functions to Schedule ---

// Helper function to print messages with a timestamp
void print_message(const std::string& msg) {
    auto now = std::chrono::system_clock::now();
    std::time_t current_time = std::chrono::system_clock::to_time_t(now);
    std::cout << "[" << std::put_time(std::localtime(&current_time), "%H:%M:%S") << "] " << msg << std::endl;
}

int main() {
    std::cout << "--- SiemensGPT Task Scheduler ---\n\n";

    TaskScheduler scheduler;

    // --- Schedule one-shot tasks ---
    // Task 1: Runs after 2 seconds
    scheduler.schedule_once("greeting_task", []{ print_message("Hello, SiemensGPT!"); }, std::chrono::seconds(2));
    // Task 2: Runs after 7 seconds
    scheduler.schedule_once("farewell_task", []{ print_message("Goodbye from a one-shot task!"); }, std::chrono::seconds(7));
    // Task 3: Runs after 500 milliseconds (should be one of the first to execute)
    scheduler.schedule_once("urgent_task", []{ print_message("This is an urgent task!"); }, std::chrono::milliseconds(500));

    // --- Schedule recurring tasks ---
    // Task 4: Runs first after 1 second, then every 3 seconds
    scheduler.schedule_interval("heartbeat", []{ print_message("Scheduler Heartbeat!"); },
                                std::chrono::seconds(1), std::chrono::seconds(3));
    
    // Task 5: A counter task, runs first after 3 seconds, then every 2 seconds
    int counter = 0; // Capture by reference in lambda to modify
    scheduler.schedule_interval("counter_task", [&counter]{
        print_message("Counter: " + std::to_string(++counter));
    }, std::chrono::seconds(3), std::chrono::seconds(2));

    // --- Attempt to schedule a task with an existing ID (should fail) ---
    scheduler.schedule_once("heartbeat", []{ print_message("Duplicate heartbeat attempt!"); }, std::chrono::seconds(5));

    // --- Cancel a task ---
    std::this_thread::sleep_for(std::chrono::seconds(4)); // Let some tasks run first
    scheduler.cancel_task("farewell_task"); // Cancel this task before it has a chance to run
    scheduler.cancel_task("non_existent_task"); // Attempt to cancel a task that doesn't exist

    std::cout << "\n[Main]: Scheduler running. Waiting for tasks...\n";
    std::cout << "[Main]: Press Enter to stop the scheduler and exit.\n";
    std::cin.ignore(); // Keep main thread alive until user input

    std::cout << "[Main]: User requested shutdown.\n";

    // The scheduler's destructor will be called automatically when `scheduler` goes out of scope,
    // which will handle stopping the background thread and joining it gracefully.

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}