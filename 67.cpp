#include <iostream>  // For std::cout, std::cerr, std::cin, std::getline
#include <fstream>   // For std::ofstream
#include <string>    // For std::string
#include <chrono>    // For std::chrono::system_clock, std::chrono::duration
#include <iomanip>   // For std::put_time
#include <ctime>     // For std::time_t, std::tm, localtime_s/localtime_r

const std::string LOG_FILENAME = "app.log";

/**
 * @brief Gets the current time as a formatted string.
 * @return A string representing the current timestamp (e.g., "YYYY-MM-DD HH:MM:SS").
 */
std::string get_current_timestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t current_time = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf;

    // Use platform-specific thread-safe time conversion functions
    #ifdef _WIN32
        localtime_s(&tm_buf, &current_time); // Windows specific
    #else
        localtime_r(&current_time, &tm_buf); // POSIX specific
    #endif

    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

int main() {
    std::cout << "--- SiemensGPT Log Appender ---\n\n";
    std::cout << "Enter text to append to '" << LOG_FILENAME << "'.\n";
    std::cout << "Type 'exit' to quit.\n\n";

    // Open the log file in append mode. It will be created if it doesn't exist.
    std::ofstream log_file(LOG_FILENAME, std::ios::app | std::ios::out);

    // Check if the file was opened successfully
    if (!log_file.is_open()) {
        std::cerr << "Error: Could not open or create log file: " << LOG_FILENAME << std::endl;
        return 1; // Indicate an error
    }

    std::string user_input;
    while (true) {
        std::cout << "Log entry> ";
        std::getline(std::cin, user_input); // Read the entire line of input

        if (user_input == "exit") {
            break; // Exit the loop if user types 'exit'
        }

        // Get current timestamp
        std::string timestamp = get_current_timestamp();

        // Write the timestamp and user input to the log file
        log_file << timestamp << " - " << user_input << std::endl;

        // Optionally, flush the buffer to ensure data is written to disk immediately.
        // This can impact performance for very frequent writes, but ensures data is saved.
        // log_file.flush();
        std::cout << "Appended: [" << timestamp << "] " << user_input << std::endl;
    }

    // Close the file when the loop finishes
    log_file.close();
    std::cout << "\nLogging session ended. Data saved to '" << LOG_FILENAME << "'.\n";

    return 0;
}