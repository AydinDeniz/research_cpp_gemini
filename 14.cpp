#include <iostream> // For standard input/output (std::cout, std::cerr)
#include <string>   // For std::string
#include <vector>   // For potential future use, not strictly needed here
#include <cstring>  // For memset
#include <iomanip>  // For std::quoted (optional, for printing strings with quotes)

// --- nlohmann/json Includes ---
// This is a header-only library. Just download "json.hpp" and place it
// in your project's include path or the same directory as this source file.
// GitHub: https://github.com/nlohmann/json
#include "json.hpp" // Or <nlohmann/json.hpp> if installed globally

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
const int BUFFER_SIZE = 4096;       // Increased buffer size for JSON messages

// --- Platform-specific helper functions (from previous example) ---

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

/**
 * @brief Parses an incoming JSON string and extracts specific fields.
 *
 * This function demonstrates how to use nlohmann/json to parse a string
 * and safely extract various data types, including nested objects and arrays.
 *
 * @param jsonString The string containing the JSON data received from the socket.
 */
void parseAndExtractJsonFields(const std::string& jsonString) {
    std::cout << "\n--- Attempting to parse JSON ---\n";
    std::cout << "Received JSON:\n" << jsonString << "\n";

    try {
        // 1. Parse the JSON string
        nlohmann::json json_data = nlohmann::json::parse(jsonString);

        std::cout << "\n--- Extracted Fields ---\n";

        // 2. Extract basic fields with type checking
        if (json_data.contains("id") && json_data["id"].is_number_integer()) {
            int id = json_data["id"].get<int>();
            std::cout << "ID: " << id << std::endl;
        } else {
            std::cout << "ID: Not found or not an integer.\n";
        }

        if (json_data.contains("name") && json_data["name"].is_string()) {
            std::string name = json_data["name"].get<std::string>();
            std::cout << "Name: " << std::quoted(name) << std::endl;
        } else {
            std::cout << "Name: Not found or not a string.\n";
        }

        if (json_data.contains("status") && json_data["status"].is_string()) {
            std::string status = json_data["status"].get<std::string>();
            std::cout << "Status: " << std::quoted(status) << std::endl;
        } else {
            std::cout << "Status: Not found or not a string.\n";
        }

        // 3. Extract nested fields
        if (json_data.contains("details") && json_data["details"].is_object()) {
            const nlohmann::json& details = json_data["details"]; // Get reference to nested object
            if (details.contains("manager") && details["manager"].is_string()) {
                std::string manager = details["manager"].get<std::string>();
                std::cout << "Manager (from details): " << std::quoted(manager) << std::endl;
            } else {
                std::cout << "Manager (from details): Not found or not a string.\n";
            }
        } else {
            std::cout << "Details object: Not found or not an object.\n";
        }

        // 4. Extract array fields
        if (json_data.contains("tags") && json_data["tags"].is_array()) {
            std::cout << "Tags: [";
            bool first = true;
            for (const auto& tag : json_data["tags"]) {
                if (!first) {
                    std::cout << ", ";
                }
                if (tag.is_string()) {
                    std::cout << std::quoted(tag.get<std::string>());
                } else {
                    std::cout << "non-string-tag";
                }
                first = false;
            }
            std::cout << "]\n";
        } else {
            std::cout << "Tags: Not found or not an array.\n";
        }

        // 5. Extract boolean fields
        if (json_data.contains("is_critical") && json_data["is_critical"].is_boolean()) {
            bool is_critical = json_data["is_critical"].get<bool>();
            std::cout << "Is Critical: " << (is_critical ? "true" : "false") << std::endl;
        } else {
            std::cout << "Is Critical: Not found or not a boolean.\n";
        }

    } catch (const nlohmann::json::parse_error& e) {
        std::cerr << "Error: Failed to parse JSON: " << e.what() << std::endl;
        std::cerr << "Position of error: " << e.byte << std::endl;
    } catch (const nlohmann::json::exception& e) {
        // Catch other nlohmann::json exceptions (e.g., type errors if not checked)
        std::cerr << "Error: JSON processing exception: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "Error: An unexpected standard exception occurred: " << e.what() << std::endl;
    }
    std::cout << "--------------------------------\n";
}

// --- Server Implementation for Demonstration ---
void runJsonServer() {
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

    // Optional: Allow socket reuse (useful for quick restarts)
    int optval = 1;
    if (setsockopt(listenSocket, SOL_SOCKET, SO_REUSEADDR, (const char*)&optval, sizeof(optval)) == SOCKET_ERROR) {
        std::cerr << "Server: setsockopt(SO_REUSEADDR) failed: " << get_last_socket_error() << std::endl;
    }

    // 2. Set up the server address structure
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_addr.s_addr = inet_addr(SERVER_IP);
    serverAddr.sin_port = htons(PORT);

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

    std::cout << "JSON Server listening on " << SERVER_IP << ":" << PORT << "..." << std::endl;
    std::cout << "Waiting for a client to send JSON data...\n";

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

    // 6. Receive JSON data from the client
    memset(buffer, 0, BUFFER_SIZE); // Clear buffer
    int bytesReceived = recv(clientSocket, buffer, BUFFER_SIZE - 1, 0);

    if (bytesReceived > 0) {
        std::string receivedJson(buffer, bytesReceived); // Convert received bytes to string
        parseAndExtractJsonFields(receivedJson);         // Parse and extract fields
    } else if (bytesReceived == 0) {
        std::cout << "Server: Client disconnected before sending data." << std::endl;
    } else {
        std::cerr << "Server: Recv failed: " << get_last_socket_error() << std::endl;
    }

    // 7. Cleanup
    close_socket(clientSocket);
    cleanup_sockets();
    std::cout << "JSON Server shut down." << std::endl;
}

// --- Main function ---
int main() {
    std::cout << "--- JSON Parsing from Network Socket Demonstration ---\n\n";
    runJsonServer();
    std::cout << "\n--- End of Demonstration ---\n";
    return 0;
}