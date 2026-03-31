#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string, std::getline
#include <vector>       // For std::vector
#include <cstring>      // For memset, strerror
#include <thread>       // For std::thread
#include <mutex>        // For std::mutex
#include <fstream>      // For std::ifstream, std::ofstream
#include <filesystem>   // For std::filesystem (C++17 for file operations)
#include <sstream>      // For std::stringstream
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

namespace fs = std::filesystem;

const int BUFFER_SIZE = 4096; // Buffer size for network and file operations

// Forward declaration for Winsock cleanup on Windows
#ifdef _WIN32
void cleanup_winsock() {
    WSACleanup();
}
#endif

// Helper function to send a string message over a socket
bool send_string(SOCKET sock, const std::string& message) {
    if (send(sock, message.c_str(), message.length(), 0) == SOCKET_ERROR) {
        std::cerr << "Send failed: " << DL_ERROR() << "\n";
        return false;
    }
    return true;
}

// Helper function to receive a newline-terminated string message from a socket
std::string recv_string(SOCKET sock) {
    std::string received_data;
    char buffer[BUFFER_SIZE];
    int bytes_received;

    while (true) {
        bytes_received = recv(sock, buffer, sizeof(buffer), 0);
        if (bytes_received == SOCKET_ERROR) {
            std::cerr << "Receive failed: " << DL_ERROR() << "\n";
            return ""; // Error
        }
        if (bytes_received == 0) {
            std::cout << "Client disconnected gracefully.\n";
            return ""; // Client disconnected
        }

        received_data.append(buffer, bytes_received);
        if (received_data.find('\n') != std::string::npos) {
            break; // Found newline, command complete
        }
    }
    // Trim everything after and including the first newline
    size_t newline_pos = received_data.find('\n');
    if (newline_pos != std::string::npos) {
        received_data = received_data.substr(0, newline_pos);
    }
    return received_data;
}

// Function to safely resolve a filename against the server's working directory
fs::path get_safe_filepath(const std::string& filename) {
    fs::path current_path = fs::current_path();
    fs::path requested_path = current_path / filename;

    // Basic security: prevent path traversal (e.g., "filename/../secret")
    // This is a simple check; a robust solution would canonicalize paths.
    if (requested_path.lexically_normal().string().find(current_path.string()) != 0) {
        return fs::path(); // Return empty path if it tries to escape the current directory
    }
    return requested_path;
}

// Handles file upload from client
void handle_upload(SOCKET client_socket, const std::string& filename, long long file_size) {
    std::cout << "  Receiving UPLOAD: " << filename << " (" << file_size << " bytes)\n";
    fs::path safe_filepath = get_safe_filepath(filename);

    if (safe_filepath.empty()) {
        send_string(client_socket, "UPLOAD_FAILED Invalid filename/path\n");
        std::cerr << "  UPLOAD failed: Invalid filename/path for " << filename << "\n";
        return;
    }

    std::ofstream outfile(safe_filepath, std::ios::binary);
    if (!outfile.is_open()) {
        send_string(client_socket, "UPLOAD_FAILED Could not open file on server\n");
        std::cerr << "  UPLOAD failed: Could not open " << safe_filepath << " for writing.\n";
        return;
    }

    send_string(client_socket, "UPLOAD_READY\n"); // Tell client we're ready for data

    std::vector<char> buffer(BUFFER_SIZE);
    long long total_received = 0;
    int bytes_read;

    while (total_received < file_size) {
        long long bytes_to_receive = std::min((long long)BUFFER_SIZE, file_size - total_received);
        bytes_read = recv(client_socket, buffer.data(), static_cast<int>(bytes_to_receive), 0);

        if (bytes_read == SOCKET_ERROR) {
            std::cerr << "  UPLOAD error during data receive: " << DL_ERROR() << "\n";
            send_string(client_socket, "UPLOAD_FAILED Network error during transfer\n");
            outfile.close();
            fs::remove(safe_filepath); // Clean up partially received file
            return;
        }
        if (bytes_read == 0) {
            std::cerr << "  UPLOAD client disconnected prematurely.\n";
            send_string(client_socket, "UPLOAD_FAILED Client disconnected\n");
            outfile.close();
            fs::remove(safe_filepath);
            return;
        }

        outfile.write(buffer.data(), bytes_read);
        total_received += bytes_read;
    }

    outfile.close();
    if (total_received == file_size) {
        send_string(client_socket, "UPLOAD_SUCCESS\n");
        std::cout << "  UPLOAD of " << filename << " completed successfully.\n";
    } else {
        send_string(client_socket, "UPLOAD_FAILED Incomplete transfer\n");
        std::cerr << "  UPLOAD of " << filename << " failed: Incomplete transfer.\n";
        fs::remove(safe_filepath);
    }
}

// Handles file download to client
void handle_download(SOCKET client_socket, const std::string& filename) {
    std::cout << "  Handling DOWNLOAD request for: " << filename << "\n";
    fs::path safe_filepath = get_safe_filepath(filename);

    if (safe_filepath.empty() || !fs::exists(safe_filepath) || !fs::is_regular_file(safe_filepath)) {
        send_string(client_socket, "DOWNLOAD_FAILED File not found or invalid path\n");
        std::cerr << "  DOWNLOAD failed: File not found or invalid path: " << filename << "\n";
        return;
    }

    long long file_size = fs::file_size(safe_filepath);
    send_string(client_socket, "DOWNLOAD_READY " + std::to_string(file_size) + "\n");

    std::ifstream infile(safe_filepath, std::ios::binary);
    if (!infile.is_open()) {
        send_string(client_socket, "DOWNLOAD_FAILED Could not open file on server\n");
        std::cerr << "  DOWNLOAD failed: Could not open " << safe_filepath << " for reading.\n";
        return;
    }

    std::vector<char> buffer(BUFFER_SIZE);
    long long total_sent = 0;
    while (total_sent < file_size) {
        infile.read(buffer.data(), BUFFER_SIZE);
        std::streamsize bytes_read = infile.gcount(); // Number of bytes actually read

        if (bytes_read > 0) {
            if (send(client_socket, buffer.data(), static_cast<int>(bytes_read), 0) == SOCKET_ERROR) {
                std::cerr << "  DOWNLOAD error during data send: " << DL_ERROR() << "\n";
                send_string(client_socket, "DOWNLOAD_FAILED Network error during transfer\n");
                infile.close();
                return;
            }
            total_sent += bytes_read;
        } else if (infile.eof()) {
            break; // End of file
        } else {
            std::cerr << "  DOWNLOAD error reading file: " << filename << "\n";
            send_string(client_socket, "DOWNLOAD_FAILED Server file read error\n");
            infile.close();
            return;
        }
    }

    infile.close();
    if (total_sent == file_size) {
        send_string(client_socket, "DOWNLOAD_SUCCESS\n");
        std::cout << "  DOWNLOAD of " << filename << " completed successfully.\n";
    } else {
        send_string(client_socket, "DOWNLOAD_FAILED Incomplete transfer\n");
        std::cerr << "  DOWNLOAD of " << filename << " failed: Incomplete transfer.\n";
    }
}

// Handles listing files for client
void handle_list(SOCKET client_socket) {
    std::cout << "  Handling LIST request.\n";
    std::stringstream ss;
    try {
        for (const auto& entry : fs::directory_iterator(fs::current_path())) {
            if (fs::is_regular_file(entry.path())) {
                ss << entry.path().filename().string() << " (" << fs::file_size(entry.path()) << " bytes)\n";
            }
        }
        std::string file_list = ss.str();
        send_string(client_socket, "LIST_RESPONSE " + std::to_string(file_list.length()) + "\n");
        send_string(client_socket, file_list); // Send the actual list data
        std::cout << "  LIST response sent.\n";
    } catch (const fs::filesystem_error& e) {
        std::cerr << "  LIST failed: Filesystem error: " << e.what() << "\n";
        send_string(client_socket, "LIST_FAILED Server filesystem error\n");
    }
}

// Handles a single client connection in a separate thread
void handle_client(SOCKET client_socket) {
    std::cout << "Client connected: " << client_socket << "\n";
    std::string command_line;
    bool client_active = true;

    while (client_active) {
        command_line = recv_string(client_socket);
        if (command_line.empty()) { // Error or client disconnected
            client_active = false;
            break;
        }

        std::cout << "  Received command from client " << client_socket << ": " << command_line << "\n";

        std::stringstream ss(command_line);
        std::string command_type;
        ss >> command_type;

        if (command_type == "UPLOAD") {
            std::string filename;
            long long file_size;
            ss >> filename >> file_size;
            if (ss.fail() || filename.empty() || file_size < 0) {
                send_string(client_socket, "SERVER_ERROR Invalid UPLOAD command format\n");
                std::cerr << "  Invalid UPLOAD command from client " << client_socket << "\n";
                continue;
            }
            handle_upload(client_socket, filename, file_size);
        } else if (command_type == "DOWNLOAD") {
            std::string filename;
            ss >> filename;
            if (ss.fail() || filename.empty()) {
                send_string(client_socket, "SERVER_ERROR Invalid DOWNLOAD command format\n");
                std::cerr << "  Invalid DOWNLOAD command from client " << client_socket << "\n";
                continue;
            }
            handle_download(client_socket, filename);
        } else if (command_type == "LIST") {
            handle_list(client_socket);
        } else if (command_type == "QUIT") {
            std::cout << "  Client " << client_socket << " requested QUIT.\n";
            client_active = false;
        } else {
            send_string(client_socket, "SERVER_ERROR Unknown command\n");
            std::cerr << "  Unknown command from client " << client_socket << ": " << command_type << "\n";
        }
    }

    closesocket(client_socket);
    std::cout << "Client disconnected: " << client_socket << ". Handler thread exiting.\n";
}

int main() {
    std::cout << "--- Simple FTP-like Server ---\n\n";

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

    // Optional: Allow socket reuse (useful for rapid restarts)
    int optval = 1;
    if (setsockopt(listen_socket, SOL_SOCKET, SO_REUSEADDR, (char*)&optval, sizeof(optval)) == SOCKET_ERROR) {
        std::cerr << "Warning: setsockopt SO_REUSEADDR failed: " << DL_ERROR() << "\n";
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

    std::cout << "Server listening on port " << port << " in directory: " << fs::current_path() << "\n";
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
        std::thread client_handler(handle_client, client_socket);
        client_handler.detach(); // Detach the thread to run independently
    }

    // This part might not be reached in an infinite server loop unless explicitly stopped
    closesocket(listen_socket);
    std::cout << "Server shutting down.\n";

    return 0;
}