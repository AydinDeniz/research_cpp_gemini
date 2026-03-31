#include <iostream>     // For standard input/output (std::cout, std::cerr, std::cin)
#include <string>       // For std::string, std::getline
#include <cstring>      // For memset

// Platform-specific includes and definitions
#ifdef _WIN32
    #include <winsock2.h>   // For SOCKET, WSAStartup, WSACleanup, closesocket, etc.
    #include <ws2tcpip.h>   // For getaddrinfo, freeaddrinfo
    #pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib
    // Use int for socklen_t on Windows for compatibility with Winsock functions
    using socklen_t = int;
#else
    #include <sys/socket.h> // For socket, connect, send, recv
    #include <netinet/in.h> // For sockaddr_in
    #include <arpa/inet.h>  // For inet_pton (though getaddrinfo is preferred)
    #include <unistd.h>     // For close()
    #include <netdb.h>      // For getaddrinfo, freeaddrinfo, gai_strerror
    // Define Windows-specific types/macros for Linux/macOS for portability
    #define INVALID_SOCKET -1
    #define SOCKET_ERROR   -1
    using SOCKET = int;     // SOCKET is int on Unix-like systems
#endif

// Forward declaration for Winsock cleanup on Windows
#ifdef _WIN32
void cleanup_winsock() {
    WSACleanup();
}
#endif

int main() {
    std::cout << "--- Simple TCP Client ---\n\n";

    // 1. Initialize Winsock on Windows
#ifdef _WIN32
    WSADATA wsaData;
    int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (iResult != 0) {
        std::cerr << "Error: WSAStartup failed: " << iResult << "\n";
        return 1;
    }
    // Ensure WSACleanup is called when the program exits
    atexit(cleanup_winsock);
#endif

    std::string server_address_str;
    std::string port_str;

    std::cout << "Enter server IP address or hostname (e.g., 127.0.0.1 or localhost): ";
    std::getline(std::cin, server_address_str);

    std::cout << "Enter server port number (e.g., 8080): ";
    std::getline(std::cin, port_str);

    SOCKET client_socket = INVALID_SOCKET;
    struct addrinfo hints, *res, *p;
    int status;

    // Set up hints for getaddrinfo
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;     // Allow IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM; // TCP stream socket

    // 2. Resolve server address and port
    status = getaddrinfo(server_address_str.c_str(), port_str.c_str(), &hints, &res);
    if (status != 0) {
        std::cerr << "Error: getaddrinfo failed: " << gai_strerror(status) << "\n";
        return 1;
    }

    // 3. Loop through all the resolved addresses and connect to the first one that works
    for (p = res; p != NULL; p = p->ai_next) {
        client_socket = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (client_socket == INVALID_SOCKET) {
#ifdef _WIN32
            std::cerr << "Socket creation failed with error: " << WSAGetLastError() << ". Trying next address...\n";
#else
            std::cerr << "Socket creation failed. Trying next address...\n";
#endif
            continue;
        }

        std::cout << "Attempting to connect to " << server_address_str << ":" << port_str << "...\n";
        if (connect(client_socket, p->ai_addr, p->ai_addrlen) == SOCKET_ERROR) {
#ifdef _WIN32
            std::cerr << "Connection failed with error: " << WSAGetLastError() << ". Closing socket and trying next address...\n";
            closesocket(client_socket);
#else
            std::cerr << "Connection failed. Closing socket and trying next address...\n";
            close(client_socket);
#endif
            client_socket = INVALID_SOCKET; // Reset socket to invalid for next attempt
            continue;
        }
        break; // If we reach here, we've successfully connected
    }

    freeaddrinfo(res); // Free the memory allocated by getaddrinfo

    if (client_socket == INVALID_SOCKET) {
        std::cerr << "Error: Unable to connect to any of the provided addresses.\n";
        return 1;
    }

    std::cout << "Successfully connected to the server!\n";
    std::cout << "Type messages to send, or 'exit' to quit.\n";

    std::string message;
    while (true) {
        std::cout << "> ";
        std::getline(std::cin, message);

        if (message == "exit") {
            break; // User wants to quit
        }

        if (message.empty()) {
            continue; // Don't send empty messages
        }

        // 4. Send the message to the server
        // message.c_str() provides a C-style string pointer
        // message.length() is the number of bytes to send (excluding null terminator)
        int bytes_sent = send(client_socket, message.c_str(), message.length(), 0);
        if (bytes_sent == SOCKET_ERROR) {
#ifdef _WIN32
            std::cerr << "Error: Send failed with error: " << WSAGetLastError() << "\n";
#else
            std::cerr << "Error: Send failed.\n";
#endif
            break; // Exit loop on send error
        }
        std::cout << "Sent " << bytes_sent << " bytes.\n";

        // Optional: You could also add code here to receive a response from the server
        // char buffer[512];
        // int bytes_received = recv(client_socket, buffer, sizeof(buffer) - 1, 0);
        // if (bytes_received > 0) {
        //     buffer[bytes_received] = '\0'; // Null-terminate the received data
        //     std::cout << "Server response: " << buffer << "\n";
        // } else if (bytes_received == 0) {
        //     std::cout << "Server closed connection.\n";
        //     break;
        // } else {
        //     std::cerr << "Receive failed.\n";
        //     break;
        // }
    }

    // 5. Cleanup: Close the socket
#ifdef _WIN32
    closesocket(client_socket);
#else
    close(client_socket);
#endif

    std::cout << "Connection closed. Exiting.\n";

    return 0;
}