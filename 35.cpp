#include <iostream> // For standard input/output (std::cout, std::cin)
#include <string>   // For std::string and std::getline
#include <memory>   // For std::unique_ptr
#include <cstring>  // For std::strcpy (C-style string copy)

/**
 * @brief Prompts the user for a string, dynamically allocates a buffer,
 *        stores the input in it, and then prints from the buffer.
 */
void getUserInputAndStoreDynamically() {
    std::string userInput; // Use std::string to safely read arbitrary input

    std::cout << "Please enter any string (e.g., 'Hello SiemensGPT!'):\n";
    std::cout << "Your input: ";
    std::getline(std::cin, userInput); // Read the entire line of input

    // Determine the length of the input string
    // We need space for all characters + 1 for the null terminator '\0'
    size_t bufferLength = userInput.length() + 1;

    // Dynamically allocate a character array (C-style string buffer)
    // std::unique_ptr<char[]> ensures automatic memory deallocation (RAII)
    std::unique_ptr<char[]> dynamicBuffer = std::make_unique<char[]>(bufferLength);

    // Copy the content from std::string to the dynamically allocated char array
    // userInput.c_str() provides a null-terminated C-style string
    std::strcpy(dynamicBuffer.get(), userInput.c_str());

    std::cout << "\n--- Output from Dynamic Buffer ---\n";
    std::cout << "Original input (from std::string): \"" << userInput << "\"\n";
    std::cout << "Stored in buffer (from char*):     \"" << dynamicBuffer.get() << "\"\n";
    std::cout << "Buffer size allocated: " << bufferLength << " bytes\n";

    // The memory pointed to by dynamicBuffer will be automatically freed
    // when dynamicBuffer goes out of scope at the end of this function.
}

int main() {
    std::cout << "--- Dynamic String Buffer Demo ---\n\n";

    getUserInputAndStoreDynamically(); // Call the function to perform the task

    std::cout << "\n--- End of Program ---\n";

    return 0;
}