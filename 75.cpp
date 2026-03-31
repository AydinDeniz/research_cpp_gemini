#include <iostream>  // For std::cout, std::cerr, std::cin, std::getline
#include <string>    // For std::string, std::to_string
#include <vector>    // For std::vector
#include <thread>    // For std::thread, std::this_thread::sleep_for
#include <mutex>     // For std::mutex, std::lock_guard
#include <atomic>    // For std::atomic<bool>
#include <stdexcept> // For std::runtime_error
#include <algorithm> // For std::remove_if
#include <sstream>   // For std::stringstream (used for message formatting)
#include <cstring>   // For memset

// Platform-specific includes for socket programming
#ifdef _WIN32
    #include <winsock2.h>   // Core Winsock functions
    #include <ws2tcpip.h>   // For InetPton (modern IP address conversion)
    #pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib on Windows
#else
    #include <sys/socket.h> // Core POSIX socket functions
    #include <netinet/in.h> // For sockaddr_in structure
    #include <arpa/inet.  h>  // For inet_pton (IP address conversion)
    #include <unistd.h>     // For close()
    #include <cerrno>       // For errno
#endif

// Define SOCKET_ERROR and INVALID_SOCKET for POSIX for consistent error checking
#ifndef _WIN32
    #define SOCKET_ERROR (-1)
    #define INVALID_SOCKET (-1)
    typedef int SOCKET; // Define SOCKET type for POSIX
#endif

const int BUFFER_SIZE = 1024; // Buffer size for receiving messages
std::mutex cout_mutex; // Mutex to ensure thread-safe output to the console

// --- Platform-specific helper functions ---
/**
 * @brief Closes a socket in a platform-agnostic way.
 * @param sock The socket to close.
 */
void close_socket(SOCKET sock) {
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

/**
 * @brief Retrieves the last socket error as a string in a platform-agnostic way.
 * @return A string representation of the last socket error.
 */
std::string get_last_error_string() {
#ifdef _WIN32
    return std::to_string(WSAGetLastError());
#else
    return std::string(strerror(errno));
#endif
}

// --- Client Connection Structure ---
/**
 * @brief Represents a single client connection to the server.
 *        Manages the client's socket, address, and dedicated handler thread.
 */
struct ClientConnection {
    SOCKET client_socket;
    std::string client_ip;
    int client_port;
    std::thread handler_thread; // Thread dedicated to handling this client
    std::atomic<bool> active;   // Flag to indicate if the client is still connected

    // Constructor to initialize members
    ClientConnection(SOCKET sock, const std::string& ip, int port)
        : client_socket(sock), client_ip(ip), client_port(port), active(true) {}

    // Move constructor for std::thread (std::thread is not copyable)
    ClientConnection(ClientConnection&& other) noexcept
        : client_socket(other.client_socket),
          client_ip(std::move(other.client_ip)),
          client_port(other.client_port),
          handler_thread(std::move(other.handler_thread)),
          active(other.active.load()) {
        other.client_socket = INVALID_SOCKET; // Invalidate other's socket
    }

    // Move assignment operator
    ClientConnection& operator=(ClientConnection&& other) noexcept {
        if (this != &other) {
            // Clean up current resources if any
            if (handler_thread.joinable()) {
                handler_thread.join();
            }
            if (client_socket != INVALID_SOCKET) {
                close_socket(client_socket);
            }

            client_socket = other.client_socket;
            client_ip = std::move(other.client_ip);
            client_port = other.client_port;
            handler_thread = std::move(other.handler_thread);
            active = other.active.load();

            other.client_socket = INVALID_SOCKET;
        }
        return *this;
    }

    // Destructor: Ensure the thread is joined if it's joinable and socket is closed
    ~ClientConnection() {
        if (handler_thread.joinable()) {
            handler_thread.join();
        }
        if (client_socket != INVALID_SOCKET) {
            close_socket(client_socket);
        }
    }

    // Delete copy constructor and copy assignment operator to prevent accidental copies
    ClientConnection(const ClientConnection&) = delete;
    ClientConnection& operator=(const ClientConnection&) = delete;
};

/**
 * @brief TcpBroadcastServer class manages a multithreaded TCP server
 *        that accepts multiple client connections and broadcasts messages
 *        received from one client to all other connected clients.
 */
class TcpBroadcastServer {
public:
    /**
     * @brief Constructor: Initializes platform-specific socket library (Winsock on Windows).
     * @throws std::runtime_error if socket initialization fails.
     */
    TcpBroadcastServer() : listen_socket_(INVALID_SOCKET), running_(false) {
#ifdef _WIN32
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
    }

    /**
     * @brief Destructor: Stops the server and cleans up socket library.
     */
    ~TcpBroadcastServer() {
        stop(); // Ensure server is stopped and resources are cleaned up
#ifdef _WIN32
        WSACleanup(); // Clean up Winsock on Windows
#endif
    }

    /**
     * @brief Starts the server, binding to a port and listening for connections.
     * @param port The port number to listen on.
     * @throws std::runtime_error if any socket operation fails.
     */
    void start(int port) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Starting TCP broadcast server on port " << port << "..." << std::endl;

        // 1. Create a TCP socket
        listen_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_socket_ == INVALID_SOCKET) {
            throw std::runtime_error("Socket creation failed: " + get_last_error_string());
        }

        // Optional: Set SO_REUSEADDR to allow binding to the same port quickly after restart
        int opt = 1;
        if (setsockopt(listen_socket_, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt)) == SOCKET_ERROR) {
            std::cerr << "Warning: Failed to set SO_REUSEADDR: " << get_last_error_string() << std::endl;
        }

        // 2. Bind the socket to an IP address and port
        sockaddr_in server_addr;
        memset(&server_addr, 0, sizeof(server_addr));
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY; // Listen on all available network interfaces
        server_addr.sin_port = htons(port);

        if (bind(listen_socket_, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Bind failed: " + get_last_error_string());
        }

        // 3. Start listening for incoming connections
        if (listen(listen_socket_, SOMAXCONN) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Listen failed: " + get_last_error_string());
        }

        std::cout << "Server listening for incoming connections." << std::endl;
        running_ = true;

        // Start a separate thread to periodically clean up disconnected client threads
        cleanup_thread_ = std::thread(&TcpBroadcastServer::cleanup_clients_loop, this);

        // Main server loop: accept new clients
        while (running_.load()) {
            sockaddr_in client_addr;
            socklen_t client_addr_len = sizeof(client_addr);
            SOCKET client_socket = accept(listen_socket_, (sockaddr*)&client_addr, &client_addr_len);

            if (client_socket == INVALID_SOCKET) {
                // Check if the server is intentionally shutting down
                if (!running_.load()) {
                    break; // Server is stopping, exit accept loop
                }
#ifdef _WIN32
                if (WSAGetLastError() == WSAEINTR) { // Interrupted system call, likely by closesocket in stop()
                    break;
                }
#else
                if (errno == EINTR) { // Interrupted system call, likely by close() in stop()
                    break;
                }
#endif
                std::lock_guard<std::mutex> clog_lock(cout_mutex);
                std::cerr << "Accept failed: " << get_last_error_string() << std::endl;
                continue;
            }

            // Get client IP and port
            char ip_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &(client_addr.sin_addr), ip_str, INET_ADDRSTRLEN);
            std::string client_ip = ip_str;
            int client_port = ntohs(client_addr.sin_port);

            // Add new client to the vector and start its handler thread
            std::lock_guard<std::mutex> clients_lock(clients_mutex_);
            clients_.emplace_back(client_socket, client_ip, client_port);
            ClientConnection& new_client = clients_.back(); // Get reference to the newly added client

            std::lock_guard<std::mutex> clog_lock(cout_mutex);
            std::cout << "New client connected: " << new_client.client_ip << ":" << new_client.client_port << std::endl;

            // Start a new thread to handle communication with this client
            new_client.handler_thread = std::thread(&TcpBroadcastServer::handle_client, this, std::ref(new_client));
        }
    }

    /**
     * @brief Stops the server, closes all sockets, and joins all threads.
     */
    void stop() {
        if (!running_.exchange(false)) { // Atomically set running_ to false and check its previous value
            return; // Already stopped
        }

        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Shutting down server..." << std::endl;

        // Close the listening socket first to unblock accept()
        if (listen_socket_ != INVALID_SOCKET) {
            close_socket(listen_socket_);
            listen_socket_ = INVALID_SOCKET;
        }

        // Signal all client threads to stop and close their sockets
        {
            std::lock_guard<std::mutex> clients_lock(clients_mutex_);
            for (auto& client : clients_) {
                client.active = false; // Signal handler_thread to stop
                if (client.client_socket != INVALID_SOCKET) {
                    // Shutdown sends to ensure recv on client side gets 0 bytes
                    // This can help unblock recv calls in client threads
#ifdef _WIN32
                    shutdown(client.client_socket, SD_SEND);
#else
                    shutdown(client.client_socket, SHUT_WR);
#endif
                    close_socket(client.client_socket); // Explicitly close client socket
                    client.client_socket = INVALID_SOCKET;
                }
            }
        } // Mutex unlocked

        // Join all client handler threads
        {
            std::lock_guard<std::mutex> clients_lock(clients_mutex_);
            for (auto& client : clients_) {
                if (client.handler_thread.joinable()) {
                    client.handler_thread.join();
                }
            }
            clients_.clear(); // Clear the vector after joining all threads
        } // Mutex unlocked

        // Join the cleanup thread
        if (cleanup_thread_.joinable()) {
            cleanup_thread_.join();
        }

        std::cout << "Server stopped." << std::endl;
    }

private:
    SOCKET listen_socket_;
    std::vector<ClientConnection> clients_;
    std::mutex clients_mutex_; // Protects access to 'clients_' vector
    std::atomic<bool> running_;
    std::thread cleanup_thread_; // Thread for cleaning up disconnected clients

    /**
     * @brief Handles communication with a single client in a dedicated thread.
     * @param client A reference to the ClientConnection object for this client.
     */
    void handle_client(ClientConnection& client) {
        std::vector<char> buffer(BUFFER_SIZE);
        std::string incoming_data_buffer; // To handle partial messages

        while (client.active.load() && running_.load()) {
            memset(buffer.data(), 0, BUFFER_SIZE); // Clear buffer
            int bytes_received = recv(client.client_socket, buffer.data(), BUFFER_SIZE - 1, 0);

            if (bytes_received > 0) {
                incoming_data_buffer.append(buffer.data(), bytes_received);
                size_t newline_pos;
                while ((newline_pos = incoming_data_buffer.find('\n')) != std::string::npos) {
                    std::string message = incoming_data_buffer.substr(0, newline_pos);
                    incoming_data_buffer.erase(0, newline_pos + 1); // Remove processed message

                    std::string formatted_message = "[" + client.client_ip + ":" + std::to_string(client.client_port) + "]: " + message + "\n";
                    
                    std::lock_guard<std::mutex> clog_lock(cout_mutex);
                    std::cout << "Received from " << client.client_ip << ":" << client.client_port << ": " << message << std::endl;

                    broadcast_message(formatted_message, client.client_socket);
                }
            } else if (bytes_received == 0) {
                // Client gracefully disconnected
                std::lock_guard<std::mutex> clog_lock(cout_mutex);
                std::cout << "Client disconnected: " << client.client_ip << ":" << client.client_port << std::endl;
                client.active = false; // Mark client as inactive
                break;
            } else {
                // An error occurred during recv
                // Ignore benign errors like WSAEINTR/EINTR (interrupted system call)
                // or WSAECONNRESET/ECONNRESET (connection reset by peer)
                bool is_benign_error = false;
#ifdef _WIN32
                int error_code = WSAGetLastError();
                if (error_code == WSAEINTR || error_code == WSAECONNRESET) {
                    is_benign_error = true;
                }
#else
                if (errno == EINTR || errno == ECONNRESET) {
                    is_benign_error = true;
                }
#endif
                if (!is_benign_error) {
                    std::lock_guard<std::mutex> clog_lock(cout_mutex);
                    std::cerr << "Receive error from " << client.client_ip << ":" << client.client_port << ": " << get_last_error_string() << std::endl;
                }
                client.active = false; // Mark client as inactive
                break;
            }
        }
        // Ensure client socket is closed when thread exits
        if (client.client_socket != INVALID_SOCKET) {
            close_socket(client.client_socket);
            client.client_socket = INVALID_SOCKET;
        }
    }

    /**
     * @brief Broadcasts a message to all active clients except the sender.
     * @param message The message string to broadcast.
     * @param sender_socket The socket of the client who sent the message (to avoid sending back to them).
     */
    void broadcast_message(const std::string& message, SOCKET sender_socket) {
        std::lock_guard<std::mutex> clients_lock(clients_mutex_); // Protect clients_ vector
        for (auto& client : clients_) {
            if (client.active.load() && client.client_socket != sender_socket) {
                int bytes_sent = send(client.client_socket, message.c_str(), message.length(), 0);
                if (bytes_sent == SOCKET_ERROR) {
                    // Log error, but don't stop the server for one client's send failure
                    std::lock_guard<std::mutex> clog_lock(cout_mutex);
                    std::cerr << "Error sending to client " << client.client_ip << ":" << client.client_port << ": " << get_last_error_string() << std::endl;
                    client.active = false; // Mark this client as inactive due to send error
                }
            }
        }
    }

    /**
     * @brief Periodically cleans up disconnected client entries.
     *        This runs in a separate thread.
     */
    void cleanup_clients_loop() {
        while (running_.load()) {
            std::this_thread::sleep_for(std::chrono::seconds(5)); // Check every 5 seconds
            
            std::lock_guard<std::mutex> clients_lock(clients_mutex_);
            // Use erase-remove idiom to remove inactive clients
            clients_.erase(std::remove_if(clients_.begin(), clients_.end(),
                [](ClientConnection& client) {
                    if (!client.active.load()) {
                        // Ensure the thread is joined before removing the ClientConnection object
                        if (client.handler_thread.joinable()) {
                            client.handler_thread.join();
                        }
                        // Socket should already be closed by handle_client or stop()
                        return true; // Mark for removal
                    }
                    return false;
                }),
                clients_.end());
        }
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Multithreaded TCP Broadcast Server ---\n\n";

    TcpBroadcastServer server;
    int port;
    std::string port_str;

    // Prompt for port number
    std::cout << "Enter port number to listen on: ";
    std::getline(std::cin, port_str);
    try {
        port = std::stoi(port_str);
        if (port <= 1024 || port > 65535) {
            std::cerr << "Warning: Port numbers below 1024 often require elevated privileges. Recommended range 1025-65535." << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "Invalid port number. Exiting. Error: " << e.what() << std::endl;
        return 1;
    }

    try {
        // Start the server in a separate thread to allow main thread to process commands
        std::thread server_thread([&]() {
            try {
                server.start(port);
            } catch (const std::runtime_error& e) {
                std::lock_guard<std::mutex> lock(cout_mutex);
                std::cerr << "Server runtime error: " << e.what() << std::endl;
            }
        });

        std::cout << "\nServer is running. Type 'exit' to shut down.\n";
        std::string command;
        while (std::getline(std::cin, command)) {
            if (command == "exit") {
                break;
            }
            std::lock_guard<std::mutex> lock(cout_mutex);
            std::cout << "Unknown command: '" << command << "'. Type 'exit' to shut down." << std::endl;
            std::cout << "> " << std::flush; // Reprompt
        }

        server.stop(); // Signal server to stop
        if (server_thread.joinable()) {
            server_thread.join(); // Wait for server thread to finish
        }

    } catch (const std::runtime_error& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "An unexpected error occurred: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}