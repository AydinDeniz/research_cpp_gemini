#include <iostream>     // For standard input/output (std::cout, std::cerr, std::cin)
#include <fstream>      // For file stream operations (std::ifstream, std::ofstream)
#include <string>       // For std::string, std::getline
#include <unordered_map>// For std::unordered_map (efficient key-value storage)
#include <limits>       // For std::numeric_limits (used with std::cin.ignore)

// Constants for file operations
const std::string FILENAME = "users.txt";
const char DELIMITER = ':';

/**
 * @brief Loads usernames and passwords from the specified file into an unordered_map.
 * @param filename The name of the file to load user data from.
 * @return An unordered_map where keys are usernames and values are passwords.
 */
std::unordered_map<std::string, std::string> load_users(const std::string& filename) {
    std::unordered_map<std::string, std::string> users;
    std::ifstream infile(filename);

    if (!infile.is_open()) {
        std::cout << "User data file '" << filename << "' not found or could not be opened. Starting with no users.\n";
        return users; // Return an empty map if file doesn't exist
    }

    std::string line;
    while (std::getline(infile, line)) {
        size_t delimiter_pos = line.find(DELIMITER);
        if (delimiter_pos != std::string::npos) {
            std::string username = line.substr(0, delimiter_pos);
            std::string password = line.substr(delimiter_pos + 1);
            users[username] = password;
        }
    }
    infile.close();
    std::cout << "Loaded " << users.size() << " users from '" << filename << "'.\n";
    return users;
}

/**
 * @brief Saves the current user data from the unordered_map to the specified file.
 *        This overwrites the existing file.
 * @param filename The name of the file to save user data to.
 * @param users The unordered_map containing usernames and passwords.
 * @return True if saving was successful, false otherwise.
 */
bool save_users(const std::string& filename, const std::unordered_map<std::string, std::string>& users) {
    std::ofstream outfile(filename);

    if (!outfile.is_open()) {
        std::cerr << "Error: Could not open file '" << filename << "' for writing.\n";
        return false;
    }

    for (const auto& pair : users) {
        outfile << pair.first << DELIMITER << pair.second << "\n";
    }
    outfile.close();
    std::cout << "Saved " << users.size() << " users to '" << filename << "'.\n";
    return true;
}

/**
 * @brief Allows a user to register a new account.
 * @param users A reference to the unordered_map of users (to add the new user).
 * @param filename The name of the file to save updated user data to.
 */
void register_user(std::unordered_map<std::string, std::string>& users, const std::string& filename) {
    std::string username, password;
    std::cout << "\n--- Register New Account ---\n";
    std::cout << "Enter desired username: ";
    std::getline(std::cin, username);

    // Check if username already exists
    if (users.count(username)) {
        std::cout << "Error: Username '" << username << "' already exists. Please choose another.\n";
        return;
    }

    std::cout << "Enter password: ";
    std::getline(std::cin, password);

    // Basic password strength check (optional)
    if (password.length() < 3) {
        std::cout << "Warning: Password is too short. Please choose a stronger password.\n";
        // In a real system, you might enforce stronger rules or reject it.
    }

    users[username] = password; // Add new user to the map
    if (save_users(filename, users)) { // Persist the change to file
        std::cout << "Registration successful for user: '" << username << "'.\n";
    } else {
        std::cerr << "Registration failed: Could not save user data.\n";
        users.erase(username); // Remove from map if file save failed
    }
}

/**
 * @brief Allows an existing user to log in.
 * @param users A constant reference to the unordered_map of users (for lookup).
 */
void login_user(const std::unordered_map<std::string, std::string>& users) {
    std::string username, password;
    std::cout << "\n--- User Login ---\n";
    std::cout << "Enter username: ";
    std::getline(std::cin, username);

    std::cout << "Enter password: ";
    std::getline(std::cin, password);

    auto it = users.find(username);
    if (it != users.end()) {
        // Username found, now check password
        if (it->second == password) {
            std::cout << "Login successful! Welcome, " << username << "!\n";
            // In a real application, you'd grant access here.
        } else {
            std::cout << "Login failed: Incorrect password.\n";
        }
    } else {
        std::cout << "Login failed: Username '" << username << "' not found.\n";
    }
}

int main() {
    std::cout << "--- Simple Console Login Program ---\n";

    // Load existing users from file
    std::unordered_map<std::string, std::string> users = load_users(FILENAME);

    int choice;
    do {
        std::cout << "\n--- Menu ---\n";
        std::cout << "1. Register\n";
        std::cout << "2. Login\n";
        std::cout << "3. Exit\n";
        std::cout << "Enter your choice: ";
        std::cin >> choice;

        // Clear the input buffer after reading an integer
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

        switch (choice) {
            case 1:
                register_user(users, FILENAME);
                break;
            case 2:
                login_user(users);
                break;
            case 3:
                std::cout << "Exiting program. Goodbye!\n";
                break;
            default:
                std::cout << "Invalid choice. Please try again.\n";
                break;
        }
    } while (choice != 3);

    return 0;
}