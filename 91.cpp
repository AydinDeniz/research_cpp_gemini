#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <random>
#include <chrono>
#include <stdexcept>
#include <algorithm> // For std::remove_if
#include <map>       // For MIME types
#include <cstdio>    // For remove()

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

// --- HTTPUploader Class ---
class HTTPUploader {
public:
    HTTPUploader() {
#ifdef _WIN32
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
    }

    ~HTTPUploader() {
#ifdef _WIN32
        WSACleanup();
#endif
    }

    /**
     * @brief Uploads a file to an HTTP server using POST multipart/form-data.
     * @param filepath The path to the file to upload.
     * @param host The hostname or IP address of the HTTP server.
     * @param port The port of the HTTP server (e.g., 80 for HTTP, 8080 for dev servers).
     * @param path The URL path for the upload endpoint (e.g., "/upload").
     * @param form_field_name The name of the form field for the file (e.g., "file").
     * @return The server's full HTTP response.
     * @throws std::runtime_error on network errors, file errors, or HTTP errors.
     */
    std::string upload_file(const std::string& filepath, const std::string& host, int port,
                            const std::string& path, const std::string& form_field_name = "file") {
        std::ifstream file_stream(filepath, std::ios::binary | std::ios::ate);
        if (!file_stream.is_open()) {
            throw std::runtime_error("Failed to open file: " + filepath);
        }
        std::streamsize file_size = file_stream.tellg();
        file_stream.seekg(0, std::ios::beg);

        if (file_size == 0) {
            throw std::runtime_error("File is empty: " + filepath);
        }

        std::string filename = filepath.substr(filepath.find_last_of("/\\") + 1);
        std::string mime_type = _get_mime_type(filename);
        std::string boundary = _generate_boundary();

        // Build the multipart body
        std::stringstream body_ss;
        body_ss << "--" << boundary << "\r\n";
        body_ss << "Content-Disposition: form-data; name=\"" << form_field_name << "\"; filename=\"" << filename << "\"\r\n";
        body_ss << "Content-Type: " << mime_type << "\r\n";
        body_ss << "\r\n"; // End of headers for this part

        std::string pre_file_body = body_ss.str();
        std::string post_file_body = "\r\n--" + boundary + "--\r\n";

        // Calculate total content length
        size_t total_content_length = pre_file_body.length() + file_size + post_file_body.length();

        // Build HTTP request headers
        std::stringstream request_ss;
        request_ss << "POST " << path << " HTTP/1.1\r\n";
        request_ss << "Host: " << host << "\r\n";
        request_ss << "User-Agent: SiemensGPT-HTTPUploader/1.0\r\n";
        request_ss << "Content-Type: multipart/form-data; boundary=" << boundary << "\r\n";
        request_ss << "Content-Length: " << total_content_length << "\r\n";
        request_ss << "Connection: close\r\n"; // Close connection after request
        request_ss << "\r\n"; // End of HTTP headers

        std::string request_headers = request_ss.str();

        SOCKET sock = INVALID_SOCKET;
        try {
            sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (sock == INVALID_SOCKET) {
                throw std::runtime_error("Socket creation failed: " + get_last_error_string());
            }

            sockaddr_in server_addr;
            memset(&server_addr, 0, sizeof(server_addr));
            server_addr.sin_family = AF_INET;
            server_addr.sin_port = htons(port);

            // Resolve host if it's a hostname, otherwise assume IP
            if (inet_pton(AF_INET, host.c_str(), &(server_addr.sin_addr)) <= 0) {
                // Not a direct IP, try DNS resolution (simplified, no full DNS client here)
                // For a real client, you'd use getaddrinfo()
                std::cerr << "Warning: Host '" << host << "' is not a direct IP. Attempting basic resolution (might fail).\n";
                // Fallback to a basic gethostbyname if available (deprecated, but simple for demo)
#ifdef _WIN32
                hostent* he = gethostbyname(host.c_str());
                if (he == NULL) {
                    throw std::runtime_error("Failed to resolve hostname: " + host + ". Error: " + get_last_error_string());
                }
                server_addr.sin_addr = *(in_addr*)he->h_addr_list[0];
#else
                struct addrinfo hints, *res;
                memset(&hints, 0, sizeof(hints));
                hints.ai_family = AF_INET;
                hints.ai_socktype = SOCK_STREAM;
                int status = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res);
                if (status != 0) {
                    throw std::runtime_error("Failed to resolve hostname: " + host + ". Error: " + gai_strerror(status));
                }
                server_addr = *(sockaddr_in*)res->ai_addr;
                freeaddrinfo(res);
#endif
            }

            if (connect(sock, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
                throw std::runtime_error("Connection failed to " + host + ":" + std::to_string(port) + ": " + get_last_error_string());
            }

            // Send headers
            if (send(sock, request_headers.c_str(), request_headers.length(), 0) == SOCKET_ERROR) {
                throw std::runtime_error("Failed to send HTTP headers: " + get_last_error_string());
            }

            // Send pre-file body part
            if (send(sock, pre_file_body.c_str(), pre_file_body.length(), 0) == SOCKET_ERROR) {
                throw std::runtime_error("Failed to send pre-file body: " + get_last_error_string());
            }

            // Send file content in chunks
            std::vector<char> file_buffer(BUFFER_SIZE);
            while (file_stream.read(file_buffer.data(), BUFFER_SIZE)) {
                if (send(sock, file_buffer.data(), file_stream.gcount(), 0) == SOCKET_ERROR) {
                    throw std::runtime_error("Failed to send file chunk: " + get_last_error_string());
                }
            }
            if (file_stream.gcount() > 0) { // Send last partial chunk
                 if (send(sock, file_buffer.data(), file_stream.gcount(), 0) == SOCKET_ERROR) {
                    throw std::runtime_error("Failed to send final file chunk: " + get_last_error_string());
                }
            }
            if (file_stream.bad()) {
                throw std::runtime_error("Error reading file during upload.");
            }

            // Send post-file body part (closing boundary)
            if (send(sock, post_file_body.c_str(), post_file_body.length(), 0) == SOCKET_ERROR) {
                throw std::runtime_error("Failed to send post-file body: " + get_last_error_string());
            }

            // Receive response
            std::string full_response;
            std::vector<char> response_chunk(BUFFER_SIZE);
            int bytes_received;
            while ((bytes_received = recv(sock, response_chunk.data(), BUFFER_SIZE - 1, 0)) > 0) {
                response_chunk[bytes_received] = '\0'; // Null-terminate for string append
                full_response.append(response_chunk.data(), bytes_received);
            }
            if (bytes_received == SOCKET_ERROR) {
                throw std::runtime_error("Error receiving response: " + get_last_error_string());
            }

            close_socket(sock);
            return full_response;

        } catch (const std::exception& e) {
            if (sock != INVALID_SOCKET) close_socket(sock);
            throw; // Re-throw the exception
        }
    }

private:
    /**
     * @brief Generates a unique boundary string for multipart/form-data.
     * @return A unique boundary string.
     */
    std::string _generate_boundary() const {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<long long> distrib(1000000000000000LL, 9999999999999999LL);
        return "------------------------" + std::to_string(distrib(gen));
    }

    /**
     * @brief Guesses the MIME type based on file extension. (Simplified)
     * @param filename The name of the file.
     * @return The guessed MIME type string.
     */
    std::string _get_mime_type(const std::string& filename) const {
        size_t dot_pos = filename.find_last_of('.');
        if (dot_pos == std::string::npos) return "application/octet-stream"; // Default binary

        std::string ext = filename.substr(dot_pos + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        static const std::map<std::string, std::string> mime_types = {
            {"txt", "text/plain"},
            {"html", "text/html"},
            {"css", "text/css"},
            {"js", "application/javascript"},
            {"json", "application/json"},
            {"xml", "application/xml"},
            {"jpg", "image/jpeg"},
            {"jpeg", "image/jpeg"},
            {"png", "image/png"},
            {"gif", "image/gif"},
            {"bmp", "image/bmp"},
            {"ico", "image/x-icon"},
            {"svg", "image/svg+xml"},
            {"pdf", "application/pdf"},
            {"zip", "application/zip"},
            {"tar", "application/x-tar"},
            {"gz", "application/gzip"},
            {"mp3", "audio/mpeg"},
            {"wav", "audio/wav"},
            {"mp4", "video/mp4"},
            {"avi", "video/x-msvideo"},
            {"doc", "application/msword"},
            {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
            {"xls", "application/vnd.ms-excel"},
            {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
            {"ppt", "application/vnd.ms-powerpoint"},
            {"pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"}
        };

        auto it = mime_types.find(ext);
        if (it != mime_types.end()) {
            return it->second;
        }
        return "application/octet-stream"; // Default for unknown types
    }
};

int main() {
    std::cout << "--- SiemensGPT HTTP File Uploader ---\n\n";

    HTTPUploader uploader;
    std::string file_to_upload = "test_upload.txt"; // Default test file
    std::string server_host = "127.0.0.1"; // Or "localhost"
    int server_port = 8080;
    std::string upload_path = "/upload";
    std::string form_field_name = "file";

    // --- Create a dummy file for upload ---
    std::ofstream dummy_file(file_to_upload);
    if (!dummy_file.is_open()) {
        std::cerr << "Error: Could not create dummy file '" << file_to_upload << "'." << std::endl;
        return 1;
    }
    dummy_file << "This is a test file uploaded by the SiemensGPT HTTP Uploader.\n";
    dummy_file << "Current time: " << std::chrono::system_clock::now().time_since_epoch().count() << "\n";
    dummy_file.close();
    std::cout << "Created dummy file: '" << file_to_upload << "' for upload.\n";

    std::cout << "\nEnsure you have an HTTP server running at " << server_host << ":" << server_port << upload_path << "\n";
    std::cout << "A simple Python Flask server example is provided in the comments.\n";
    std::cout << "Press Enter to start upload...\n";
    std::cin.ignore();

    try {
        std::cout << "Attempting to upload '" << file_to_upload << "' to " << server_host << ":" << server_port << upload_path << "...\n";
        std::string response = uploader.upload_file(file_to_upload, server_host, server_port, upload_path, form_field_name);
        
        std::cout << "\n--- Server Response ---\n";
        std::cout << response << std::endl;
        std::cout << "-----------------------\n";

        // Clean up the dummy file
        std::remove(file_to_upload.c_str());
        std::cout << "Removed dummy file: '" << file_to_upload << "'.\n";

    } catch (const std::exception& e) {
        std::cerr << "Upload Error: " << e.what() << std::endl;
        // Clean up the dummy file even on error
        std::remove(file_to_upload.c_str());
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}