#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string, std::getline
#include <vector>       // For std::vector
#include <cstring>      // For memset, strerror
#include <memory>       // For std::unique_ptr
#include <stdexcept>    // For std::runtime_error

// Platform-specific includes and definitions
#ifdef _WIN32
    #include <winsock2.h>   // For SOCKET, WSAStartup, WSACleanup, closesocket, etc.
    #include <ws2tcpip.h>   // For getaddrinfo, freeaddrinfo, inet_ntop
    #pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib
    using socklen_t = int; // Use int for socklen_t on Windows for compatibility
    #define DL_ERROR() ([&]() { \
        DWORD err = WSAGetLastError(); \
        LPSTR messageBuffer = nullptr; \
        size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, \
                                     NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, NULL); \
        std::string msg(messageBuffer, size); \
        LocalFree(messageBuffer); \
        return msg; \
    }())
#else
    #include <sys/socket.h> // For socket, connect, send, recv
    #include <netinet/in.h> // For sockaddr_in
    #include <arpa/inet.h>  // For inet_ntop
    #include <unistd.h>     // For close()
    #include <netdb.h>      // For getaddrinfo, freeaddrinfo, gai_strerror
    #include <errno.h>      // For errno
    // Define Windows-specific types/macros for Linux/macOS for portability
    #define INVALID_SOCKET -1
    #define SOCKET_ERROR   -1
    using SOCKET = int;     // SOCKET is int on Unix-like systems
    #define closesocket close // Alias closesocket to close for portability
    #define DL_ERROR() strerror(errno)
#endif

// Forward declaration for Winsock cleanup on Windows
#ifdef _WIN32
void cleanup_winsock() {
    WSACleanup();
}
#endif

// Structure to hold parsed URL components
struct ParsedUrl {
    std::string host;
    std::string path;
    std::string port;
};

// Function to parse the URL
ParsedUrl parseUrl(const std::string& url) {
    ParsedUrl parsed;
    std::string temp_url = url;

    // Handle "http://" prefix
    size_t protocol_pos = temp_url.find("http://");
    if (protocol_pos == 0) {
        temp_url = temp_url.substr(7); // Remove "http://"
    } else if (protocol_pos != std::string::npos) {
        throw std::runtime_error("Only http:// protocol is supported.");
    }

    // Find path
    size_t path_pos = temp_url.find('/');
    if (path_pos == std::string::npos) {
        parsed.host = temp_url;
        parsed.path = "/"; // Default path
    } else {
        parsed.host = temp_url.substr(0, path_pos);
        parsed.path = temp_url.substr(path_pos);
    }

    // Check for port in host (e.g., "localhost:8080")
    size_t port_pos = parsed.host.find(':');
    if (port_pos != std::string::npos) {
        parsed.port = parsed.host.substr(port_pos + 1);
        parsed.host = parsed.host.substr(0, port_pos);
    } else {
        parsed.port = "80"; // Default HTTP port
    }

    return parsed;
}

int main() {
    std::cout << "--- Simple HTTP GET Client (Raw Sockets) ---\n\n";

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

    std::string full_url;
    std::cout << "Enter the full URL (e.g., http://httpbin.org/get or http://example.com):\n";
    std::cout << "URL: ";
    std::getline(std::cin, full_url);

    ParsedUrl p_url;
    try {
        p_url = parseUrl(full_url);
    } catch (const std::runtime_error& e) {
        std::cerr << "Error parsing URL: " << e.what() << "\n";
        return 1;
    }

    std::cout << "Parsed URL:\n";
    std::cout << "  Host: " << p_url.host << "\n";
    std::cout << "  Port: " << p_url.port << "\n";
    std::cout << "  Path: " << p_url.path << "\n";

    SOCKET client_socket = INVALID_SOCKET;
    struct addrinfo hints, *res, *p;
    int status;

    // Set up hints for getaddrinfo
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;     // Allow IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM; // TCP stream socket
    hints.ai_protocol = IPPROTO_TCP; // TCP protocol

    // 2. Resolve server address and port
    std::cout << "\nResolving " << p_url.host << "...\n";
    status = getaddrinfo(p_url.host.c_str(), p_url.port.c_str(), &hints, &res);
    if (status != 0) {
        std::cerr << "Error: getaddrinfo failed: " << gai_strerror(status) << "\n";
        return 1;
    }

    // Use a unique_ptr to ensure freeaddrinfo is called
    std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> res_ptr(res, &freeaddrinfo);

    // 3. Loop through all the resolved addresses and connect to the first one that works
    for (p = res_ptr.get(); p != NULL; p = p->ai_next) {
        client_socket = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (client_socket == INVALID_SOCKET) {
            std::cerr << "Socket creation failed. Trying next address...\n";
            continue;
        }

        char ip_str[INET_ADDRSTRLEN];
        if (p->ai_family == AF_INET) {
            inet_ntop(AF_INET, &(((sockaddr_in*)p->ai_addr)->sin_addr), ip_str, INET_ADDRSTRLEN);
        } else if (p->ai_family == AF_INET6) {
            inet_ntop(AF_INET6, &(((sockaddr_in6*)p->ai_addr)->sin6_addr), ip_str, INET_ADDRSTRLEN);
        } else {
            std::strcpy(ip_str, "Unknown IP Family");
        }

        std::cout << "Attempting to connect to " << ip_str << ":" << p_url.port << "...\n";
        if (connect(client_socket, p->ai_addr, p->ai_addrlen) == SOCKET_ERROR) {
            std::cerr << "Connection failed: " << DL_ERROR() << ". Closing socket and trying next address...\n";
            closesocket(client_socket);
            client_socket = INVALID_SOCKET; // Reset socket to invalid for next attempt
            continue;
        }
        break; // If we reach here, we've successfully connected
    }

    if (client_socket == INVALID_SOCKET) {
        std::cerr << "Error: Unable to connect to any of the provided addresses.\n";
        return 1;
    }

    std::cout << "Successfully connected to the server!\n";

    // 4. Construct HTTP GET request
    std::string request_str = "GET " + p_url.path + " HTTP/1.1\r\n";
    request_str += "Host: " + p_url.host + "\r\n";
    request_str += "User-Agent: SiemensGPT-RawClient/1.0\r\n";
    request_str += "Accept: */*\r\n";
    request_str += "Connection: close\r\n"; // Important for simple clients to detect end of response
    request_str += "\r\n"; // End of headers

    std::cout << "\n--- Sending HTTP Request ---\n";
    std::cout << request_str; // Print the request we're sending

    // 5. Send the request
    int bytes_sent = send(client_socket, request_str.c_str(), request_str.length(), 0);
    if (bytes_sent == SOCKET_ERROR) {
        std::cerr << "Error: Send failed: " << DL_ERROR() << "\n";
        closesocket(client_socket);
        return 1;
    }
    std::cout << "Sent " << bytes_sent << " bytes.\n";

    // 6. Receive the HTTP response
    std::cout << "\n--- Receiving HTTP Response ---\n";
    std::string response_buffer;
    std::vector<char> recv_buf(4096); // 4KB buffer for receiving data
    int bytes_received;

    while ((bytes_received = recv(client_socket, recv_buf.data(), recv_buf.size(), 0)) > 0) {
        response_buffer.append(recv_buf.data(), bytes_received);
    }

    if (bytes_received == SOCKET_ERROR) {
        std::cerr << "Error: Receive failed: " << DL_ERROR() << "\n";
    } else if (bytes_received == 0) {
        std::cout << "Server closed connection.\n";
    }

    // 7. Print the complete response
    std::cout << "\n--- Complete HTTP Response ---\n";
    std::cout << response_buffer << "\n";

    // 8. Cleanup
    std::cout << "\nClosing socket.\n";
    closesocket(client_socket);

    std::cout << "\n--- Program Finished ---\n";
    return 0;
}