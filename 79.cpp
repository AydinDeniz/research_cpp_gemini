#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string, std::getline
#include <vector>    // For std::vector
#include <thread>    // For std::thread, std::this_thread::sleep_for
#include <mutex>     // For std::mutex, std::lock_guard
#include <atomic>    // For std::atomic<bool>
#include <map>       // For std::map (method registry)
#include <functional>// For std::function
#include <stdexcept> // For std::runtime_error
#include <sstream>   // For std::stringstream
#include <chrono>    // For std::chrono::milliseconds
#include <cstring>   // For memset

// Include nlohmann/json library
// You need to download this single-header file and place it in your project directory
// GitHub: https://github.com/nlohmann/json
#include "json.hpp"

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
#endif

// Define SOCKET_ERROR and INVALID_SOCKET for POSIX for consistent error checking
#ifndef _WIN32
    #define SOCKET_ERROR (-1)
    #define INVALID_SOCKET (-1)
    typedef int SOCKET; // Define SOCKET type for POSIX
#endif

const int BUFFER_SIZE = 4096; // Buffer size for receiving messages
std::mutex cout_mutex; // Mutex to ensure thread-safe output to the console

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

// --- JSON-RPC 2.0 Error Codes ---
enum JsonRpcError {
    PARSE_ERROR = -32700,
    INVALID_REQUEST = -32600,
    METHOD_NOT_FOUND = -32601,
    INVALID_PARAMS = -32602,
    INTERNAL_ERROR = -32603
};

// --- JSON-RPC Method Registry Type ---
using JsonRpcMethod = std::function<nlohmann::json(const nlohmann::json&)>;

/**
 * @brief Implements a multithreaded JSON-RPC 2.0 server over TCP.
 */
class JsonRpcServer {
public:
    /**
     * @brief Constructor: Initializes platform-specific socket library (Winsock on Windows).
     * @throws std::runtime_error if socket initialization fails.
     */
    JsonRpcServer() : listen_socket_(INVALID_SOCKET), running_(false) {
#ifdef _WIN32
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
    }

    /**
     * @brief Destructor: Stops the server and cleans up socket library.
     */
    ~JsonRpcServer() {
        stop(); // Ensure server is stopped and resources are cleaned up
#ifdef _WIN32
        WSACleanup(); // Clean up Winsock on Windows
#endif
    }

    /**
     * @brief Registers a C++ function as an RPC method.
     * @param method_name The name of the method as it will appear in JSON-RPC requests.
     * @param func The C++ function to execute when this method is called.
     */
    void register_method(const std::string& method_name, JsonRpcMethod func) {
        std::lock_guard<std::mutex> lock(methods_mutex_);
        methods_[method_name] = func;
        std::lock_guard<std::mutex> clog_lock(cout_mutex);
        std::cout << "Registered RPC method: " << method_name << std::endl;
    }

    /**
     * @brief Starts the server, binding to a port and listening for connections.
     * @param port The port number to listen on.
     * @throws std::runtime_error if any socket operation fails.
     */
    void start(int port) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Starting JSON-RPC server on port " << port << "..." << std::endl;

        // 1. Create a TCP socket
        listen_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_socket_ == INVALID_SOCKET) {
            throw std::runtime_error("Socket creation failed: " + get_last_error_string());
        }

        // Optional: Set SO_REUSEADDR to allow binding to the same port quickly after restart
        int opt = 1;
        if (setsockopt(listen_socket_, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt)) == SOCKET_ERROR) {
            std::cerr << "Warning: Failed to set SO_REUSEADDR: " << get_last_error_string() << std::endl;
        }

        // 2. Bind the socket to an IP address and port
        sockaddr_in server_addr;
        memset(&server_addr, 0, sizeof(server_addr));
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY; // Listen on all available network interfaces
        server_addr.sin_port = htons(port);

        if (bind(listen_socket_, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Bind failed: " + get_last_error_string());
        }

        // 3. Start listening for incoming connections
        if (listen(listen_socket_, SOMAXCONN) == SOCKET_ERROR) {
            close_socket(listen_socket_);
            throw std::runtime_error("Listen failed: " + get_last_error_string());
        }

        std::cout << "Server listening for incoming connections." << std::endl;
        running_ = true;

        // Main server loop: accept new clients
        while (running_.load()) {
            sockaddr_in client_addr;
            socklen_t client_addr_len = sizeof(client_addr);
            SOCKET client_socket = accept(listen_socket_, (sockaddr*)&client_addr, &client_addr_len);

            if (client_socket == INVALID_SOCKET) {
                // Check if the server is intentionally shutting down
                if (!running_.load()) {
                    break; // Server is stopping, exit accept loop
                }
#ifdef _WIN32
                if (WSAGetLastError() == WSAEINTR) { // Interrupted system call, likely by closesocket in stop()
                    break;
                }
#else
                if (errno == EINTR) { // Interrupted system call, likely by close() in stop()
                    break;
                }
#endif
                std::lock_guard<std::mutex> clog_lock(cout_mutex);
                std::cerr << "Accept failed: " << get_last_error_string() << std::endl;
                continue;
            }

            // Get client IP and port
            char ip_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &(client_addr.sin_addr), ip_str, INET_ADDRSTRLEN);
            std::string client_ip = ip_str;
            int client_port = ntohs(client_addr.sin_port);

            std::lock_guard<std::mutex> clog_lock(cout_mutex);
            std::cout << "New client connected: " << client_ip << ":" << client_port << std::endl;

            // Start a new thread to handle communication with this client
            client_threads_.emplace_back(std::thread(&JsonRpcServer::handle_client, this, client_socket, client_ip, client_port));
        }
    }

    /**
     * @brief Stops the server, closes all sockets, and joins all client threads.
     */
    void stop() {
        if (!running_.exchange(false)) { // Atomically set running_ to false and check its previous value
            return; // Already stopped
        }

        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Shutting down server..." << std::endl;

        // Close the listening socket first to unblock accept()
        if (listen_socket_ != INVALID_SOCKET) {
            close_socket(listen_socket_);
            listen_socket_ = INVALID_SOCKET;
        }

        // Join all client handler threads
        for (auto& thread : client_threads_) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        client_threads_.clear();

        std::cout << "Server stopped." << std::endl;
    }

private:
    SOCKET listen_socket_;
    std::atomic<bool> running_;
    std::vector<std::thread> client_threads_;
    std::map<std::string, JsonRpcMethod> methods_;
    std::mutex methods_mutex_; // Protects access to 'methods_' map

    /**
     * @brief Handles a single client connection in a dedicated thread.
     * @param client_socket The socket connected to the client.
     * @param client_ip The IP address of the client.
     * @param client_port The port of the client.
     */
    void handle_client(SOCKET client_socket, const std::string& client_ip, int client_port) {
        std::vector<char> buffer(BUFFER_SIZE);
        std::string incoming_data_buffer; // To accumulate partial JSON messages

        while (running_.load()) {
            memset(buffer.data(), 0, BUFFER_SIZE); // Clear buffer
            int bytes_received = recv(client_socket, buffer.data(), BUFFER_SIZE - 1, 0);

            if (bytes_received > 0) {
                incoming_data_buffer.append(buffer.data(), bytes_received);
                
                // Process all complete JSON messages in the buffer
                size_t json_start = 0;
                while (json_start < incoming_data_buffer.length()) {
                    try {
                        nlohmann::json request_json = nlohmann::json::parse(incoming_data_buffer.substr(json_start));
                        
                        // If parsing succeeds, it means we have a complete JSON object.
                        // Find where this JSON object ends to remove it from the buffer.
                        // This is a simple heuristic; more robust parsing might involve
                        // tracking bracket counts for nested JSON.
                        std::string parsed_str = request_json.dump();
                        json_start += parsed_str.length();
                        
                        std::lock_guard<std::mutex> clog_lock(cout_mutex);
                        std::cout << "[" << client_ip << ":" << client_port << "] Received: " << request_json.dump() << std::endl;

                        nlohmann::json response_json = process_request(request_json);
                        if (!response_json.is_null()) { // Only send response if it's not a notification
                            std::string response_str = response_json.dump() + "\n"; // Add newline for client parsing
                            send(client_socket, response_str.c_str(), response_str.length(), 0);
                            std::cout << "[" << client_ip << ":" << client_port << "] Sent: " << response_json.dump() << std::endl;
                        }

                    } catch (const nlohmann::json::parse_error& e) {
                        // Incomplete JSON or malformed JSON.
                        // If it's an incomplete JSON, we wait for more data.
                        // If it's malformed, we send a parse error and clear the buffer.
                        if (e.id == 101) { // Unexpected end of input - likely incomplete
                            // Wait for more data
                            break;
                        } else { // Actual parse error
                            std::lock_guard<std::mutex> clog_lock(cout_mutex);
                            std::cerr << "[" << client_ip << ":" << client_port << "] JSON Parse Error: " << e.what() << std::endl;
                            nlohmann::json error_response = create_error_response(JsonRpcError::PARSE_ERROR, "Parse error", nullptr);
                            std::string error_str = error_response.dump() + "\n";
                            send(client_socket, error_str.c_str(), error_str.length(), 0);
                            incoming_data_buffer.clear(); // Clear buffer after error
                            json_start = 0;
                            break;
                        }
                    } catch (const std::exception& e) {
                        std::lock_guard<std::mutex> clog_lock(cout_mutex);
                        std::cerr << "[" << client_ip << ":" << client_port << "] Unexpected error during JSON parsing: " << e.what() << std::endl;
                        nlohmann::json error_response = create_error_response(JsonRpcError::INTERNAL_ERROR, "Internal server error during parsing", nullptr);
                        std::string error_str = error_response.dump() + "\n";
                        send(client_socket, error_str.c_str(), error_str.length(), 0);
                        incoming_data_buffer.clear(); // Clear buffer after error
                        json_start = 0;
                        break;
                    }
                }
                // Remove processed JSON from the buffer
                if (json_start > 0) {
                    incoming_data_buffer.erase(0, json_start);
                }

            } else if (bytes_received == 0) {
                // Client gracefully disconnected
                std::lock_guard<std::mutex> clog_lock(cout_mutex);
                std::cout << "Client disconnected: " << client_ip << ":" << client_port << std::endl;
                break;
            } else {
                // An error occurred during recv
                // Ignore benign errors like WSAEINTR/EINTR (interrupted system call)
                // or WSAECONNRESET/ECONNRESET (connection reset by peer)
                bool is_benign_error = false;
#ifdef _WIN32
                int error_code = WSAGetLastError();
                if (error_code == WSAEINTR || error_code == WSAECONNRESET) {
                    is_benign_error = true;
                }
#else
                if (errno == EINTR || errno == ECONNRESET) {
                    is_benign_error = true;
                }
#endif
                if (!is_benign_error) {
                    std::lock_guard<std::mutex> clog_lock(cout_mutex);
                    std::cerr << "Receive error from " << client_ip << ":" << client_port << ": " << get_last_error_string() << std::endl;
                }
                break;
            }
        }
        close_socket(client_socket); // Close client socket when handler thread exits
    }

    /**
     * @brief Processes a single JSON-RPC request.
     * @param request_json The parsed JSON-RPC request.
     * @return A JSON-RPC response object (or null if it's a notification).
     */
    nlohmann::json process_request(const nlohmann::json& request_json) {
        // Check for JSON-RPC 2.0 version
        if (!request_json.contains("jsonrpc") || request_json["jsonrpc"] != "2.0") {
            return create_error_response(JsonRpcError::INVALID_REQUEST, "Invalid JSON-RPC version", request_json.value("id", nullptr));
        }

        // Check for method
        if (!request_json.contains("method") || !request_json["method"].is_string()) {
            return create_error_response(JsonRpcError::INVALID_REQUEST, "Method not specified or invalid", request_json.value("id", nullptr));
        }

        std::string method_name = request_json["method"].get<std::string>();
        nlohmann::json params = request_json.value("params", nlohmann::json::array()); // Default to empty array if no params
        nlohmann::json id = request_json.value("id", nullptr); // Null if it's a notification

        // If 'id' is null, it's a notification, no response is required
        if (id.is_null()) {
            std::lock_guard<std::mutex> clog_lock(cout_mutex);
            std::cout << "Received notification for method: " << method_name << std::endl;
            return nlohmann::json(); // Return null JSON to indicate no response
        }

        // Find and execute the method
        std::lock_guard<std::mutex> lock(methods_mutex_);
        auto it = methods_.find(method_name);
        if (it == methods_.end()) {
            return create_error_response(JsonRpcError::METHOD_NOT_FOUND, "Method not found", id);
        }

        try {
            nlohmann::json result = it->second(params);
            return create_success_response(result, id);
        } catch (const nlohmann::json::exception& e) {
            // Error during parameter access or method execution related to JSON
            return create_error_response(JsonRpcError::INVALID_PARAMS, "Invalid parameters: " + std::string(e.what()), id);
        } catch (const std::exception& e) {
            // General C++ exception from method execution
            return create_error_response(JsonRpcError::INTERNAL_ERROR, "Internal server error: " + std::string(e.what()), id);
        }
    }

    /**
     * @brief Creates a JSON-RPC success response.
     * @param result The result of the method call.
     * @param id The request ID.
     * @return A JSON-RPC success response object.
     */
    nlohmann::json create_success_response(const nlohmann::json& result, const nlohmann::json& id) {
        return {
            {"jsonrpc", "2.0"},
            {"result", result},
            {"id", id}
        };
    }

    /**
     * @brief Creates a JSON-RPC error response.
     * @param code The error code.
     * @param message The error message.
     * @param id The request ID (can be null for parse errors).
     * @return A JSON-RPC error response object.
     */
    nlohmann::json create_error_response(int code, const std::string& message, const nlohmann::json& id) {
        return {
            {"jsonrpc", "2.0"},
            {"error", {
                {"code", code},
                {"message", message}
            }},
            {"id", id}
        };
    }
};

// --- Example RPC Methods ---
// These functions will be registered with the server.
// They must take a const nlohmann::json& and return nlohmann::json.

nlohmann::json add(const nlohmann::json& params) {
    if (!params.is_array() || params.size() != 2 || !params[0].is_number() || !params[1].is_number()) {
        throw nlohmann::json::exception::create(0, "Expected two numbers in params array.");
    }
    double a = params[0].get<double>();
    double b = params[1].get<double>();
    return a + b;
}

nlohmann::json subtract(const nlohmann::json& params) {
    if (!params.is_array() || params.size() != 2 || !params[0].is_number() || !params[1].is_number()) {
        throw nlohmann::json::exception::create(0, "Expected two numbers in params array.");
    }
    double a = params[0].get<double>();
    double b = params[1].get<double>();
    return a - b;
}

nlohmann::json echo(const nlohmann::json& params) {
    if (!params.is_array() || params.size() != 1) {
        throw nlohmann::json::exception::create(0, "Expected one parameter.");
    }
    return params[0]; // Echo back the first parameter
}

nlohmann::json get_server_time(const nlohmann::json& params) {
    if (!params.is_array() || !params.empty()) {
        throw nlohmann::json::exception::create(0, "Expected no parameters.");
    }
    auto now = std::chrono::system_clock::now();
    std::time_t current_time = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << std::put_time(std::localtime(&current_time), "%Y-%m-%d %H:%M:%S");
    return ss.str();
}


// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT JSON-RPC 2.0 Server ---\n\n";

    JsonRpcServer server;
    int port;
    std::string port_str;

    // Register example RPC methods
    server.register_method("add", add);
    server.register_method("subtract", subtract);
    server.register_method("echo", echo);
    server.register_method("get_server_time", get_server_time);

    // Prompt for port number
    std::cout << "Enter port number to listen on (e.g., 8080): ";
    std::getline(std::cin, port_str);
    try {
        port = std::stoi(port_str);
        if (port <= 1024 || port > 65535) {
            std::cerr << "Warning: Port numbers below 1024 often require elevated privileges. Recommended range 1025-65535." << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "Invalid port number. Exiting. Error: " << e.what() << std::endl;
        return 1;
    }

    try {
        // Start the server in a separate thread to allow main thread to process commands
        std::thread server_thread([&]() {
            try {
                server.start(port);
            } catch (const std::runtime_error& e) {
                std::lock_guard<std::mutex> lock(cout_mutex);
                std::cerr << "Server runtime error: " << e.what() << std::endl;
            }
        });

        std::cout << "\nServer is running. Type 'exit' to shut down.\n";
        std::string command;
        while (std::getline(std::cin, command)) {
            if (command == "exit") {
                break;
            }
            std::lock_guard<std::mutex> lock(cout_mutex);
            std::cout << "Unknown command: '" << command << "'. Type 'exit' to shut down." << std::endl;
            std::cout << "> " << std::flush; // Reprompt
        }

        server.stop(); // Signal server to stop
        if (server_thread.joinable()) {
            server_thread.join(); // Wait for server thread to finish
        }

    } catch (const std::runtime_error& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "An unexpected error occurred: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}