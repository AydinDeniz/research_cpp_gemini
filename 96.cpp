#include <iostream>
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <fstream>    // For file operations
#include <map>        // For headers
#include <algorithm>  // For std::transform, std::find
#include <filesystem> // For creating directories (C++17)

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
    #include <cerrno>       // For errno
    #include <cstring>      // For strerror
#endif

// Define SOCKET_ERROR and INVALID_SOCKET for POSIX for consistent error checking
#ifndef _WIN32
    #define SOCKET_ERROR (-1)
    #define INVALID_SOCKET (-1)
    typedef int SOCKET; // Define SOCKET type for POSIX
#endif

const int BUFFER_SIZE = 4096; // Buffer size for receiving messages
std::mutex g_cout_mutex;      // Mutex to ensure thread-safe output to the console

// --- Platform-specific helper functions ---
void close_socket(SOCKET sock) {
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

std::string get_last_error_string() {
#ifdef _WIN32
    return std::to_string(WSAGetLastError());
#else
    return std::string(strerror(errno));
#endif
}

// --- Utility functions ---
// Trim whitespace from string
std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\n\r");
    if (std::string::npos == first) {
        return str;
    }
    size_t last = str.find_last_not_of(" \t\n\r");
    return str.substr(first, (last - first + 1));
}

// Case-insensitive string comparison
bool iequals(const std::string& a, const std::string& b) {
    return std::equal(a.begin(), a.end(),
                      b.begin(), b.end(),
                      [](char a, char b) {
                          return std::tolower(a) == std::tolower(b);
                      });
}

// --- HTTPServer Class ---
class HTTPServer {
public:
    /**
     * @brief Constructor for the HTTPServer.
     * @param port The port number to listen on.
     * @param upload_directory The directory where uploaded files will be saved.
     */
    HTTPServer(int port, const std::string& upload_directory)
        : port_(port), listen_socket_(INVALID_SOCKET), running_(false), upload_directory_(upload_directory) {
#ifdef _WIN32
        // Initialize Winsock
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
        // Ensure upload directory exists
        if (!std::filesystem::exists(upload_directory_)) {
            std::filesystem::create_directories(upload_directory_);
            std::lock_guard<std::mutex> lock(g_cout_mutex);
            std::cout << "[Server]: Created upload directory: " << upload_directory_ << std::endl;
        }
    }

    /**
     * @brief Destructor. Stops the server and cleans up resources.
     */
    ~HTTPServer() {
        stop();
#ifdef _WIN32
        WSACleanup(); // Clean up Winsock
#endif
    }

    /**
     * @brief Starts the server, binding to the specified port and listening for connections.
     */
    void start() {
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Server]: Starting on port " << port_ << ", upload directory: " << upload_directory_ << "...\n";

        listen_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_socket_ == INVALID_SOCKET) {
            throw std::runtime_error("Socket creation failed: " + get_last_error_string());
        }

        int opt = 1;
        setsockopt(listen_socket_, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

        sockaddr_in server_addr;
        memset(&server_addr, 0, sizeof(server_addr));
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY;
        server_addr.sin_port = htons(port_);

        if (bind(listen_socket_, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Bind failed: " + get_last_error_string());
        }

        if (listen(listen_socket_, SOMAXCONN) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Listen failed: " + get_last_error_string());
        }

        std::cout << "[Server]: Listening for connections.\n";
        running_ = true;

        while (running_.load()) {
            sockaddr_in client_addr;
            socklen_t client_addr_len = sizeof(client_addr);
            SOCKET client_socket = accept(listen_socket_, (sockaddr*)&client_addr, &client_addr_len);

            if (client_socket == INVALID_SOCKET) {
                if (!running_.load()) break; // Server is stopping
#ifdef _WIN32
                if (WSAGetLastError() == WSAEINTR) break;
#else
                if (errno == EINTR) break;
#endif
                std::lock_guard<std::mutex> lock_cerr(g_cout_mutex);
                std::cerr << "[Server]: Accept failed: " << get_last_error_string() << std::endl;
                continue;
            }

            char ip_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &(client_addr.sin_addr), ip_str, INET_ADDRSTRLEN);
            std::lock_guard<std::mutex> lock_cout(g_cout_mutex);
            std::cout << "[Server]: Client connected from " << ip_str << ":" << ntohs(client_addr.sin_port) << std::endl;

            client_threads_.emplace_back(std::thread(&HTTPServer::_handle_client, this, client_socket));
        }
    }

    /**
     * @brief Stops the server.
     */
    void stop() {
        if (!running_.exchange(false)) return;

        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Server]: Shutting down...\n";

        if (listen_socket_ != INVALID_SOCKET) {
            close_socket(listen_socket_);
            listen_socket_ = INVALID_SOCKET;
        }

        for (auto& thread : client_threads_) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        client_threads_.clear();
        std::cout << "[Server]: Shut down complete.\n";
    }

private:
    int port_;
    SOCKET listen_socket_;
    std::atomic<bool> running_;
    std::vector<std::thread> client_threads_;
    std::string upload_directory_;

    /**
     * @brief Sends an HTTP response to the client.
     * @param client_socket The client socket.
     * @param status_code The HTTP status code (e.g., "200 OK").
     * @param content The response body content.
     * @param content_type The Content-Type header value.
     */
    void _send_response(SOCKET client_socket, const std::string& status_code, const std::string& content, const std::string& content_type = "text/plain") {
        std::stringstream response_ss;
        response_ss << "HTTP/1.1 " << status_code << "\r\n";
        response_ss << "Content-Type: " << content_type << "\r\n";
        response_ss << "Content-Length: " << content.length() << "\r\n";
        response_ss << "Connection: close\r\n";
        response_ss << "\r\n";
        response_ss << content;

        std::string response_str = response_ss.str();
        send(client_socket, response_str.c_str(), response_str.length(), 0);
    }

    /**
     * @brief Reads the full HTTP request (headers + body) from the client.
     * @param client_socket The client socket.
     * @param request_line Output parameter for the request line.
     * @param headers Output parameter for parsed headers.
     * @param body Output parameter for the request body.
     * @return True on success, false on error.
     */
    bool _read_full_request(SOCKET client_socket, std::string& request_line, std::map<std::string, std::string>& headers, std::string& body) {
        std::string raw_request;
        char buffer[BUFFER_SIZE];
        int bytes_received;
        size_t header_end_pos = std::string::npos;
        
        // Read headers until \r\n\r\n
        while (running_.load()) {
            bytes_received = recv(client_socket, buffer, BUFFER_SIZE, 0);
            if (bytes_received <= 0) {
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cerr << "[Server]: Client disconnected or recv error: " << get_last_error_string() << std::endl;
                return false;
            }
            raw_request.append(buffer, bytes_received);
            header_end_pos = raw_request.find("\r\n\r\n");
            if (header_end_pos != std::string::npos) {
                break;
            }
            // Prevent excessively large headers
            if (raw_request.length() > 16 * 1024) { // Max 16KB headers
                 std::lock_guard<std::mutex> lock(g_cout_mutex);
                 std::cerr << "[Server]: Too large headers from client." << std::endl;
                 return false;
            }
        }

        // Extract headers and request line
        std::string header_part = raw_request.substr(0, header_end_pos);
        std::stringstream ss(header_part);
        std::string line;

        std::getline(ss, request_line); // First line is request line
        request_line = trim(request_line);

        while (std::getline(ss, line) && !line.empty()) {
            line = trim(line);
            size_t colon_pos = line.find(':');
            if (colon_pos != std::string::npos) {
                std::string key = trim(line.substr(0, colon_pos));
                std::string value = trim(line.substr(colon_pos + 1));
                headers[key] = value;
            }
        }

        // Read body if Content-Length is present
        auto it_content_length = headers.find("Content-Length");
        if (it_content_length != headers.end()) {
            size_t content_length = std::stoul(it_content_length->second);
            size_t body_start_pos = header_end_pos + 4; // Skip "\r\n\r\n"
            
            // If we already received part of the body with the headers
            if (raw_request.length() > body_start_pos) {
                body = raw_request.substr(body_start_pos);
            }

            // Read remaining body data
            while (body.length() < content_length && running_.load()) {
                bytes_received = recv(client_socket, buffer, BUFFER_SIZE, 0);
                if (bytes_received <= 0) {
                    std::lock_guard<std::mutex> lock(g_cout_mutex);
                    std::cerr << "[Server]: Client disconnected or recv error while reading body: " << get_last_error_string() << std::endl;
                    return false;
                }
                body.append(buffer, bytes_received);
            }
            // Ensure body size matches Content-Length exactly
            if (body.length() != content_length) {
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cerr << "[Server]: Mismatch in Content-Length. Expected " << content_length << ", got " << body.length() << std::endl;
                return false;
            }
        }
        return true;
    }

    /**
     * @brief Handles a single client connection.
     * @param client_socket The socket connected to the client.
     */
    void _handle_client(SOCKET client_socket) {
        std::string request_line;
        std::map<std::string, std::string> headers;
        std::string request_body;

        if (!_read_full_request(client_socket, request_line, headers, request_body)) {
            _send_response(client_socket, "400 Bad Request", "Failed to read request.\n");
            close_socket(client_socket);
            return;
        }

        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Server]: Received request line: " << request_line << std::endl;
        // For debugging: print headers
        // for (const auto& header : headers) {
        //     std::cout << "  Header: " << header.first << ": " << header.second << std::endl;
        // }

        std::stringstream request_line_ss(request_line);
        std::string method, path, http_version;
        request_line_ss >> method >> path >> http_version;

        if (iequals(method, "POST")) {
            auto it_content_type = headers.find("Content-Type");
            if (it_content_type == headers.end()) {
                _send_response(client_socket, "400 Bad Request", "Missing Content-Type header.\n");
                close_socket(client_socket);
                return;
            }

            std::string content_type = it_content_type->second;
            if (content_type.rfind("multipart/form-data", 0) == 0) { // Starts with "multipart/form-data"
                size_t boundary_pos = content_type.find("boundary=");
                if (boundary_pos == std::string::npos) {
                    _send_response(client_socket, "400 Bad Request", "Multipart/form-data missing boundary.\n");
                    close_socket(client_socket);
                    return;
                }
                std::string boundary = "--" + content_type.substr(boundary_pos + 9);
                
                // Find the file part in the body
                size_t file_part_start = request_body.find(boundary);
                if (file_part_start == std::string::npos) {
                    _send_response(client_socket, "400 Bad Request", "File part boundary not found.\n");
                    close_socket(client_socket);
                    return;
                }
                file_part_start += boundary.length() + 2; // +2 for \r\n

                size_t file_part_end = request_body.find(boundary, file_part_start);
                if (file_part_end == std::string::npos) {
                    _send_response(client_socket, "400 Bad Request", "Closing file part boundary not found.\n");
                    close_socket(client_socket);
                    return;
                }

                std::string file_part = request_body.substr(file_part_start, file_part_end - file_part_start);
                
                // Extract filename and actual file data
                size_t disp_start = file_part.find("Content-Disposition:");
                size_t disp_end = file_part.find("\r\n\r\n", disp_start);
                if (disp_start == std::string::npos || disp_end == std::string::npos) {
                    _send_response(client_socket, "400 Bad Request", "Content-Disposition not found in file part.\n");
                    close_socket(client_socket);
                    return;
                }

                std::string disp_header = file_part.substr(disp_start, disp_end - disp_start);
                size_t filename_key_pos = disp_header.find("filename=\"");
                std::string filename;
                if (filename_key_pos != std::string::npos) {
                    filename_key_pos += 10; // Length of "filename=\""
                    size_t filename_end_pos = disp_header.find("\"", filename_key_pos);
                    if (filename_end_pos != std::string::npos) {
                        filename = disp_header.substr(filename_key_pos, filename_end_pos - filename_key_pos);
                    }
                }

                if (filename.empty()) {
                    _send_response(client_socket, "400 Bad Request", "Filename not found in Content-Disposition.\n");
                    close_socket(client_socket);
                    return;
                }

                // Sanitize filename to prevent path traversal
                filename = filename.substr(filename.find_last_of("/\\") + 1); // Get base name
                if (filename.empty() || filename == "." || filename == "..") {
                     _send_response(client_socket, "400 Bad Request", "Invalid filename.\n");
                    close_socket(client_socket);
                    return;
                }

                size_t file_data_start = disp_end + 4; // Skip \r\n\r\n
                size_t file_data_end = file_part.rfind("\r\n", file_part.length() - 1); // Find the \r\n before the boundary
                if (file_data_end == std::string::npos || file_data_end < file_data_start) {
                    _send_response(client_socket, "400 Bad Request", "File data not found or malformed.\n");
                    close_socket(client_socket);
                    return;
                }

                std::string file_data = file_part.substr(file_data_start, file_data_end - file_data_start);
                
                std::string full_filepath = upload_directory_ + "/" + filename;
                std::ofstream outfile(full_filepath, std::ios::binary);
                if (!outfile.is_open()) {
                    std::lock_guard<std::mutex> lock_cerr(g_cout_mutex);
                    std::cerr << "[Server]: Failed to open file for writing: " << full_filepath << std::endl;
                    _send_response(client_socket, "500 Internal Server Error", "Failed to save file on server.\n");
                    close_socket(client_socket);
                    return;
                }
                outfile.write(file_data.c_str(), file_data.length());
                outfile.close();

                std::lock_guard<std::mutex> lock_cout(g_cout_mutex);
                std::cout << "[Server]: Successfully uploaded file: " << filename << " (" << file_data.length() << " bytes) to " << full_filepath << std::endl;
                _send_response(client_socket, "200 OK", "File uploaded successfully: " + filename + "\n");

            } else {
                _send_response(client_socket, "400 Bad Request", "Unsupported Content-Type for POST request.\n");
            }
        } else if (iequals(method, "GET")) {
            // Basic GET handler for testing server status
            _send_response(client_socket, "200 OK", "HTTP Server is running. Send a POST request with multipart/form-data to upload files.\n");
        } else {
            _send_response(client_socket, "405 Method Not Allowed", "Only POST and GET methods are supported.\n");
        }

        close_socket(client_socket);
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT HTTP File Upload Server ---\n\n";

    const int server_port = 8080;
    const std::string upload_dir = "uploads";

    try {
        HTTPServer server(server_port, upload_dir);
        std::thread server_thread([&]() {
            try {
                server.start();
            } catch (const std::exception& e) {
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cerr << "[Server Thread]: Error: " << e.what() << std::endl;
            }
        });

        std::cout << "\n[Main]: Server started. Press Enter to stop.\n";
        std::cin.ignore();

        std::cout << "\n[Main]: Stopping server...\n";
        server.stop();
        if (server_thread.joinable()) {
            server_thread.join();
        }

    } catch (const std::exception& e) {
        std::cerr << "[Main]: Application Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}