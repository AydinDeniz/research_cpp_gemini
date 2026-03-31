#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <map>
#include <iomanip> // For std::hex, std::setfill, std::setw
#include <stdexcept>
#include <memory>    // For std::unique_ptr
#include <filesystem> // C++17 for directory traversal

// OpenSSL headers
#include <openssl/evp.h>
#include <openssl/sha.h> // For SHA512_DIGEST_LENGTH
#include <openssl/err.h>

// nlohmann/json library (assuming json.hpp is in the include path)
// You can download it from https://github.com/nlohmann/json/releases
#include "json.hpp"

// --- Constants ---
const size_t SHA512_DIGEST_LENGTH_BYTES = SHA512_DIGEST_LENGTH; // 64 bytes
const size_t FILE_READ_BUFFER_SIZE = 4096; // 4KB buffer for reading files

// --- Helper Functions and Deleters for OpenSSL Objects ---

/**
 * @brief Helper to print OpenSSL errors to stderr.
 * @param message A custom message to prepend to the OpenSSL error.
 */
void printOpenSSLError(const std::string& message) {
    std::cerr << "OpenSSL Error (" << message << "): ";
    ERR_print_errors_fp(stderr);
}

/**
 * @brief Custom deleter for EVP_MD_CTX to use with std::unique_ptr.
 */
struct EVPMDCTXDeleter {
    void operator()(EVP_MD_CTX* ctx) const {
        EVP_MD_CTX_free(ctx);
    }
};

/**
 * @brief Computes the SHA-512 hash of a given file.
 * @param filepath The path to the file.
 * @return The SHA-512 hash as a hexadecimal string.
 * @throws std::runtime_error if file cannot be opened or hashing fails.
 */
std::string compute_sha512(const std::filesystem::path& filepath) {
    std::ifstream file(filepath, std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("Failed to open file: " + filepath.string());
    }

    std::unique_ptr<EVP_MD_CTX, EVPMDCTXDeleter> md_ctx(EVP_MD_CTX_new());
    if (!md_ctx) {
        printOpenSSLError("EVP_MD_CTX_new");
        throw std::runtime_error("Failed to create EVP_MD_CTX.");
    }

    if (EVP_DigestInit_ex(md_ctx.get(), EVP_sha512(), NULL) != 1) {
        printOpenSSLError("EVP_DigestInit_ex");
        throw std::runtime_error("Failed to initialize SHA-512 digest.");
    }

    std::vector<char> buffer(FILE_READ_BUFFER_SIZE);
    while (file.read(buffer.data(), buffer.size())) {
        if (EVP_DigestUpdate(md_ctx.get(), buffer.data(), file.gcount()) != 1) {
            printOpenSSLError("EVP_DigestUpdate");
            throw std::runtime_error("Failed to update SHA-512 digest.");
        }
    }
    // Process remaining bytes if file size is not a multiple of buffer size
    if (file.gcount() > 0) {
        if (EVP_DigestUpdate(md_ctx.get(), buffer.data(), file.gcount()) != 1) {
            printOpenSSLError("EVP_DigestUpdate");
            throw std::runtime_error("Failed to update SHA-512 digest (final chunk).");
        }
    }

    unsigned char hash[SHA512_DIGEST_LENGTH_BYTES];
    unsigned int hash_len;
    if (EVP_DigestFinal_ex(md_ctx.get(), hash, &hash_len) != 1) {
        printOpenSSLError("EVP_DigestFinal_ex");
        throw std::runtime_error("Failed to finalize SHA-512 digest.");
    }

    std::stringstream ss;
    for (unsigned int i = 0; i < hash_len; ++i) {
        ss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
    }
    return ss.str();
}

// --- FileIntegrityVerifier Class Definition ---

/**
 * @brief A class to verify the integrity of files in a directory using SHA-512 hashes.
 */
class FileIntegrityVerifier {
public:
    /**
     * @brief Constructor.
     * @param root_directory The directory to monitor.
     * @param manifest_filename The name of the JSON file to store/load hashes.
     */
    FileIntegrityVerifier(const std::filesystem::path& root_directory, const std::string& manifest_filename)
        : root_dir_(root_directory), manifest_path_(root_directory / manifest_filename) {
        if (!std::filesystem::exists(root_dir_)) {
            throw std::runtime_error("Root directory does not exist: " + root_dir_.string());
        }
        std::cout << "Monitoring directory: " << root_dir_.string() << "\n";
        std::cout << "Manifest file: " << manifest_path_.string() << "\n";
    }

    /**
     * @brief Runs the integrity verification process.
     *        If manifest doesn't exist, it creates one. Otherwise, it verifies.
     */
    void run() {
        if (!std::filesystem::exists(manifest_path_)) {
            std::cout << "\nManifest file not found. Generating new manifest...\n";
            computeAllHashes();
            saveManifest();
            std::cout << "Manifest generated and saved. Run again to verify integrity.\n";
        } else {
            std::cout << "\nLoading existing manifest...\n";
            loadManifest();
            std::cout << "Verifying file integrity...\n";
            verifyIntegrity();
            std::cout << "\nVerification complete.\n";
        }
    }

private:
    std::filesystem::path root_dir_;
    std::filesystem::path manifest_path_;
    nlohmann::json stored_hashes_; // Hashes loaded from the manifest
    nlohmann::json current_hashes_; // Hashes computed in the current run

    /**
     * @brief Loads hashes from the manifest file into `stored_hashes_`.
     * @throws std::runtime_error if manifest file cannot be opened or parsed.
     */
    void loadManifest() {
        std::ifstream ifs(manifest_path_);
        if (!ifs.is_open()) {
            throw std::runtime_error("Failed to open manifest file: " + manifest_path_.string());
        }
        try {
            ifs >> stored_hashes_;
        } catch (const nlohmann::json::exception& e) {
            throw std::runtime_error("Failed to parse manifest JSON: " + std::string(e.what()));
        }
    }

    /**
     * @brief Saves current computed hashes from `current_hashes_` to the manifest file.
     * @throws std::runtime_error if manifest file cannot be opened for writing.
     */
    void saveManifest() {
        std::ofstream ofs(manifest_path_);
        if (!ofs.is_open()) {
            throw std::runtime_error("Failed to open manifest file for writing: " + manifest_path_.string());
        }
        ofs << std::setw(4) << current_hashes_ << std::endl; // Pretty print JSON
    }

    /**
     * @brief Computes SHA-512 hashes for all regular files in the root directory and its subdirectories.
     *        Stores results in `current_hashes_`.
     */
    void computeAllHashes() {
        current_hashes_.clear();
        for (const auto& entry : std::filesystem::recursive_directory_iterator(root_dir_)) {
            if (entry.is_regular_file()) {
                const std::filesystem::path& filepath = entry.path();
                // Get relative path for manifest
                std::string relative_path = std::filesystem::relative(filepath, root_dir_).string();
                try {
                    std::string hash = compute_sha512(filepath);
                    current_hashes_[relative_path] = hash;
                    std::cout << "[HASHED] " << relative_path << "\n";
                } catch (const std::runtime_error& e) {
                    std::cerr << "[ERROR] Could not hash " << relative_path << ": " << e.what() << "\n";
                }
            }
        }
    }

    /**
     * @brief Compares `current_hashes_` with `stored_hashes_` and reports differences.
     *        Updates the manifest if changes are detected.
     */
    void verifyIntegrity() {
        computeAllHashes(); // Recompute hashes for all files

        bool changes_detected = false;

        // Check for changed and OK files
        for (const auto& [path, current_hash] : current_hashes_.items()) {
            if (stored_hashes_.count(path)) {
                const std::string& stored_hash = stored_hashes_[path];
                if (current_hash == stored_hash) {
                    std::cout << "[OK] " << path << "\n";
                } else {
                    std::cout << "[CHANGED] " << path << " (Old: " << stored_hash.substr(0, 16) << "... New: " << current_hash.substr(0, 16) << "...)\n";
                    changes_detected = true;
                }
            } else {
                std::cout << "[NEW] " << path << "\n";
                changes_detected = true;
            }
        }

        // Check for deleted files
        for (const auto& [path, stored_hash] : stored_hashes_.items()) {
            if (!current_hashes_.count(path)) {
                std::cout << "[DELETED] " << path << "\n";
                changes_detected = true;
            }
        }

        if (changes_detected) {
            std::cout << "\nIntegrity check detected changes. Updating manifest...\n";
            stored_hashes_ = current_hashes_; // Update stored hashes to current state
            saveManifest();
            std::cout << "Manifest updated.\n";
        } else {
            std::cout << "\nAll files are intact. No changes detected.\n";
        }
    }
};

// --- Main function for demonstration ---
int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT File Integrity Verifier (SHA-512) ---\n\n";

    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " <directory_to_monitor> <manifest_filename.json>\n";
        std::cerr << "Example: " << argv[0] << " ./my_project hashes.json\n";
        return 1;
    }

    std::filesystem::path root_dir_arg = argv[1];
    std::string manifest_filename_arg = argv[2];

    try {
        FileIntegrityVerifier verifier(root_dir_arg, manifest_filename_arg);
        verifier.run();
    } catch (const std::runtime_error& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "An unexpected error occurred: " << e.what() << "\n";
        return 1;
    }

    std::cout << "\n--- Verifier Finished ---\n";
    return 0;
}