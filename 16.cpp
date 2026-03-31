#include <iostream>         // For standard input/output (std::cout)
#include <vector>           // For std::vector
#include <queue>            // For std::queue (our shared job buffer)
#include <thread>           // For std::thread
#include <mutex>            // For std::mutex
#include <condition_variable> // For std::condition_variable
#include <chrono>           // For std::chrono::high_resolution_clock, std::chrono::milliseconds
#include <string>           // For std::string, std::to_string
#include <random>           // For std::random_device, std::mt19937, std::uniform_int_distribution
#include <atomic>           // For std::atomic<bool>
#include <algorithm>        // For std::sort

// --- 1. Job Structure ---
struct Job {
    int id;
    std::string name;
    std::chrono::milliseconds duration; // Simulated duration of the job
    std::chrono::high_resolution_clock::time_point start_time; // Actual start time
    std::chrono::high_resolution_clock::time_point end_time;   // Actual end time

    Job(int i, const std::string& n, std::chrono::milliseconds d)
        : id(i), name(n), duration(d) {}
};

// --- Global Shared Resources ---
std::queue<Job> job_queue;                  // The queue where jobs wait for processing
std::mutex queue_mutex;                     // Mutex to protect access to job_queue
std::condition_variable queue_cv;           // Condition variable for workers to wait on new jobs

std::vector<Job> completed_jobs_results;    // Stores details of completed jobs
std::mutex results_mutex;                   // Mutex to protect access to completed_jobs_results

std::atomic<bool> stop_workers(false);      // Flag to signal worker threads to stop

// --- 2. Worker Thread Function ---
void worker_function(int worker_id) {
    std::cout << "Worker " << worker_id << ": Started.\n";

    while (true) {
        Job current_job(0, "", std::chrono::milliseconds(0)); // Default-construct a job

        { // Scope for lock on queue_mutex
            std::unique_lock<std::mutex> lock(queue_mutex);

            // Wait until there's a job in the queue OR the stop_workers flag is set.
            // The lambda predicate prevents spurious wakeups and ensures the condition is met.
            queue_cv.wait(lock, [&] {
                return !job_queue.empty() || stop_workers.load();
            });

            // Check for shutdown condition:
            // If stop_workers is true AND the job_queue is empty, it means no more jobs
            // will be added, and we should exit.
            if (stop_workers.load() && job_queue.empty()) {
                std::cout << "Worker " << worker_id << ": No more jobs and shutdown signaled. Exiting.\n";
                break; // Exit the worker loop
            }

            // If we reached here, there must be a job to process.
            current_job = job_queue.front(); // Get the job
            job_queue.pop();                 // Remove it from the queue
            std::cout << "Worker " << worker_id << ": Picked up Job " << current_job.id
                      << " (" << current_job.name << "). Jobs left in queue: "
                      << job_queue.size() << "\n";
        } // Lock on queue_mutex is released here

        // Simulate job execution (outside the lock to allow other workers to pick jobs)
        current_job.start_time = std::chrono::high_resolution_clock::now();
        std::this_thread::sleep_for(current_job.duration); // Simulate work
        current_job.end_time = std::chrono::high_resolution_clock::now();

        { // Scope for lock on results_mutex
            std::lock_guard<std::mutex> lock(results_mutex);
            completed_jobs_results.push_back(current_job); // Store the completed job details
        }

        std::cout << "Worker " << worker_id << ": Finished Job " << current_job.id << ".\n";
    }
}

// --- Main Function ---
int main() {
    std::cout << "--- Simple Multithreaded Job Scheduler ---\n\n";

    const int NUM_WORKERS = 4;  // Number of worker threads
    const int NUM_JOBS = 15;    // Total number of jobs to schedule

    // Setup for random job durations
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> distrib_duration(100, 1000); // Job durations between 100ms and 1000ms

    // 1. Create and add jobs to the queue
    std::cout << "Main: Creating " << NUM_JOBS << " jobs and adding them to the queue...\n";
    {
        std::lock_guard<std::mutex> lock(queue_mutex); // Protect queue access
        for (int i = 0; i < NUM_JOBS; ++i) {
            std::string job_name = "Task-" + std::to_string(i + 1);
            std::chrono::milliseconds duration(distrib_duration(gen));
            job_queue.push(Job(i + 1, job_name, duration));
            std::cout << "Main: Added Job " << i + 1 << " (" << job_name << ") with duration " << duration.count() << "ms.\n";
        }
    }
    queue_cv.notify_all(); // Notify all workers that jobs are now available

    // 2. Launch worker threads
    std::vector<std::thread> workers;
    std::cout << "\nMain: Launching " << NUM_WORKERS << " worker threads...\n";
    for (int i = 0; i < NUM_WORKERS; ++i) {
        workers.emplace_back(worker_function, i + 1);
    }

    // 3. Allow workers to process jobs.
    // In a real application, this might involve waiting for external events,
    // or continuously adding new jobs. For this demo, we'll wait until
    // all jobs are likely processed before signaling shutdown.
    // A more robust solution would track the count of completed jobs.
    std::cout << "\nMain: All jobs submitted. Workers are processing...\n";
    // Wait for a duration that should be sufficient for most jobs to start/finish
    std::this_thread::sleep_for(std::chrono::seconds(NUM_JOBS * 500 / NUM_WORKERS / 1000 + 1)); // Heuristic wait

    // 4. Signal workers to stop and wait for them to finish
    std::cout << "\nMain: Signalling worker threads to stop and joining...\n";
    stop_workers.store(true); // Set the atomic flag to true
    queue_cv.notify_all();    // Wake up all waiting workers so they can check the stop_workers flag

    // Join all worker threads
    for (std::thread& worker : workers) {
        worker.join();
    }
    std::cout << "Main: All worker threads have finished.\n";

    // 5. Report completion times
    std::cout << "\n--- Job Completion Report ---\n";
    if (completed_jobs_results.empty()) {
        std::cout << "No jobs were completed.\n";
    } else {
        // Sort results by job ID for consistent reporting
        std::sort(completed_jobs_results.begin(), completed_jobs_results.end(),
                  [](const Job& a, const Job& b) { return a.id < b.id; });

        for (const auto& job : completed_jobs_results) {
            auto duration_taken = std::chrono::duration_cast<std::chrono::milliseconds>(job.end_time - job.start_time);
            std::cout << "Job " << job.id << " (" << job.name << "): "
                      << "Scheduled Duration: " << job.duration.count() << "ms, "
                      << "Actual Duration: " << duration_taken.count() << "ms\n";
        }
    }

    std::cout << "\n--- End of Job Scheduler Demonstration ---\n";

    return 0;
}