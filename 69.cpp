#include <iostream>  // For input/output operations (std::cout, std::cin, std::cerr)
#include <string>    // For std::string
#include <vector>    // Not directly used but common
#include <thread>    // For std::thread for concurrent receive operations
#include <mutex>     // For std::mutex to protect console output
#include <stdexcept> // For std::runtime_error
#include <atomic>    // For std::atomic<bool> to safely signal thread termination

// Platform-specific includes for socket programming
#ifdef _WIN32
    #include <winsock2.h>   // Core Winsock functions
    #include <ws2tcpip.h>   // For InetPton (modern IP address conversion)
    #pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib on Windows
#else
    #include <sys/socket.h> // Core POSIX socket functions
    #include <netinet/in.h> // For sockaddr_in structure
    #include <arpa/inet.h>  // For inet_pton (IP address conversion)
    #include <unistd.h>     // For close()
    #include <cstring>      // For memset, strerror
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

/**
 * @brief ChatPeer class encapsulates the logic for a single chat participant.
 *        It can operate as either a server (listener) or a client (connector).
 */
class ChatPeer {
public:
    /**
     * @brief Constructor: Initializes platform-specific socket library (Winsock on Windows).
     * @throws std::runtime_error if socket initialization fails.
     */
    ChatPeer() : peer_socket_(INVALID_SOCKET), running_(false) {
        #ifdef _WIN32
            WSADATA wsa_data;
            int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
            if (result != 0) {
                throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
            }
        #endif
    }

    /**
     * @brief Destructor: Stops the chat, closes the socket, and cleans up socket library.
     */
    ~ChatPeer() {
        stop(); // Ensure the connection is closed and receive thread is joined
        #ifdef _WIN32
            WSACleanup(); // Clean up Winsock on Windows
        #endif
    }

    /**
     * @brief Starts the peer in server mode, binding to a port and listening for connections.
     * @param port The port number to listen on.
     * @throws std::runtime_error if any socket operation fails.
     */
    void start_server(int port) {
        std::lock_guard<std::mutex> lock(cout_mutex); // Protect console output
        std::cout << "Starting chat server on port " << port << "..." << std::endl;

        // 1. Create a TCP socket
        peer_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (peer_socket_ == INVALID_SOCKET) {
            throw std::runtime_error("Socket creation failed: " + get_last_error_string());
        }

        // 2. Bind the socket to an IP address and port
        sockaddr_in server_addr;
        memset(&server_addr, 0, sizeof(server_addr)); // Zero out the structure
        server_addr.sin_family = AF_INET;             // IPv4 address family
        server_addr.sin_addr.s_addr = INADDR_ANY;     // Listen on all available network interfaces
        server_addr.sin_port = htons(port);           // Convert port to network byte order

        if (bind(peer_socket_, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
            close_socket(peer_socket_);
            throw std::runtime_error("Bind failed: " + get_last_error_string());
        }

        // 3. Start listening for incoming connections
        if (listen(peer_socket_, SOMAXCONN) == SOCKET_ERROR) { // SOMAXCONN is the maximum pending connections
            close_socket(peer_socket_);
            throw std::runtime_error("Listen failed: " + get_last_error_string());
        }

        std::cout << "Waiting for a client to connect..." << std::endl;
        // 4. Accept a new connection
        SOCKET client_socket = accept(peer_socket_, nullptr, nullptr); // nullptr for client address info
        if (client_socket == INVALID_SOCKET) {
            close_socket(peer_socket_);
            throw std::runtime_error("Accept failed: " + get_last_error_string());
        }

        // Close the listening socket as we only need one connection for P2P
        close_socket(peer_socket_);
        peer_socket_ = client_socket; // Use the newly accepted client socket for communication
        std::cout << "Client connected!" << std::endl;
        running_ = true; // Mark peer as running
    }

    /**
     * @brief Starts the peer in client mode, connecting to a remote server.
     * @param ip The IP address of the remote peer.
     * @param port The port number of the remote peer.
     * @throws std::runtime_error if any socket operation fails.
     */
    void connect_to_peer(const std::string& ip, int port) {
        std::lock_guard<std::mutex> lock(cout_mutex); // Protect console output
        std::cout << "Connecting to peer at " << ip << ":" << port << "..." << std::endl;

        // 1. Create a TCP socket
        peer_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (peer_socket_ == INVALID_SOCKET) {
            throw std::runtime_error("Socket creation failed: " + get_last_error_string());
        }

        // 2. Prepare the server address structure
        sockaddr_in server_addr;
        memset(&server_addr, 0, sizeof(server_addr)); // Zero out the structure
        server_addr.sin_family = AF_INET;             // IPv4 address family
        server_addr.sin_port = htons(port);           // Convert port to network byte order

        // Convert IP address string to binary form
        #ifdef _WIN32
            if (InetPton(AF_INET, ip.c_str(), &server_addr.sin_addr) != 1) {
                close_socket(peer_socket_);
                throw std::runtime_error("Invalid IP address: " + ip);
            }
        #else
            if (inet_pton(AF_INET, ip.c_str(), &server_addr.sin_addr) <= 0) {
                close_socket(peer_socket_);
                throw std::runtime_error("Invalid IP address: " + ip);
            }
        #endif

        // 3. Connect to the remote peer
        if (connect(peer_socket_, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
            close_socket(peer_socket_);
            throw std::runtime_error("Connect failed: " + get_last_error_string());
        }

        std::cout << "Connected to peer!" << std::endl;
        running_ = true; // Mark peer as running
    }

    /**
     * @brief Starts a separate thread to continuously receive messages from the connected peer.
     * @throws std::runtime_error if the peer is not connected.
     */
    void start_receive_thread() {
        if (!running_) {
            throw std::runtime_error("Peer is not connected. Cannot start receive thread.");
        }
        receive_thread_ = std::thread(&ChatPeer::receive_messages, this);
    }

    /**
     * @brief Sends a message to the connected peer.
     * @param message The string message to send.
     */
    void send_message(const std::string& message) {
        if (!running_) {
            std::lock_guard<std::mutex> lock(cout_mutex);
            std::cerr << "Error: Not connected to send message." << std::endl;
            return;
        }
        // Append a newline character to delimit messages
        std::string msg_to_send = message + "\n";
        int bytes_sent = send(peer_socket_, msg_to_send.c_str(), msg_to_send.length(), 0);
        if (bytes_sent == SOCKET_ERROR) {
            std::lock_guard<std::mutex> lock(cout_mutex);
            std::cerr << "Send failed: " << get_last_error_string() << std::endl;
            stop(); // Stop the peer if sending fails
        }
    }

    /**
     * @brief Checks if the chat peer is currently running and connected.
     * @return true if running, false otherwise.
     */
    bool is_running() const {
        return running_.load(); // Atomically load the running_ state
    }

    /**
     * @brief Stops the chat peer, closes the socket, and joins the receive thread.
     */
    void stop() {
        // Atomically set running_ to false and check its previous value.
        // This ensures cleanup happens only once.
        if (running_.exchange(false)) {
            std::lock_guard<std::mutex> lock(cout_mutex);
            std::cout << "Shutting down connection..." << std::endl;
            if (peer_socket_ != INVALID_SOCKET) {
                // How to close socket depends on OS
                close_socket(peer_socket_);
                peer_socket_ = INVALID_SOCKET;
            }
            // Wait for the receive thread to finish its execution
            if (receive_thread_.joinable()) {
                receive_thread_.join();
            }
            std::cout << "Connection closed." << std::endl;
        }
    }

private:
    SOCKET peer_socket_;          // The socket used for communication
    std::thread receive_thread_;  // Thread for receiving messages
    std::atomic<bool> running_;   // Atomic flag to control the receive thread loop

    /**
     * @brief The function executed by the receive thread.
     *        Continuously listens for incoming messages and prints them.
     */
    void receive_messages() {
        char buffer[BUFFER_SIZE];
        std::string incoming_data_buffer; // Buffer to handle partial messages (e.g., if a message is split across multiple recv calls)

        while (running_.load()) { // Loop as long as the peer is running
            memset(buffer, 0, BUFFER_SIZE); // Clear the buffer
            int bytes_received = recv(peer_socket_, buffer, BUFFER_SIZE - 1, 0);

            if (bytes_received > 0) {
                incoming_data_buffer.append(buffer, bytes_received); // Append received data to buffer
                size_t newline_pos;
                // Process messages delimited by newline
                while ((newline_pos = incoming_data_buffer.find('\n')) != std::string::npos) {
                    std::string message = incoming_data_buffer.substr(0, newline_pos);
                    incoming_data_buffer.erase(0, newline_pos + 1); // Remove processed message from buffer
                    
                    std::lock_guard<std::mutex> lock(cout_mutex); // Protect console output
                    std::cout << "\n[Peer]: " << message << std::endl;
                    std::cout << "You: " << std::flush; // Re-prompt user input after printing peer's message
                }
            } else if (bytes_received == 0) {
                // Peer gracefully disconnected
                std::lock_guard<std::mutex> lock(cout_mutex);
                std::cout << "\nPeer disconnected." << std::endl;
                running_ = false; // Stop the chat
            } else {
                // An error occurred during recv
                #ifdef _WIN32
                    int error_code = WSAGetLastError();
                    // Ignore benign errors like WSAEINTR (interrupted system call) or WSAECONNRESET (connection reset)
                    if (error_code != WSAEINTR && error_code != WSAECONNRESET) {
                        std::lock_guard<std::mutex> lock(cout_mutex);
                        std::cerr << "\nReceive failed: " << error_code << std::endl;
                    }
                #else
                    // Ignore benign errors like EINTR (interrupted system call) or ECONNRESET (connection reset)
                    if (errno != EINTR && errno != ECONNRESET) {
                        std::lock_guard<std::mutex> lock(cout_mutex);
                        std::cerr << "\nReceive failed: " << strerror(errno) << std::endl;
                    }
                #endif
                running_ = false; // Stop the chat on error
            }
        }
    }

    /**
     * @brief Platform-specific function to close a socket.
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
     * @brief Platform-specific function to get the last socket error as a string.
     * @return A string representation of the last socket error.
     */
    std::string get_last_error_string() {
        #ifdef _WIN32
            return std::to_string(WSAGetLastError());
        #else
            return std::string(strerror(errno));
        #endif
    }
};

int main() {
    std::cout << "--- SiemensGPT Peer-to-Peer Chat System ---\n\n";

    ChatPeer peer;
    std::string mode_choice;
    int port;
    std::string ip_address;

    // Prompt user to choose server or client mode
    while (true) {
        std::cout << "Choose mode (server/client): ";
        std::getline(std::cin, mode_choice);
        if (mode_choice == "server" || mode_choice == "client") {
            break;
        }
        std::cout << "Invalid choice. Please type 'server' or 'client'." << std::endl;
    }

    // Prompt for port number
    std::cout << "Enter port number: ";
    std::string port_str;
    std::getline(std::cin, port_str);
    try {
        port = std::stoi(port_str);
    } catch (const std::exception& e) {
        std::cerr << "Invalid port number. Exiting." << std::endl;
        return 1;
    }

    try {
        if (mode_choice == "server") {
            peer.start_server(port);
        } else { // client mode
            std::cout << "Enter peer IP address (e.g., 127.0.0.1 for localhost): ";
            std::getline(std::cin, ip_address);
            peer.connect_to_peer(ip_address, port);
        }

        // Start the thread for receiving messages
        peer.start_receive_thread();

        std::cout << "\nChat started! Type 'exit' to quit.\n";
        std::string user_message;
        
        // Main loop for sending messages
        while (peer.is_running()) {
            std::cout << "You: " << std::flush; // Prompt for user input, flush to ensure it appears immediately
            std::getline(std::cin, user_message);

            if (user_message == "exit") {
                break; // User wants to quit
            }
            
            // Only send if the peer is still connected (might have disconnected while user was typing)
            if (peer.is_running()) {
                peer.send_message(user_message);
            }
        }

    } catch (const std::runtime_error& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "An unexpected error occurred: " << e.what() << std::endl;
        return 1;
    }

    peer.stop(); // Ensure proper cleanup of resources
    std::cout << "Chat session ended." << std::endl;
    return 0;
}