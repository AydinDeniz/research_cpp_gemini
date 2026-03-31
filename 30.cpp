#include <iostream>     // For standard input/output (std::cout, std::cerr, std::cin)
#include <string>       // For std::string
#include <cstdlib>      // For std::system

/**
 * @brief Executes a given command string using the system shell.
 *
 * This function wraps the std::system() call and provides feedback on its
 * execution status.
 *
 * @param command The command string to be executed.
 * @return The integer return code from the system command.
 *         Typically 0 for success, non-zero for failure.
 */
int executeCommand(const std::string& command) {
    std::cout << "\nExecuting command: \"" << command << "\"\n";
    int result = std::system(command.c_str());

    if (result == 0) {
        std::cout << "Command executed successfully.\n";
    } else {
        std::cerr << "Command execution failed or returned non-zero exit code: " << result << "\n";
        // On some systems (like Linux), the actual exit status can be obtained
        // by WEXITSTATUS(result) if result is the value returned by waitpid.
        // For std::system, it's usually just the exit status directly or -1 on error.
    }
    return result;
}

int main() {
    std::cout << "--- System Command Executor ---\n\n";
    std::cout << "Enter a command to execute (e.g., 'ls -l', 'dir', 'echo Hello', 'ping google.com').\n";
    std::cout << "Type 'exit' to quit.\n";

    std::string user_command;
    while (true) {
        std::cout << "\nEnter command: ";
        std::getline(std::cin, user_command);

        if (user_command == "exit") {
            std::cout << "Exiting program.\n";
            break;
        }

        if (user_command.empty()) {
            std::cout << "No command entered. Please try again.\n";
            continue;
        }

        executeCommand(user_command);
    }

    std::cout << "\n--- End of Program ---\n";
    return 0;
}