#include <iostream> // For standard input/output (std::cout, std::cin, std::cerr)
#include <string>   // For std::string
#include <limits>   // Required for std::numeric_limits (used with std::cin.ignore)

// Platform-specific headers for password masking
#ifdef _WIN32
    #include <conio.h> // For _getch() on Windows
#else
    #include <termios.h> // For termios functions (e.g., tcgetattr, tcsetattr) on Unix-like systems
    #include <unistd.h>  // For STDIN_FILENO on Unix-like systems
#endif

/**
 * @brief Gets input from the user, masking the characters (e.g., for passwords).
 *
 * This function reads characters one by one without echoing them to the console.
 * Instead, it prints an asterisk (*) for each character entered. It also handles
 * backspace.
 *
 * @param prompt The message to display to the user before input.
 * @return The string entered by the user.
 */
std::string getMaskedInput(const std::string& prompt) {
    std::string input;
    std::cout << prompt;

#ifdef _WIN32
    // Windows-specific implementation using _getch()
    char ch;
    while ((ch = _getch()) != '\r') { // Read character without echoing until Enter ('\r') is pressed
        if (ch == '\b') { // Backspace character
            if (!input.empty()) {
                std::cout << "\b \b"; // Erase character from console: backspace, space, backspace
                input.pop_back();     // Remove last character from string
            }
        } else {
            input.push_back(ch); // Add character to string
            std::cout << "*";    // Print asterisk instead of the actual character
        }
    }
    std::cout << std::endl; // Move to a new line after input is complete
#else
    // Unix-like (Linux/macOS) specific implementation using termios
    termios oldt;
    tcgetattr(STDIN_FILENO, &oldt); // Get current terminal settings
    termios newt = oldt;
    newt.c_lflag &= ~ECHO; // Disable character echoing
    tcsetattr(STDIN_FILENO, TCSANOW, &newt); // Apply new settings immediately

    char ch;
    while ((ch = getchar()) != '\n') { // Read character until Enter ('\n') is pressed
        if (ch == 127 || ch == '\b') { // Backspace character (ASCII 127 or 8)
            if (!input.empty()) {
                std::cout << "\b \b"; // Erase character from console
                input.pop_back();     // Remove last character from string
            }
        } else {
            input.push_back(ch); // Add character to string
            std::cout << "*";    // Print asterisk instead of the actual character
        }
    }
    std::cout << std::endl; // Move to a new line after input is complete

    tcsetattr(STDIN_FILENO, TCSANOW, &oldt); // Restore original terminal settings
#endif
    return input;
}

/**
 * @brief Validates the provided username and password against predefined credentials.
 *
 * In a real-world application, this would involve querying a database,
 * an authentication service, or a secure configuration. For this example,
 * credentials are hardcoded.
 *
 * @param username The username entered by the user.
 * @param password The password entered by the user.
 * @return true if credentials are valid, false otherwise.
 */
bool validateCredentials(const std::string& username, const std::string& password) {
    // --- Hardcoded valid credentials for demonstration ---
    const std::string VALID_USERNAME = "siemens_user";
    const std::string VALID_PASSWORD = "SecurePassword123!";
    // -----------------------------------------------------

    return (username == VALID_USERNAME && password == VALID_PASSWORD);
}

// --- Main function: The entry point of the program ---
int main() {
    std::cout << "--- Command-Line Authentication Utility ---\n\n";

    const int MAX_ATTEMPTS = 3; // Maximum number of login attempts allowed
    int attempts_left = MAX_ATTEMPTS;

    std::string username;
    std::string password;
    bool authenticated = false;

    // Loop until authenticated or maximum attempts are exhausted
    while (attempts_left > 0 && !authenticated) {
        std::cout << "Attempts remaining: " << attempts_left << "\n";

        // Get username input
        std::cout << "Enter username: ";
        // Using std::getline to handle usernames with spaces (though uncommon for login)
        std::getline(std::cin, username);

        // Clear any potential error flags and ignore remaining characters in the buffer
        // This is a good practice if previous input operations might have failed or
        // left unexpected characters in the input stream.
        if (std::cin.fail()) {
            std::cin.clear();
            std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        }

        // Get masked password input
        password = getMaskedInput("Enter password: ");

        // Validate the entered credentials
        if (validateCredentials(username, password)) {
            authenticated = true;
            std::cout << "\nWelcome, " << username << "! Access granted.\n";
        } else {
            std::cout << "Invalid username or password. Please try again.\n";
            attempts_left--;
        }
    }

    // After the loop, check if authentication was successful
    if (!authenticated) {
        std::cout << "\nToo many failed attempts. Access denied.\n";
    }

    std::cout << "\n--- Exiting Authentication Utility ---\n";

    return 0;
}