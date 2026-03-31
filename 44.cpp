#include <iostream>  // For standard input/output (std::cout, std::cin, std::cerr)
#include <string>    // For std::string, std::getline
#include <fstream>   // For file stream operations (std::ofstream)
#include <algorithm> // For std::remove_if, std::find_first_not_of, std::find_last_not_of
#include <cctype>    // For std::isspace, std::isalnum (character classification)
#include <limits>    // For std::numeric_limits (used with std::cin.ignore, though not strictly needed here)

/**
 * @brief Trims leading and trailing whitespace characters from a string.
 * @param s The string to trim (passed by reference to modify in place).
 */
void trim(std::string& s) {
    // Remove leading whitespace
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), [](unsigned char ch) {
        return !std::isspace(ch);
    }));

    // Remove trailing whitespace
    s.erase(std::find_if(s.rbegin(), s.rend(), [](unsigned char ch) {
        return !std::isspace(ch);
    }).base(), s.end());
}

/**
 * @brief Removes all non-alphanumeric characters from a string.
 *        Keeps only letters (a-z, A-Z) and numbers (0-9).
 * @param s The string to modify (passed by reference to modify in place).
 */
void removeNonAlphanumeric(std::string& s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char ch) {
        return !std::isalnum(ch);
    }), s.end());
}

/**
 * @brief Asks the user for input, trims whitespace, removes non-alphanumeric
 *        characters, and saves the processed string to a user-specified file.
 */
void processAndSaveUserInput() {
    std::cout << "--- SiemensGPT Input Processor & File Saver ---\n\n";

    std::string userInput;
    std::string filename;

    // 1. Get user input
    std::cout << "Please enter your text input (press Enter when done):\n";
    std::getline(std::cin, userInput);

    std::cout << "\nOriginal input: \"" << userInput << "\"\n";

    // 2. Trim whitespace
    trim(userInput);
    std::cout << "After trimming: \"" << userInput << "\"\n";

    // 3. Remove non-alphanumeric characters
    removeNonAlphanumeric(userInput);
    std::cout << "After removing non-alphanumeric: \"" << userInput << "\"\n";

    // Check if the string is empty after processing
    if (userInput.empty()) {
        std::cout << "Processed input is empty. Nothing to save.\n";
        return;
    }

    // 4. Get filename from user
    std::cout << "\nPlease enter the name of the file to save the processed text to:\n";
    std::getline(std::cin, filename);

    if (filename.empty()) {
        std::cerr << "Error: Filename cannot be empty. Aborting save.\n";
        return;
    }

    // 5. Save to file
    std::ofstream outputFile(filename);
    if (outputFile.is_open()) {
        outputFile << userInput;
        outputFile.close();
        std::cout << "\nSuccessfully saved processed text to '" << filename << "'.\n";
    } else {
        std::cerr << "\nError: Could not open file '" << filename << "' for writing.\n";
        std::cerr << "Please check if the path is valid and you have write permissions.\n";
    }

    std::cout << "\n--- Processing Complete ---\n";
}

int main() {
    // Call the function to start the process
    processAndSaveUserInput();

    return 0;
}