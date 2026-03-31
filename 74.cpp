#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string
#include <fstream>   // For std::ifstream, std::ofstream
#include <future>    // For std::async, std::future
#include <thread>    // For std::this_thread::sleep_for
#include <chrono>    // For std::chrono::seconds
#include <vector>    // For std::vector<char> (alternative read buffer)
#include <stdexcept> // For std::runtime_error
#include <filesystem> // For std::filesystem::remove (C++17+)

/**
 * @brief A class to manage asynchronous file I/O operations.
 *        Uses C++17 std::async and std::future for non-blocking file access.
 */
class AsyncFileManager {
public:
    /**
     * @brief Initiates an asynchronous read of a file's content.
     * @param filename The path to the file to read.
     * @return A std::future<std::string> that will eventually hold the file's content.
     */
    std::future<std::string> read_file_async(const std::string& filename) {
        std::cout << "[Main Thread]: Initiating asynchronous read for '" << filename << "'...\n";
        // std::launch::async ensures the function runs on a new thread immediately.
        return std::async(std::launch::async, &AsyncFileManager::read_file_content, this, filename);
    }

    /**
     * @brief Initiates an asynchronous write of content to a file.
     * @param filename The path to the file to write to.
     * @param content The string content to write.
     * @return A std::future<bool> that will eventually indicate write success (true/false).
     */
    std::future<bool> write_file_async(const std::string& filename, const std::string& content) {
        std::cout << "[Main Thread]: Initiating asynchronous write to '" << filename << "'...\n";
        return std::async(std::launch::async, &AsyncFileManager::write_file_content, this, filename, content);
    }

private:
    /**
     * @brief Synchronously reads the entire content of a file into a string.
     * @param filename The path to the file.
     * @return The content of the file as a string.
     * @throws std::runtime_error if the file cannot be opened.
     */
    std::string read_file_content(const std::string& filename) {
        std::cout << "[Async Read Thread]: Starting read operation for '" << filename << "'...\n";
        std::ifstream file(filename);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open file for reading: " + filename);
        }

        std::stringstream buffer;
        buffer << file.rdbuf(); // Read entire file into stringstream
        file.close();
        
        std::cout << "[Async Read Thread]: Finished read operation for '" << filename << "'.\n";
        return buffer.str();
    }

    /**
     * @brief Synchronously writes content to a file.
     * @param filename The path to the file.
     * @param content The string content to write.
     * @return true if write was successful, false otherwise.
     * @throws std::runtime_error if the file cannot be opened.
     */
    bool write_file_content(const std::string& filename, const std::string& content) {
        std::cout << "[Async Write Thread]: Starting write operation for '" << filename << "'...\n";
        std::ofstream file(filename);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open file for writing: " + filename);
        }

        file << content;
        file.close();

        if (file.good()) {
            std::cout << "[Async Write Thread]: Finished write operation for '" << filename << "'.\n";
            return true;
        } else {
            std::cerr << "[Async Write Thread]: Error writing to file: '" << filename << "'.\n";
            return false;
        }
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Asynchronous File I/O ---\n\n";

    const std::string source_filename = "source_data.txt";
    const std::string destination_filename = "copied_data.txt";
    const std::string error_filename = "/nonexistent_dir/error_file.txt"; // Path likely to cause an error

    // --- Create a dummy source file for testing ---
    std::ofstream dummy_source_creator(source_filename);
    if (dummy_source_creator.is_open()) {
        dummy_source_creator << "Hello, SiemensGPT!\n";
        dummy_source_creator << "This is some test data for asynchronous file operations.\n";
        dummy_source_creator << "Line 3.\nLine 4.\nLine 5.\n";
        dummy_source_creator.close();
        std::cout << "[Main Thread]: Created dummy source file: '" << source_filename << "'\n\n";
    } else {
        std::cerr << "[Main Thread]: Error: Could not create dummy source file. Aborting demo.\n";
        return 1;
    }

    AsyncFileManager file_manager;

    // --- Scenario 1: Asynchronous Read ---
    std::cout << "--- Scenario 1: Asynchronous Read Operation ---\n";
    std::future<std::string> read_future = file_manager.read_file_async(source_filename);

    std::cout << "[Main Thread]: Doing other work while read operation is in progress...\n";
    std::this_thread::sleep_for(std::chrono::seconds(1)); // Simulate other work
    std::cout << "[Main Thread]: More work...\n";

    try {
        std::string file_content = read_future.get(); // Blocks until read is complete
        std::cout << "[Main Thread]: Read operation completed. Content:\n---\n" << file_content << "---\n\n";
    } catch (const std::runtime_error& e) {
        std::cerr << "[Main Thread]: Error during async read: " << e.what() << "\n\n";
    }

    // --- Scenario 2: Asynchronous Write ---
    std::cout << "--- Scenario 2: Asynchronous Write Operation ---\n";
    std::string write_content = "This content was written asynchronously to the destination file.";
    std::future<bool> write_future = file_manager.write_file_async(destination_filename, write_content);

    std::cout << "[Main Thread]: Doing other work while write operation is in progress...\n";
    std::this_thread::sleep_for(std::chrono::seconds(1)); // Simulate other work
    std::cout << "[Main Thread]: Even more work...\n";

    try {
        bool write_success = write_future.get(); // Blocks until write is complete
        if (write_success) {
            std::cout << "[Main Thread]: Write operation completed successfully to '" << destination_filename << "'.\n";
            std::cout << "[Main Thread]: You can verify its content.\n\n";
        } else {
            std::cerr << "[Main Thread]: Write operation completed but reported failure.\n\n";
        }
    } catch (const std::runtime_error& e) {
        std::cerr << "[Main Thread]: Error during async write: " << e.what() << "\n\n";
    }

    // --- Scenario 3: Asynchronous Operation with Error Handling ---
    std::cout << "--- Scenario 3: Asynchronous Operation with Expected Error ---\n";
    std::future<std::string> error_read_future = file_manager.read_file_async(error_filename);

    std::cout << "[Main Thread]: Waiting for error-prone read to complete...\n";
    try {
        std::string content = error_read_future.get(); // This will rethrow the exception
        std::cout << "[Main Thread]: Unexpected success reading from '" << error_filename << "'. Content: " << content << "\n\n";
    } catch (const std::runtime_error& e) {
        std::cerr << "[Main Thread]: Expected error during async read: " << e.what() << "\n\n";
    }

    // --- Clean up dummy files ---
    std::filesystem::remove(source_filename);
    std::filesystem::remove(destination_filename);
    std::cout << "[Main Thread]: Cleaned up dummy files.\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}