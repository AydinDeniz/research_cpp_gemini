#include <iostream>
#include <fstream>
#include <string>
#include <map>
#include <algorithm> // For std::remove_if, std::isspace
#include <cctype>    // For std::isspace

// Helper function to trim leading/trailing whitespace from a string
std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\n\r\f\v");
    if (std::string::npos == first) {
        return ""; // Return empty string if all whitespace or empty
    }
    size_t last = str.find_last_not_of(" \t\n\r\f\v");
    return str.substr(first, (last - first + 1));
}

// Function to load key-value pairs from a configuration file into a map
// Ignores empty lines, comment lines (starting with #), and malformed lines
// (missing '=', empty key, or empty value after trimming).
bool loadConfig(const std::string& filename, std::map<std::string, std::string>& configMap) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        return false; // Failed to open file
    }

    std::string line;
    while (std::getline(file, line)) {
        std::string trimmedLine = trim(line);

        // Ignore empty lines or lines starting with '#' (comments)
        if (trimmedLine.empty() || trimmedLine[0] == '#') {
            continue;
        }

        size_t equalsPos = trimmedLine.find('=');
        if (equalsPos == std::string::npos) {
            // Malformed line: no '=' separator
            continue;
        }

        std::string key = trim(trimmedLine.substr(0, equalsPos));
        std::string value = trim(trimmedLine.substr(equalsPos + 1));

        if (key.empty() || value.empty()) {
            // Malformed line: empty key or empty value after trimming
            continue;
        }

        configMap[key] = value;
    }

    file.close();
    return true;
}

int main() {
    // Create a dummy config file for testing purposes
    std::ofstream outFile("config.txt");
    if (outFile.is_open()) {
        outFile << "# This is a sample configuration file\n";
        outFile << "key1 = value1\n";
        outFile << "  key2 =   another_value\n";
        outFile << "malformed_line_without_equals\n";
        outFile << "key3=value3\n";
        outFile << "  key4 = \n"; // Empty value after trimming
        outFile << "=value4\n";   // Empty key after trimming
        outFile << "key5 = value with spaces\n";
        outFile << "  empty_value_line = \n"; // Empty value after trimming
        outFile << "another_key = another_value_here\n";
        outFile.close();
    } else {
        std::cerr << "Error: Could not create config.txt for testing.\n";
        return 1;
    }

    std::map<std::string, std::string> myConfig;
    if (loadConfig("config.txt", myConfig)) {
        for (const auto& pair : myConfig) {
            std::cout << pair.first << "=" << pair.second << std::endl;
        }
    } else {
        std::cout << "Failed to load configuration file.\n";
    }

    // Clean up the dummy file (optional)
    // std::remove("config.txt");

    return 0;
}