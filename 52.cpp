#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string
#include <vector>    // For std::vector
#include <stdexcept> // For std::runtime_error
#include <memory>    // For std::unique_ptr
#include <iomanip>   // For std::hex, std::setfill, std::setw (if using hex encoding, though Base64 is used here)

// OpenSSL headers
#include <openssl/hmac.h>   // For HMAC_CTX, HMAC
#include <openssl/sha.h>    // For SHA256_DIGEST_LENGTH
#include <openssl/evp.h>    // For EVP_sha256()
#include <openssl/err.h>    // For OpenSSL error handling
#include <openssl/bio.h>    // For BIO_new_mem_buf, BIO_f_base64
#include <openssl/buffer.h> // For BUF_MEM
#include <openssl/crypto.h> // For CRYPTO_memcmp (secure memory comparison)

// nlohmann/json library
// Assuming json.hpp is in the include path or current directory
// You can download it from https://github.com/nlohmann/json/releases
#include "json.hpp"

// --- Constants ---
const size_t HMAC_SHA256_DIGEST_LENGTH = SHA256_DIGEST_LENGTH; // 32 bytes

// --- Helper Functions and Deleters for OpenSSL Objects ---

/**
 * @brief Helper to print OpenSSL errors to stderr.
 * @param message A custom message to prepend to the OpenSSL error.
 */
void printOpenSSLError(const std::string& message) {
    std::cerr << "OpenSSL Error (" << message << "): ";
    ERR_print_errors_fp(stderr); // Prints the OpenSSL error stack to stderr
}

/**
 * @brief Custom deleter for BIO objects to use with std::unique_ptr.
 */
struct BIODeleter {
    void operator()(BIO* b) const {
        BIO_free_all(b); // Frees the BIO chain
    }
};

/**
 * @brief Custom deleter for BUF_MEM objects to use with std::unique_ptr.
 */
struct BUFMemDeleter {
    void operator()(BUF_MEM* bm) const {
        BUF_MEM_free(bm);
    }
};

/**
 * @brief Custom deleter for HMAC_CTX objects to use with std::unique_ptr.
 */
struct HmacCtxDeleter {
    void operator()(HMAC_CTX* ctx) const {
        HMAC_CTX_free(ctx);
    }
};

// --- Base64 Encoding/Decoding Helpers ---

/**
 * @brief Encodes a binary vector to a Base64 string.
 * @param in The binary data to encode.
 * @return The Base64 encoded string.
 * @throws std::runtime_error if encoding fails.
 */
std::string base64_encode(const std::vector<unsigned char>& in) {
    if (in.empty()) return "";

    std::unique_ptr<BIO, BIODeleter> b64(BIO_new(BIO_f_base64()));
    std::unique_ptr<BIO, BIODeleter> bio_mem(BIO_new(BIO_s_mem()));
    BIO* bio = BIO_push(b64.get(), bio_mem.get()); // Chain b64 filter to memory BIO

    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL); // No newlines in output
    if (BIO_write(bio, in.data(), in.size()) <= 0) {
        printOpenSSLError("base64_encode BIO_write");
        throw std::runtime_error("Base64 encode BIO_write failed.");
    }
    if (BIO_flush(bio) <= 0) {
        printOpenSSLError("base64_encode BIO_flush");
        throw std::runtime_error("Base64 encode BIO_flush failed.");
    }

    BUF_MEM *bufferPtr;
    BIO_get_mem_ptr(bio_mem.get(), &bufferPtr); // Get pointer to memory buffer
    std::string result(bufferPtr->data, bufferPtr->length);
    return result;
}

/**
 * @brief Decodes a Base64 string to a binary vector.
 * @param in The Base64 string to decode.
 * @return The binary decoded data.
 * @throws std::runtime_error if decoding fails.
 */
std::vector<unsigned char> base64_decode(const std::string& in) {
    if (in.empty()) return {};

    std::unique_ptr<BIO, BIODeleter> b64(BIO_new(BIO_f_base64()));
    std::unique_ptr<BIO, BIODeleter> bio_mem_buf(BIO_new_mem_buf(in.data(), in.length()));
    BIO* bio = BIO_push(b64.get(), bio_mem_buf.get()); // Chain b64 filter to memory buffer BIO

    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL); // Expect no newlines in input

    std::vector<unsigned char> result(in.length()); // Max possible size for decoded data is roughly input length
    int len = BIO_read(bio, result.data(), result.size());
    if (len < 0) {
        printOpenSSLError("base64_decode BIO_read");
        throw std::runtime_error("Base64 decode BIO_read failed.");
    }
    result.resize(len); // Resize to actual decoded length
    return result;
}

// --- JsonHmacSigner Class Definition ---

/**
 * @brief A class to sign and verify JSON payloads using HMAC-SHA256.
 *        It uses a secret key to generate and validate message authentication codes.
 */
class JsonHmacSigner {
public:
    /**
     * @brief Constructor. Initializes the signer with a secret key.
     * @param secret_key The secret key to use for HMAC.
     * @throws std::runtime_error if the secret key is empty.
     */
    JsonHmacSigner(const std::string& secret_key) {
        if (secret_key.empty()) {
            throw std::runtime_error("Secret key cannot be empty for HMAC-SHA256.");
        }
        secret_key_.assign(secret_key.begin(), secret_key.end());
    }

    /**
     * @brief Signs a JSON payload using HMAC-SHA256.
     *        The JSON is first canonicalized to a string, then signed.
     * @param payload The JSON object to sign.
     * @return The Base64-encoded HMAC-SHA256 signature.
     * @throws std::runtime_error if HMAC computation or encoding fails.
     */
    std::string sign(const nlohmann::json& payload) const {
        std::string canonical_json = canonicalizeJson(payload);
        std::vector<unsigned char> hmac_digest = computeHmac(canonical_json);
        return base64_encode(hmac_digest);
    }

    /**
     * @brief Verifies a JSON payload against a given HMAC-SHA256 signature.
     *        The JSON is first canonicalized to a string, then its HMAC is computed
     *        and compared with the provided signature.
     * @param payload The JSON object to verify.
     * @param signature The Base64-encoded HMAC-SHA256 signature to verify against.
     * @return true if the signature is valid for the payload, false otherwise.
     * @throws std::runtime_error if HMAC computation or decoding fails.
     */
    bool verify(const nlohmann::json& payload, const std::string& signature) const {
        std::string canonical_json = canonicalizeJson(payload);
        std::vector<unsigned char> computed_hmac = computeHmac(canonical_json);
        std::vector<unsigned char> decoded_signature = base64_decode(signature);

        if (computed_hmac.size() != decoded_signature.size()) {
            std::cerr << "Verification failed: HMAC size mismatch. Computed: " << computed_hmac.size() << ", Decoded: " << decoded_signature.size() << "\n";
            return false;
        }

        // Use constant-time comparison to prevent timing attacks
        return CRYPTO_memcmp(computed_hmac.data(), decoded_signature.data(), computed_hmac.size()) == 0;
    }

private:
    std::vector<unsigned char> secret_key_;

    /**
     * @brief Canonicalizes a JSON object into a consistent string representation.
     *        This is crucial for HMAC, as changes in whitespace or key order
     *        would result in different signatures.
     *        Uses nlohmann::json::dump with specific parameters:
     *        -1: no indentation (compact)
     *        ' ': fill character (not used with -1)
     *        false: disable escaping of non-ASCII characters
     *        nlohmann::json::error_handler_t::ignore: ignore errors during dump
     * @param payload The JSON object to canonicalize.
     * @return The canonicalized JSON string.
     */
    std::string canonicalizeJson(const nlohmann::json& payload) const {
        // dump(-1, ' ', false, nlohmann::json::error_handler_t::ignore)
        // -1 for no indentation (compact)
        // ' ' is ignored when indent is -1
        // false for no escaping of non-ASCII characters (often preferred for canonicalization)
        // ignore error handler for robustness
        return payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::ignore);
    }

    /**
     * @brief Computes the HMAC-SHA256 digest for a given data string.
     * @param data The data string to hash.
     * @return A vector of unsigned chars representing the HMAC digest.
     * @throws std::runtime_error if HMAC computation fails.
     */
    std::vector<unsigned char> computeHmac(const std::string& data) const {
        std::vector<unsigned char> hmac_digest(HMAC_SHA256_DIGEST_LENGTH);
        unsigned int hmac_len = 0;

        // HMAC_CTX_new and HMAC_CTX_free are handled by unique_ptr with custom deleter
        std::unique_ptr<HMAC_CTX, HmacCtxDeleter> ctx(HMAC_CTX_new());
        if (!ctx) {
            printOpenSSLError("HMAC_CTX_new");
            throw std::runtime_error("Failed to create HMAC_CTX.");
        }

        if (HMAC_Init_ex(ctx.get(), secret_key_.data(), secret_key_.size(), EVP_sha256(), NULL) <= 0) {
            printOpenSSLError("HMAC_Init_ex");
            throw std::runtime_error("Failed to initialize HMAC.");
        }

        if (HMAC_Update(ctx.get(), reinterpret_cast<const unsigned char*>(data.data()), data.length()) <= 0) {
            printOpenSSLError("HMAC_Update");
            throw std::runtime_error("Failed to update HMAC with data.");
        }

        if (HMAC_Final(ctx.get(), hmac_digest.data(), &hmac_len) <= 0) {
            printOpenSSLError("HMAC_Final");
            throw std::runtime_error("Failed to finalize HMAC.");
        }

        hmac_digest.resize(hmac_len); // Ensure exact size
        return hmac_digest;
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT HMAC-SHA256 JSON Signer/Verifier Demo ---\n\n";

    // --- Configuration ---
    // In a real application, this key should be securely generated and stored.
    const std::string secret_key = "ThisIsASuperSecretKeyForHMACVerification12345!";
    std::cout << "Using secret key: '" << secret_key << "'\n\n";

    JsonHmacSigner signer(secret_key);

    // --- Scenario 1: Valid Payload and Signature ---
    std::cout << "--- Scenario 1: Valid Payload ---\n";
    nlohmann::json payload1 = {
        {"user_id", 123},
        {"role", "admin"},
        {"timestamp", "2023-10-27T10:00:00Z"},
        {"data", {
            {"project", "SiemensGPT"},
            {"version", "1.0"}
        }}
    };
    std::cout << "Original Payload 1:\n" << payload1.dump(2) << "\n"; // dump(2) for pretty printing

    try {
        std::string signature1 = signer.sign(payload1);
        std::cout << "Generated Signature 1 (Base64): " << signature1 << "\n";

        bool is_valid1 = signer.verify(payload1, signature1);
        std::cout << "Verification 1 (Expected: true): " << (is_valid1 ? "SUCCESS" : "FAILED") << "\n\n";

    } catch (const std::exception& e) {
        std::cerr << "Error in Scenario 1: " << e.what() << "\n\n";
    }

    // --- Scenario 2: Tampered Payload ---
    std::cout << "--- Scenario 2: Tampered Payload ---\n";
    nlohmann::json payload2 = payload1; // Start with the same payload
    payload2["role"] = "guest"; // Tamper with the role
    std::cout << "Tampered Payload 2:\n" << payload2.dump(2) << "\n";

    try {
        // Use the original signature generated for payload1
        std::string signature_for_payload1 = signer.sign(payload1); // Re-sign original to get its signature
        bool is_valid2 = signer.verify(payload2, signature_for_payload1);
        std::cout << "Verification 2 (Expected: false): " << (is_valid2 ? "SUCCESS" : "FAILED") << "\n\n";

    } catch (const std::exception& e) {
        std::cerr << "Error in Scenario 2: " << e.what() << "\n\n";
    }

    // --- Scenario 3: Incorrect Signature (malformed Base64) ---
    std::cout << "--- Scenario 3: Incorrect Signature (malformed Base64) ---\n";
    std::string incorrect_signature_malformed = "invalid-signature-base64-string-A1B2C3D4E5F6G7H8I9J0K1L2M3N4O5P6Q7R8S9T0U1V2W3X4Y5Z6";
    std::cout << "Payload 1 (Original):\n" << payload1.dump(2) << "\n";
    std::cout << "Incorrect Signature: " << incorrect_signature_malformed << "\n";

    try {
        bool is_valid3 = signer.verify(payload1, incorrect_signature_malformed);
        std::cout << "Verification 3 (Expected: false, or error if Base64 fails): " << (is_valid3 ? "SUCCESS" : "FAILED") << "\n\n";
    } catch (const std::exception& e) {
        std::cerr << "Error in Scenario 3 (expected for invalid base64): " << e.what() << "\n\n";
    }

    // --- Scenario 4: Different key (simulate different sender) ---
    std::cout << "--- Scenario 4: Different Key ---\n";
    const std::string other_secret_key = "AnotherTotallyDifferentSecretKey!";
    JsonHmacSigner other_signer(other_secret_key);
    std::cout << "Original Payload 1:\n" << payload1.dump(2) << "\n";

    try {
        std::string signature_from_other_key = other_signer.sign(payload1);
        std::cout << "Signature from other key (Base64): " << signature_from_other_key << "\n";
        bool is_valid4 = signer.verify(payload1, signature_from_other_key); // Verify with original signer's key
        std::cout << "Verification 4 (Expected: false): " << (is_valid4 ? "SUCCESS" : "FAILED") << "\n\n";
    } catch (const std::exception& e) {
        std::cerr << "Error in Scenario 4: " << e.what() << "\n\n";
    }

    std::cout << "--- Demo Complete ---\n";
    return 0;
}