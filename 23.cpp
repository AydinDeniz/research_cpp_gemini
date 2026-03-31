#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string, std::stoll
#include <vector>       // For std::vector (not strictly needed for this version, but common)
#include <filesystem>   // For std::filesystem (C++17)
#include <iomanip>      // For std::fixed, std::setprecision
#include <algorithm>    // For std::min (not directly used, but common)
#include <sstream>      // For std::stringstream in format_bytes

// Alias for std::filesystem for brevity
namespace fs = std::filesystem;

/**
 * @brief Converts a byte count into a human-readable string (e.g., "1.23 MB").
 * @param bytes The size in bytes.
 * @return A formatted string representing the size.
 */
std::string format_bytes(long long bytes) {
    const long long KB = 1024;
    const long long MB = KB * 1024;
    const long long GB = MB * 1024;

    std::stringstream ss;
    ss << std::fixed << std::setprecision(2); // Set precision for floating point output

    if (bytes >= GB) {
        ss << static_cast<double>(bytes) / GB << " GB";
    } else if (bytes >= MB) {
        ss << static_cast<double>(bytes) / MB << " MB";
    } else if (bytes >= KB) {
        ss << static_cast<double>(bytes) / KB << " KB";
    } else {
        ss << bytes << " bytes";
    }
    return ss.str();
}

int main(int argc, char* argv[]) {
    std::cout << "--- Large File Finder Tool ---\n\n";

    // 1. Argument Parsing and Validation
    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " <directory_path> <size_threshold_bytes>\n";
        std::cerr << "Example: " << argv[0] << " /home/user/documents 1048576\n";
        std::cerr << "         (This will find files larger than 1MB in /home/user/documents)\n";
        return 1; // Indicate error
    }

    fs::path root_dir = argv[1];
    long long size_threshold_bytes;

    try {
        size_threshold_bytes = std::stoll(argv[2]); // Convert string argument to long long
        if (size_threshold_bytes < 0) {
            std::cerr << "Error: Size threshold cannot be negative. Please provide a positive number.\n";
            return 1;
        }
    } catch (const std::invalid_argument& e) {
        std::cerr << "Error: Invalid size threshold '" << argv[2] << "'. Please provide a valid number.\n";
        return 1;
    } catch (const std::out_of_range& e) {
        std::cerr << "Error: Size threshold '" << argv[2] << "' is too large or too small.\n";
        return 1;
    }

    // 2. Validate Directory Path
    if (!fs::exists(root_dir)) {
        std::cerr << "Error: Directory '" << root_dir << "' does not exist.\n";
        return 1;
    }
    if (!fs::is_directory(root_dir)) {
        std::cerr << "Error: Path '" << root_dir << "' is not a directory.\n";
        return 1;
    }

    std::cout << "Searching for files larger than " << format_bytes(size_threshold_bytes)
              << " in '" << root_dir << "' (and its subdirectories)...\n\n";

    int files_found_count = 0;
    try {
        // 3. Recursive Directory Traversal
        // recursive_directory_iterator automatically handles subdirectories
        for (const auto& entry : fs::recursive_directory_iterator(root_dir)) {
            // Check if the current entry is a regular file
            if (entry.is_regular_file()) {
                try {
                    long long file_size = entry.file_size(); // Get the size of the file
                    if (file_size > size_threshold_bytes) {
                        std::cout << "Found: " << entry.path()
                                  << " (Size: " << format_bytes(file_size) << ")\n";
                        files_found_count++;
                    }
                } catch (const fs::filesystem_error& e) {
                    // Handle cases where file_size might fail (e.g., permission denied for a specific file)
                    std::cerr << "Warning: Could not get size for '" << entry.path()
                              << "': " << e.what() << "\n";
                }
            }
        }
    } catch (const fs::filesystem_error& e) {
        // Handle errors during directory traversal (e.g., permission denied for a whole directory)
        std::cerr << "Error during directory traversal of '" << root_dir << "': " << e.what() << "\n";
        return 1;
    }

    std::cout << "\n--- Search Complete ---\n";
    if (files_found_count == 0) {
        std::cout << "No files found larger than " << format_bytes(size_threshold_bytes) << ".\n";
    } else {
        std::cout << "Total " << files_found_count << " files found larger than "
                  << format_bytes(size_threshold_bytes) << ".\n";
    }

    return 0; // Indicate successful execution
}