#include <iostream> // For input/output operations (std::cout, std::cerr)
#include <fstream>  // For file stream operations (std::ifstream, std::ofstream)
#include <string>   // For string manipulation (std::string)
#include <vector>   // For dynamic array (std::vector<char> for the buffer)

// Function to copy a file from sourcePath to destinationPath
// Returns true on success, false on failure.
bool copyFile(const std::string& sourcePath, const std::string& destinationPath) {
    // Open the source file in binary mode for reading
    std::ifstream source(sourcePath, std::ios::binary);
    if (!source.is_open()) {
        std::cerr << "Error: Could not open source file '" << sourcePath << "' for reading.\n";
        return false;
    }

    // Open the destination file in binary mode for writing.
    // std::ios::trunc ensures that if the file exists, its contents are discarded.
    std::ofstream destination(destinationPath, std::ios::binary | std::ios::trunc);
    if (!destination.is_open()) {
        std::cerr << "Error: Could not open destination file '" << destinationPath << "' for writing.\n";
        // Close the source file before returning
        source.close();
        return false;
    }

    // Define a buffer size for reading/writing chunks.
    // A common size like 4KB or 8KB is usually efficient.
    const size_t bufferSize = 4096; // 4 KB
    std::vector<char> buffer(bufferSize);

    // Read from source and write to destination in chunks
    while (source.read(buffer.data(), bufferSize)) {
        // If read successful, write the entire buffer
        destination.write(buffer.data(), bufferSize);
    }

    // After the loop, there might be some remaining bytes (less than bufferSize)
    // that were read by the last 'source.read()' call.
    // 'source.gcount()' returns the number of characters extracted by the last unformatted input operation.
    if (source.gcount() > 0) {
        destination.write(buffer.data(), source.gcount());
    }

    // Check for errors during the copy process (e.g., disk full, write error)
    if (source.bad() || destination.bad()) {
        std::cerr << "Error: An I/O error occurred during file copy.\n";
        source.close();
        destination.close();
        return false;
    }

    // Close both files
    source.close();
    destination.close();

    std::cout << "Successfully copied '" << sourcePath << "' to '" << destinationPath << "'.\n";
    return true;
}

int main(int argc, char* argv[]) {
    // Check if the correct number of command-line arguments is provided
    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " <source_file> <destination_file>\n";
        return 1; // Indicate an error
    }

    // Get source and destination file paths from command-line arguments
    std::string sourceFile = argv[1];
    std::string destinationFile = argv[2];

    // Attempt to copy the file
    if (!copyFile(sourceFile, destinationFile)) {
        return 1; // Indicate an error if copy failed
    }

    return 0; // Indicate success
}