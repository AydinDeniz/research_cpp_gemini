#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <vector>       // For std::vector
#include <string>       // For std::string, std::to_string
#include <fstream>      // For std::ifstream
#include <sstream>      // For std::stringstream
#include <algorithm>    // For std::sort, std::min, std::all_of
#include <map>          // For std::map to store previous CPU times
#include <thread>       // For std::this_thread::sleep_for
#include <chrono>       // For std::chrono::seconds, std::chrono::system_clock
#include <iomanip>      // For std::setprecision, std::setw, std::fixed, std::put_time
#include <ctime>        // For std::localtime, std::time_t

// For POSIX specific functions like sysconf, getpid, etc.
#include <unistd.h>

// For iterating /proc directory (C++17 filesystem)
#if __cplusplus >= 201703L
#include <filesystem>
namespace fs = std::filesystem;
#else
// Fallback for older C++ versions (requires dirent.h)
#include <dirent.h>
#include <cerrno> // For errno
#endif

// Structure to hold process information for display
struct ProcessInfo {
    pid_t pid;
    std::string name;
    double cpu_usage_percent; // % CPU usage over the last interval
    long long memory_usage_kb; // Resident Set Size in KB

    // Overload < operator for sorting: primarily by CPU usage (descending),
    // then by memory usage (descending) for tie-breaking.
    bool operator<(const ProcessInfo& other) const {
        if (cpu_usage_percent != other.cpu_usage_percent) {
            return cpu_usage_percent > other.cpu_usage_percent; // Sort by CPU desc
        }
        return memory_usage_kb > other.memory_usage_kb; // Then by Memory desc
    }
};

// Helper struct to store CPU times for a process between intervals
struct ProcessCpuTimes {
    long long utime;      // User mode CPU time (jiffies)
    long long stime;      // Kernel mode CPU time (jiffies)
};

// Global map to store previous CPU times for each PID for calculation across intervals
std::map<pid_t, ProcessCpuTimes> g_prev_process_cpu_times;
// Global variable for previous total system CPU time (jiffies)
long long g_prev_total_system_cpu_time = 0;
// Global variable for system clock ticks per second (jiffies per second)
long long g_clock_ticks_per_second = 100; // Default, will be updated by sysconf

/**
 * @brief Reads /proc/stat to get the total system CPU time.
 * @return Total CPU time in jiffies (clock ticks).
 */
long long get_system_total_cpu_time() {
    std::ifstream file("/proc/stat");
    if (!file.is_open()) {
        std::cerr << "Error: Could not open /proc/stat. Is this a Linux-like system?\n";
        return 0;
    }
    std::string line;
    std::getline(file, line); // Read the first line "cpu ..."
    std::stringstream ss(line);
    std::string cpu_label;
    long long user, nice, system, idle, iowait, irq, softirq, steal, guest, guest_nice;
    ss >> cpu_label >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal >> guest >> guest_nice;

    // Sum of all CPU times in jiffies
    return user + nice + system + idle + iowait + irq + softirq + steal + guest + guest_nice;
}

/**
 * @brief Reads /proc/[pid]/stat to get user and kernel mode CPU times for a process.
 * @param pid The process ID.
 * @param times Reference to a ProcessCpuTimes struct to store the read values.
 * @return True on success, false if the file cannot be read or parsed.
 */
bool get_process_cpu_times(pid_t pid, ProcessCpuTimes& times) {
    std::string path = "/proc/" + std::to_string(pid) + "/stat";
    std::ifstream file(path);
    if (!file.is_open()) {
        return false; // Process might have died, or permissions issue
    }

    std::string line;
    std::getline(file, line);
    
    // The /proc/[pid]/stat format is tricky, especially the 'comm' field which can contain spaces
    // Example: "1 (systemd) S 0 1 1 0 -1 4194304 2276 10189 0 0 1481 1238 ..."
    // We need fields 14 (utime) and 15 (stime).
    // Find the end of the 'comm' field (the last ')' )
    size_t last_paren_pos = line.rfind(')');
    if (last_paren_pos == std::string::npos) {
        return false; // Malformed /proc/stat line
    }

    // Extract the part of the string *after* the 'comm' field
    std::string data_after_comm = line.substr(last_paren_pos + 1);
    std::stringstream ss(data_after_comm);

    long long dummy;
    // Skip 11 fields to get to utime (field 14)
    for (int i = 0; i < 11; ++i) {
        ss >> dummy;
    }
    ss >> times.utime >> times.stime; // utime (14), stime (15)

    return true;
}

/**
 * @brief Reads /proc/[pid]/comm to get the process name.
 * @param pid The process ID.
 * @return The process name, or "[unknown]" if not found/accessible.
 */
std::string get_process_name(pid_t pid) {
    std::string path = "/proc/" + std::to_string(pid) + "/comm";
    std::ifstream file(path);
    if (!file.is_open()) {
        return "[unknown]"; // Process might have died or permissions issue
    }
    std::string name;
    std::getline(file, name);
    // Remove trailing newline character if present
    if (!name.empty() && name.back() == '\n') {
        name.pop_back();
    }
    return name;
}

/**
 * @brief Reads /proc/[pid]/status to get the Resident Set Size (VmRSS).
 * @param pid The process ID.
 * @return Memory usage in kilobytes (KB), or 0 if not found/accessible.
 */
long long get_process_memory_usage_kb(pid_t pid) {
    std::string path = "/proc/" + std::to_string(pid) + "/status";
    std::ifstream file(path);
    if (!file.is_open()) {
        return 0; // Process might have died or permissions issue
    }

    std::string line;
    long long vm_rss = 0;
    while (std::getline(file, line)) {
        if (line.rfind("VmRSS:", 0) == 0) { // Check if line starts with "VmRSS:"
            std::stringstream ss(line);
            std::string label;
            ss >> label >> vm_rss; // Read "VmRSS:" and the value
            break;
        }
    }
    return vm_rss;
}

/**
 * @brief Gets a list of all currently running process IDs by iterating /proc.
 * @return A vector of PIDs.
 */
std::vector<pid_t> get_all_pids() {
    std::vector<pid_t> pids;
#if __cplusplus >= 201703L
    // C++17 std::filesystem approach
    for (const auto& entry : fs::directory_iterator("/proc")) {
        if (entry.is_directory()) {
            std::string dir_name = entry.path().filename().string();
            // Check if directory name consists only of digits (indicating a PID)
            if (std::all_of(dir_name.begin(), dir_name.end(), ::isdigit)) {
                pids.push_back(std::stoi(dir_name));
            }
        }
    }
#else
    // Fallback for older C++ versions using POSIX dirent.h
    DIR* dir = opendir("/proc");
    if (!dir) {
        std::cerr << "Error: Could not open /proc. errno: " << errno << "\n";
        return pids;
    }
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        std::string dir_name = entry->d_name;
        if (std::all_of(dir_name.begin(), dir_name.end(), ::isdigit)) {
            pids.push_back(std::stoi(dir_name));
        }
    }
    closedir(dir);
#endif
    return pids;
}

/**
 * @brief Monitors CPU and memory usage of running processes and prints top consumers.
 * @param interval_seconds The delay between reports in seconds.
 * @param top_n The number of top processes to display.
 */
void monitor_processes(int interval_seconds, int top_n) {
    std::cout << "--- CPU and Memory Monitor ---\n\n";
    std::cout << "Monitoring top " << top_n << " processes every " << interval_seconds << " seconds.\n";
    std::cout << "Press Ctrl+C to stop.\n\n";

    // Get system clock ticks per second (jiffies per second)
    g_clock_ticks_per_second = sysconf(_SC_CLK_TCK);
    if (g_clock_ticks_per_second <= 0) {
        std::cerr << "Warning: Could not determine system clock ticks per second. Using default 100.\n";
        g_clock_ticks_per_second = 100;
    }

    // --- Initial Snapshot for CPU Calculation ---
    // This first iteration populates global variables with baseline CPU times.
    // No CPU usage can be accurately calculated yet, as it's based on deltas.
    std::cout << "Taking initial snapshot for CPU usage calculation...\n";
    std::vector<pid_t> pids_initial = get_all_pids();
    g_prev_total_system_cpu_time = get_system_total_cpu_time();

    for (pid_t pid : pids_initial) {
        ProcessCpuTimes times;
        if (get_process_cpu_times(pid, times)) {
            g_prev_process_cpu_times[pid] = times;
        }
    }
    std::cout << "Initialization complete. Waiting for " << interval_seconds << " seconds for first report...\n";
    std::this_thread::sleep_for(std::chrono::seconds(interval_seconds));

    // --- Main Monitoring Loop ---
    while (true) {
        std::vector<ProcessInfo> current_processes;
        std::map<pid_t, ProcessCpuTimes> current_snapshot_cpu_times; // To store for the *next* interval
        long long new_total_system_cpu_time = get_system_total_cpu_time();

        // Get list of all currently running PIDs
        std::vector<pid_t> current_pids = get_all_pids();

        // Calculate total CPU time delta for the entire system over the last interval
        long long delta_total_system_cpu_time = new_total_system_cpu_time - g_prev_total_system_cpu_time;

        // Avoid division by zero or negative time (e.g., if system time wraps or is less than previous)
        if (delta_total_system_cpu_time <= 0) {
            delta_total_system_cpu_time = 1; // Treat as minimal change to avoid issues
        }

        // Iterate through all current PIDs to gather info and calculate CPU usage
        for (pid_t pid : current_pids) {
            ProcessCpuTimes current_proc_times;
            if (!get_process_cpu_times(pid, current_proc_times)) {
                // Process might have died since get_all_pids, or permissions changed
                continue; // Skip this process
            }

            ProcessInfo info;
            info.pid = pid;
            info.name = get_process_name(pid);
            info.memory_usage_kb = get_process_memory_usage_kb(pid);

            // Calculate CPU usage for this specific process
            auto it_prev = g_prev_process_cpu_times.find(pid);
            if (it_prev != g_prev_process_cpu_times.end()) {
                long long delta_process_utime = current_proc_times.utime - it_prev->second.utime;
                long long delta_process_stime = current_proc_times.stime - it_prev->second.stime;
                long long delta_process_total_time = delta_process_utime + delta_process_stime;

                // CPU usage % is (process_jiffies_used / total_system_jiffies_available) * 100
                // This gives the percentage of total CPU capacity this process used over the interval.
                info.cpu_usage_percent = (static_cast<double>(delta_process_total_time) * 100.0) / delta_total_system_cpu_time;
                if (info.cpu_usage_percent < 0) info.cpu_usage_percent = 0; // Guard against negative values
            } else {
                info.cpu_usage_percent = 0.0; // No previous data for this process, cannot calculate delta
            }
            current_processes.push_back(info);
            current_snapshot_cpu_times[pid] = current_proc_times; // Store for next interval
        }

        // Update global previous snapshots for the next monitoring cycle
        g_prev_process_cpu_times = current_snapshot_cpu_times;
        g_prev_total_system_cpu_time = new_total_system_cpu_time;

        // Sort processes by CPU usage (descending), then by memory (descending)
        std::sort(current_processes.begin(), current_processes.end());

        // --- Print Top N Processes Report ---
        // You can uncomment the line below to clear the screen and make it look like a live monitor
        // std::cout << "\033[2J\033[1;1H"; // ANSI escape codes: Clear screen and move cursor to top-left

        std::cout << "------------------------------------------------------------------------\n";
        auto now = std::chrono::system_clock::now();
        std::time_t current_time = std::chrono::system_clock::to_time_t(now);
        std::cout << "Report Time: " << std::put_time(std::localtime(&current_time), "%Y-%m-%d %H:%M:%S") << "\n";
        std::cout << "------------------------------------------------------------------------\n";
        std::cout << std::setw(8) << "PID"
                  << std::left << std::setw(30) << "Name"
                  << std::right << std::setw(10) << "CPU %"
                  << std::setw(15) << "Mem (MB)" << "\n";
        std::cout << std::string(75, '-') << "\n";

        for (int i = 0; i < std::min((int)current_processes.size(), top_n); ++i) {
            const auto& p = current_processes[i];
            std::cout << std::setw(8) << p.pid
                      << std::left << std::setw(30) << (p.name.length() > 29 ? p.name.substr(0, 26) + "..." : p.name) // Truncate long names
                      << std::right << std::setw(10) << std::fixed << std::setprecision(2) << p.cpu_usage_percent
                      << std::setw(15) << std::fixed << std::setprecision(2) << static_cast<double>(p.memory_usage_kb) / 1024.0 << "\n";
        }
        std::cout << std::string(75, '-') << "\n\n";

        std::this_thread::sleep_for(std::chrono::seconds(interval_seconds));
    }
}

int main() {
    // Set default interval and top N processes to display
    const int MONITOR_INTERVAL_SECONDS = 10;
    const int TOP_N_PROCESSES = 5;

    monitor_processes(MONITOR_INTERVAL_SECONDS, TOP_N_PROCESSES);

    return 0;
}