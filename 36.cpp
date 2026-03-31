#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string
#include <cstring>      // For memset
#include <limits>       // For std::numeric_limits (used with std::cin.ignore)

// Platform-specific includes and definitions
#ifdef _WIN32
    #include <winsock2.h>   // For SOCKET, WSAStartup, WSACleanup, closesocket, etc.
    #include <ws2tcpip.h>   // For sockaddr_in, inet_ntop, INET_ADDRSTRLEN
    #pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib
    using socklen_t = int; // Use int for socklen_t on Windows for compatibility
#else
    #include <sys/socket.h> // For socket, bind, recvfrom
    #include <netinet/in.h> // For sockaddr_in, IPPROTO_UDP, htons, ntohs
    #include <arpa/inet.h>  // For inet_ntop, INET_ADDRSTRLEN
    #include <unistd.h>     // For close()
    // Define Windows-specific types/macros for Linux/macOS for portability
    #define INVALID_SOCKET -1
    #define SOCKET_ERROR   -1
    using SOCKET = int;     // SOCKET is int on Unix-like systems
    #define closesocket close // Alias closesocket to close for portability
#endif

// Forward declaration for Winsock cleanup on Windows
#ifdef _WIN32
void cleanup_winsock() {
    WSACleanup();
}
#endif

int main() {
    std::cout << "--- Simple UDP Server ---\n\n";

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

    SOCKET server_socket = INVALID_SOCKET;
    struct sockaddr_in server_addr;
    int port = 0;

    std::cout << "Enter the port number to listen on (e.g., 12345): ";
    std::cin >> port;
    // Clear the input buffer after reading an integer
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');


    // 2. Create UDP socket
    server_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (server_socket == INVALID_SOCKET) {
#ifdef _WIN32
        std::cerr << "Error: Socket creation failed with error: " << WSAGetLastError() << "\n";
#else
        std::cerr << "Error: Socket creation failed.\n";
#endif
        return 1;
    }

    // 3. Bind the socket to an address and port
    memset(&server_addr, 0, sizeof(server_addr)); // Clear structure
    server_addr.sin_family = AF_INET;             // IPv4 address family
    server_addr.sin_addr.s_addr = INADDR_ANY;     // Listen on all available network interfaces
    server_addr.sin_port = htons(static_cast<u_short>(port)); // Convert port to network byte order

    if (bind(server_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
#ifdef _WIN32
        std::cerr << "Error: Bind failed with error: " << WSAGetLastError() << "\n";
        closesocket(server_socket);
#else
        std::cerr << "Error: Bind failed.\n";
        closesocket(server_socket);
#endif
        return 1;
    }

    std::cout << "UDP Server listening on port " << port << "...\n";
    std::cout << "Waiting for datagrams...\n";

    char buffer[1024]; // Buffer to store received data (max 1023 bytes + null terminator)
    struct sockaddr_in client_addr;
    socklen_t client_addr_len = sizeof(client_addr);

    while (true) {
        memset(buffer, 0, sizeof(buffer)); // Clear buffer before each receive

        // 4. Receive datagrams
        int bytes_received = recvfrom(server_socket, buffer, sizeof(buffer) - 1, 0,
                                      (struct sockaddr*)&client_addr, &client_addr_len);

        if (bytes_received == SOCKET_ERROR) {
#ifdef _WIN32
            std::cerr << "Error: recvfrom failed with error: " << WSAGetLastError() << "\n";
#else
            std::cerr << "Error: recvfrom failed.\n";
#endif
            break; // Exit loop on error
        }

        buffer[bytes_received] = '\0'; // Null-terminate the received data

        char client_ip[INET_ADDRSTRLEN]; // Buffer for client IP address string
        // Convert binary IP address to string format
        if (inet_ntop(AF_INET, &(client_addr.sin_addr), client_ip, INET_ADDRSTRLEN) == nullptr) {
            std::cerr << "Error: inet_ntop failed to convert IP address.\n";
            std::strcpy(client_ip, "Unknown IP"); // Fallback if conversion fails
        }
        int client_port_host_order = ntohs(client_addr.sin_port); // Convert port to host byte order

        std::cout << "\n--- Received Datagram ---\n";
        std::cout << "  From: " << client_ip << ":" << client_port_host_order << "\n";
        std::cout << "  Message: \"" << buffer << "\"\n";
        std::cout << "  Bytes received: " << bytes_received << "\n";
    }

    // 5. Cleanup
    std::cout << "\nServer shutting down.\n";
    closesocket(server_socket);

    return 0;
}