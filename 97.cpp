#include <iostream>
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <map>
#include <algorithm> // For std::transform, std::find
#include <iomanip>   // For std::put_time
#include <ctime>     // For std::localtime, std::time_t
#include <set>       // For header keys to lower case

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
    #include <netdb.h>      // For getaddrinfo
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

// --- CachedResponse Struct ---
struct CachedResponse {
    std::string response_headers;
    std::string response_body;
    std::chrono::steady_clock::time_point timestamp;
    int max_age_seconds; // How long this response is valid in cache

    bool is_valid() const {
        if (max_age_seconds <= 0) return false; // Not cacheable or already expired
        auto now = std::chrono::steady_clock::now();
        auto elapsed_seconds = std::chrono::duration_cast<std::chrono::seconds>(now - timestamp).count();
        return elapsed_seconds < max_age_seconds;
    }
};

// --- HTTPProxy Class ---
class HTTPProxy {
public:
    /**
     * @brief Constructor for the HTTPProxy.
     * @param listen_port The port number the proxy will listen on.
     */
    HTTPProxy(int listen_port) : listen_port_(listen_port), listen_socket_(INVALID_SOCKET), running_(false) {
#ifdef _WIN32
        // Initialize Winsock
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
    }

    /**
     * @brief Destructor. Stops the proxy and cleans up resources.
     */
    ~HTTPProxy() {
        stop();
#ifdef _WIN32
        WSACleanup(); // Clean up Winsock
#endif
    }

    /**
     * @brief Starts the proxy server, binding to the specified port and listening for connections.
     */
    void start() {
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Proxy]: Starting on port " << listen_port_ << "...\n";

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
        server_addr.sin_port = htons(listen_port_);

        if (bind(listen_socket_, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Bind failed: " + get_last_error_string());
        }

        if (listen(listen_socket_, SOMAXCONN) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Listen failed: " + get_last_error_string());
        }

        std::cout << "[Proxy]: Listening for client connections.\n";
        running_ = true;

        while (running_.load()) {
            sockaddr_in client_addr;
            socklen_t client_addr_len = sizeof(client_addr);
            SOCKET client_socket = accept(listen_socket_, (sockaddr*)&client_addr, &client_addr_len);

            if (client_socket == INVALID_SOCKET) {
                if (!running_.load()) break; // Proxy is stopping
#ifdef _WIN32
                if (WSAGetLastError() == WSAEINTR) break;
#else
                if (errno == EINTR) break;
#endif
                std::lock_guard<std::mutex> lock_cerr(g_cout_mutex);
                std::cerr << "[Proxy]: Accept failed: " << get_last_error_string() << std::endl;
                continue;
            }

            char ip_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &(client_addr.sin_addr), ip_str, INET_ADDRSTRLEN);
            std::lock_guard<std::mutex> lock_cout(g_cout_mutex);
            std::cout << "[Proxy]: Client connected from " << ip_str << ":" << ntohs(client_addr.sin_port) << std::endl;

            client_threads_.emplace_back(std::thread(&HTTPProxy::_handle_client, this, client_socket));
        }
    }

    /**
     * @brief Stops the proxy server.
     */
    void stop() {
        if (!running_.exchange(false)) return;

        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Proxy]: Shutting down...\n";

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
        std::cout << "[Proxy]: Shut down complete.\n";
    }

private:
    int listen_port_;
    SOCKET listen_socket_;
    std::atomic<bool> running_;
    std::vector<std::thread> client_threads_;

    std::map<std::string, CachedResponse> cache_;
    std::mutex _cache_mutex_;

    /**
     * @brief Parses HTTP headers from a raw string.
     * @param raw_headers The raw header string (e.g., "Host: example.com\r\nContent-Length: 100\r\n").
     * @return A map of header names to values.
     */
    std::map<std::string, std::string> _parse_http_headers(const std::string& raw_headers) {
        std::map<std::string, std::string> parsed_headers;
        std::stringstream ss(raw_headers);
        std::string line;
        while (std::getline(ss, line) && !line.empty()) {
            line = trim(line);
            size_t colon_pos = line.find(':');
            if (colon_pos != std::string::npos) {
                std::string key = trim(line.substr(0, colon_pos));
                std::string value = trim(line.substr(colon_pos + 1));
                // Store header keys in a canonical form (e.g., lowercase) for easier lookup
                std::transform(key.begin(), key.end(), key.begin(), ::tolower);
                parsed_headers[key] = value;
            }
        }
        return parsed_headers;
    }

    /**
     * @brief Reads a full HTTP message (headers + body) from a socket.
     * @param sock The socket to read from.
     * @param raw_headers_out Output parameter for raw headers string.
     * @param body_out Output parameter for body string.
     * @param is_request True if reading a request, false if reading a response.
     * @return True on success, false on error.
     */
    bool _read_full_http_message(SOCKET sock, std::string& raw_headers_out, std::string& body_out, bool is_request) {
        std::string raw_message;
        char buffer[BUFFER_SIZE];
        int bytes_received;
        size_t header_end_pos = std::string::npos;
        
        // Read headers until \r\n\r\n
        while (running_.load()) {
            bytes_received = recv(sock, buffer, BUFFER_SIZE, 0);
            if (bytes_received <= 0) {
                // Client/server disconnected or error
                return false;
            }
            raw_message.append(buffer, bytes_received);
            header_end_pos = raw_message.find("\r\n\r\n");
            if (header_end_pos != std::string::npos) {
                break;
            }
            if (raw_message.length() > 64 * 1024) { // Prevent excessively large headers
                return false;
            }
        }

        raw_headers_out = raw_message.substr(0, header_end_pos);
        std::string remaining_data = raw_message.substr(header_end_pos + 4); // Skip "\r\n\r\n"

        // Parse headers to get Content-Length
        std::map<std::string, std::string> headers = _parse_http_headers(raw_headers_out);
        auto it_content_length = headers.find("content-length");
        
        if (it_content_length != headers.end()) {
            size_t content_length = std::stoul(it_content_length->second);
            body_out = remaining_data;

            // Read remaining body data
            while (body_out.length() < content_length && running_.load()) {
                bytes_received = recv(sock, buffer, BUFFER_SIZE, 0);
                if (bytes_received <= 0) {
                    return false;
                }
                body_out.append(buffer, bytes_received);
            }
            if (body_out.length() != content_length) {
                // Mismatch in Content-Length, might be an error or truncated data
                return false;
            }
        } else {
            // No Content-Length, so no body (or chunked encoding, which we don't handle)
            body_out = remaining_data; // Any data after headers that isn't part of body
        }
        return true;
    }

    /**
     * @brief Connects to a target server.
     * @param host The target hostname or IP.
     * @param port The target port.
     * @return The connected socket, or INVALID_SOCKET on failure.
     */
    SOCKET _connect_to_target(const std::string& host, int port) {
        SOCKET target_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (target_sock == INVALID_SOCKET) {
            return INVALID_SOCKET;
        }

        sockaddr_in target_addr;
        memset(&target_addr, 0, sizeof(target_addr));
        target_addr.sin_family = AF_INET;
        target_addr.sin_port = htons(port);

        // Resolve host
#ifdef _WIN32
        if (InetPton(AF_INET, host.c_str(), &(target_addr.sin_addr)) != 1) {
            HOSTENT* he = gethostbyname(host.c_str());
            if (he == NULL) {
                close_socket(target_sock);
                return INVALID_SOCKET;
            }
            target_addr.sin_addr = *(in_addr*)he->h_addr_list[0];
        }
#else
        if (inet_pton(AF_INET, host.c_str(), &(target_addr.sin_addr)) <= 0) {
            struct addrinfo hints, *res;
            memset(&hints, 0, sizeof(hints));
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            int status = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res);
            if (status != 0) {
                close_socket(target_sock);
                return INVALID_SOCKET;
            }
            target_addr = *(sockaddr_in*)res->ai_addr;
            freeaddrinfo(res);
        }
#endif

        if (connect(target_sock, (sockaddr*)&target_addr, sizeof(target_addr)) == SOCKET_ERROR) {
            close_socket(target_sock);
            return INVALID_SOCKET;
        }
        return target_sock;
    }

    /**
     * @brief Handles a single client connection, acting as a proxy.
     * @param client_socket The socket connected to the client.
     */
    void _handle_client(SOCKET client_socket) {
        std::string client_request_headers_raw;
        std::string client_request_body;
        std::string client_request_line;
        
        // Read client's request
        if (!_read_full_http_message(client_socket, client_request_headers_raw, client_request_body, true)) {
            _send_error_response(client_socket, "400 Bad Request", "Failed to read client request.\n");
            close_socket(client_socket);
            return;
        }

        std::stringstream ss_req_line(client_request_headers_raw);
        std::getline(ss_req_line, client_request_line);
        client_request_line = trim(client_request_line);

        std::map<std::string, std::string> client_headers = _parse_http_headers(client_request_headers_raw);

        std::string method, full_url, http_version;
        std::stringstream req_line_ss(client_request_line);
        req_line_ss >> method >> full_url >> http_version;

        if (!iequals(method, "GET")) { // Only cache GET requests for simplicity
            std::lock_guard<std::mutex> lock(g_cout_mutex);
            std::cout << "[Proxy]: Not a GET request (" << method << "), forwarding without caching: " << full_url << std::endl;
        }

        std::string cache_key = method + " " + full_url;
        CachedResponse cached_resp;
        bool served_from_cache = false;

        // Check cache for GET requests
        if (iequals(method, "GET")) {
            std::lock_guard<std::mutex> cache_lock(_cache_mutex_);
            auto it = cache_.find(cache_key);
            if (it != cache_.end() && it->second.is_valid()) {
                cached_resp = it->second;
                served_from_cache = true;
            }
        }

        if (served_from_cache) {
            std::lock_guard<std::mutex> lock(g_cout_mutex);
            std::cout << "[Proxy]: Served from cache: " << cache_key << std::endl;
            std::string full_response = cached_resp.response_headers + "\r\n\r\n" + cached_resp.response_body;
            send(client_socket, full_response.c_str(), full_response.length(), 0);
        } else {
            // Determine target host and port
            std::string target_host;
            int target_port = 80; // Default HTTP port

            auto it_host = client_headers.find("host");
            if (it_host != client_headers.end()) {
                target_host = it_host->second;
                size_t colon_pos = target_host.find(':');
                if (colon_pos != std::string::npos) {
                    target_port = std::stoi(target_host.substr(colon_pos + 1));
                    target_host = target_host.substr(0, colon_pos);
                }
            } else {
                // If no Host header, try to parse from full_url (e.g., "GET http://example.com/path HTTP/1.1")
                size_t proto_end = full_url.find("://");
                if (proto_end != std::string::npos) {
                    size_t host_start = proto_end + 3;
                    size_t path_start = full_url.find('/', host_start);
                    if (path_start == std::string::npos) path_start = full_url.length();
                    target_host = full_url.substr(host_start, path_start - host_start);
                    
                    size_t colon_pos = target_host.find(':');
                    if (colon_pos != std::string::npos) {
                        target_port = std::stoi(target_host.substr(colon_pos + 1));
                        target_host = target_host.substr(0, colon_pos);
                    }
                }
            }

            if (target_host.empty()) {
                _send_error_response(client_socket, "400 Bad Request", "Could not determine target host.\n");
                close_socket(client_socket);
                return;
            }

            std::lock_guard<std::mutex> lock(g_cout_mutex);
            std::cout << "[Proxy]: Forwarding " << method << " request to " << target_host << ":" << target_port << full_url << std::endl;

            // Connect to target server
            SOCKET target_sock = _connect_to_target(target_host, target_port);
            if (target_sock == INVALID_SOCKET) {
                std::cerr << "[Proxy]: Failed to connect to target " << target_host << ":" << target_port << std::endl;
                _send_error_response(client_socket, "502 Bad Gateway", "Could not connect to target server.\n");
                close_socket(client_socket);
                return;
            }

            // Construct request to send to target (remove proxy-specific headers if any)
            std::string request_to_target = client_request_headers_raw + "\r\n\r\n" + client_request_body;
            
            // Send request to target
            if (send(target_sock, request_to_target.c_str(), request_to_target.length(), 0) == SOCKET_ERROR) {
                std::cerr << "[Proxy]: Failed to send request to target: " << get_last_error_string() << std::endl;
                _send_error_response(client_socket, "502 Bad Gateway", "Failed to send request to target server.\n");
                close_socket(target_sock);
                close_socket(client_socket);
                return;
            }

            // Read response from target
            std::string target_response_headers_raw;
            std::string target_response_body;
            if (!_read_full_http_message(target_sock, target_response_headers_raw, target_response_body, false)) {
                std::cerr << "[Proxy]: Failed to read response from target: " << get_last_error_string() << std::endl;
                _send_error_response(client_socket, "502 Bad Gateway", "Failed to read response from target server.\n");
                close_socket(target_sock);
                close_socket(client_socket);
                return;
            }
            close_socket(target_sock);

            // Cache response if it's a GET request and cacheable
            if (iequals(method, "GET")) {
                std::map<std::string, std::string> response_headers = _parse_http_headers(target_response_headers_raw);
                int max_age = 0;
                auto it_cache_control = response_headers.find("cache-control");
                if (it_cache_control != response_headers.end()) {
                    size_t max_age_pos = it_cache_control->second.find("max-age=");
                    if (max_age_pos != std::string::npos) {
                        max_age = std::stoi(it_cache_control->second.substr(max_age_pos + 8));
                    }
                }

                if (max_age > 0) { // Only cache if max-age is positive
                    CachedResponse new_cached_resp;
                    new_cached_resp.response_headers = target_response_headers_raw;
                    new_cached_resp.response_body = target_response_body;
                    new_cached_resp.timestamp = std::chrono::steady_clock::now();
                    new_cached_resp.max_age_seconds = max_age;

                    std::lock_guard<std::mutex> cache_lock(_cache_mutex_);
                    cache_[cache_key] = new_cached_resp;
                    std::cout << "[Proxy]: Cached response for " << cache_key << " with max-age " << max_age << "s." << std::endl;
                } else {
                    std::cout << "[Proxy]: Not caching response for " << cache_key << " (max-age <= 0)." << std::endl;
                }
            }

            // Send target's response to client
            std::string full_response = target_response_headers_raw + "\r\n\r\n" + target_response_body;
            send(client_socket, full_response.c_str(), full_response.length(), 0);
        }

        close_socket(client_socket);
    }

    /**
     * @brief Sends an HTTP error response to the client.
     */
    void _send_error_response(SOCKET client_socket, const std::string& status_code, const std::string& message) {
        std::stringstream response_ss;
        response_ss << "HTTP/1.1 " << status_code << "\r\n";
        response_ss << "Content-Type: text/plain\r\n";
        response_ss << "Content-Length: " << message.length() << "\r\n";
        response_ss << "Connection: close\r\n";
        response_ss << "\r\n";
        response_ss << message;
        std::string response_str = response_ss.str();
        send(client_socket, response_str.c_str(), response_str.length(), 0);
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT HTTP Caching Proxy Server ---\n\n";

    const int proxy_port = 8081; // Choose a port for the proxy to listen on

    try {
        HTTPProxy proxy(proxy_port);
        std::thread proxy_thread([&]() {
            try {
                proxy.start();
            } catch (const std::exception& e) {
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cerr << "[Proxy Thread]: Error: " << e.what() << std::endl;
            }
        });

        std::cout << "\n[Main]: Proxy started on port " << proxy_port << ".\n";
        std::cout << "Configure your browser or curl to use this proxy (e.g., HTTP_PROXY=http://127.0.0.1:" << proxy_port << ")\n";
        std::cout << "Press Enter to stop the proxy.\n";
        std::cin.ignore();

        std::cout << "\n[Main]: Stopping proxy...\n";
        proxy.stop();
        if (proxy_thread.joinable()) {
            proxy_thread.join();
        }

    } catch (const std::exception& e) {
        std::cerr << "[Main]: Application Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}