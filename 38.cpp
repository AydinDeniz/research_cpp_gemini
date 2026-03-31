#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string
#include <vector>       // For std::vector (to store client sockets)
#include <cstring>      // For memset
#include <thread>       // For std::thread (to handle multiple clients concurrently)
#include <mutex>        // For std::mutex (to protect shared resources)
#include <algorithm>    // For std::remove (to remove client sockets from vector)
#include <limits>       // For std::numeric_limits (used with std::cin.ignore)

// Platform-specific includes and definitions
#ifdef _WIN32
    #include <winsock2.h>   // For SOCKET, WSAStartup, WSACleanup, closesocket, etc.
    #include <ws2tcpip.h>   // For getaddrinfo, freeaddrinfo
    #pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib
    using socklen_t = int; // Use int for socklen_t on Windows for compatibility
    // Macro for Windows-specific error reporting
    #define DL_ERROR() ([&]() { \
        DWORD err = WSAGetLastError(); \
        LPSTR messageBuffer = nullptr; \
        size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, \
                                     NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, NULL); \
        std::string msg(messageBuffer, size); \
        LocalFree(messageBuffer); \
        return msg; \
    }())
    // Alias closesocket for cross-platform consistency
    #define closesocket closesocket
#else // Linux and macOS
    #include <sys/socket.h> // For socket, bind, listen, accept, recv, send
    #include <netinet/in.h> // For sockaddr_in, IPPROTO_TCP, htons, INADDR_ANY
    #include <arpa/inet.h>  // For inet_ntop
    #include <unistd.h>     // For close()
    #include <netdb.h>      // For getaddrinfo, freeaddrinfo, gai_strerror
    #include <errno.h>      // For errno, strerror
    // Define Windows-specific types/macros for Linux/macOS for portability
    #define INVALID_SOCKET -1
    #define SOCKET_ERROR   -1
    using SOCKET = int;     // SOCKET is int on Unix-like systems
    // Alias close for cross-platform consistency
    #define closesocket close
    // Macro for POSIX-specific error reporting
    #define DL_ERROR() strerror(errno)
#endif

// Global list of connected client sockets and a mutex to protect it
std::vector<SOCKET> client_sockets;
std::mutex client_sockets_mutex;
int next_client_id = 1; // Simple ID for new connections

// Forward declaration for Winsock cleanup on Windows
#ifdef _WIN32
void cleanup_winsock() {
    WSACleanup();
}
#endif

/**
 * @brief Broadcasts a message to all connected clients except the sender.
 * @param message The string message to broadcast.
 * @param sender_socket The socket of the client that sent the message (to exclude from broadcast).
 *                      Use INVALID_SOCKET if the message is from the server itself.
 */
void broadcast_message(const std::string& message, SOCKET sender_socket = INVALID_SOCKET) {
    std::lock_guard<std::mutex> guard(client_sockets_mutex); // Protect access to client_sockets
    for (SOCKET client_sock : client_sockets) {
        if (client_sock != INVALID_SOCKET && client_sock != sender_socket) { // Don't send to self or invalid sockets
            if (send(client_sock, message.c_str(), message.length(), 0) == SOCKET_ERROR) {
                std::cerr << "Error broadcasting to client socket (" << client_sock << "): " << DL_ERROR() << "\n";
                // In a more robust application, you might want to mark this client for removal
                // if send repeatedly fails, indicating a dead connection.
            }
        }
    }
}

/**
 * @brief Handles communication with a single client in a separate thread.
 * @param client_socket The socket connected to the client.
 * @param client_id A unique ID for this client.
 */
void handle_client(SOCKET client_socket, int client_id) {
    std::string username = "Client" + std::to_string(client_id); // Default username
    char buffer[1024]; // Buffer for receiving messages (including username)

    // First message from client is expected to be their username
    memset(buffer, 0, sizeof(buffer));
    int bytes_received = recv(client_socket, buffer, sizeof(buffer) - 1, 0);
    if (bytes_received > 0) {
        buffer[bytes_received] = '\0';
        username = buffer;
        std::cout << "Client " << client_id << " (" << username << ") connected.\n";
    } else {
        std::cerr << "Error or disconnect while receiving username from client " << client_id << ": " << DL_ERROR() << "\n";
        closesocket(client_socket);
        return;
    }

    // Add client socket to the global list and broadcast join message
    {
        std::lock_guard<std::mutex> guard(client_sockets_mutex);
        client_sockets.push_back(client_socket);
        std::string join_msg = "SERVER: " + username + " has joined the chat.\n";
        broadcast_message(join_msg, client_socket); // Broadcast to others, not the joining client
    }

    // Main loop to receive messages from this client
    while (true) {
        memset(buffer, 0, sizeof(buffer));
        bytes_received = recv(client_socket, buffer, sizeof(buffer) - 1, 0);

        if (bytes_received > 0) {
            buffer[bytes_received] = '\0';
            std::string received_message = buffer;
            std::cout << "[" << username << "]: " << received_message << "\n";

            std::string full_message = "[" + username + "]: " + received_message + "\n";
            broadcast_message(full_message, client_socket); // Broadcast to all other clients
        } else if (bytes_received == 0) {
            std::cout << "Client " << username << " disconnected gracefully.\n";
            break; // Client disconnected
        } else {
            std::cerr << "Error receiving from client " << username << ": " << DL_ERROR() << "\n";
            break; // Error
        }
    }

    // Cleanup: Remove client socket from list and broadcast leave message
    {
        std::lock_guard<std::mutex> guard(client_sockets_mutex);
        // Remove the disconnected client's socket from the vector
        client_sockets.erase(std::remove(client_sockets.begin(), client_sockets.end(), client_socket), client_sockets.end());
        std::string leave_msg = "SERVER: " + username + " has left the chat.\n";
        broadcast_message(leave_msg); // Broadcast to all remaining clients (sender_socket is INVALID_SOCKET here)
    }
    closesocket(client_socket);
    std::cout << "Handler for client " << username << " finished.\n";
}

int main() {
    std::cout << "--- Simple Chat Server ---\n\n";

    // 1. Initialize Winsock on Windows
#ifdef _WIN32
    WSADATA wsaData;
    int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (iResult != 0) {
        std::cerr << "Error: WSAStartup failed: " << iResult << "\n";
        return 1;
    }
    atexit(cleanup_winsock); // Ensure WSACleanup is called on program exit
#endif

    SOCKET listen_socket = INVALID_SOCKET;
    struct sockaddr_in server_addr;
    int port = 0;

    std::cout << "Enter the port number to listen on (e.g., 12345): ";
    std::cin >> port;
    // Clear the input buffer after reading an integer
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

    // 2. Create listening socket
    listen_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_socket == INVALID_SOCKET) {
        std::cerr << "Error: Socket creation failed: " << DL_ERROR() << "\n";
        return 1;
    }

    // 3. Bind the socket to an address and port
    memset(&server_addr, 0, sizeof(server_addr)); // Clear structure
    server_addr.sin_family = AF_INET;             // IPv4 address family
    server_addr.sin_addr.s_addr = INADDR_ANY;     // Listen on all available network interfaces
    server_addr.sin_port = htons(static_cast<u_short>(port)); // Convert port to network byte order

    if (bind(listen_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
        std::cerr << "Error: Bind failed: " << DL_ERROR() << "\n";
        closesocket(listen_socket);
        return 1;
    }

    // 4. Listen for incoming connections
    if (listen(listen_socket, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "Error: Listen failed: " << DL_ERROR() << "\n";
        closesocket(listen_socket);
        return 1;
    }

    std::cout << "Server listening on port " << port << "...\n";
    std::cout << "Waiting for client connections...\n";

    // 5. Accept connections and handle them in separate threads
    while (true) {
        SOCKET client_socket = INVALID_SOCKET;
        struct sockaddr_in client_addr;
        socklen_t client_addr_len = sizeof(client_addr);

        client_socket = accept(listen_socket, (struct sockaddr*)&client_addr, &client_addr_len);
        if (client_socket == INVALID_SOCKET) {
            std::cerr << "Error: Accept failed: " << DL_ERROR() << "\n";
            // In a production server, you might want to handle specific errors
            // (e.g., too many open files) differently. For now, just continue.
            continue;
        }

        // Start a new thread to handle the client
        std::thread client_handler(handle_client, client_socket, next_client_id++);
        client_handler.detach(); // Detach the thread to run independently
    }

    // This part might not be reached in an infinite server loop unless explicitly stopped
    closesocket(listen_socket);
    std::cout << "Server shutting down.\n";

    return 0;
}