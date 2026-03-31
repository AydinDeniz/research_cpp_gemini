#include <iostream>
#include <string>
#include <vector>
#include <stdexcept>
#include <memory>    // For std::unique_ptr
#include <cstring>   // For strerror

// POSIX network headers
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>  // For close()

// OpenSSL headers
#include <openssl/evp.h>
#include <openssl/dh.h>
#include <openssl/rand.h>
#include <openssl/err.h>
#include <openssl/sha.h> // For SHA256_DIGEST_LENGTH

// --- Constants ---
const int AES_KEY_SIZE_BYTES = 32; // AES-256 key
const int AES_BLOCK_SIZE_BYTES = 16; // AES block size (also IV size for CBC)
const int DH_PRIME_BITS = 2048; // Recommended DH prime size
const int DH_GENERATOR = 2; // Common DH generator
const int MAX_MSG_SIZE = 4096; // Max size of encrypted message (including IV)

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
 * @brief Custom deleter for EVP_PKEY to use with std::unique_ptr.
 */
struct EVPPKeyDeleter {
    void operator()(EVP_PKEY* p) const {
        EVP_PKEY_free(p);
    }
};

/**
 * @brief Custom deleter for EVP_CIPHER_CTX to use with std::unique_ptr.
 */
struct EVPCipherCtxDeleter {
    void operator()(EVP_CIPHER_CTX* ctx) const {
        EVP_CIPHER_CTX_free(ctx);
    }
};

/**
 * @brief Generates cryptographically secure random bytes.
 * @param num_bytes The number of bytes to generate.
 * @return A vector of unsigned chars containing the random bytes.
 * @throws std::runtime_error if random byte generation fails.
 */
std::vector<unsigned char> generateRandomBytes(size_t num_bytes) {
    std::vector<unsigned char> bytes(num_bytes);
    if (RAND_bytes(bytes.data(), num_bytes) != 1) {
        printOpenSSLError("RAND_bytes");
        throw std::runtime_error("Failed to generate random bytes.");
    }
    return bytes;
}

/**
 * @brief Sends data over a socket with a 4-byte length prefix.
 * @param sock_fd The socket file descriptor.
 * @param data The data to send.
 * @throws std::runtime_error if sending fails.
 */
void send_data(int sock_fd, const std::vector<unsigned char>& data) {
    uint32_t len = data.size();
    uint32_t net_len = htonl(len); // Convert to network byte order

    if (send(sock_fd, &net_len, sizeof(net_len), 0) != sizeof(net_len)) {
        throw std::runtime_error("Failed to send data length: " + std::string(strerror(errno)));
    }
    if (send(sock_fd, data.data(), len, 0) != (ssize_t)len) {
        throw std::runtime_error("Failed to send data: " + std::string(strerror(errno)));
    }
}

/**
 * @brief Receives data from a socket with a 4-byte length prefix.
 * @param sock_fd The socket file descriptor.
 * @return The received data.
 * @throws std::runtime_error if receiving fails or message is too large.
 */
std::vector<unsigned char> recv_data(int sock_fd) {
    uint32_t net_len;
    if (recv(sock_fd, &net_len, sizeof(net_len), MSG_WAITALL) != sizeof(net_len)) {
        throw std::runtime_error("Failed to receive data length or connection closed: " + std::string(strerror(errno)));
    }
    uint32_t len = ntohl(net_len); // Convert from network byte order

    if (len == 0) return {}; // Empty message

    if (len > MAX_MSG_SIZE) {
        throw std::runtime_error("Received message too large: " + std::to_string(len) + " bytes.");
    }

    std::vector<unsigned char> data(len);
    if (recv(sock_fd, data.data(), len, MSG_WAITALL) != (ssize_t)len) {
        throw std::runtime_error("Failed to receive data: " + std::string(strerror(errno)));
    }
    return data;
}

// --- SecureMessenger Class Definition ---

/**
 * @brief Manages secure communication over a TCP socket using AES-256-CBC and DH key exchange.
 */
class SecureMessenger {
public:
    SecureMessenger() : aes_key_(AES_KEY_SIZE_BYTES), is_initialized_(false) {
        // OpenSSL initialization (often handled implicitly in modern versions, but good practice)
        // OPENSSL_init_crypto(OPENSSL_INIT_LOAD_CRYPTO_STRINGS | OPENSSL_INIT_ADD_ALL_CIPHERS | OPENSSL_INIT_ADD_ALL_DIGESTS, NULL);
    }

    /**
     * @brief Performs Diffie-Hellman key exchange as a server.
     * @param client_sock_fd The socket connected to the client.
     * @throws std::runtime_error if key exchange fails.
     */
    void performKeyExchangeServer(int client_sock_fd) {
        std::cout << "Server: Starting DH key exchange...\n";

        // 1. Generate DH parameters
        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> pctx_params(EVP_PKEY_CTX_new_id(EVP_PKEY_DH, NULL));
        if (!pctx_params) { printOpenSSLError("EVP_PKEY_CTX_new_id (params)"); throw std::runtime_error("Server: Failed to create param context."); }
        if (EVP_PKEY_paramgen_init(pctx_params.get()) <= 0) { printOpenSSLError("EVP_PKEY_paramgen_init"); throw std::runtime_error("Server: Failed to init paramgen."); }
        if (EVP_PKEY_CTX_set_dh_paramgen_prime_len(pctx_params.get(), DH_PRIME_BITS) <= 0) { printOpenSSLError("EVP_PKEY_CTX_set_dh_paramgen_prime_len"); throw std::runtime_error("Server: Failed to set prime len."); }
        if (EVP_PKEY_CTX_set_dh_paramgen_generator(pctx_params.get(), DH_GENERATOR) <= 0) { printOpenSSLError("EVP_PKEY_CTX_set_dh_paramgen_generator"); throw std::runtime_error("Server: Failed to set generator."); }

        EVP_PKEY* dh_params_raw = nullptr;
        if (EVP_PKEY_paramgen(pctx_params.get(), &dh_params_raw) <= 0) { printOpenSSLError("EVP_PKEY_paramgen"); throw std::runtime_error("Server: Failed to generate DH params."); }
        std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> dh_params(dh_params_raw);

        // 2. Generate server's DH key pair using the generated parameters
        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> pctx_key(EVP_PKEY_CTX_new(dh_params.get(), NULL));
        if (!pctx_key) { printOpenSSLError("EVP_PKEY_CTX_new (key)"); throw std::runtime_error("Server: Failed to create key context."); }
        if (EVP_PKEY_keygen_init(pctx_key.get()) <= 0) { printOpenSSLError("EVP_PKEY_keygen_init"); throw std::runtime_error("Server: Failed to init keygen."); }

        EVP_PKEY* server_pkey_raw = nullptr;
        if (EVP_PKEY_keygen(pctx_key.get(), &server_pkey_raw) <= 0) { printOpenSSLError("EVP_PKEY_keygen"); throw std::runtime_error("Server: Failed to generate server key."); }
        std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> server_pkey(server_pkey_raw);

        // 3. Serialize and send DH parameters and server's public key to client
        std::vector<unsigned char> dh_params_der;
        int len = i2d_PublicKey(dh_params.get(), NULL); // Get length
        dh_params_der.resize(len);
        unsigned char* p = dh_params_der.data();
        i2d_PublicKey(dh_params.get(), &p); // Serialize

        std::vector<unsigned char> server_pub_key_der;
        len = i2d_PublicKey(server_pkey.get(), NULL);
        server_pub_key_der.resize(len);
        p = server_pub_key_der.data();
        i2d_PublicKey(server_pkey.get(), &p);

        send_data(client_sock_fd, dh_params_der);
        send_data(client_sock_fd, server_pub_key_der);
        std::cout << "Server: Sent DH parameters and public key.\n";

        // 4. Receive client's public key
        std::vector<unsigned char> client_pub_key_der = recv_data(client_sock_fd);
        const unsigned char* pp = client_pub_key_der.data();
        std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> client_pub_pkey(d2i_PublicKey(EVP_PKEY_DH, NULL, &pp, client_pub_key_der.size()));
        if (!client_pub_pkey) { printOpenSSLError("d2i_PublicKey (client)"); throw std::runtime_error("Server: Failed to decode client public key."); }
        std::cout << "Server: Received client public key.\n";

        // 5. Compute shared secret
        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> derive_ctx(EVP_PKEY_CTX_new(server_pkey.get(), NULL));
        if (!derive_ctx) { printOpenSSLError("EVP_PKEY_CTX_new (derive)"); throw std::runtime_error("Server: Failed to create derive context."); }
        if (EVP_PKEY_derive_init(derive_ctx.get()) <= 0) { printOpenSSLError("EVP_PKEY_derive_init"); throw std::runtime_error("Server: Failed to init derive."); }
        if (EVP_PKEY_derive_set_peer(derive_ctx.get(), client_pub_pkey.get()) <= 0) { printOpenSSLError("EVP_PKEY_derive_set_peer"); throw std::runtime_error("Server: Failed to set peer key."); }

        size_t shared_secret_len;
        if (EVP_PKEY_derive(derive_ctx.get(), NULL, &shared_secret_len) <= 0) { printOpenSSLError("EVP_PKEY_derive (len)"); throw std::runtime_error("Server: Failed to get shared secret length."); }
        std::vector<unsigned char> shared_secret(shared_secret_len);
        if (EVP_PKEY_derive(derive_ctx.get(), shared_secret.data(), &shared_secret_len) <= 0) { printOpenSSLError("EVP_PKEY_derive (data)"); throw std::runtime_error("Server: Failed to derive shared secret."); }
        std::cout << "Server: Derived shared secret.\n";

        deriveAesKey(shared_secret);
        is_initialized_ = true;
        std::cout << "Server: AES key derived. Secure channel established.\n";
    }

    /**
     * @brief Performs Diffie-Hellman key exchange as a client.
     * @param server_sock_fd The socket connected to the server.
     * @throws std::runtime_error if key exchange fails.
     */
    void performKeyExchangeClient(int server_sock_fd) {
        std::cout << "Client: Starting DH key exchange...\n";

        // 1. Receive DH parameters and server's public key
        std::vector<unsigned char> dh_params_der = recv_data(server_sock_fd);
        const unsigned char* pp_params = dh_params_der.data();
        std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> dh_params(d2i_PublicKey(EVP_PKEY_DH, NULL, &pp_params, dh_params_der.size()));
        if (!dh_params) { printOpenSSLError("d2i_PublicKey (params)"); throw std::runtime_error("Client: Failed to decode DH parameters."); }

        std::vector<unsigned char> server_pub_key_der = recv_data(server_sock_fd);
        const unsigned char* pp_server_pub = server_pub_key_der.data();
        std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> server_pub_pkey(d2i_PublicKey(EVP_PKEY_DH, NULL, &pp_server_pub, server_pub_key_der.size()));
        if (!server_pub_pkey) { printOpenSSLError("d2i_PublicKey (server)"); throw std::runtime_error("Client: Failed to decode server public key."); }
        std::cout << "Client: Received DH parameters and server public key.\n";

        // 2. Generate client's DH key pair using the received parameters
        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> pctx_key(EVP_PKEY_CTX_new(dh_params.get(), NULL));
        if (!pctx_key) { printOpenSSLError("EVP_PKEY_CTX_new (key)"); throw std::runtime_error("Client: Failed to create key context."); }
        if (EVP_PKEY_keygen_init(pctx_key.get()) <= 0) { printOpenSSLError("EVP_PKEY_keygen_init"); throw std::runtime_error("Client: Failed to init keygen."); }

        EVP_PKEY* client_pkey_raw = nullptr;
        if (EVP_PKEY_keygen(pctx_key.get(), &client_pkey_raw) <= 0) { printOpenSSLError("EVP_PKEY_keygen"); throw std::runtime_error("Client: Failed to generate client key."); }
        std::unique_ptr<EVP_PKEY, EVPPKeyDeleter> client_pkey(client_pkey_raw);

        // 3. Serialize and send client's public key to server
        std::vector<unsigned char> client_pub_key_der;
        int len = i2d_PublicKey(client_pkey.get(), NULL);
        client_pub_key_der.resize(len);
        unsigned char* p = client_pub_key_der.data();
        i2d_PublicKey(client_pkey.get(), &p);

        send_data(server_sock_fd, client_pub_key_der);
        std::cout << "Client: Sent client public key.\n";

        // 4. Compute shared secret
        std::unique_ptr<EVP_PKEY_CTX, EVPPKeyDeleter> derive_ctx(EVP_PKEY_CTX_new(client_pkey.get(), NULL));
        if (!derive_ctx) { printOpenSSLError("EVP_PKEY_CTX_new (derive)"); throw std::runtime_error("Client: Failed to create derive context."); }
        if (EVP_PKEY_derive_init(derive_ctx.get()) <= 0) { printOpenSSLError("EVP_PKEY_derive_init"); throw std::runtime_error("Client: Failed to init derive."); }
        if (EVP_PKEY_derive_set_peer(derive_ctx.get(), server_pub_pkey.get()) <= 0) { printOpenSSLError("EVP_PKEY_derive_set_peer"); throw std::runtime_error("Client: Failed to set peer key."); }

        size_t shared_secret_len;
        if (EVP_PKEY_derive(derive_ctx.get(), NULL, &shared_secret_len) <= 0) { printOpenSSLError("EVP_PKEY_derive (len)"); throw std::runtime_error("Client: Failed to get shared secret length."); }
        std::vector<unsigned char> shared_secret(shared_secret_len);
        if (EVP_PKEY_derive(derive_ctx.get(), shared_secret.data(), &shared_secret_len) <= 0) { printOpenSSLError("EVP_PKEY_derive (data)"); throw std::runtime_error("Client: Failed to derive shared secret."); }
        std::cout << "Client: Derived shared secret.\n";

        deriveAesKey(shared_secret);
        is_initialized_ = true;
        std::cout << "Client: AES key derived. Secure channel established.\n";
    }

    /**
     * @brief Encrypts a plaintext message using AES-256-CBC.
     *        Generates a random IV for each encryption.
     * @param plaintext The message to encrypt.
     * @return A vector containing the IV followed by the ciphertext.
     * @throws std::runtime_error if not initialized or encryption fails.
     */
    std::vector<unsigned char> encryptMessage(const std::string& plaintext) {
        if (!is_initialized_) {
            throw std::runtime_error("SecureMessenger not initialized. Perform key exchange first.");
        }

        std::vector<unsigned char> iv = generateRandomBytes(AES_BLOCK_SIZE_BYTES);
        std::unique_ptr<EVP_CIPHER_CTX, EVPCipherCtxDeleter> ctx(EVP_CIPHER_CTX_new());
        if (!ctx) { printOpenSSLError("EVP_CIPHER_CTX_new (encrypt)"); throw std::runtime_error("Failed to create encryption context."); }

        if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_cbc(), NULL, aes_key_.data(), iv.data()) != 1) {
            printOpenSSLError("EVP_EncryptInit_ex"); throw std::runtime_error("Failed to initialize encryption.");
        }

        std::vector<unsigned char> ciphertext(plaintext.length() + AES_BLOCK_SIZE_BYTES); // Max possible size
        int len = 0;
        int ciphertext_len = 0;

        if (EVP_EncryptUpdate(ctx.get(), ciphertext.data(), &len, reinterpret_cast<const unsigned char*>(plaintext.data()), plaintext.length()) != 1) {
            printOpenSSLError("EVP_EncryptUpdate"); throw std::runtime_error("Failed to update encryption.");
        }
        ciphertext_len = len;

        if (EVP_EncryptFinal_ex(ctx.get(), ciphertext.data() + len, &len) != 1) {
            printOpenSSLError("EVP_EncryptFinal_ex"); throw std::runtime_error("Failed to finalize encryption.");
        }
        ciphertext_len += len;
        ciphertext.resize(ciphertext_len);

        // Prepend IV to ciphertext
        std::vector<unsigned char> encrypted_data;
        encrypted_data.insert(encrypted_data.end(), iv.begin(), iv.end());
        encrypted_data.insert(encrypted_data.end(), ciphertext.begin(), ciphertext.end());

        return encrypted_data;
    }

    /**
     * @brief Decrypts an encrypted message (IV + ciphertext) using AES-256-CBC.
     * @param encrypted_data A vector containing the IV followed by the ciphertext.
     * @return The decrypted plaintext message.
     * @throws std::runtime_error if not initialized or decryption fails.
     */
    std::string decryptMessage(const std::vector<unsigned char>& encrypted_data) {
        if (!is_initialized_) {
            throw std::runtime_error("SecureMessenger not initialized. Perform key exchange first.");
        }
        if (encrypted_data.size() < AES_BLOCK_SIZE_BYTES) {
            throw std::runtime_error("Received encrypted data too short (missing IV).");
        }

        std::vector<unsigned char> iv(encrypted_data.begin(), encrypted_data.begin() + AES_BLOCK_SIZE_BYTES);
        std::vector<unsigned char> ciphertext(encrypted_data.begin() + AES_BLOCK_SIZE_BYTES, encrypted_data.end());

        std::unique_ptr<EVP_CIPHER_CTX, EVPCipherCtxDeleter> ctx(EVP_CIPHER_CTX_new());
        if (!ctx) { printOpenSSLError("EVP_CIPHER_CTX_new (decrypt)"); throw std::runtime_error("Failed to create decryption context."); }

        if (EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_cbc(), NULL, aes_key_.data(), iv.data()) != 1) {
            printOpenSSLError("EVP_DecryptInit_ex"); throw std::runtime_error("Failed to initialize decryption.");
        }

        std::vector<unsigned char> plaintext(ciphertext.size()); // Max possible size
        int len = 0;
        int plaintext_len = 0;

        if (EVP_DecryptUpdate(ctx.get(), plaintext.data(), &len, ciphertext.data(), ciphertext.size()) != 1) {
            printOpenSSLError("EVP_DecryptUpdate"); throw std::runtime_error("Failed to update decryption.");
        }
        plaintext_len = len;

        if (EVP_DecryptFinal_ex(ctx.get(), plaintext.data() + len, &len) != 1) {
            printOpenSSLError("EVP_DecryptFinal_ex"); throw std::runtime_error("Failed to finalize decryption (likely bad key/IV or corrupted data).");
        }
        plaintext_len += len;
        plaintext.resize(plaintext_len);

        return std::string(plaintext.begin(), plaintext.end());
    }

private:
    std::vector<unsigned char> aes_key_;
    bool is_initialized_;

    /**
     * @brief Derives the AES key from the shared secret using SHA256.
     * @param shared_secret The shared secret from Diffie-Hellman.
     * @throws std::runtime_error if key derivation fails.
     */
    void deriveAesKey(const std::vector<unsigned char>& shared_secret) {
        unsigned char hash[SHA256_DIGEST_LENGTH];
        SHA256(shared_secret.data(), shared_secret.size(), hash);
        std::copy(hash, hash + AES_KEY_SIZE_BYTES, aes_key_.begin());
    }
};

// --- Main Server Function ---
int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Secure TCP Messenger Server ---\n\n";

    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <port>\n";
        return 1;
    }

    int port = std::stoi(argv[1]);
    int listen_sock_fd = -1, client_sock_fd = -1;

    try {
        // 1. Create socket
        listen_sock_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (listen_sock_fd == -1) {
            throw std::runtime_error("Failed to create socket: " + std::string(strerror(errno)));
        }

        // Allow reuse of address
        int opt = 1;
        if (setsockopt(listen_sock_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
            throw std::runtime_error("Failed to set socket options: " + std::string(strerror(errno)));
        }

        // 2. Bind socket
        sockaddr_in server_addr{};
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY; // Listen on all interfaces
        server_addr.sin_port = htons(port);

        if (bind(listen_sock_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) == -1) {
            throw std::runtime_error("Failed to bind socket: " + std::string(strerror(errno)));
        }

        // 3. Listen for connections
        if (listen(listen_sock_fd, 5) == -1) { // Max 5 pending connections
            throw std::runtime_error("Failed to listen on socket: " + std::string(strerror(errno)));
        }
        std::cout << "Server listening on port " << port << "...\n";

        // 4. Accept client connection
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        client_sock_fd = accept(listen_sock_fd, (struct sockaddr*)&client_addr, &client_len);
        if (client_sock_fd == -1) {
            throw std::runtime_error("Failed to accept client connection: " + std::string(strerror(errno)));
        }
        std::cout << "Client connected from " << inet_ntoa(client_addr.sin_addr) << ":" << ntohs(client_addr.sin_port) << "\n";

        // 5. Perform secure key exchange
        SecureMessenger messenger;
        messenger.performKeyExchangeServer(client_sock_fd);

        // 6. Secure communication loop
        std::string message_to_send;
        while (true) {
            // Receive message from client
            try {
                std::vector<unsigned char> encrypted_data = recv_data(client_sock_fd);
                if (encrypted_data.empty()) {
                    std::cout << "Client disconnected.\n";
                    break;
                }
                std::string decrypted_message = messenger.decryptMessage(encrypted_data);
                std::cout << "Received (decrypted): " << decrypted_message << "\n";
            } catch (const std::runtime_error& e) {
                std::cerr << "Error receiving/decrypting message: " << e.what() << "\n";
                break;
            }

            // Send message to client
            std::cout << "Enter message to send (or 'quit' to exit): ";
            std::getline(std::cin >> std::ws, message_to_send); // Use std::ws to consume newline
            if (message_to_send == "quit") {
                break;
            }
            std::vector<unsigned char> encrypted_data = messenger.encryptMessage(message_to_send);
            send_data(client_sock_fd, encrypted_data);
        }

    } catch (const std::exception& e) {
        std::cerr << "Server Error: " << e.what() << "\n";
    }

    // Cleanup
    if (client_sock_fd != -1) close(client_sock_fd);
    if (listen_sock_fd != -1) close(listen_sock_fd);
    std::cout << "\n--- Server Shut Down ---\n";
    return 0;
}