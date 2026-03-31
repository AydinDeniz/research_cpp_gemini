#include <iostream> // For standard input/output (std::cout, std::cin)
#include <string>   // For std::string and std::getline
#include <vector>   // For std::vector<char> as a dynamic character buffer
#include <algorithm>// For std::reverse (though we'll implement it manually for the buffer)

/**
 * @brief Asks the user for a string, reverses it using a character buffer,
 *        and then prints the reversed string.
 */
void reverseAndPrintString() {
    std::string original_str; // To store the user's input safely

    std::cout << "Please enter a string: ";
    std::getline(std::cin, original_str); // Read the entire line, including spaces

    // Get the length of the original string
    size_t length = original_str.length();

    // Create a character buffer (std::vector<char>) to hold the reversed string.
    // We add 1 for the null terminator ('\0') which marks the end of a C-style string.
    std::vector<char> reversed_buffer(length + 1);

    // Manually reverse the string by copying characters into the buffer
    for (size_t i = 0; i < length; ++i) {
        // Copy character from original_str (from end to beginning)
        // to reversed_buffer (from beginning to end)
        reversed_buffer[i] = original_str[length - 1 - i];
    }

    // Add the null terminator at the end of the reversed string in the buffer
    reversed_buffer[length] = '\0';

    std::cout << "Original string:  \"" << original_str << "\"\n";
    // Print the reversed string using the data() method of std::vector<char>
    // which returns a pointer to the underlying C-style array.
    std::cout << "Reversed string:  \"" << reversed_buffer.data() << "\"\n";
}

int main() {
    std::cout << "--- String Reverser using Character Buffer ---\n\n";

    reverseAndPrintString(); // Call the function to perform the task

    std::cout << "\n--- End of Program ---\n";

    return 0;
}