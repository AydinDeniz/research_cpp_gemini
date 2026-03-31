#include <iostream>  // For std::cout, std::cerr, std::cin, std::getline
#include <fstream>   // For std::ifstream, std::ofstream
#include <string>    // For std::string
#include <vector>    // For std::vector (used as a buffer)
#include <stdexcept> // For std::runtime_error
#include <filesystem> // For std::filesystem::equivalent (C++17+)

/**
 * @brief Copies a file from a specified source path to a destination path.
 *
 * This function reads the source file in binary mode, writes its content
 * to the destination file in binary mode, and handles various error conditions.
 *
 * @param source_path The full path to the file to be copied.
 * @param destination_path The full path where the file should be copied to.
 * @throws std::runtime_error if any file operation fails (e.g., file not found,
 *         permission issues, read/write errors, or source/destination are the same).
 */
void copy_file(const std::string& source_path, const std::string& destination_path) {
    std::cout << "Attempting to copy from:\n  " << source_path << "\nTo:\n  " << destination_path << std::endl;

    // 1. Check if source and destination paths refer to the same file.
    //    Using std::filesystem::equivalent for a robust check (C++17 and later).
    //    A simple string comparison is a fallback for older standards, but less robust.
    #if __cplusplus >= 201703L
    try {
        if (std::filesystem::exists(source_path) && std::filesystem::exists(destination_path)) {
            if (std::filesystem::equivalent(source_path, destination_path)) {
                throw std::runtime_error("Source and destination paths refer to the same file. Aborting copy.");
            }
        }
    } catch (const std::filesystem::filesystem_error& e) {
        std::cerr << "Warning: Could not fully check if source/destination are equivalent (filesystem error: " << e.what() << "). Proceeding with copy, but be aware of potential issues if paths are identical but spelled differently." << std::endl;
    }
    #else
    if (source_path == destination_path) {
        throw std::runtime_error("Source and destination paths are identical. Aborting copy.");
    }
    #endif

    // 2. Open source file for reading in binary mode
    std::ifstream source_file(source_path, std::ios::in | std::ios::binary);
    if (!source_file.is_open()) {
        throw std::runtime_error("Failed to open source file: '" + source_path + "'. Check if it exists and you have read permissions.");
    }

    // 3. Open destination file for writing in binary mode.
    //    std::ios::trunc ensures that if the file exists, its contents are discarded.
    std::ofstream destination_file(destination_path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!destination_file.is_open()) {
        source_file.close(); // Close source file before throwing
        // This might fail if the destination directory doesn't exist or due to permissions.
        throw std::runtime_error("Failed to open destination file: '" + destination_path + "'. Check if the directory exists and you have write permissions.");
    }

    // 4. Copy data in chunks for efficiency
    const size_t BUFFER_SIZE = 4096; // Use a 4 KB buffer
    std::vector<char> buffer(BUFFER_SIZE);

    while (source_file.read(buffer.data(), buffer.size())) {
        // Read up to BUFFER_SIZE bytes into the buffer
        // source_file.gcount() returns the number of bytes actually read
        destination_file.write(buffer.data(), source_file.gcount());
        if (destination_file.bad()) { // Check for write errors
            source_file.close();
            destination_file.close();
            throw std::runtime_error("Error writing to destination file: '" + destination_path + "'.");
        }
    }

    // 5. Write any remaining bytes from the last read operation
    //    source_file.gcount() will be less than BUFFER_SIZE if it was the last chunk
    if (source_file.gcount() > 0) {
        destination_file.write(buffer.data(), source_file.gcount());
        if (destination_file.bad()) {
            source_file.close();
            destination_file.close();
            throw std::runtime_error("Error writing final chunk to destination file: '" + destination_path + "'.");
        }
    }

    // 6. Check for read errors that might have occurred (e.g., during the last read)
    //    `eof()` means end-of-file was reached, which is expected.
    //    `fail()` indicates a format error or other logical error.
    //    `bad()` indicates a read error.
    if (!source_file.eof() && source_file.fail()) {
        source_file.close();
        destination_file.close();
        throw std::runtime_error("Error reading from source file: '" + source_path + "'.");
    }

    // Files are closed automatically when source_file and destination_file go out of scope,
    // but explicit close calls are often used for clarity or to check for close errors.
    source_file.close();
    destination_file.close();

    std::cout << "File copied successfully!\n";
}

int main() {
    std::cout << "--- SiemensGPT File Copy Utility ---\n\n";

    const std::string dummy_source_filename = "source_file.txt";
    const std::string dummy_destination_filename = "destination_file.txt";
    const std::string dummy_nonexistent_source = "non_existent_file.txt";
    const std::string dummy_same_file = "source_file.txt"; // For testing same file error

    // --- Create a dummy source file for testing ---
    std::ofstream dummy_source_creator(dummy_source_filename);
    if (dummy_source_creator.is_open()) {
        dummy_source_creator << "This is some test content for the source file.\n";
        dummy_source_creator << "It has multiple lines to ensure full copy.\n";
        dummy_source_creator << "Including numbers: 12345 and symbols: !@#$.\n";
        dummy_source_creator.close();
        std::cout << "Created dummy source file: '" << dummy_source_filename << "'\n\n";
    } else {
        std::cerr << "Error: Could not create dummy source file. Aborting demo.\n";
        return 1;
    }

    // --- Test Case 1: Successful copy ---
    try {
        std::cout << "--- Test Case 1: Successful Copy ---\n";
        copy_file(dummy_source_filename, dummy_destination_filename);
        std::cout << "Verification: Check if '" << dummy_destination_filename << "' exists and has the same content.\n\n";
    } catch (const std::runtime_error& e) {
        std::cerr << "Error during successful copy test: " << e.what() << "\n\n";
    }

    // --- Test Case 2: Source file does not exist ---
    try {
        std::cout << "--- Test Case 2: Non-existent Source File ---\n";
        copy_file(dummy_nonexistent_source, "new_destination.txt");
    } catch (const std::runtime_error& e) {
        std::cerr << "Expected Error: " << e.what() << "\n\n";
    }

    // --- Test Case 3: Source and destination are the same file ---
    try {
        std::cout << "--- Test Case 3: Source and Destination are the Same File ---\n";
        copy_file(dummy_source_filename, dummy_same_file);
    } catch (const std::runtime_error& e) {
        std::cerr << "Expected Error: " << e.what() << "\n\n";
    }

    // --- User-driven copy (optional) ---
    std::cout << "--- User-Driven File Copy (Optional) ---\n";
    std::cout << "Enter source file path (or leave empty to skip): ";
    std::string user_source_path;
    std::getline(std::cin, user_source_path);

    if (!user_source_path.empty()) {
        std::cout << "Enter destination file path: ";
        std::string user_destination_path;
        std::getline(std::cin, user_destination_path);

        try {
            copy_file(user_source_path, user_destination_path);
        } catch (const std::runtime_error& e) {
            std::cerr << "Error during user-driven copy: " << e.what() << "\n";
        }
    } else {
        std::cout << "Skipping user-driven copy.\n";
    }

    // --- Cleanup dummy files ---
    std::filesystem::remove(dummy_source_filename);
    std::filesystem::remove(dummy_destination_filename);
    std::cout << "\nCleaned up dummy files.\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}