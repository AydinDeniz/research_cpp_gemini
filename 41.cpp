#include <iostream> // For standard input/output (std::cout, std::cin, std::cerr)
#include <fstream>  // For file stream operations (std::ifstream, std::ofstream)
#include <string>   // For std::string
#include <limits>   // For std::numeric_limits (used with std::cin.ignore)
#include <vector>   // Not strictly needed but good for general C++ practice
#include <sstream>  // For std::stringstream to parse lines (not used in final, but good alternative)

// The name of the file where user credentials will be stored.
// This file will be created in the same directory as the executable.
const std::string CREDENTIALS_FILE_NAME = "users.txt";

// --- Helper Functions ---

/**
 * @brief Clears the input buffer to prevent issues with mixed std::cin >> and std::getline calls.
 */
void clearInputBuffer() {
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
}

/**
 * @brief Checks if a given username already exists in the credentials file.
 * @param username The username to check.
 * @return true if the username exists, false otherwise.
 */
bool userExists(const std::string& username) {
    std::ifstream file(CREDENTIALS_FILE_NAME);
    if (!file.is_open()) {
        // If the file doesn't exist, no users are registered yet, so the username doesn't exist.
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        size_t delimiter_pos = line.find(':'); // Find the delimiter between username and password
        if (delimiter_pos != std::string::npos) {
            std::string stored_username = line.substr(0, delimiter_pos);
            if (stored_username == username) {
                file.close();
                return true; // Username found
            }
        }
    }
    file.close();
    return false; // Username not found after checking all lines
}

/**
 * @brief Verifies if the provided username and password match any stored credentials.
 * @param username The username to verify.
 * @param password The password to verify.
 * @return true if the credentials are valid, false otherwise.
 */
bool verifyCredentials(const std::string& username, const std::string& password) {
    std::ifstream file(CREDENTIALS_FILE_NAME);
    if (!file.is_open()) {
        std::cerr << "Error: Credentials file '" << CREDENTIALS_FILE_NAME << "' not found. No users registered yet.\n";
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        size_t delimiter_pos = line.find(':');
        if (delimiter_pos != std::string::npos) {
            std::string stored_username = line.substr(0, delimiter_pos);
            std::string stored_password = line.substr(delimiter_pos + 1);

            if (stored_username == username && stored_password == password) {
                file.close();
                return true; // Credentials match
            }
        }
    }
    file.close();
    return false; // No matching credentials found
}

// --- Core System Functions ---

/**
 * @brief Guides the user through the registration process.
 */
void registerUser() {
    std::cout << "\n--- User Registration ---\n";
    std::string username, password;

    std::cout << "Enter desired username: ";
    std::getline(std::cin, username);

    if (username.empty()) {
        std::cout << "Username cannot be empty. Please try again.\n";
        return;
    }

    // Check if username already exists
    if (userExists(username)) {
        std::cout << "Error: Username '" << username << "' already exists. Please choose a different one.\n";
        return;
    }

    std::cout << "Enter desired password: ";
    std::getline(std::cin, password);

    if (password.empty()) {
        std::cout << "Password cannot be empty. Please try again.\n";
        return;
    }

    // Open the file in append mode (std::ios::app) so new entries are added to the end
    std::ofstream file(CREDENTIALS_FILE_NAME, std::ios::app);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open credentials file '" << CREDENTIALS_FILE_NAME << "' for writing.\n";
        return;
    }

    // Write username and password, separated by a colon, followed by a newline
    file << username << ":" << password << "\n";
    file.close();
    std::cout << "User '" << username << "' registered successfully!\n";
}

/**
 * @brief Guides the user through the login process.
 */
void loginUser() {
    std::cout << "\n--- User Login ---\n";
    std::string username, password;

    std::cout << "Enter username: ";
    std::getline(std::cin, username);

    std::cout << "Enter password: ";
    std::getline(std::cin, password);

    // Verify the entered credentials
    if (verifyCredentials(username, password)) {
        std::cout << "Login successful! Welcome, " << username << "!\n";
    } else {
        std::cout << "Login failed: Invalid username or password.\n";
    }
}

/**
 * @brief Displays the main menu options to the user.
 */
void displayMenu() {
    std::cout << "\n--- SiemensGPT User System ---\n";
    std::cout << "1. Register a new user\n";
    std::cout << "2. Login with existing credentials\n";
    std::cout << "3. Exit\n";
    std::cout << "Enter your choice: ";
}

// --- Main Program ---

int main() {
    std::cout << "Welcome to the SiemensGPT User Management System!\n";
    std::cout << "--------------------------------------------------\n";
    std::cout << "NOTE: This is a simple demonstration. Passwords are stored in plain text.\n";
    std::cout << "      DO NOT use real or sensitive passwords with this system.\n";
    std::cout << "--------------------------------------------------\n";

    int choice;
    do {
        displayMenu();
        std::cin >> choice;
        clearInputBuffer(); // Clear the newline character left by std::cin >> choice

        switch (choice) {
            case 1:
                registerUser();
                break;
            case 2:
                loginUser();
                break;
            case 3:
                std::cout << "Exiting. Goodbye!\n";
                break;
            default:
                std::cout << "Invalid choice. Please try again.\n";
                break;
        }
    } while (choice != 3);

    return 0;
}