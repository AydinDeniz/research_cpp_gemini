// --- user_code_examples.cpp ---
// This file contains multiple example 'main' functions.
// To test the sandbox, copy one of these 'main' functions into a new file
// named 'user_code.cpp' and use that as input to the sandbox_runner.

#include <iostream>
#include <vector>
#include <chrono>
#include <thread>
#include <numeric> // For std::iota
#include <cstdlib> // For exit, rand
#include <stdexcept> // For std::runtime_error

// Example 1: Normal execution, prints some output
/*
int main() {
    std::cout << "Hello from sandboxed code!" << std::endl;
    std::cerr << "This is an error message from sandboxed code." << std::endl;
    for (int i = 0; i < 5; ++i) {
        std::cout << "Counting: " << i << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    std::cout << "Sandboxed code finished successfully." << std::endl;
    return 0;
}
*/

// Example 2: CPU-intensive loop (will hit CPU limit if set low enough)
/*
int main() {
    std::cout << "Starting CPU-intensive task..." << std::endl;
    long long counter = 0;
    // This loop will consume CPU cycles
    while (true) {
        counter++;
        if (counter % 100000000 == 0) { // Print periodically to show progress
            std::cout << "CPU cycles: " << counter << std::endl;
        }
    }
    std::cout << "CPU-intensive task finished (should not be reached)." << std::endl;
    return 0;
}
*/

// Example 3: Memory-intensive allocation (will hit memory limit if set low enough)
/*
int main() {
    std::cout << "Starting memory-intensive task..." << std::endl;
    std::vector<std::vector<int>> big_data;
    size_t current_mb = 0;
    try {
        while (true) {
            // Allocate 1 MB at a time
            big_data.emplace_back(250 * 1024, 0); // 250k ints * 4 bytes/int = 1MB
            current_mb++;
            std::cout << "Allocated " << current_mb << " MB." << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(100)); // Slow down allocation slightly
        }
    } catch (const std::bad_alloc& e) {
        std::cerr << "Caught std::bad_alloc: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "Caught unexpected exception: " << e.what() << std::endl;
    }
    std::cout << "Memory-intensive task finished." << std::endl;
    return 0;
}
*/

// Example 4: Runtime crash (segmentation fault)
/*
int main() {
    std::cout << "Attempting to cause a segmentation fault..." << std::endl;
    int* ptr = nullptr;
    *ptr = 42; // Dereferencing a null pointer causes a segfault
    std::cout << "Should not reach here." << std::endl;
    return 0;
}
*/

// Example 5: Infinite loop without consuming much CPU (will hit CPU limit eventually if set to RLIMIT_CPU, but might be slow)
// This is an example where a simple CPU limit might not catch it quickly.
// A real sandbox might use a separate timer thread to kill or monitor actual wall clock time.
/*
int main() {
    std::cout << "Starting infinite sleep loop..." << std::endl;
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        std::cout << "Still sleeping..." << std::endl;
    }
    return 0;
}
*/

// Example 6: Large output (to test output capture)
/*
int main() {
    std::cout << "Generating large output..." << std::endl;
    for (int i = 0; i < 10000; ++i) {
        std::cout << "Line " << i << ": This is a long line of text to test output capture and potential limits." << std::endl;
    }
    std::cerr << "A final error message." << std::endl;
    return 0;
}
*/

// Example 7: Exit with non-zero status
/*
int main() {
    std::cout << "Exiting with non-zero status." << std::endl;
    return 123;
}
*/
#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string
#include <vector>    // For std::vector
#include <fstream>   // For std::ifstream, std::ofstream
#include <chrono>    // For std::chrono::system_clock, std::chrono::seconds, std::this_thread::sleep_for
#include <thread>    // For std::this_thread
#include <sstream>   // For std::stringstream
#include <iomanip>   // For std::put_time
#include <cstdlib>   // For exit(), getenv(), rand(), srand()
#include <unistd.h>  // For fork(), execv(), getpid(), kill(), dup2(), close()
#include <sys/wait.h> // For waitpid(), WIFEXITED(), WEXITSTATUS(), WIFSIGNALED(), WTERMSIG()
#include <sys/types.h> // For pid_t
#include <sys/resource.h> // For setrlimit(), RLIMIT_CPU, RLIMIT_AS
#include <csignal>   // For signal(), SIGKILL, SIGTERM
#include <cstring>   // For strerror()
#include <cerrno>    // For errno
#include <fcntl.h>   // For open(), O_CREAT, O_WRONLY, O_TRUNC

// --- Configuration Constants ---
const long COMPILATION_TIMEOUT_SEC = 10; // Max time allowed for compilation
const long MONITOR_INTERVAL_MS = 100;    // How often the parent checks child status (in milliseconds)
const size_t MAX_OUTPUT_CAPTURE_BYTES = 1024 * 1024; // 1 MB max output to capture

// --- Enums and Structs for Results ---
enum class ExecutionResultType {
    Success,
    CompilationError,
    Timeout,
    MemoryLimitExceeded,
    RuntimeError, // Non-zero exit code
    SignalCrash,  // Terminated by signal (e.g., SIGSEGV)
    SandboxError, // Error in the sandbox itself (e.g., fork failed)
    Unknown
};

struct ExecutionResult {
    ExecutionResultType type;
    std::string message;
    int exit_code_or_signal = 0; // Stores exit code if exited, or signal number if terminated by signal
    long cpu_time_used_sec = 0;  // User CPU time used by the process
    std::string stdout_content;
    std::string stderr_content;
};

// --- Helper Functions ---

/**
 * @brief Generates a unique temporary filename.
 * @param prefix A prefix for the filename.
 * @param suffix A suffix (e.g., ".out", ".err").
 * @return A unique temporary filename string.
 */
std::string generate_temp_filename(const std::string& prefix, const std::string& suffix) {
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    std::time_t timer = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << prefix << "_" << std::put_time(std::localtime(&timer), "%Y%m%d%H%M%S") << "_" << ms.count() << "_" << (rand() % 10000) << suffix;
    return ss.str();
}

/**
 * @brief Reads content from a file, up to a maximum size.
 * @param filepath The path to the file.
 * @param max_bytes The maximum number of bytes to read.
 * @return The content of the file as a string.
 */
std::string read_file_content(const std::string& filepath, size_t max_bytes) {
    std::ifstream file(filepath, std::ios::binary);
    if (!file.is_open()) {
        return "";
    }
    std::string content;
    file.seekg(0, std::ios::end);
    size_t file_size = file.tellg();
    file.seekg(0, std::ios::beg);

    size_t bytes_to_read = std::min(file_size, max_bytes);
    content.resize(bytes_to_read);
    file.read(&content[0], bytes_to_read);

    if (file_size > max_bytes) {
        content += "\n... (output truncated) ...\n";
    }
    return content;
}

/**
 * @brief Compiles the user's C++ code.
 * @param source_path Path to the user's source file.
 * @param output_executable_path Path where the compiled executable will be stored.
 * @param compilation_stderr Output from g++'s stderr.
 * @return true if compilation is successful, false otherwise.
 */
bool compile_user_code(const std::string& source_path, const std::string& output_executable_path, std::string& compilation_stderr) {
    std::cout << "Compiling '" << source_path << "' to '" << output_executable_path << "'...\n";

    std::string temp_stderr_file = generate_temp_filename("compile_err", ".txt");
    int stderr_fd = open(temp_stderr_file.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (stderr_fd == -1) {
        std::cerr << "Error: Failed to open temporary stderr file for compilation: " << strerror(errno) << std::endl;
        return false;
    }

    pid_t pid = fork();
    if (pid == -1) {
        std::cerr << "Error: Failed to fork for compilation: " << strerror(errno) << std::endl;
        close(stderr_fd);
        unlink(temp_stderr_file.c_str());
        return false;
    } else if (pid == 0) { // Child process for compilation
        // Redirect stderr to the temporary file
        dup2(stderr_fd, STDERR_FILENO);
        close(stderr_fd); // Close original fd

        // Execute g++
        // Using -static-libstdc++ and -static-libgcc to reduce dependency issues,
        // but this increases executable size. For a true sandbox, you'd manage shared libs.
        execlp("g++", "g++", source_path.c_str(), "-o", output_executable_path.c_str(), "-std=c++17", "-O2", "-Wall", (char*)NULL);

        // If execlp returns, it means it failed
        std::cerr << "Error: execlp failed for g++: " << strerror(errno) << std::endl;
        _exit(127); // Exit child process with an error
    } else { // Parent process
        close(stderr_fd); // Parent closes its copy of the stderr file descriptor

        int status;
        pid_t result_pid;
        auto start_time = std::chrono::steady_clock::now();

        while (true) {
            result_pid = waitpid(pid, &status, WNOHANG);
            if (result_pid == -1) {
                std::cerr << "Error: waitpid failed during compilation: " << strerror(errno) << std::endl;
                kill(pid, SIGKILL); // Ensure child is terminated
                unlink(temp_stderr_file.c_str());
                return false;
            } else if (result_pid == pid) { // Child terminated
                break;
            }

            auto elapsed_time = std::chrono::steady_clock::now() - start_time;
            if (std::chrono::duration_cast<std::chrono::seconds>(elapsed_time).count() > COMPILATION_TIMEOUT_SEC) {
                std::cerr << "Compilation timed out after " << COMPILATION_TIMEOUT_SEC << " seconds. Killing compiler process.\n";
                kill(pid, SIGKILL);
                waitpid(pid, &status, 0); // Wait for it to die
                compilation_stderr = "Compilation timed out.";
                unlink(temp_stderr_file.c_str());
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(MONITOR_INTERVAL_MS));
        }

        compilation_stderr = read_file_content(temp_stderr_file, MAX_OUTPUT_CAPTURE_BYTES);
        unlink(temp_stderr_file.c_str()); // Clean up temp stderr file

        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            std::cout << "Compilation successful.\n";
            return true;
        } else {
            std::cerr << "Compilation failed. Exit status: " << (WIFEXITED(status) ? std::to_string(WEXITSTATUS(status)) : "N/A")
                      << ", Signal: " << (WIFSIGNALED(status) ? std::to_string(WTERMSIG(status)) : "N/A") << "\n";
            return false;
        }
    }
}

/**
 * @brief Executes the compiled user code in a sandboxed environment.
 * @param executable_path Path to the compiled executable.
 * @param cpu_time_limit_sec Maximum CPU time allowed (in seconds).
 * @param memory_limit_mb Maximum virtual memory allowed (in MB).
 * @return An ExecutionResult struct detailing the outcome.
 */
ExecutionResult execute_sandboxed(const std::string& executable_path, long cpu_time_limit_sec, long memory_limit_mb) {
    ExecutionResult result;
    result.type = ExecutionResultType::Unknown;
    std::cout << "Executing sandboxed code with CPU limit " << cpu_time_limit_sec << "s, Memory limit " << memory_limit_mb << "MB...\n";

    std::string temp_stdout_file = generate_temp_filename("sandbox_out", ".txt");
    std::string temp_stderr_file = generate_temp_filename("sandbox_err", ".txt");

    // Open files for stdout/stderr redirection
    int stdout_fd = open(temp_stdout_file.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
    int stderr_fd = open(temp_stderr_file.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);

    if (stdout_fd == -1 || stderr_fd == -1) {
        std::cerr << "Error: Failed to open temporary output files for execution: " << strerror(errno) << std::endl;
        if (stdout_fd != -1) close(stdout_fd);
        if (stderr_fd != -1) close(stderr_fd);
        result.type = ExecutionResultType::SandboxError;
        result.message = "Failed to open output redirection files.";
        return result;
    }

    pid_t pid = fork();
    if (pid == -1) {
        std::cerr << "Error: Failed to fork for sandboxed execution: " << strerror(errno) << std::endl;
        close(stdout_fd); close(stderr_fd);
        result.type = ExecutionResultType::SandboxError;
        result.message = "Failed to fork child process.";
        return result;
    } else if (pid == 0) { // Child process
        // Set resource limits *before* execv
        struct rlimit cpu_limit;
        cpu_limit.rlim_cur = cpu_time_limit_sec;
        cpu_limit.rlim_max = cpu_time_limit_sec + 1; // A bit more for max, but current is the hard limit
        if (setrlimit(RLIMIT_CPU, &cpu_limit) == -1) {
            std::cerr << "Error: setrlimit(RLIMIT_CPU) failed: " << strerror(errno) << std::endl;
            _exit(1); // Exit with error
        }

        struct rlimit mem_limit;
        mem_limit.rlim_cur = memory_limit_mb * 1024 * 1024; // Convert MB to bytes
        mem_limit.rlim_max = mem_limit.rlim_cur + (10 * 1024 * 1024); // A bit more for max
        if (setrlimit(RLIMIT_AS, &mem_limit) == -1) { // RLIMIT_AS for virtual memory
            std::cerr << "Error: setrlimit(RLIMIT_AS) failed: " << strerror(errno) << std::endl;
            _exit(1); // Exit with error
        }

        // Redirect stdout and stderr
        dup2(stdout_fd, STDOUT_FILENO);
        dup2(stderr_fd, STDERR_FILENO);
        close(stdout_fd); // Close original file descriptors after dup2
        close(stderr_fd);

        // Execute the user's compiled program
        char* argv[] = {const_cast<char*>(executable_path.c_str()), (char*)NULL};
        execv(executable_path.c_str(), argv);

        // If execv returns, it means it failed
        std::cerr << "Error: execv failed for '" << executable_path << "': " << strerror(errno) << std::endl;
        _exit(127); // Exit child process with a distinct error code
    } else { // Parent process
        close(stdout_fd); // Parent closes its copies of the file descriptors
        close(stderr_fd);

        int status;
        pid_t result_pid;
        auto start_time = std::chrono::steady_clock::now();
        bool timed_out = false;

        while (true) {
            result_pid = waitpid(pid, &status, WNOHANG);
            if (result_pid == -1) {
                std::cerr << "Error: waitpid failed during execution monitoring: " << strerror(errno) << std::endl;
                kill(pid, SIGKILL); // Ensure child is terminated
                result.type = ExecutionResultType::SandboxError;
                result.message = "Waitpid error.";
                break;
            } else if (result_pid == pid) { // Child terminated
                break;
            }

            auto elapsed_time = std::chrono::steady_clock::now() - start_time;
            if (std::chrono::duration_cast<std::chrono::seconds>(elapsed_time).count() > cpu_time_limit_sec + 2) { // Add a small buffer for wall clock
                std::cerr << "Execution exceeded wall clock time limit. Killing child process.\n";
                kill(pid, SIGKILL);
                waitpid(pid, &status, 0); // Wait for it to die
                timed_out = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(MONITOR_INTERVAL_MS));
        }

        // Read resource usage (if available)
        struct rusage usage;
        if (getrusage(RUSAGE_CHILDREN, &usage) == 0) {
            result.cpu_time_used_sec = usage.ru_utime.tv_sec + usage.ru_stime.tv_sec;
        }

        // Determine result type
        if (timed_out) {
            result.type = ExecutionResultType::Timeout;
            result.message = "Execution wall clock timed out.";
        } else if (WIFEXITED(status)) {
            result.exit_code_or_signal = WEXITSTATUS(status);
            if (result.exit_code_or_signal == 0) {
                result.type = ExecutionResultType::Success;
                result.message = "Execution completed successfully.";
            } else {
                result.type = ExecutionResultType::RuntimeError;
                result.message = "Execution failed with exit code " + std::to_string(result.exit_code_or_signal) + ".";
            }
        } else if (WIFSIGNALED(status)) {
            result.exit_code_or_signal = WTERMSIG(status);
            result.message = "Execution terminated by signal " + std::to_string(result.exit_code_or_signal) + " (" + strsignal(result.exit_code_or_signal) + ").";
            if (result.exit_code_or_signal == SIGXCPU) {
                result.type = ExecutionResultType::Timeout;
                result.message = "Execution CPU time limit exceeded.";
            } else if (result.exit_code_or_signal == SIGSEGV || result.exit_code_or_signal == SIGABRT) {
                result.type = ExecutionResultType::SignalCrash;
                result.message = "Runtime crash (e.g., segmentation fault or abort).";
            } else if (result.exit_code_or_signal == SIGXFSZ) { // File size limit exceeded
                result.type = ExecutionResultType::SandboxError; // Or specific 'OutputLimitExceeded'
                result.message = "Output file size limit exceeded.";
            } else {
                result.type = ExecutionResultType::SignalCrash;
            }
        }

        // Check for memory limit based on rusage and signal (if any)
        // This is a heuristic; direct detection of RLIMIT_AS exceeding is hard without ptrace or /proc monitoring.
        // Often, exceeding RLIMIT_AS leads to SIGSEGV or SIGABRT if memory allocation fails.
        if (result.type == ExecutionResultType::SignalCrash && (result.exit_code_or_signal == SIGSEGV || result.exit_code_or_signal == SIGABRT)) {
            // This is a very rough heuristic. A real system would parse /proc/<pid>/status or use ptrace.
            // If the process crashed and used a lot of memory, it might be a memory limit.
            // For a more accurate check, one would need to monitor /proc/<pid>/status VmPeak or VmRSS.
            // For this example, we'll rely on SIGXCPU for CPU and assume SIGSEGV/SIGABRT could be memory related.
            // A better way to detect memory limit is to check if the process was killed by SIGKILL due to exceeding RLIMIT_AS
            // (though RLIMIT_AS often leads to allocation failure errors rather than direct SIGKILL from kernel).
            // For now, we'll just report it as a crash.
        }

        // Read captured output
        result.stdout_content = read_file_content(temp_stdout_file, MAX_OUTPUT_CAPTURE_BYTES);
        result.stderr_content = read_file_content(temp_stderr_file, MAX_OUTPUT_CAPTURE_BYTES);

        // Clean up temporary files
        unlink(temp_stdout_file.c_str());
        unlink(temp_stderr_file.c_str());
    }
    return result;
}

// --- Main Function ---
int main(int argc, char* argv[]) {
    srand(time(NULL)); // Seed random for temp filenames

    std::cout << "--- SiemensGPT Sandbox Runner ---\n";
    std::cout << "Executes user-submitted C++ code in a restricted environment.\n\n";

    if (argc != 4) {
        std::cerr << "Usage: " << argv[0] << " <user_source_file.cpp> <cpu_limit_sec> <memory_limit_mb>\n";
        std::cerr << "Example: " << argv[0] << " user_code.cpp 2 64\n";
        return 1;
    }

    std::string user_source_file = argv[1];
    long cpu_limit_sec = std::stol(argv[2]);
    long memory_limit_mb = std::stol(argv[3]);

    if (cpu_limit_sec <= 0 || memory_limit_mb <= 0) {
        std::cerr << "Error: CPU and memory limits must be positive.\n";
        return 1;
    }

    std::string compiled_executable = generate_temp_filename("user_exec", "");
    std::string compilation_stderr_output;

    // --- Step 1: Compile User Code ---
    if (!compile_user_code(user_source_file, compiled_executable, compilation_stderr_output)) {
        std::cout << "\n--- Compilation Result: FAILED ---\n";
        std::cout << "Error Output:\n" << compilation_stderr_output << "\n";
        unlink(compiled_executable.c_str()); // Clean up if partially created
        return 1;
    }

    // --- Step 2: Execute Sandboxed Code ---
    ExecutionResult exec_res = execute_sandboxed(compiled_executable, cpu_limit_sec, memory_limit_mb);

    // --- Step 3: Report Results ---
    std::cout << "\n--- Execution Result ---\n";
    switch (exec_res.type) {
        case ExecutionResultType::Success:
            std::cout << "Status: SUCCESS\n";
            break;
        case ExecutionResultType::CompilationError: // Should be caught earlier
            std::cout << "Status: COMPILATION ERROR\n";
            break;
        case ExecutionResultType::Timeout:
            std::cout << "Status: TIMEOUT\n";
            break;
        case ExecutionResultType::MemoryLimitExceeded: // Hard to detect directly with rlimit, often manifests as SignalCrash
            std::cout << "Status: MEMORY LIMIT EXCEEDED (or related crash)\n";
            break;
        case ExecutionResultType::RuntimeError:
            std::cout << "Status: RUNTIME ERROR (Exit Code: " << exec_res.exit_code_or_signal << ")\n";
            break;
        case ExecutionResultType::SignalCrash:
            std::cout << "Status: RUNTIME CRASH (Signal: " << exec_res.exit_code_or_signal << " - " << strsignal(exec_res.exit_code_or_signal) << ")\n";
            break;
        case ExecutionResultType::SandboxError:
            std::cout << "Status: SANDBOX INTERNAL ERROR\n";
            break;
        case ExecutionResultType::Unknown:
            std::cout << "Status: UNKNOWN OUTCOME\n";
            break;
    }
    std::cout << "Message: " << exec_res.message << "\n";
    std::cout << "CPU Time Used: " << exec_res.cpu_time_used_sec << "s\n";
    std::cout << "--- Standard Output ---\n" << exec_res.stdout_content << "\n";
    std::cout << "--- Standard Error ---\n" << exec_res.stderr_content << "\n";

    // --- Step 4: Cleanup ---
    unlink(compiled_executable.c_str()); // Remove the compiled executable
    std::cout << "Cleaned up temporary executable: " << compiled_executable << "\n";

    std::cout << "\n--- Sandbox Runner Finished ---\n";

    return (exec_res.type == ExecutionResultType::Success) ? 0 : 1;
}