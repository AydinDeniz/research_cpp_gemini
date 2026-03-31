#include <iostream>
#include <string>
#include <vector>
#include <stdexcept>
#include <cstdio> // For popen, pclose

// Platform-specific includes/defines
#ifdef _WIN32
    #define POPEN _popen
    #define PCLOSE _pclose
#else
    #define POPEN popen
    #define PCLOSE pclose
#endif

/**
 * @brief Executes a shell command and captures its standard output.
 * @param command The shell command string to execute.
 * @return A string containing the entire standard output of the command.
 * @throws std::runtime_error if the command cannot be executed or an I/O error occurs.
 */
std::string execute_command(const std::string& command) {
    // Buffer to read command output in chunks
    char buffer[128]; 
    std::string result = "";
    
    // POPEN opens a pipe to a child process. "r" means read mode (stdout of child).
    FILE* pipe = POPEN(command.c_str(), "r");
    if (!pipe) {
        throw std::runtime_error("Failed to execute command: " + command);
    }

    try {
        // Read from the pipe until EOF
        while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
            result += buffer;
        }
    } catch (...) {
        // Ensure pipe is closed even if an exception occurs during reading
        PCLOSE(pipe);
        throw; // Re-throw the exception
    }

    // PCLOSE closes the pipe and waits for the command to terminate.
    // It returns the exit status of the command.
    int status = PCLOSE(pipe);
    if (status == -1) {
        // Error occurred closing the pipe or getting exit status
        throw std::runtime_error("Error closing command pipe for: " + command);
    }
    // You can check 'status' for the command's exit code if needed.
    // On POSIX, WEXITSTATUS(status) gets the exit code. On Windows, it's just 'status'.

    return result;
}

int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Shell Command Executor ---\n\n";

    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <shell_command_and_arguments>\n";
        std::cerr << "Example: " << argv[0] << " ls -l\n";
        std::cerr << "Example: " << argv[0] << " dir\n";
        return 1;
    }

    // Reconstruct the command string from command-line arguments
    std::string command_to_execute;
    for (int i = 1; i < argc; ++i) {
        command_to_execute += argv[i];
        if (i < argc - 1) {
            command_to_execute += " ";
        }
    }

    std::cout << "Executing command: '" << command_to_execute << "'\n";

    try {
        std::string output = execute_command(command_to_execute);
        std::cout << "\n--- Command Output ---\n";
        std::cout << output;
        std::cout << "----------------------\n";
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}