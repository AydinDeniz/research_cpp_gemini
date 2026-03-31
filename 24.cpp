#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string
#include <cstdio>       // For popen, pclose (Unix-like) or _popen, _pclose (Windows)
#include <array>        // For std::array as a buffer
#include <utility>      // For std::pair

/**
 * @brief Executes a shell command and captures its standard output and exit status.
 *
 * This function uses popen() (or _popen() on Windows) to run a command
 * in a child process and reads its standard output.
 *
 * @param command The shell command to execute.
 * @return A std::pair where:
 *         - first: A string containing the captured standard output of the command.
 *         - second: The exit status of the command. Returns -1 if popen() fails.
 *         Note: Error messages from the command's stderr are not captured by default.
 *         To capture stderr, redirect it to stdout in the command itself (e.g., "command 2>&1").
 */
std::pair<std::string, int> execute_command_with_status(const std::string& command) {
    std::array<char, 128> buffer; // Buffer to read command output in chunks
    std::string result;           // String to accumulate the entire output
    int exit_status = -1;         // Default to -1, indicating popen failure or uninitialized status

    // Use platform-specific popen/pclose functions
#ifdef _WIN32
    FILE* pipe = _popen(command.c_str(), "r");
#else
    FILE* pipe = popen(command.c_str(), "r");
#endif

    if (!pipe) {
        std::cerr << "Error: popen() failed to execute command: '" << command << "'\n";
        return {"", exit_status}; // Return empty string and -1 on failure
    }

    // Read the output from the pipe a chunk at a time until EOF
    while (fgets(buffer.data(), buffer.size(), pipe) != nullptr) {
        result += buffer.data();
    }

    // Close the pipe and retrieve the command's exit status
#ifdef _WIN32
    exit_status = _pclose(pipe);
#else
    exit_status = pclose(pipe);
#endif

    // Return the captured output and the command's exit status
    return {result, exit_status};
}

int main() {
    std::cout << "--- Shell Command Execution and Output Capture ---\n\n";

    // Example 1: Basic directory listing
    std::cout << "Executing 'ls -l' (Unix-like) or 'dir' (Windows):\n";
#ifdef _WIN32
    auto [output1, status1] = execute_command_with_status("dir");
#else
    auto [output1, status1] = execute_command_with_status("ls -l");
#endif
    std::cout << "Output:\n" << output1;
    std::cout << "Exit Status: " << status1 << "\n";
    std::cout << "----------------------------------------\n\n";

    // Example 2: Echo a simple message
    std::cout << "Executing 'echo \"Hello from C++!\"':\n";
    auto [output2, status2] = execute_command_with_status("echo \"Hello from C++!\"");
    std::cout << "Output:\n" << output2;
    std::cout << "Exit Status: " << status2 << "\n";
    std::cout << "----------------------------------------\n\n";

    // Example 3: Ping command (1 packet to localhost)
    std::cout << "Executing 'ping' (1 packet to localhost):\n";
#ifdef _WIN32
    // Windows ping uses -n for count
    auto [output3, status3] = execute_command_with_status("ping -n 1 127.0.0.1");
#else
    // Unix-like ping uses -c for count
    auto [output3, status3] = execute_command_with_status("ping -c 1 127.0.0.1");
#endif
    std::cout << "Output:\n" << output3;
    std::cout << "Exit Status: " << status3 << "\n";
    std::cout << "----------------------------------------\n\n";

    // Example 4: A command that typically produces an error (and stderr might go to console)
    std::cout << "Executing 'ls non_existent_file' (expected error):\n";
#ifdef _WIN32
    // Windows 'dir' command for non-existent file
    auto [output4, status4] = execute_command_with_status("dir non_existent_file");
#else
    // Unix-like 'ls' command for non-existent file
    auto [output4, status4] = execute_command_with_status("ls non_existent_file");
#endif
    std::cout << "Output (if any captured from stdout/stderr redirected to stdout):\n" << output4;
    std::cout << "Exit Status: " << status4 << "\n";
    std::cout << "Note: Error messages might go to stderr and not be captured by popen by default.\n";
    std::cout << "      To capture stderr, you'd typically redirect it to stdout in the command itself (e.g., 'command 2>&1').\n";
    std::cout << "----------------------------------------\n\n";

    // Example 5: Command with stderr redirected to stdout (capturing error messages)
    std::cout << "Executing 'ls non_existent_file 2>&1' (capturing stderr):\n";
#ifdef _WIN32
    // On Windows, you need to wrap the command in 'cmd /C "... 2>&1"'
    auto [output5, status5] = execute_command_with_status("cmd /C \"dir non_existent_file 2>&1\"");
#else
    // Standard Unix-like redirection
    auto [output5, status5] = execute_command_with_status("ls non_existent_file 2>&1");
#endif
    std::cout << "Output:\n" << output5;
    std::cout << "Exit Status: " << status5 << "\n";
    std::cout << "----------------------------------------\n\n";

    std::cout << "--- End of Demonstration ---\n";

    return 0;
}