#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string
#include <vector>    // For std::vector (though not directly used in RSA class, good for general C++)
#include <stdexcept> // For std::runtime_error
#include <fstream>   // For file operations (not directly used in RSA class, but for main demo)
#include <memory>    // For std::unique_ptr
#include <cstdio>    // For std::remove (for cleaning up files in main)

// OpenSSL headers
#include <openssl/rsa.h>   // For RSA_PKCS1_OAEP_PADDING
#include <openssl/pem.h>   // For PEM_read/write functions
#include <openssl/err.h>   // For OpenSSL error handling
#include <openssl/evp.h>   // For EVP_PKEY and EVP_PKEY_CTX
#include <openssl/bio.h>   // For BIO_new_file, BIO_new_mem_buf, BIO_f_base64

// --- Helper Functions and Deleters for OpenSSL Objects ---

// Helper to print OpenSSL errors to stderr
void printOpenSSLError(const std::string& message) {
    std::cerr << "OpenSSL Error (" << message << "): ";
    ERR_print_errors_fp(stderr); // Prints the OpenSSL error stack to stderr
}

// Custom deleter for EVP_PKEY to use with std::unique_ptr
struct EVPPKeyDeleter {
    void operator()(EVP_PKEY* p) const {
        EVP_PKEY_free(p);
    }
};

// Custom deleter for BIO to use with std::unique_ptr
struct BIODeleter {
    void operator()(BIO* b) const {
        BIO_free_all(b); // Frees the BIO chain
    }
};

// Custom deleter for BUF_MEM to use with std::unique_ptr (used in Base64 helpers)
struct BUFMemDeleter {
    void operator()(BUF_MEM* bm) const {
        BUF_MEM_free(bm);
    }
};

// --- RSAEncryptorDecryptor Class Definition ---

/**
 * @brief A C++ class to perform RSA key generation, encryption, and decryption
 *        using the OpenSSL library.
 *        It handles key management, padding (OAEP), and error reporting.
 */
class RSAEncryptorDecryptor {
public:
    /**
     * @brief Constructor. Initializes the OpenSSL library (if needed by version).
     */
    RSAEncryptorDecryptor() {
        // OPENSSL_init_crypto is generally not strictly necessary for basic operations
        // in modern OpenSSL versions, as it's often initialized implicitly or by other calls.
        // Uncomment if you encounter initialization issues in specific environments.
        // OPENSSL_init_crypto(OPENSSL_INIT_LOAD_CRYPTO_STRINGS | OPENSSL_INIT_ADD_ALL_CIPHERS | OPENSSL_INIT_ADD_ALL_DIGESTS, NULL);
    }

    /**
     * @brief Destructor. OpenSSL objects are managed by unique_ptr, ensuring automatic cleanup.
     */
    ~RSAEncryptorDecryptor() = default;

    /**
     * @brief Generates a new RSA key pair (public and private).
     *        The generated key pair is stored internally.
     * @param bits The key length in bits (e.g., 2048, 4096).
     * @throws std::runtime_error if key generation fails.
     */
    void generateKeys(int bits) {
        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> ctx(EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, NULL));
        if (!ctx) {
            printOpenSSLError("EVP_PKEY_CTX_new_id");
            throw std::runtime_error("Failed to create EVP_PKEY_CTX for key generation.");
        }

        if (EVP_PKEY_keygen_init(ctx.get()) <= 0) {
            printOpenSSLError("EVP_PKEY_keygen_init");
            throw std::runtime_error("Failed to initialize key generation context.");
        }

        if (EVP_PKEY_CTX_set_rsa_keygen_bits(ctx.get(), bits) <= 0) {
            printOpenSSLError("EVP_PKEY_CTX_set_rsa_keygen_bits");
            throw std::runtime_error("Failed to set RSA key bits.");
        }

        EVP_PKEY *pkey_raw = nullptr;
        if (EVP_PKEY_keygen(ctx.get(), &pkey_raw) <= 0) {
            printOpenSSLError("EVP_PKEY_keygen");
            throw std::runtime_error("Failed to generate RSA key pair.");
        }
        private_key_.reset(pkey_raw); // The generated pkey contains both public and private parts

        // Clear any explicitly loaded public key, as the private_key_ now holds the definitive pair.
        public_key_.reset(nullptr);

        std::cout << "RSA key pair generated successfully (" << bits << " bits).\n";
    }

    /**
     * @brief Saves the public key to a file in PEM format.
     * @param filename The path to the file where the public key will be saved.
     * @throws std::runtime_error if no key is available or saving fails.
     */
    void savePublicKey(const std::string& filename) {
        EVP_PKEY* key_to_save = public_key_ ? public_key_.get() : private_key_.get();
        if (!key_to_save) {
            throw std::runtime_error("No public key available to save. Generate or load a key first.");
        }

        std::unique_ptr<BIO, BIODeleter> bio(BIO_new_file(filename.c_str(), "w+"));
        if (!bio) {
            printOpenSSLError("BIO_new_file (public key)");
            throw std::runtime_error("Failed to create BIO for public key file.");
        }

        if (PEM_write_bio_PUBKEY(bio.get(), key_to_save) <= 0) {
            printOpenSSLError("PEM_write_bio_PUBKEY");
            throw std::runtime_error("Failed to write public key to file.");
        }
        std::cout << "Public key saved to " << filename << "\n";
    }

    /**
     * @brief Saves the private key to a file in PEM format.
     * @param filename The path to the file where the private key will be saved.
     * @throws std::runtime_error if no private key is available or saving fails.
     */
    void savePrivateKey(const std::string& filename) {
        if (!private_key_) {
            throw std::runtime_error("No private key available to save. Generate or load a private key first.");
        }

        std::unique_ptr<BIO, BIODeleter> bio(BIO_new_file(filename.c_str(), "w+"));
        if (!bio) {
            printOpenSSLError("BIO_new_file (private key)");
            throw std::runtime_error("Failed to create BIO for private key file.");
        }

        // PEM_write_bio_PrivateKey writes the private key. No password for this example.
        if (PEM_write_bio_PrivateKey(bio.get(), private_key_.get(), NULL, NULL, 0, NULL, NULL) <= 0) {
            printOpenSSLError("PEM_write_bio_PrivateKey");
            throw std::runtime_error("Failed to write private key to file.");
        }
        std::cout << "Private key saved to " << filename << "\n";
    }

    /**
     * @brief Loads a public key from a file in PEM format.
     *        This overwrites any previously loaded public key.
     * @param filename The path to the public key file.
     * @throws std::runtime_error if loading fails.
     */
    void loadPublicKey(const std::string& filename) {
        std::unique_ptr<BIO, BIODeleter> bio(BIO_new_file(filename.c_str(), "r"));
        if (!bio) {
            printOpenSSLError("BIO_new_file (public key loading)");
            throw std::runtime_error("Failed to open public key file.");
        }

        EVP_PKEY *pkey_raw = PEM_read_bio_PUBKEY(bio.get(), NULL, NULL, NULL);
        if (!pkey_raw) {
            printOpenSSLError("PEM_read_bio_PUBKEY");
            throw std::runtime_error("Failed to read public key from file. Is it a valid PEM public key?");
        }
        public_key_.reset(pkey_raw);
        std::cout << "Public key loaded from " << filename << "\n";
    }

    /**
     * @brief Loads a private key from a file in PEM format.
     *        This overwrites any previously loaded private key.
     * @param filename The path to the private key file.
     * @throws std::runtime_error if loading fails.
     */
    void loadPrivateKey(const std::string& filename) {
        std::unique_ptr<BIO, BIODeleter> bio(BIO_new_file(filename.c_str(), "r"));
        if (!bio) {
            printOpenSSLError("BIO_new_file (private key loading)");
            throw std::runtime_error("Failed to open private key file.");
        }

        EVP_PKEY *pkey_raw = PEM_read_bio_PrivateKey(bio.get(), NULL, NULL, NULL);
        if (!pkey_raw) {
            printOpenSSLError("PEM_read_bio_PrivateKey");
            throw std::runtime_error("Failed to read private key from file. Is it a valid PEM private key?");
        }
        private_key_.reset(pkey_raw);
        std::cout << "Private key loaded from " << filename << "\n";
    }

    /**
     * @brief Encrypts plaintext using the public key (or the public part of the private key).
     *        Uses PKCS1_OAEP_PADDING.
     * @param plaintext The data to encrypt.
     * @return The ciphertext as a binary string.
     * @throws std::runtime_error if no public key is available, plaintext is too long, or encryption fails.
     */
    std::string encrypt(const std::string& plaintext) {
        EVP_PKEY* key = public_key_ ? public_key_.get() : private_key_.get();
        if (!key) {
            throw std::runtime_error("No public key available for encryption. Generate or load a key first.");
        }
        if (EVP_PKEY_get_id(key) != EVP_PKEY_RSA) {
             throw std::runtime_error("The available key is not an RSA key, cannot perform RSA encryption.");
        }

        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> ctx(EVP_PKEY_CTX_new(key, NULL));
        if (!ctx) {
            printOpenSSLError("EVP_PKEY_CTX_new (encryption)");
            throw std::runtime_error("Failed to create EVP_PKEY_CTX for encryption.");
        }

        if (EVP_PKEY_encrypt_init(ctx.get()) <= 0) {
            printOpenSSLError("EVP_PKEY_encrypt_init");
            throw std::runtime_error("Failed to initialize encryption context.");
        }

        // Set OAEP padding, which is recommended for RSA encryption
        if (EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_PKCS1_OAEP_PADDING) <= 0) {
            printOpenSSLError("EVP_PKEY_CTX_set_rsa_padding");
            throw std::runtime_error("Failed to set RSA padding for encryption.");
        }

        size_t outlen;
        // First call to EVP_PKEY_encrypt with NULL output buffer to determine required output size
        if (EVP_PKEY_encrypt(ctx.get(), NULL, &outlen, reinterpret_cast<const unsigned char*>(plaintext.data()), plaintext.length()) <= 0) {
            printOpenSSLError("EVP_PKEY_encrypt (size calculation)");
            throw std::runtime_error("Failed to determine encrypted data size. Plaintext might be too long.");
        }

        std::string ciphertext_str;
        ciphertext_str.resize(outlen); // Allocate buffer for ciphertext

        // Second call to EVP_PKEY_encrypt to perform the actual encryption
        if (EVP_PKEY_encrypt(ctx.get(), reinterpret_cast<unsigned char*>(&ciphertext_str[0]), &outlen, reinterpret_cast<const unsigned char*>(plaintext.data()), plaintext.length()) <= 0) {
            printOpenSSLError("EVP_PKEY_encrypt (actual encryption)");
            throw std::runtime_error("Failed to encrypt data.");
        }
        ciphertext_str.resize(outlen); // Adjust size in case the actual output was smaller than predicted

        return ciphertext_str;
    }

    /**
     * @brief Decrypts ciphertext using the private key.
     *        Uses PKCS1_OAEP_PADDING.
     * @param ciphertext The binary ciphertext to decrypt.
     * @return The plaintext as a string.
     * @throws std::runtime_error if no private key is available or decryption fails.
     */
    std::string decrypt(const std::string& ciphertext) {
        if (!private_key_) {
            throw std::runtime_error("No private key available for decryption. Generate or load a private key first.");
        }
        if (EVP_PKEY_get_id(private_key_.get()) != EVP_PKEY_RSA) {
             throw std::runtime_error("The available key is not an RSA key, cannot perform RSA decryption.");
        }

        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> ctx(EVP_PKEY_CTX_new(private_key_.get(), NULL));
        if (!ctx) {
            printOpenSSLError("EVP_PKEY_CTX_new (decryption)");
            throw std::runtime_error("Failed to create EVP_PKEY_CTX for decryption.");
        }

        if (EVP_PKEY_decrypt_init(ctx.get()) <= 0) {
            printOpenSSLError("EVP_PKEY_decrypt_init");
            throw std::runtime_error("Failed to initialize decryption context.");
        }

        // Set OAEP padding, must match the padding used for encryption
        if (EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_PKCS1_OAEP_PADDING) <= 0) {
            printOpenSSLError("EVP_PKEY_CTX_set_rsa_padding");
            throw std::runtime_error("Failed to set RSA padding for decryption.");
        }

        size_t outlen;
        // First call to EVP_PKEY_decrypt with NULL output buffer to determine required output size
        if (EVP_PKEY_decrypt(ctx.get(), NULL, &outlen, reinterpret_cast<const unsigned char*>(ciphertext.data()), ciphertext.length()) <= 0) {
            printOpenSSLError("EVP_PKEY_decrypt (size calculation)");
            throw std::runtime_error("Failed to determine decrypted data size. Ciphertext might be invalid.");
        }

        std::string plaintext_str;
        plaintext_str.resize(outlen); // Allocate buffer for plaintext

        // Second call to EVP_PKEY_decrypt to perform the actual decryption
        if (EVP_PKEY_decrypt(ctx.get(), reinterpret_cast<unsigned char*>(&plaintext_str[0]), &outlen, reinterpret_cast<const unsigned char*>(ciphertext.data()), ciphertext.length()) <= 0) {
            printOpenSSLError("EVP_PKEY_decrypt (actual decryption)");
            throw std::runtime_error("Failed to decrypt data. Ciphertext might be corrupted or not encrypted with this key.");
        }
        plaintext_str.resize(outlen); // Adjust size in case the actual output was smaller than predicted

        return plaintext_str;
    }

private:
    // Holds the full key pair (public and private parts) if generated or private key loaded.
    // This is the primary key storage.
    std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> private_key_;

    // Holds only the public key if explicitly loaded from a public key file.
    // Used for encryption if only a public key is available.
    std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> public_key_;
};

// --- Helper for Base64 encoding/decoding for display/transmission of binary data ---
// These are not part of the core RSA class but are very useful for demonstrating
// binary encrypted data in a human-readable format.

/**
 * @brief Encodes a binary string to a Base64 string.
 * @param in The binary string to encode.
 * @return The Base64 encoded string.
 * @throws std::runtime_error if encoding fails.
 */
std::string base64_encode(const std::string& in) {
    std::unique_ptr<BIO, BIODeleter> b64(BIO_new(BIO_f_base64()));
    std::unique_ptr<BIO, BIODeleter> bio_mem(BIO_new(BIO_s_mem()));
    BIO* bio = BIO_push(b64.get(), bio_mem.get()); // Chain b64 filter to memory BIO

    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL); // No newlines in output
    if (BIO_write(bio, in.data(), in.length()) <= 0) {
        throw std::runtime_error("Base64 encode BIO_write failed.");
    }
    if (BIO_flush(bio) <= 0) {
        throw std::runtime_error("Base64 encode BIO_flush failed.");
    }

    BUF_MEM *bufferPtr;
    BIO_get_mem_ptr(bio_mem.get(), &bufferPtr); // Get pointer to memory buffer
    std::string result(bufferPtr->data, bufferPtr->length);
    return result;
}

/**
 * @brief Decodes a Base64 string to a binary string.
 * @param in The Base64 string to decode.
 * @return The binary decoded string.
 * @throws std::runtime_error if decoding fails.
 */
std::string base64_decode(const std::string& in) {
    std::unique_ptr<BIO, BIODeleter> b64(BIO_new(BIO_f_base64()));
    std::unique_ptr<BIO, BIODeleter> bio_mem_buf(BIO_new_mem_buf(in.data(), in.length()));
    BIO* bio = BIO_push(b64.get(), bio_mem_buf.get()); // Chain b64 filter to memory buffer BIO

    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL); // Expect no newlines in input

    // Read maximum possible length, then resize
    std::string result;
    result.resize(in.length()); // Max possible size for decoded data is roughly input length
    int len = BIO_read(bio, &result[0], result.length());
    if (len < 0) {
        throw std::runtime_error("Base64 decode BIO_read failed.");
    }
    result.resize(len); // Resize to actual decoded length
    return result;
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT RSA Encryption/Decryption Demo ---\n\n";

    RSAEncryptorDecryptor rsa_manager;
    const std::string public_key_file = "public_key.pem";
    const std::string private_key_file = "private_key.pem";
    const std::string original_message = "This is a secret message from SiemensGPT. Keep it confidential!";
    const int key_size = 2048; // Recommended key size for security (e.g., 2048 or 4096)

    try {
        // 1. Generate Keys
        std::cout << "Generating " << key_size << "-bit RSA key pair...\n";
        rsa_manager.generateKeys(key_size);
        std::cout << "Keys generated.\n\n";

        // 2. Save Keys to Files
        std::cout << "Saving keys to files...\n";
        rsa_manager.savePublicKey(public_key_file);
        rsa_manager.savePrivateKey(private_key_file);
        std::cout << "Keys saved.\n\n";

        // 3. Demonstrate Encryption and Decryption with the generated keys
        std::cout << "Original Message: '" << original_message << "'\n";
        std::string encrypted_message = rsa_manager.encrypt(original_message);
        std::cout << "Encrypted Message (Base64): " << base64_encode(encrypted_message) << "\n";
        std::string decrypted_message = rsa_manager.decrypt(encrypted_message);
        std::cout << "Decrypted Message: '" << decrypted_message << "'\n";

        if (original_message == decrypted_message) {
            std::cout << "Encryption and Decryption successful!\n\n";
        } else {
            std::cerr << "Error: Decrypted message does not match original!\n\n";
        }

        // 4. Demonstrate Loading Keys and then Encrypting/Decrypting
        std::cout << "--- Testing with Loaded Keys ---\n";
        // Create a new instance to ensure keys are loaded from files, not reused from memory
        RSAEncryptorDecryptor loaded_rsa_manager;
        loaded_rsa_manager.loadPublicKey(public_key_file);
        loaded_rsa_manager.loadPrivateKey(private_key_file);

        const std::string another_message = "Another secret from SiemensGPT!";
        std::cout << "Another Message: '" << another_message << "'\n";
        std::string encrypted_another = loaded_rsa_manager.encrypt(another_message);
        std::cout << "Encrypted Another Message (Base64): " << base64_encode(encrypted_another) << "\n";
        std::string decrypted_another = loaded_rsa_manager.decrypt(encrypted_another);
        std::cout << "Decrypted Another Message: '" << decrypted_another << "'\n";

        if (another_message == decrypted_another) {
            std::cout << "Encryption and Decryption with loaded keys successful!\n\n";
        } else {
            std::cerr << "Error: Decrypted message with loaded keys does not match original!\n\n";
        }

        // 5. Demonstrate Public Key Only Encryption (e.g., a sender who only has the recipient's public key)
        std::cout << "--- Testing Public Key Only Encryption ---\n";
        RSAEncryptorDecryptor public_only_rsa_manager;
        public_only_rsa_manager.loadPublicKey(public_key_file);

        const std::string public_encrypt_message = "Message for public key encryption.";
        std::cout << "Public Encrypt Message: '" << public_encrypt_message << "'\n";
        std::string encrypted_public = public_only_rsa_manager.encrypt(public_encrypt_message);
        std::cout << "Encrypted Public Message (Base64): " << base64_encode(encrypted_public) << "\n";

        // To decrypt this, we still need the private key, which is in the original rsa_manager
        std::string decrypted_public = rsa_manager.decrypt(encrypted_public);
        std::cout << "Decrypted Public Message (using private key from original manager): '" << decrypted_public << "'\n";

        if (public_encrypt_message == decrypted_public) {
            std::cout << "Public key encryption and private key decryption successful!\n\n";
        } else {
            std::cerr << "Error: Public key decrypted message does not match original!\n\n";
        }

    } catch (const std::runtime_error& e) {
        std::cerr << "Runtime Error: " << e.what() << std::endl;
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "Standard Exception: " << e.what() << std::endl;
        return 1;
    }

    // Clean up generated key files
    std::remove(public_key_file.c_str());
    std::remove(private_key_file.c_str());
    std::cout << "Cleaned up generated key files.\n";

    std::cout << "--- Demo Complete ---\n";
    return 0;
}