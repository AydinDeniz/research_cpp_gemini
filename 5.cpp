#include <iostream>   // For standard input/output operations (e.g., std::cerr)
#include <fstream>    // For file stream operations (std::ofstream)
#include <string>     // For string manipulation (std::string)
#include <chrono>     // For time-related operations (std::chrono::system_clock)
#include <iomanip>    // For output formatting (std::put_time)
#include <ctime>      // For std::time_t, std::localtime
#include <filesystem> // For file system utilities (std::filesystem::file_size, rename, exists)
// #include <thread>  // Optional: For std::this_thread::sleep_for in main for demonstration

// Alias for std::filesystem for convenience
namespace fs = std::filesystem;

/**
 * @brief A class for logging application messages to a file with rotation.
 *
 * This logger writes messages to a specified file, prepending each message
 * with a timestamp. When the log file reaches a maximum size, it performs
 * a rotation, renaming the current log file and starting a new one.
 * It keeps a fixed number of rotated log files.
 */
class FileLogger {
public:
    /**
     * @brief Constructs a FileLogger instance.
     *
     * @param logFilenameBase The base name of the log file (e.g., "application.log").
     *                        Can include a path (e.g., "logs/app.log").
     * @param maxFileSizeB The maximum size a log file can reach before rotation, in bytes.
     * @param maxRotatedFiles The maximum number of rotated log files to keep (e.g., 5 for .1 to .5).
     */
    FileLogger(const std::string& logFilenameBase, long long maxFileSizeB, int maxRotatedFiles = 5)
        : _logFilenameBase(logFilenameBase), _maxFileSize(maxFileSizeB),
          _maxRotatedFiles(maxRotatedFiles), _currentFileSize(0) {

        // Ensure the directory for the log file exists
        fs::path logPath = _logFilenameBase;
        if (logPath.has_parent_path()) {
            try {
                fs::create_directories(logPath.parent_path());
            } catch (const fs::filesystem_error& e) {
                std::cerr << "Error creating log directory " << logPath.parent_path() << ": " << e.what() << std::endl;
                // Continue, but file opening might fail later
            }
        }

        // If the log file already exists, get its current size
        if (fs::exists(_logFilenameBase)) {
            try {
                _currentFileSize = fs::file_size(_logFilenameBase);
            } catch (const fs::filesystem_error& e) {
                std::cerr << "Warning: Could not get initial size of '" << _logFilenameBase << "': " << e.what() << std::endl;
                // _currentFileSize remains 0, which means it might rotate on the first log if file exists but size unknown.
            }
        }

        // Open the log file in append mode. If it doesn't exist, it will be created.
        _logStream.open(_logFilenameBase, std::ios::app);
        if (!_logStream.is_open()) {
            std::cerr << "Error: Could not open log file '" << _logFilenameBase << "' for writing.\n";
            // The logger is in a bad state, subsequent log calls will fail gracefully.
        }
    }

    /**
     * @brief Destructor: Ensures the log file stream is closed.
     */
    ~FileLogger() {
        if (_logStream.is_open()) {
            _logStream.close();
        }
    }

    /**
     * @brief Logs a message to the file with a timestamp.
     *
     * @param message The string message to be logged.
     */
    void log(const std::string& message) {
        // Check if the log stream is valid before attempting to write
        if (!_logStream.is_open()) {
            std::cerr << "Logger is not open. Message not logged: " << message << std::endl;
            return;
        }

        // Get current timestamp and format the log entry
        std::string timestamp = _getTimestamp();
        std::string logEntry = "[" + timestamp + "] " + message + "\n";

        // Write the log entry to the file
        _logStream << logEntry;
        _logStream.flush(); // Ensure the message is written to disk immediately

        // Update the current file size. Add the length of the written string.
        _currentFileSize += logEntry.length();

        // Check if rotation is needed
        if (_currentFileSize >= _maxFileSize) {
            _rotateLogFile();
        }
    }

private:
    std::string _logFilenameBase; // Base name of the log file (e.g., "application.log")
    long long _maxFileSize;       // Maximum size in bytes before rotation
    int _maxRotatedFiles;         // Maximum number of rotated files to keep (e.g., .1 to .5)
    long long _currentFileSize;   // Current size of the active log file
    std::ofstream _logStream;     // Output file stream for logging

    /**
     * @brief Helper function to get a formatted timestamp string.
     * @return A string representing the current time (e.g., "YYYY-MM-DD HH:MM:SS").
     */
    std::string _getTimestamp() {
        auto now = std::chrono::system_clock::now();
        std::time_t currentTime = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;
        // Format: YYYY-MM-DD HH:MM:SS
        ss << std::put_time(std::localtime(&currentTime), "%Y-%m-%d %H:%M:%S");
        return ss.str();
    }

    /**
     * @brief Performs log file rotation.
     *
     * Closes the current log file, renames existing rotated files (e.g., .N-1 to .N),
     * deletes the oldest, and then renames the active log file to .1 before
     * opening a new, empty active log file.
     */
    void _rotateLogFile() {
        if (!_logStream.is_open()) {
            std::cerr << "Cannot rotate log file: Stream is not open.\n";
            return;
        }

        _logStream.close(); // Close the current active log file

        // 1. Delete the oldest log file (e.g., application.log.5)
        std::string oldestLogName = _logFilenameBase + "." + std::to_string(_maxRotatedFiles);
        if (fs::exists(oldestLogName)) {
            try {
                fs::remove(oldestLogName);
                // std::cout << "Removed oldest log: " << oldestLogName << std::endl; // For debugging
            } catch (const fs::filesystem_error& e) {
                std::cerr << "Error removing oldest log file " << oldestLogName << ": " << e.what() << std::endl;
            }
        }

        // 2. Shift existing rotated files: application.log.N-1 -> application.log.N
        // Start from the second oldest (maxRotatedFiles - 1) down to the newest rotated file (1)
        for (int i = _maxRotatedFiles - 1; i >= 1; --i) {
            std::string oldName = _logFilenameBase + "." + std::to_string(i);
            std::string newName = _logFilenameBase + "." + std::to_string(i + 1);
            if (fs::exists(oldName)) {
                try {
                    fs::rename(oldName, newName);
                    // std::cout << "Renamed " << oldName << " to " << newName << std::endl; // For debugging
                } catch (const fs::filesystem_error& e) {
                    std::cerr << "Error renaming log file from " << oldName << " to " << newName << ": " << e.what() << std::endl;
                }
            }
        }

        // 3. Rename the current active log file to application.log.1
        std::string currentActiveLog = _logFilenameBase;
        std::string newRotatedLog = _logFilenameBase + ".1";
        if (fs::exists(currentActiveLog)) {
            try {
                fs::rename(currentActiveLog, newRotatedLog);
                // std::cout << "Renamed active log " << currentActiveLog << " to " << newRotatedLog << std::endl; // For debugging
            } catch (const fs::filesystem_error& e) {
                std::cerr << "Error renaming current active log file from " << currentActiveLog << " to " << newRotatedLog << ": " << e.what() << std::endl;
            }
        }

        // 4. Open a new, empty active log file
        _logStream.open(_logFilenameBase, std::ios::trunc); // Use trunc to create a new empty file
        if (!_logStream.is_open()) {
            std::cerr << "Error: Could not open new log file '" << _logFilenameBase << "' after rotation.\n";
            // The logger is now in a bad state.
        }
        _currentFileSize = 0; // Reset current file size for the new log file
    }
};

// --- Main function for demonstration ---
int main() {
    // Define log file name, max size (e.g., 1KB for quick testing), and number of rotated files
    const std::string logFileName = "my_app.log";
    const long long maxLogSize = 1024; // 1 KB (for quick demonstration of rotation)
    const int numRotatedFiles = 3;     // Keep my_app.log.1, my_app.log.2, my_app.log.3

    std::cout << "--- File Logger Demonstration ---\n";
    std::cout << "Log file: " << logFileName << "\n";
    std::cout << "Max size per log: " << maxLogSize << " bytes\n";
    std::cout << "Max rotated files: " << numRotatedFiles << "\n";
    std::cout << "Writing messages to trigger rotation...\n\n";

    // Create a logger instance
    FileLogger logger(logFileName, maxLogSize, numRotatedFiles);

    // Write a sufficient number of messages to trigger multiple rotations
    // Each message is approximately 30-40 bytes long, so 200 messages will cause several rotations.
    for (int i = 0; i < 200; ++i) {
        std::string message = "This is a sample log message number " + std::to_string(i) + ". It helps fill up the file.";
        logger.log(message);
        // Optional: uncomment the line below to slow down the logging for easier observation
        // std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    std::cout << "\nFinished writing messages.\n";
    std::cout << "Please check your current directory for files like:\n";
    std::cout << "  - " << logFileName << " (the active log)\n";
    for (int i = 1; i <= numRotatedFiles; ++i) {
        std::cout << "  - " << logFileName << "." << i << " (rotated logs)\n";
    }
    std::cout << "\nNote: The exact number of messages in each file will vary slightly\n";
    std::cout << "due to timestamp length and message content.\n";

    // You can also log a final message to see it in the active log
    logger.log("Demonstration complete. This is the last message.");

    return 0;
}