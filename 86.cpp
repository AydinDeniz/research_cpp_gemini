#include <iostream>
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <numeric> // For std::iota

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
/**
 * @brief Closes a socket in a platform-agnostic way.
 * @param sock The socket to close.
 */
void close_socket(SOCKET sock) {
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

/**
 * @brief Retrieves the last socket error as a string in a platform-agnostic way.
 * @return A string representation of the last socket error.
 */
std::string get_last_error_string() {
#ifdef _WIN32
    return std::to_string(WSAGetLastError());
#else
    return std::string(strerror(errno));
#endif
}

// --- CounterServer Class ---
class CounterServer {
public:
    /**
     * @brief Constructor for the CounterServer.
     * @param port The port number to listen on.
     */
    CounterServer(int port) : port_(port), counter_(0), listen_socket_(INVALID_SOCKET), running_(false) {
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
     * @brief Destructor. Stops the server and cleans up resources.
     */
    ~CounterServer() {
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
        std::cout << "[Server]: Starting on port " << port_ << "...\n";

        listen_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_socket_ == INVALID_SOCKET) {
            throw std::runtime_error("Socket creation failed: " + get_last_error_string());
        }

        int opt = 1;
        if (setsockopt(listen_socket_, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt)) == SOCKET_ERROR) {
            std::cerr << "[Server]: Warning: Failed to set SO_REUSEADDR: " << get_last_error_string() << std::endl;
        }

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
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cerr << "[Server]: Accept failed: " << get_last_error_string() << std::endl;
                continue;
            }

            char ip_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &(client_addr.sin_addr), ip_str, INET_ADDRSTRLEN);
            std::string client_ip = ip_str;
            int client_port = ntohs(client_addr.sin_port);

            std::lock_guard<std::mutex> lock(g_cout_mutex);
            std::cout << "[Server]: Client connected: " << client_ip << ":" << client_port << std::endl;

            client_threads_.emplace_back(std::thread(&CounterServer::_handle_client, this, client_socket, client_ip, client_port));
        }
    }

    /**
     * @brief Stops the server.
     */
    void stop() {
        if (!running_.exchange(false)) return; // Already stopped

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
    std::atomic<long long> counter_;
    SOCKET listen_socket_;
    std::atomic<bool> running_;
    std::vector<std::thread> client_threads_;

    /**
     * @brief Handles communication with a single client.
     * @param client_socket The socket connected to the client.
     * @param client_ip The IP address of the client.
     * @param client_port The port of the client.
     */
    void _handle_client(SOCKET client_socket, const std::string& client_ip, int client_port) {
        std::vector<char> buffer(BUFFER_SIZE);
        std::string request_buffer;

        while (running_.load()) {
            int bytes_received = recv(client_socket, buffer.data(), BUFFER_SIZE - 1, 0);

            if (bytes_received > 0) {
                request_buffer.append(buffer.data(), bytes_received);
                size_t newline_pos;
                while ((newline_pos = request_buffer.find('\n')) != std::string::npos) {
                    std::string command = request_buffer.substr(0, newline_pos);
                    request_buffer.erase(0, newline_pos + 1);

                    std::string response_msg;
                    if (command == "INCREMENT") {
                        long long new_val = counter_.fetch_add(1) + 1; // fetch_add returns old value
                        response_msg = "OK " + std::to_string(new_val) + "\n";
                        std::lock_guard<std::mutex> lock(g_cout_mutex);
                        std::cout << "[Server]: Client " << client_ip << ":" << client_port << " incremented counter to " << new_val << std::endl;
                    } else if (command == "GET") {
                        long long current_val = counter_.load();
                        response_msg = "VALUE " + std::to_string(current_val) + "\n";
                        std::lock_guard<std::mutex> lock(g_cout_mutex);
                        std::cout << "[Server]: Client " << client_ip << ":" << client_port << " requested counter: " << current_val << std::endl;
                    } else {
                        response_msg = "ERROR Unknown command\n";
                        std::lock_guard<std::mutex> lock(g_cout_mutex);
                        std::cerr << "[Server]: Client " << client_ip << ":" << client_port << " sent unknown command: " << command << std::endl;
                    }
                    send(client_socket, response_msg.c_str(), response_msg.length(), 0);
                }
            } else if (bytes_received == 0) {
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cout << "[Server]: Client " << client_ip << ":" << client_port << " disconnected.\n";
                break;
            } else {
                bool is_benign_error = false;
#ifdef _WIN32
                int error_code = WSAGetLastError();
                if (error_code == WSAEINTR || error_code == WSAECONNRESET) { is_benign_error = true; }
#else
                if (errno == EINTR || errno == ECONNRESET) { is_benign_error = true; }
#endif
                if (!is_benign_error) {
                    std::lock_guard<std::mutex> lock(g_cout_mutex);
                    std::cerr << "[Server]: Receive error from " << client_ip << ":" << client_port << ": " << get_last_error_string() << std::endl;
                }
                break;
            }
        }
        close_socket(client_socket);
    }
};

// --- CounterClient Class ---
class CounterClient {
public:
    CounterClient(const std::string& host, int port) : host_(host), port_(port) {
#ifdef _WIN32
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
    }

    ~CounterClient() {
#ifdef _WIN32
        WSACleanup();
#endif
    }

    /**
     * @brief Increments the counter on the server.
     * @return The new value of the counter.
     */
    long long increment() {
        std::string response = _send_request("INCREMENT\n");
        if (response.rfind("OK ", 0) == 0) {
            return std::stoll(response.substr(3));
        }
        throw std::runtime_error("Increment failed: " + response);
    }

    /**
     * @brief Gets the current value of the counter from the server.
     * @return The current value of the counter.
     */
    long long get_value() {
        std::string response = _send_request("GET\n");
        if (response.rfind("VALUE ", 0) == 0) {
            return std::stoll(response.substr(6));
        }
        throw std::runtime_error("Get value failed: " + response);
    }

private:
    std::string host_;
    int port_;

    /**
     * @brief Sends a request to the server and receives the response.
     * @param request The request string to send.
     * @return The server's response string.
     */
    std::string _send_request(const std::string& request) {
        SOCKET sock = INVALID_SOCKET;
        try {
            sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (sock == INVALID_SOCKET) {
                throw std::runtime_error("Socket creation failed: " + get_last_error_string());
            }

            sockaddr_in server_addr;
            memset(&server_addr, 0, sizeof(server_addr));
            server_addr.sin_family = AF_INET;
            server_addr.sin_port = htons(port_);

            if (inet_pton(AF_INET, host_.c_str(), &(server_addr.sin_addr)) <= 0) {
                throw std::runtime_error("Invalid address/Address not supported: " + host_);
            }

            if (connect(sock, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
                throw std::runtime_error("Connection failed: " + get_last_error_string());
            }

            if (send(sock, request.c_str(), request.length(), 0) == SOCKET_ERROR) {
                throw std::runtime_error("Send failed: " + get_last_error_string());
            }

            std::vector<char> buffer(BUFFER_SIZE);
            std::string response_buffer;
            int bytes_received = recv(sock, buffer.data(), BUFFER_SIZE - 1, 0);
            if (bytes_received > 0) {
                response_buffer.append(buffer.data(), bytes_received);
                // Assume response ends with newline. For robustness, one might read until newline.
                if (!response_buffer.empty() && response_buffer.back() == '\n') {
                    response_buffer.pop_back(); // Remove trailing newline
                }
            } else if (bytes_received == 0) {
                throw std::runtime_error("Server closed connection unexpectedly.");
            } else {
                throw std::runtime_error("Receive failed: " + get_last_error_string());
            }
            close_socket(sock);
            return response_buffer;

        } catch (const std::exception& e) {
            if (sock != INVALID_SOCKET) close_socket(sock);
            throw; // Re-throw the exception
        }
    }
};

// --- Client Worker Function ---
void client_worker(int client_id, const std::string& host, int port, std::atomic<bool>& running) {
    try {
        CounterClient client(host, port);
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Client " << client_id << "]: Started.\n";

        for (int i = 0; i < 5 && running.load(); ++i) { // Perform 5 operations
            if (i % 2 == 0) { // Increment
                long long new_val = client.increment();
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cout << "[Client " << client_id << "]: Incremented. New value: " << new_val << std::endl;
            } else { // Get
                long long current_val = client.get_value();
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cout << "[Client " << client_id << "]: Got value: " << current_val << std::endl;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(200 + client_id * 50)); // Simulate some work
        }
    } catch (const std::exception& e) {
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cerr << "[Client " << client_id << "]: Error: " << e.what() << std::endl;
    }
    std::lock_guard<std::mutex> lock(g_cout_mutex);
    std::cout << "[Client " << client_id << "]: Finished.\n";
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Distributed Counter ---\n\n";

    const std::string server_host = "127.0.0.1"; // Localhost
    const int server_port = 12345;
    const int num_clients = 3;

    std::atomic<bool> running(true);

    try {
        // Start the server in a separate thread
        CounterServer server(server_port);
        std::thread server_thread([&]() {
            try {
                server.start();
            } catch (const std::exception& e) {
                std::lock_guard<std::mutex> lock(g_cout_mutex);
                std::cerr << "[Server Thread]: Error: " << e.what() << std::endl;
            }
        });

        // Give the server a moment to start up
        std::this_thread::sleep_for(std::chrono::seconds(1));

        // Start multiple client threads
        std::vector<std::thread> client_threads;
        for (int i = 0; i < num_clients; ++i) {
            client_threads.emplace_back(client_worker, i + 1, server_host, server_port, std::ref(running));
        }

        // Wait for client threads to finish their operations
        for (auto& t : client_threads) {
            if (t.joinable()) {
                t.join();
            }
        }

        std::cout << "\n[Main]: All clients finished. Stopping server...\n";
        server.stop(); // Signal server to stop
        if (server_thread.joinable()) {
            server_thread.join(); // Wait for server thread to finish
        }

    } catch (const std::exception& e) {
        std::cerr << "[Main]: Application Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}