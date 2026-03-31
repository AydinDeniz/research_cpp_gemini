#include <iostream>     // For standard input/output (std::cout, std::cerr, std::cin)
#include <fstream>      // For file stream operations (std::ifstream)
#include <string>       // For std::string

int main() {
    std::cout << "--- File Content Viewer ---\n\n";

    std::string filename; // Variable to store the filename
    std::cout << "Please enter the name of the file you want to view: ";
    std::getline(std::cin, filename); // Read the entire line for filename (allows spaces)

    // Create an input file stream object
    std::ifstream infile(filename);

    // Check if the file was successfully opened
    if (!infile.is_open()) {
        std::cerr << "Error: Could not open the file '" << filename << "'.\n";
        std::cerr << "Please ensure the file exists and you have read permissions.\n";
        return 1; // Indicate an error
    }

    std::cout << "\n--- Contents of '" << filename << "' ---\n";

    std::string line; // Variable to store each line read from the file
    // Read the file line by line until the end of the file is reached
    while (std::getline(infile, line)) {
        std::cout << line << std::endl; // Print each line to the console
    }

    // The file is automatically closed when 'infile' goes out of scope.
    // You could also explicitly call infile.close(); if needed.

    std::cout << "\n--- End of file contents ---\n";

    return 0; // Indicate successful execution
}