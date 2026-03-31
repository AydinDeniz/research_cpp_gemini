#include <iostream>  // For std::cout
#include <chrono>    // For std::chrono::seconds
#include <thread>    // For std::this_thread::sleep_for
#include <unistd.h>  // For getpid()

// A global variable whose value and address we want to read from another process
volatile int simulation_metric = 0; // 'volatile' to prevent compiler optimizations that might hide it

int main() {
    std::cout << "--- Target Process Started ---" << std::endl;
    std::cout << "PID: " << getpid() << std::endl;
    std::cout << "Address of 'simulation_metric': " << static_cast<void*>(&simulation_metric) << std::endl;
    std::cout << "------------------------------" << std::endl;

    // Loop indefinitely, incrementing the metric and sleeping
    while (true) {
        std::cout << "Target: Metric = " << simulation_metric << std::endl;
        simulation_metric++;
        std::this_thread::sleep_for(std::chrono::seconds(2)); // Update every 2 seconds
    }

    return 0;
}
#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string, std::stoul
#include <chrono>    // For std::chrono::seconds
#include <thread>    // For std::this_thread::sleep_for
#include <unistd.h>  // For ptrace, getpid
#include <sys/ptrace.h> // For PTRACE_ATTACH, PTRACE_DETACH, PTRACE_PEEKDATA
#include <sys/wait.h>   // For waitpid
#include <cerrno>    // For errno
#include <cstring>   // For strerror

/**
 * @brief Reads a 'long' value from a specified memory address in another process.
 * @param pid The process ID of the target process.
 * @param addr The memory address to read from.
 * @param value_out Pointer to store the read value.
 * @return true on success, false on failure.
 */
bool read_process_memory(pid_t pid, void* addr, long* value_out) {
    // Attach to the target process
    if (ptrace(PTRACE_ATTACH, pid, NULL, NULL) == -1) {
        std::cerr << "Error: PTRACE_ATTACH failed for PID " << pid << ": " << strerror(errno) << std::endl;
        return false;
    }

    // Wait for the target process to stop after attachment
    int status;
    if (waitpid(pid, &status, 0) == -1) {
        std::cerr << "Error: waitpid after PTRACE_ATTACH failed for PID " << pid << ": " << strerror(errno) << std::endl;
        // Attempt to detach before returning false
        ptrace(PTRACE_DETACH, pid, NULL, NULL);
        return false;
    }

    // Read data from the target process's memory
    // PTRACE_PEEKDATA reads a word (sizeof(long)) from the specified address
    long data = ptrace(PTRACE_PEEKDATA, pid, addr, NULL);
    if (errno != 0) { // ptrace sets errno on error, even if it returns -1 for valid data
        std::cerr << "Error: PTRACE_PEEKDATA failed for PID " << pid << " at address " << addr << ": " << strerror(errno) << std::endl;
        // Attempt to detach before returning false
        ptrace(PTRACE_DETACH, pid, NULL, NULL);
        return false;
    }
    *value_out = data;

    // Detach from the target process, allowing it to resume execution
    if (ptrace(PTRACE_DETACH, pid, NULL, NULL) == -1) {
        std::cerr << "Error: PTRACE_DETACH failed for PID " << pid << ": " << strerror(errno) << std::endl;
        return false;
    }

    return true;
}

int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Memory Reader ---" << std::endl;

    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " <target_pid> <memory_address_hex>" << std::endl;
        std::cerr << "Example: " << argv[0] << " 12345 0x555555558004" << std::endl;
        return 1;
    }

    pid_t target_pid = std::stoi(argv[1]);
    // Convert hex string address to void*
    void* target_address = reinterpret_cast<void*>(std::stoul(argv[2], nullptr, 16));

    std::cout << "Monitoring PID: " << target_pid << std::endl;
    std::cout << "Reading from address: " << target_address << std::endl;
    std::cout << "--------------------------------" << std::endl;

    // Loop to continuously read the metric
    while (true) {
        long read_value;
        if (read_process_memory(target_pid, target_address, &read_value)) {
            // Assuming we are reading an int, which fits into a long on most systems
            std::cout << "Read value: " << static_cast<int>(read_value) << std::endl;
        } else {
            std::cerr << "Failed to read memory. Exiting." << std::endl;
            break; // Exit if reading fails (e.g., target process terminated)
        }
        std::this_thread::sleep_for(std::chrono::seconds(1)); // Read every second
    }

    return 0;
}