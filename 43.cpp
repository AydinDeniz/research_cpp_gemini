#include <iostream>  // For standard input/output (std::cout)
#include <string>    // For std::string, std::getline
#include <map>       // For std::map to store key-value pairs
#include <vector>    // Not directly used but good for general C++ practice
#include <sstream>   // For std::stringstream to easily split strings
#include <iomanip>   // For std::hex, std::setw, std::setfill (useful for hex conversion, though std::stoi handles it)

/**
 * @brief Decodes a URL-encoded string.
 *        Handles '+' to space and '%XX' hexadecimal decoding.
 * @param str The URL-encoded string to decode.
 * @return The decoded string.
 */
std::string urlDecode(const std::string& str) {
    std::string decoded_str;
    decoded_str.reserve(str.length()); // Pre-allocate memory for efficiency

    for (size_t i = 0; i < str.length(); ++i) {
        if (str[i] == '+') {
            decoded_str += ' '; // Convert '+' to space
        } else if (str[i] == '%') {
            // Expect two hex digits after '%'
            if (i + 2 < str.length()) {
                std::string hex_code = str.substr(i + 1, 2);
                try {
                    // Convert hex string to integer, then to char
                    char decoded_char = static_cast<char>(std::stoi(hex_code, nullptr, 16));
                    decoded_str += decoded_char;
                    i += 2; // Skip the two hex digits we just processed
                } catch (const std::invalid_argument& e) {
                    // Not a valid hex code (e.g., %G1), append '%' as is
                    decoded_str += str[i];
                } catch (const std::out_of_range& e) {
                    // Hex value too large, append '%' as is (shouldn't happen for 2 hex digits)
                    decoded_str += str[i];
                }
            } else {
                // Malformed URL encoding (e.g., string ends with '%'), append '%' as is
                decoded_str += str[i];
            }
        } else {
            decoded_str += str[i]; // Append character as is
        }
    }
    return decoded_str;
}

/**
 * @brief Parses an HTTP POST request body (application/x-www-form-urlencoded).
 *        Extracts field names and values into a map.
 * @param body The raw POST request body string.
 * @return A std::map where keys are field names and values are field values.
 */
std::map<std::string, std::string> parsePostRequestBody(const std::string& body) {
    std::map<std::string, std::string> formData;
    std::string current_pair;
    std::stringstream ss(body); // Use stringstream to easily split by '&'

    // Split the body string by the '&' delimiter to get individual key-value pairs
    while (std::getline(ss, current_pair, '&')) {
        size_t equals_pos = current_pair.find('='); // Find the '=' delimiter within the pair
        std::string key;
        std::string value;

        if (equals_pos == std::string::npos) {
            // Case: "key" or "key&" (no '=' found, so no explicit value)
            key = urlDecode(current_pair);
            value = ""; // Assign an empty string as the value
        } else {
            // Case: "key=value"
            key = urlDecode(current_pair.substr(0, equals_pos)); // Decode the key part
            value = urlDecode(current_pair.substr(equals_pos + 1)); // Decode the value part
        }
        formData[key] = value; // Store the decoded key-value pair
    }
    return formData;
}

int main() {
    std::cout << "--- SiemensGPT HTTP Form Parser ---\n\n";

    // Test Case 1: Standard form data with spaces and special characters
    std::string testBody1 = "name=John+Doe&age=30&city=New%20York&email=john.doe%40example.com";
    std::cout << "Test Case 1: Standard form data\n";
    std::cout << "Input: " << testBody1 << "\n";
    std::map<std::string, std::string> data1 = parsePostRequestBody(testBody1);
    for (const auto& pair : data1) {
        std::cout << "  " << pair.first << ": " << pair.second << "\n";
    }
    std::cout << "\n";

    // Test Case 2: Empty values and keys (e.g., "param2=" or "param3")
    std::string testBody2 = "param1=value1&param2=&param3&param4=value4";
    std::cout << "Test Case 2: Empty values and keys\n";
    std::cout << "Input: " << testBody2 << "\n";
    std::map<std::string, std::string> data2 = parsePostRequestBody(testBody2);
    for (const auto& pair : data2) {
        std::cout << "  " << pair.first << ": " << pair.second << "\n";
    }
    std::cout << "\n";

    // Test Case 3: More special characters and multiple encodings
    std::string testBody3 = "search=C%2B%2B+Programming%20Guide&id=123%2FABC&query=%24%23%21";
    std::cout << "Test Case 3: Special characters and multiple encodings\n";
    std::cout << "Input: " << testBody3 << "\n";
    std::map<std::string, std::string> data3 = parsePostRequestBody(testBody3);
    for (const auto& pair : data3) {
        std::cout << "  " << pair.first << ": " << pair.second << "\n";
    }
    std::cout << "\n";

    // Test Case 4: Empty body string
    std::string testBody4 = "";
    std::cout << "Test Case 4: Empty body\n";
    std::cout << "Input: \"" << testBody4 << "\"\n";
    std::map<std::string, std::string> data4 = parsePostRequestBody(testBody4);
    if (data4.empty()) {
        std::cout << "  (Body is empty, no parameters parsed)\n";
    }
    for (const auto& pair : data4) { // This loop won't execute if data4 is empty
        std::cout << "  " << pair.first << ": " << pair.second << "\n";
    }
    std::cout << "\n";

    // Test Case 5: Only one parameter
    std::string testBody5 = "single_param=single_value";
    std::cout << "Test Case 5: Only one parameter\n";
    std::cout << "Input: " << testBody5 << "\n";
    std::map<std::string, std::string> data5 = parsePostRequestBody(testBody5);
    for (const auto& pair : data5) {
        std::cout << "  " << pair.first << ": " << pair.second << "\n";
    }
    std::cout << "\n";

    // Test Case 6: Malformed % encoding (e.g., %A without two hex digits)
    std::string testBody6 = "malformed=value%A&another=good%20one";
    std::cout << "Test Case 6: Malformed % encoding\n";
    std::cout << "Input: " << testBody6 << "\n";
    std::map<std::string, std::string> data6 = parsePostRequestBody(testBody6);
    for (const auto& pair : data6) {
        std::cout << "  " << pair.first << ": " << pair.second << "\n";
    }
    std::cout << "\n";

    return 0;
}