#include <iostream>  // For standard input/output (std::cout, std::cerr)
#include <chrono>    // For std::chrono::seconds, std::this_thread::sleep_for
#include <thread>    // For std::this_thread
#include <cstdlib>   // For EXIT_SUCCESS, EXIT_FAILURE, getpid()
#include <random>    // For std::random_device, std::mt19937, std::uniform_int_distribution
#include <csignal>   // For raise() (optional, for more realistic signal crash)

int main(int argc, char* argv[]) {
    // Print a startup message with the process ID
    std::cout << "Mock Service (PID: " << getpid() << ") started." << std::endl;

    // Seed the random number generator
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> distrib_duration(3, 8); // Service runs for 3-8 seconds
    std::uniform_int_distribution<> distrib_crash_type(1, 10); // Random number for crash decision

    int run_duration = distrib_duration(gen); // How long the service will run
    int crash_type = distrib_crash_type(gen); // Determines how the service will exit

    std::cout << "  Mock Service (PID: " << getpid() << ") will run for " << run_duration << " seconds." << std::endl;

    // Simulate work by sleeping
    for (int i = 0; i < run_duration; ++i) {
        std::cout << "  Mock Service (PID: " << getpid() << ") running... (" << i + 1 << "/" << run_duration << ")" << std::endl;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    // Decide how to exit based on random_value
    if (crash_type <= 3) { // 30% chance to exit normally
        std::cout << "Mock Service (PID: " << getpid() << ") exiting normally." << std::endl;
        return EXIT_SUCCESS;
    } else if (crash_type <= 7) { // 40% chance to crash with a non-zero exit code
        std::cerr << "Mock Service (PID: " << getpid() << ") CRASHING with exit code 1!" << std::endl;
        return EXIT_FAILURE; // Simulate a crash with non-zero exit status
    } else { // 30% chance to simulate a signal-based crash (e.g., SIGSEGV)
        std::cerr << "Mock Service (PID: " << getpid() << ") SIMULATING SIGNAL CRASH (SIGSEGV)!" << std::endl;
        // In a real scenario, this would be a segfault. Here, we force a signal.
        // Note: This will terminate the process abruptly.
        raise(SIGSEGV);
        // The code below will likely not be reached
        return EXIT_FAILURE; // Fallback, though raise() will terminate it
    }
}
#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string
#include <fstream>   // For std::ofstream
#include <chrono>    // For std::chrono::system_clock, std::chrono::seconds, std::this_thread::sleep_for
#include <thread>    // For std::this_thread
#include <vector>    // Not strictly used, but good for general C++ practice
#include <sstream>   // For std::stringstream
#include <iomanip>   // For std::put_time
#include <cstdlib>   // For exit(), getenv()
#include <unistd.h>  // For fork(), execv(), getpid(), kill()
#include <sys/wait.h> // For waitpid(), WIFEXITED(), WEXITSTATUS(), WIFSIGNALED(), WTERMSIG()
#include <sys/types.h> // For pid_t
#include <csignal>   // For signal(), sig_atomic_t, SIGINT, SIGTERM
#include <cstring>   // For strerror()
#include <cerrno>    // For errno

// Global flag to control the main monitoring loop, set by signal handler
volatile sig_atomic_t keep_running = 1;

/**
 * @brief Signal handler for graceful shutdown (e.g., Ctrl+C).
 * @param signal_num The signal received.
 */
void signal_handler(int signal_num) {
    if (signal_num == SIGINT || signal_num == SIGTERM) {
        std::cerr << "\nMonitor received signal " << signal_num << ". Initiating graceful shutdown...\n";
        keep_running = 0;
    }
}

/**
 * @brief Returns a formatted timestamp string.
 * @return Current timestamp as a string.
 */
std::string getTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto in_time_t = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << std::put_time(std::localtime(&in_time_t), "%Y-%m-%d %H:%M:%S");
    return ss.str();
}

/**
 * @brief Logs a message to the specified log file.
 * @param log_filepath The path to the log file.
 * @param message The message to log.
 */
void log_message(const std::string& log_filepath, const std::string& message) {
    std::ofstream log_file(log_filepath, std::ios_base::app); // Open in append mode
    if (log_file.is_open()) {
        log_file << getTimestamp() << " - " << message << std::endl;
    } else {
        std::cerr << getTimestamp() << " - ERROR: Could not open log file: " << log_filepath << std::endl;
    }
}

/**
 * @brief Manages a background service, monitoring its status and restarting it if it crashes.
 */
class ServiceMonitor {
public:
    /**
     * @brief Constructs a ServiceMonitor.
     * @param service_executable The full path to the service executable to monitor.
     * @param log_filepath The path to the file where restart events will be logged.
     * @param monitor_interval_seconds How often to check the service's status (in seconds).
     */
    ServiceMonitor(const std::string& service_executable, const std::string& log_filepath, int monitor_interval_seconds = 5)
        : service_executable_(service_executable),
          log_filepath_(log_filepath),
          monitor_interval_seconds_(monitor_interval_seconds),
          child_pid_(-1),
          restart_count_(0) {
        log_message(log_filepath_, "Service Monitor initialized for service: " + service_executable_);
    }

    /**
     * @brief Destructor. Ensures the monitored service is terminated if still running.
     */
    ~ServiceMonitor() {
        if (child_pid_ != -1) {
            log_message(log_filepath_, "Monitor shutting down. Attempting to terminate service PID " + std::to_string(child_pid_) + ".");
            kill(child_pid_, SIGTERM); // Send SIGTERM to the child
            // Give it a moment to terminate gracefully
            std::this_thread::sleep_for(std::chrono::seconds(1));
            // If it's still there, force kill
            int status;
            pid_t result = waitpid(child_pid_, &status, WNOHANG);
            if (result == 0) { // Still running
                 log_message(log_filepath_, "Service PID " + std::to_string(child_pid_) + " did not terminate gracefully. Sending SIGKILL.");
                 kill(child_pid_, SIGKILL);
                 waitpid(child_pid_, &status, 0); // Wait for it to definitely die
            }
        }
        log_message(log_filepath_, "Service Monitor stopped.");
    }

    /**
     * @brief Starts the monitoring process. This function blocks until `keep_running` is false.
     */
    void startMonitoring() {
        log_message(log_filepath_, "Starting initial service instance.");
        startService(); // Start the first instance of the service

        while (keep_running) {
            int status;
            // Check child process status non-blockingly
            pid_t result = waitpid(child_pid_, &status, WNOHANG);

            if (result == 0) { // Child is still running
                std::this_thread::sleep_for(std::chrono::seconds(monitor_interval_seconds_));
            } else if (result == child_pid_) { // Child terminated
                std::string termination_reason;
                if (WIFEXITED(status)) {
                    int exit_status = WEXITSTATUS(status);
                    termination_reason = "exited with status " + std::to_string(exit_status);
                    if (exit_status != 0) {
                        termination_reason += " (FAILURE)";
                    } else {
                        termination_reason += " (SUCCESS)";
                    }
                } else if (WIFSIGNALED(status)) {
                    int signal_num = WTERMSIG(status);
                    termination_reason = "terminated by signal " + std::to_string(signal_num) + " (" + strsignal(signal_num) + ") (CRASH)";
                } else {
                    termination_reason = "terminated for unknown reason";
                }

                log_message(log_filepath_, "Service PID " + std::to_string(child_pid_) + " " + termination_reason + ".");

                // Only restart if it wasn't a clean exit (EXIT_SUCCESS)
                if (!WIFEXITED(status) || WEXITSTATUS(status) != EXIT_SUCCESS) {
                    restart_count_++;
                    log_message(log_filepath_, "Restarting service. Total restarts: " + std::to_string(restart_count_) + ".");
                    startService(); // Restart the service
                } else {
                    log_message(log_filepath_, "Service PID " + std::to_string(child_pid_) + " exited successfully. Not restarting.");
                    keep_running = 0; // Stop monitoring if service exits successfully
                }
            } else if (result == -1) { // Error from waitpid
                log_message(log_filepath_, "Error calling waitpid for PID " + std::to_string(child_pid_) + ": " + std::string(strerror(errno)) + ". Stopping monitor.");
                keep_running = 0;
            }
        }
        log_message(log_filepath_, "Monitoring loop finished.");
    }

private:
    std::string service_executable_;
    std::string log_filepath_;
    int monitor_interval_seconds_;
    pid_t child_pid_;
    int restart_count_;

    /**
     * @brief Forks a new process and executes the service executable.
     */
    void startService() {
        pid_t pid = fork();

        if (pid == -1) {
            log_message(log_filepath_, "ERROR: Failed to fork process: " + std::string(strerror(errno)) + ". Cannot start service.");
            keep_running = 0; // Critical error, stop monitoring
        } else if (pid == 0) { // Child process
            // Prepare arguments for execv. argv[0] is the program name, followed by arguments, ending with nullptr.
            char* args[] = {const_cast<char*>(service_executable_.c_str()), nullptr};
            
            // Execute the service program
            execv(service_executable_.c_str(), args);

            // If execv returns, it means it failed
            std::cerr << getTimestamp() << " - ERROR: execv failed for " << service_executable_ << ": " << strerror(errno) << std::endl;
            _exit(127); // Exit child process immediately with a distinct error code
        } else { // Parent process
            child_pid_ = pid;
            log_message(log_filepath_, "Service '" + service_executable_ + "' launched with PID " + std::to_string(child_pid_) + ".");
        }
    }
};

int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Service Monitor ---\n";
    std::cout << "This program monitors a background service and restarts it if it crashes.\n";
    std::cout << "All events are logged to a file.\n\n";

    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <path_to_service_executable> [log_file_path]\n";
        std::cerr << "Example: " << argv[0] << " ./mock_service service_monitor.log\n";
        return 1;
    }

    std::string service_path = argv[1];
    std::string log_file = (argc > 2) ? argv[2] : "service_monitor.log";

    // Set up signal handlers for graceful shutdown
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    try {
        ServiceMonitor monitor(service_path, log_file, 3); // Check every 3 seconds
        monitor.startMonitoring();
    } catch (const std::exception& e) {
        log_message(log_file, "FATAL ERROR: " + std::string(e.what()));
        std::cerr << "FATAL ERROR: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Service Monitor Shut Down ---\n";
    return 0;
}