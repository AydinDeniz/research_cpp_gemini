#include <iostream>
#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <memory> // For unique_ptr
#include <random> // For simulating task work

// --- Task Structure for Prioritized Queue ---
struct ThreadPoolTask {
    int priority; // Higher value = higher priority
    long long submission_time; // For FIFO tie-breaking on same priority
    std::function<void()> func;

    // Custom comparator for std::priority_queue (max-heap based on priority)
    // std::priority_queue is a max-heap by default.
    // So, `operator<` should define what "less" means for priority.
    // If priority is 5 and other.priority is 10, then 5 < 10, so 10 should be "greater" and come first.
    // For max-heap, we want the element with the highest priority to be at the top.
    bool operator<(const ThreadPoolTask& other) const {
        if (priority != other.priority) {
            return priority < other.priority; // Task with lower priority is "less"
        }
        return submission_time > other.submission_time; // Older tasks (smaller submission_time) are "less" (come first for tie-breaking)
    }
};

// --- ThreadPool Class ---
class ThreadPool {
public:
    /**
     * @brief Constructs a ThreadPool with specified scaling parameters.
     * @param min_threads The minimum number of worker threads to maintain.
     * @param max_threads The maximum number of worker threads the pool can scale up to.
     * @param idle_timeout The duration an idle thread waits before attempting to scale down.
     * @param scale_up_task_threshold If pending tasks exceed (current_threads * this factor), scale up.
     */
    ThreadPool(int min_threads = 2, int max_threads = 8,
               std::chrono::milliseconds idle_timeout = std::chrono::seconds(5),
               int scale_up_task_threshold = 2);

    /**
     * @brief Destroys the ThreadPool, stopping all workers and joining them.
     */
    ~ThreadPool();

    /**
     * @brief Enqueues a new task with a given priority.
     * @tparam F The function type of the task.
     * @tparam Args The argument types for the function.
     * @param priority The priority of the task (higher value = higher priority).
     * @param f The function to execute.
     * @param args The arguments to pass to the function.
     * @throws std::runtime_error if enqueuing on a stopped pool.
     */
    template <class F, class... Args>
    void enqueue(int priority, F&& f, Args&&... args);

    // Get current pool stats (for monitoring)
    int getCurrentThreadCount() const { return current_threads.load(); }
    int getActiveThreadCount() const { return active_threads.load(); }
    int getIdleThreadCount() const { return idle_threads.load(); }
    size_t getPendingTaskCount() {
        std::unique_lock<std::mutex> lock(queue_mutex); // Lock to safely access tasks.size()
        return tasks.size();
    }

private:
    std::vector<std::unique_ptr<std::thread>> workers;
    std::priority_queue<ThreadPoolTask> tasks; // Max-heap, highest priority at top

    mutable std::mutex queue_mutex; // Mutable for getPendingTaskCount
    std::condition_variable condition; // For workers to wait on tasks
    std::atomic<bool> stop_pool; // Signals workers to stop
    std::atomic<int> current_threads; // Total number of threads in the pool
    std::atomic<int> active_threads;  // Number of threads currently executing a task
    std::atomic<int> idle_threads;    // Number of threads currently waiting for a task

    int min_threads_limit;
    int max_threads_limit;
    std::chrono::milliseconds idle_timeout_duration;
    int scale_up_task_threshold; // If pending tasks > (current_threads * this), scale up

    /**
     * @brief The main loop executed by each worker thread.
     *        Handles task retrieval, execution, and dynamic scaling down.
     */
    void worker_loop();

    /**
     * @brief Adds a new worker thread to the pool.
     */
    void add_worker_thread();
};

// --- ThreadPool Implementation ---

ThreadPool::ThreadPool(int min_t, int max_t, std::chrono::milliseconds idle_t, int scale_up_thresh)
    : stop_pool(false), current_threads(0), active_threads(0), idle_threads(0),
      min_threads_limit(min_t), max_threads_limit(max_t), idle_timeout_duration(idle_t),
      scale_up_task_threshold(scale_up_thresh) {

    if (min_threads_limit <= 0 || max_threads_limit < min_threads_limit) {
        throw std::invalid_argument("Invalid thread limits: min_threads must be > 0 and max_threads >= min_threads.");
    }
    if (scale_up_task_threshold <= 0) {
        throw std::invalid_argument("Scale up task threshold must be positive.");
    }

    for (int i = 0; i < min_threads_limit; ++i) {
        add_worker_thread();
    }
    std::cout << "ThreadPool initialized with " << min_threads_limit << " worker threads.\n";
}

ThreadPool::~ThreadPool() {
    stop_pool = true;
    condition.notify_all(); // Wake up all waiting threads
    for (auto& worker : workers) {
        if (worker->joinable()) {
            worker->join();
        }
    }
    std::cout << "ThreadPool shut down. All " << current_threads.load() << " threads joined.\n";
}

template <class F, class... Args>
void ThreadPool::enqueue(int priority, F&& f, Args&&... args) {
    if (stop_pool) {
        throw std::runtime_error("enqueue on stopped ThreadPool");
    }

    // Create a packaged task to hold the function and its arguments
    auto task_func = std::bind(std::forward<F>(f), std::forward<Args>(args)...);

    ThreadPoolTask new_task;
    new_task.priority = priority;
    new_task.submission_time = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::high_resolution_clock::now().time_since_epoch()).count();
    new_task.func = task_func;

    {
        std::unique_lock<std::mutex> lock(queue_mutex);
        tasks.push(std::move(new_task));

        // Dynamic scaling: Scale up if backlog is high and not at max threads
        // Check if pending tasks are significantly more than current active/idle threads
        if (tasks.size() > (size_t)current_threads.load() * scale_up_task_threshold &&
            current_threads.load() < max_threads_limit) {
            add_worker_thread();
            std::cout << "[Scaling Up] New thread added. Total threads: " << current_threads.load()
                      << ", Pending tasks: " << tasks.size() << "\n";
        }
    }
    condition.notify_one(); // Notify one waiting worker
}

void ThreadPool::worker_loop() {
    // This atomic increment is done here because the thread is "born" and ready to work.
    // It will be decremented when the thread finally exits.
    current_threads++;

    while (true) {
        ThreadPoolTask task;
        {
            std::unique_lock<std::mutex> lock(queue_mutex);

            idle_threads++; // This thread is now idle and waiting

            // Wait for a task or a signal to stop/scale down
            // The predicate handles stop_pool and task availability
            bool has_task = condition.wait_for(lock, idle_timeout_duration,
                                               [this]{ return stop_pool || !tasks.empty(); });

            idle_threads--; // This thread is no longer idle (either got task, or exiting)

            if (stop_pool && tasks.empty()) {
                current_threads--; // This thread is exiting because pool is stopping and no more tasks
                return;
            }

            if (!has_task) { // Timed out, no task available
                if (current_threads.load() > min_threads_limit) {
                    // This thread has been idle for too long, and we have more than min_threads.
                    // This thread will self-terminate to scale down the pool.
                    // This is a simple scale-down mechanism. In a very high-contention scenario
                    // with many threads timing out simultaneously, it could potentially drop
                    // below min_threads_limit briefly if not careful, but `current_threads.load()`
                    // check helps mitigate this.
                    current_threads--; // This thread is exiting
                    std::cout << "[Scaling Down] Thread timed out and exited. Total threads: " << current_threads.load() << "\n";
                    return;
                }
                // If we timed out but are at min_threads, just go back to waiting.
                continue; // Loop again to wait
            }

            // If we reached here, we either have a task or stop_pool is true but tasks are still present.
            if (tasks.empty()) {
                // This can happen due to spurious wakeup or if another thread took the task
                // just before this thread acquired the lock. Just loop and wait again.
                continue;
            }

            active_threads++; // This thread is now active
            task = std::move(tasks.top());
            tasks.pop();
        } // Lock is released here before executing the task

        try {
            task.func(); // Execute the task
        } catch (const std::exception& e) {
            std::cerr << "Task execution failed: " << e.what() << std::endl;
        }
        active_threads--; // This thread is no longer active
    }
}

void ThreadPool::add_worker_thread() {
    workers.emplace_back(std::make_unique<std::thread>(&ThreadPool::worker_loop, this));
    // current_threads is incremented inside worker_loop when it starts.
    // This ensures it's only counted when the thread is fully initialized and running its loop.
}

// --- Demo Function ---
void simulate_task(int id, int priority, int duration_ms) {
    std::random_device rd;
    std::mt19937 gen(rd() + id + priority);
    std::uniform_int_distribution<> distrib(duration_ms / 2, duration_ms * 2);

    std::cout << "Task " << id << " (P:" << priority << ") started. Simulating work for ~" << duration_ms << "ms.\n";
    std::this_thread::sleep_for(std::chrono::milliseconds(distrib(gen)));
    std::cout << "Task " << id << " (P:" << priority << ") finished.\n";
}

int main() {
    std::cout << "--- SiemensGPT ThreadPool with Prioritization and Dynamic Scaling ---\n\n";

    try {
        // Initialize ThreadPool: min 2 threads, max 5 threads, idle timeout 2 seconds, scale up if tasks > current_threads * 2
        ThreadPool pool(2, 5, std::chrono::seconds(2), 2);

        std::cout << "\n--- Enqueuing tasks ---\n";

        // Enqueue some tasks with varying priorities
        pool.enqueue(5, simulate_task, 1, 5, 100); // High priority
        pool.enqueue(1, simulate_task, 2, 1, 500); // Low priority, long running
        pool.enqueue(3, simulate_task, 3, 3, 200); // Medium priority
        pool.enqueue(5, simulate_task, 4, 5, 150); // High priority
        pool.enqueue(2, simulate_task, 5, 2, 300); // Low-medium priority
        pool.enqueue(4, simulate_task, 6, 4, 100); // Medium-high priority

        // Enqueue more tasks to trigger scaling up
        std::cout << "\n--- Enqueuing more tasks to trigger scaling up ---\n";
        for (int i = 7; i <= 15; ++i) {
            pool.enqueue(i % 5 + 1, simulate_task, i, i % 5 + 1, 50 + (i * 10));
            std::this_thread::sleep_for(std::chrono::milliseconds(50)); // Small delay
        }

        std::cout << "\n--- Monitoring pool status ---\n";
        for (int i = 0; i < 15; ++i) {
            std::cout << "Pool Status: Current=" << pool.getCurrentThreadCount()
                      << ", Active=" << pool.getActiveThreadCount()
                      << ", Idle=" << pool.getIdleThreadCount()
                      << ", Pending=" << pool.getPendingTaskCount() << "\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }

        std::cout << "\n--- All tasks enqueued. Waiting for completion and potential scaling down ---\n";

        // Let the pool run for a while to observe scaling down
        std::this_thread::sleep_for(std::chrono::seconds(10));

        std::cout << "\n--- Final pool status before shutdown ---\n";
        std::cout << "Pool Status: Current=" << pool.getCurrentThreadCount()
                  << ", Active=" << pool.getActiveThreadCount()
                  << ", Idle=" << pool.getIdleThreadCount()
                  << ", Pending=" << pool.getPendingTaskCount() << "\n";

    } catch (const std::exception& e) {
        std::cerr << "An error occurred: " << e.what() << "\n";
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}