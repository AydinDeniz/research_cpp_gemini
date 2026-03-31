#include <iostream>
#include <fstream>
#include <string>
#include <cctype> // For std::isspace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <filename>\n";
        return 1;
    }

    std::string filename = argv[1];
    std::ifstream file(filename);

    if (!file.is_open()) {
        std::cerr << "Error: Could not open file '" << filename << "'\n";
        return 1;
    }

    long long lineCount = 0;
    long long wordCount = 0;
    long long charCount = 0; // Includes newlines

    std::string line;
    bool inWord = false;

    while (std::getline(file, line)) {
        lineCount++;
        charCount += line.length(); // Characters in the line itself
        charCount++; // For the newline character that std::getline consumes

        // Word counting for the current line
        inWord = false; // Reset for each line
        for (char c : line) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                inWord = false;
            } else {
                if (!inWord) {
                    wordCount++;
                    inWord = true;
                }
            }
        }
    }

    file.close();

    std::cout << "Lines: " << lineCount << "\n";
    std::cout << "Words: " << wordCount << "\n";
    std::cout << "Characters: " << charCount << "\n";

    return 0;
}