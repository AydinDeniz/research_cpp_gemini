#include <iostream> // For standard input/output (std::cout, std::cerr)
#include <string>   // For std::string
#include <vector>   // For potential future use, not strictly needed here
#include <cstring>  // For memset

// Platform-specific headers for sockets
#ifdef _WIN32
    #include <winsock2.h> // For SOCKET, WSAStartup, WSACleanup, etc.
    #pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib
    using socklen_t = int; // Winsock uses int for socklen_t
#else
    #include <sys/socket.h> // For socket, bind, listen, accept, connect, send, recv
    #include <netinet/in.h> // For sockaddr_in, INADDR_ANY
    #include <arpa/inet.h>  // For inet_ntoa (though deprecated, fine for simple example)
    #include <unistd.h>     // For close
    #include <errno.h>      // For errno
    using SOCKET = int;     // Define SOCKET as int for Unix-like systems
    const int INVALID_SOCKET = -1; // Define INVALID_SOCKET
    const int SOCKET_ERROR = -1;   // Define SOCKET_ERROR
#endif

// --- Global Constants ---
const int PORT = 8080;
const char* SERVER_IP = "127.0.0.1"; // Localhost
const int BUFFER_SIZE = 1024;

// --- Platform-specific helper functions ---

// Initializes Winsock on Windows, does nothing on Unix-like systems
void init_sockets() {
#ifdef _WIN32
    WSADATA wsaData;
    int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (iResult != 0) {
        std::cerr << "WSAStartup failed: " << iResult << std::endl;
        exit(EXIT_FAILURE);
    }
#endif
}

// Cleans up Winsock on Windows, does nothing on Unix-like systems
void cleanup_sockets() {
#ifdef _WIN32
    WSACleanup();
#endif
}

// Closes a socket
void close_socket(SOCKET sock) {
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

// Gets the last socket error code
int get_last_socket_error() {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

// --- Server Implementation ---
void runServer() {
    init_sockets(); // Initialize platform-specific socket library

    SOCKET listenSocket = INVALID_SOCKET;
    SOCKET clientSocket = INVALID_SOCKET;
    struct sockaddr_in serverAddr;
    struct sockaddr_in clientAddr;
    char buffer[BUFFER_SIZE];
    socklen_t clientAddrLen = sizeof(clientAddr);

    // 1. Create a socket
    listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSocket == INVALID_SOCKET) {
        std::cerr << "Server: Error creating socket: " << get_last_socket_error() << std::endl;
        cleanup_sockets();
        exit(EXIT_FAILURE);
    }

    // 2. Set up the server address structure
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_addr.s_addr = inet_addr(SERVER_IP); // Use INADDR_ANY to listen on all interfaces
                                                     // For this example, 127.0.0.1 is fine.
    serverAddr.sin_port = htons(PORT); // Convert port to network byte order

    // 3. Bind the socket
    if (bind(listenSocket, (struct sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
        std::cerr << "Server: Bind failed: " << get_last_socket_error() << std::endl;
        close_socket(listenSocket);
        cleanup_sockets();
        exit(EXIT_FAILURE);
    }

    // 4. Listen for incoming connections
    if (listen(listenSocket, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "Server: Listen failed: " << get_last_socket_error() << std::endl;
        close_socket(listenSocket);
        cleanup_sockets();
        exit(EXIT_FAILURE);
    }

    std::cout << "Server listening on " << SERVER_IP << ":" << PORT << "..." << std::endl;

    // 5. Accept a client connection
    clientSocket = accept(listenSocket, (struct sockaddr*)&clientAddr, &clientAddrLen);
    if (clientSocket == INVALID_SOCKET) {
        std::cerr << "Server: Accept failed: " << get_last_socket_error() << std::endl;
        close_socket(listenSocket);
        cleanup_sockets();
        exit(EXIT_FAILURE);
    }

    std::cout << "Server: Client connected from " << inet_ntoa(clientAddr.sin_addr) << ":" << ntohs(clientAddr.sin_port) << std::endl;

    // Close the listening socket as we only handle one client for this example
    close_socket(listenSocket);

    // 6. Interactive communication loop
    std::string message;
    int bytesReceived;
    while (true) {
        // Receive message from client
        memset(buffer, 0, BUFFER_SIZE); // Clear buffer
        bytesReceived = recv(clientSocket, buffer, BUFFER_SIZE - 1, 0);
        if (bytesReceived > 0) {
            std::cout << "Client: " << buffer << std::endl;
            if (std::string(buffer) == "exit") {
                std::cout << "Server: Client requested exit. Closing connection." << std::endl;
                break;
            }
        } else if (bytesReceived == 0) {
            std::cout << "Server: Client disconnected." << std::endl;
            break;
        } else {
            std::cerr << "Server: Recv failed: " << get_last_socket_error() << std::endl;
            break;
        }

        // Send message to client
        std::cout << "Server (You): ";
        std::getline(std::cin, message);
        if (send(clientSocket, message.c_str(), message.length(), 0) == SOCKET_ERROR) {
            std::cerr << "Server: Send failed: " << get_last_socket_error() << std::endl;
            break;
        }
        if (message == "exit") {
            std::cout << "Server: You requested exit. Closing connection." << std::endl;
            break;
        }
    }

    // 7. Cleanup
    close_socket(clientSocket);
    cleanup_sockets();
    std::cout << "Server shut down." << std::endl;
}

// --- Client Implementation ---
void runClient() {
    init_sockets(); // Initialize platform-specific socket library

    SOCKET clientSocket = INVALID_SOCKET;
    struct sockaddr_in serverAddr;
    char buffer[BUFFER_SIZE];

    // 1. Create a socket
    clientSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (clientSocket == INVALID_SOCKET) {
        std::cerr << "Client: Error creating socket: " << get_last_socket_error() << std::endl;
        cleanup_sockets();
        exit(EXIT_FAILURE);
    }

    // 2. Set up the server address structure
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_addr.s_addr = inet_addr(SERVER_IP);
    serverAddr.sin_port = htons(PORT);

    // 3. Connect to the server
    std::cout << "Client: Attempting to connect to " << SERVER_IP << ":" << PORT << "..." << std::endl;
    if (connect(clientSocket, (struct sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
        std::cerr << "Client: Connect failed: " << get_last_socket_error() << std::endl;
        close_socket(clientSocket);
        cleanup_sockets();
        exit(EXIT_FAILURE);
    }
    std::cout << "Client: Connected to server!" << std::endl;

    // 4. Interactive communication loop
    std::string message;
    int bytesReceived;
    while (true) {
        // Send message to server
        std::cout << "Client (You): ";
        std::getline(std::cin, message);
        if (send(clientSocket, message.c_str(), message.length(), 0) == SOCKET_ERROR) {
            std::cerr << "Client: Send failed: " << get_last_socket_error() << std::endl;
            break;
        }
        if (message == "exit") {
            std::cout << "Client: You requested exit. Closing connection." << std::endl;
            break;
        }

        // Receive message from server
        memset(buffer, 0, BUFFER_SIZE); // Clear buffer
        bytesReceived = recv(clientSocket, buffer, BUFFER_SIZE - 1, 0);
        if (bytesReceived > 0) {
            std::cout << "Server: " << buffer << std::endl;
            if (std::string(buffer) == "exit") {
                std::cout << "Client: Server requested exit. Closing connection." << std::endl;
                break;
            }
        } else if (bytesReceived == 0) {
            std::cout << "Client: Server disconnected." << std::endl;
            break;
        } else {
            std::cerr << "Client: Recv failed: " << get_last_socket_error() << std::endl;
            break;
        }
    }

    // 5. Cleanup
    close_socket(clientSocket);
    cleanup_sockets();
    std::cout << "Client disconnected." << std::endl;
}

// --- Main function to choose role ---
int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <server|client>" << std::endl;
        return EXIT_FAILURE;
    }

    std::string role = argv[1];
    if (role == "server") {
        runServer();
    } else if (role == "client") {
        runClient();
    } else {
        std::cerr << "Invalid role. Use 'server' or 'client'." << std::endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}