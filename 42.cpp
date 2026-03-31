#include <iostream>  // For standard input/output (std::cout, std::cerr)
#include <fstream>   // For file stream operations (std::ifstream, std::ofstream)
#include <string>    // For std::string, std::getline
#include <vector>    // For std::vector (to store password as key bytes)
#include <limits>    // For std::numeric_limits (used with std::cin.ignore)

// --- IMPORTANT SECURITY DISCLAIMER ---
// This program implements a very simple XOR cipher for demonstration and educational purposes ONLY.
// It is NOT cryptographically secure and should NEVER be used for protecting sensitive or
// confidential information in any real-world application.
// A secure encryption system requires:
// 1. A robust, well-vetted algorithm (e.g., AES with a proper mode like GCM).
// 2. A strong Key Derivation Function (KDF) like PBKDF2 or Argon2 to turn a password into a secure key.
// 3. Proper handling of Initialization Vectors (IVs) or nonces.
// 4. Message Authentication Codes (MACs) or Authenticated Encryption (AEAD) to prevent tampering.
// -------------------------------------

/**
 * @brief Clears the input buffer to prevent issues with mixed std::cin >> and std::getline calls.
 */
void clearInputBuffer() {
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
}

/**
 * @brief Encrypts or decrypts a file using a simple XOR cipher with a password-derived key.
 *        For a symmetric XOR cipher, encryption and decryption are the same operation.
 * @param input_filepath Path to the file to be processed.
 * @param output_filepath Path where the processed file will be saved.
 * @param password The user-provided password used to derive the key.
 * @return true if the operation was successful, false otherwise.
 */
bool processFile(const std::string& input_filepath, const std::string& output_filepath, const std::string& password) {
    if (password.empty()) {
        std::cerr << "Error: Password cannot be empty.\n";
        return false;
    }

    // Open input file in binary mode
    std::ifstream infile(input_filepath, std::ios::binary);
    if (!infile.is_open()) {
        std::cerr << "Error: Could not open input file: " << input_filepath << "\n";
        return false;
    }

    // Open output file in binary mode
    std::ofstream outfile(output_filepath, std::ios::binary);
    if (!outfile.is_open()) {
        std::cerr << "Error: Could not create output file: " << output_filepath << "\n";
        infile.close(); // Close input file before returning
        return false;
    }

    // Convert password string to a vector of characters to use as the repeating key.
    // In a real application, a strong KDF would derive a fixed-size key.
    const std::vector<char> key(password.begin(), password.end());
    if (key.empty()) { // Redundant check due to password.empty() but good for robustness
        std::cerr << "Error: Key (derived from password) is empty.\n";
        infile.close();
        outfile.close();
        return false;
    }

    char byte;
    size_t key_index = 0; // Index to iterate through the key bytes

    // Read byte by byte, apply XOR, and write to output
    while (infile.get(byte)) {
        // XOR the current file byte with the current key byte
        byte ^= key[key_index];
        outfile.put(byte);

        // Move to the next key byte, wrapping around if we reach the end of the key
        key_index = (key_index + 1) % key.size();
    }

    // Check for errors during file operations
    if (infile.bad()) {
        std::cerr << "Error: Reading from input file failed unexpectedly.\n";
    }
    if (outfile.bad()) {
        std::cerr << "Error: Writing to output file failed unexpectedly.\n";
    }

    infile.close();
    outfile.close();

    // Return true if no critical errors occurred (e.g., file not found)
    // Note: infile.bad() or outfile.bad() might indicate errors after some data has been processed.
    // For this simple example, we'll consider success if files were opened and processed.
    return !infile.bad() && !outfile.bad();
}

int main() {
    std::cout << "--- SiemensGPT Simple File Encryptor/Decryptor (XOR Cipher) ---\n\n";

    std::cout << "--- IMPORTANT SECURITY DISCLAIMER ---\n";
    std::cout << "This program uses a simple XOR cipher for demonstration purposes ONLY.\n";
    std::cout << "It is NOT cryptographically secure and should NEVER be used for\n";
    std::cout << "protecting sensitive data in real-world applications.\n";
    std::cout << "-------------------------------------\n\n";

    std::string input_filepath;
    std::string output_filepath;
    std::string password;
    int choice;

    std::cout << "Enter the path to the input file: ";
    std::getline(std::cin, input_filepath);

    std::cout << "Enter the path for the output file: ";
    std::getline(std::cin, output_filepath);

    std::cout << "Enter a password (this will be used as the encryption/decryption key):\n";
    std::cout << "(Remember this password! It's crucial for decryption.)\n";
    std::cout << "Password: ";
    std::getline(std::cin, password);

    std::cout << "\nChoose operation:\n";
    std::cout << "1. Encrypt\n";
    std::cout << "2. Decrypt\n";
    std::cout << "Enter your choice (1 or 2): ";
    std::cin >> choice;
    clearInputBuffer(); // Clear the newline character left by std::cin >> choice

    std::string operation_name;
    if (choice == 1) {
        operation_name = "Encryption";
    } else if (choice == 2) {
        operation_name = "Decryption";
    } else {
        std::cerr << "Invalid choice. Please enter 1 for Encrypt or 2 for Decrypt.\n";
        return 1; // Indicate an error
    }

    std::cout << "\nStarting " << operation_name << "...\n";
    if (processFile(input_filepath, output_filepath, password)) {
        std::cout << operation_name << " successful!\n";
        std::cout << "Output saved to: " << output_filepath << "\n";
    } else {
        std::cerr << operation_name << " failed.\n";
        return 1; // Indicate an error
    }

    std::cout << "\n--- Program Finished ---\n";
    return 0; // Indicate success
}