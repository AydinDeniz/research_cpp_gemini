#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <variant> // For std::variant (C++17)
#include <fstream>
#include <sstream> // For std::stringstream
#include <stdexcept> // For std::runtime_error
#include <iomanip>   // For std::quoted
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <filesystem> // C++17 filesystem for list_dir command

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

// --- JSON Parser (Adapted from Challenge 94 for nested objects/arrays) ---

// Forward declarations
class JsonValue;

// JsonValue: Represents a single JSON value (string, number, boolean, null, object, array)
class JsonValue {
public:
    enum Type { NUL, BOOLEAN, NUMBER, STRING, OBJECT, ARRAY };

private:
    Type type_;
    std::variant<
        std::nullptr_t,
        bool,
        double,
        std::string,
        std::map<std::string, JsonValue>, // For OBJECT
        std::vector<JsonValue>            // For ARRAY
    > value_;

public:
    JsonValue() : type_(NUL), value_(nullptr) {} // Default to null
    JsonValue(std::nullptr_t) : type_(NUL), value_(nullptr) {}
    JsonValue(bool b) : type_(BOOLEAN), value_(b) {}
    JsonValue(double d) : type_(NUMBER), value_(d) {}
    JsonValue(const std::string& s) : type_(STRING), value_(s) {}
    JsonValue(std::string&& s) : type_(STRING), value_(std::move(s)) {}
    JsonValue(const char* s) : type_(STRING), value_(std::string(s)) {}
    JsonValue(const std::map<std::string, JsonValue>& obj) : type_(OBJECT), value_(obj) {}
    JsonValue(std::map<std::string, JsonValue>&& obj) : type_(OBJECT), value_(std::move(obj)) {}
    JsonValue(const std::vector<JsonValue>& arr) : type_(ARRAY), value_(arr) {}
    JsonValue(std::vector<JsonValue>&& arr) : type_(ARRAY), value_(std::move(arr)) {}

    Type get_type() const { return type_; }
    bool is_null() const { return type_ == NUL; }
    bool is_bool() const { return type_ == BOOLEAN; }
    bool is_number() const { return type_ == NUMBER; }
    bool is_string() const { return type_ == STRING; }
    bool is_object() const { return type_ == OBJECT; }
    bool is_array() const { return type_ == ARRAY; }

    bool as_bool() const {
        if (!is_bool()) throw std::bad_variant_access("JsonValue is not a boolean.");
        return std::get<bool>(value_);
    }
    double as_double() const {
        if (!is_number()) throw std::bad_variant_access("JsonValue is not a number.");
        return std::get<double>(value_);
    }
    int as_int() const { // Convenience for integers
        if (!is_number()) throw std::bad_variant_access("JsonValue is not a number.");
        return static_cast<int>(std::get<double>(value_));
    }
    const std::string& as_string() const {
        if (!is_string()) throw std::bad_variant_access("JsonValue is not a string.");
        return std::get<std::string>(value_);
    }
    const std::map<std::string, JsonValue>& as_object() const {
        if (!is_object()) throw std::bad_variant_access("JsonValue is not an object.");
        return std::get<std::map<std::string, JsonValue>>(value_);
    }
    const std::vector<JsonValue>& as_array() const {
        if (!is_array()) throw std::bad_variant_access("JsonValue is not an array.");
        return std::get<std::vector<JsonValue>>(value_);
    }

    // Operator overloads for convenient object/array access
    const JsonValue& operator[](const std::string& key) const {
        if (!is_object()) throw std::bad_variant_access("JsonValue is not an object, cannot access by key.");
        const auto& obj = as_object();
        auto it = obj.find(key);
        if (it == obj.end()) throw std::out_of_range("Key '" + key + "' not found in object.");
        return it->second;
    }
    const JsonValue& operator[](size_t index) const {
        if (!is_array()) throw std::bad_variant_access("JsonValue is not an array, cannot access by index.");
        const auto& arr = as_array();
        if (index >= arr.size()) throw std::out_of_range("Index " + std::to_string(index) + " out of bounds for array.");
        return arr[index];
    }

    // Converts the JsonValue to its string representation (for sending over network)
    std::string to_string(int indent_level = 0) const {
        std::stringstream ss;
        std::string indent = std::string(indent_level * 2, ' ');
        if (is_string()) ss << std::quoted(as_string());
        else if (is_number()) ss << as_double();
        else if (is_bool()) ss << (as_bool() ? "true" : "false");
        else if (is_null()) ss << "null";
        else if (is_object()) {
            ss << "{\n";
            bool first = true;
            for (const auto& pair : as_object()) {
                if (!first) ss << ",\n";
                first = false;
                ss << indent << "  " << std::quoted(pair.first) << ": " << pair.second.to_string(indent_level + 1);
            }
            ss << "\n" << indent << "}";
        } else if (is_array()) {
            ss << "[\n";
            bool first = true;
            for (const auto& item : as_array()) {
                if (!first) ss << ",\n";
                first = false;
                ss << indent << "  " << item.to_string(indent_level + 1);
            }
            ss << "\n" << indent << "]";
        } else {
            ss << "[UNKNOWN TYPE]";
        }
        return ss.str();
    }
};

// JsonParser: Parses a JSON string into a JsonValue tree
class JsonParser {
private:
    const std::string& json_str_;
    size_t current_pos_;

    void skip_whitespace() {
        while (current_pos_ < json_str_.length() && std::isspace(json_str_[current_pos_])) {
            current_pos_++;
        }
    }

    char peek_char() {
        skip_whitespace();
        if (current_pos_ < json_str_.length()) {
            return json_str_[current_pos_];
        }
        return '\0'; // End of string
    }

    char read_char() {
        skip_whitespace();
        if (current_pos_ >= json_str_.length()) {
            throw std::runtime_error("Unexpected end of JSON input at position " + std::to_string(current_pos_));
        }
        return json_str_[current_pos_++];
    }

    void expect_char(char expected) {
        char actual = read_char();
        if (actual != expected) {
            throw std::runtime_error("Expected '" + std::string(1, expected) + "', but got '" + std::string(1, actual) + "' at position " + std::to_string(current_pos_ - 1));
        }
    }

    std::string parse_string() {
        expect_char('"'); // Consume opening quote
        std::string result;
        while (current_pos_ < json_str_.length()) {
            char c = json_str_[current_pos_++];
            if (c == '"') { // Closing quote found
                return result;
            }
            if (c == '\\') { // Handle escape sequences
                if (current_pos_ >= json_str_.length()) throw std::runtime_error("Incomplete escape sequence at position " + std::to_string(current_pos_));
                char escaped_char = json_str_[current_pos_++];
                switch (escaped_char) {
                    case '"': result += '"'; break;
                    case '\\': result += '\\'; break;
                    case '/': result += '/'; break;
                    case 'b': result += '\b'; break;
                    case 'f': result += '\f'; break;
                    case 'n': result += '\n'; break;
                    case 'r': result += '\r'; break;
                    case 't': result += '\t'; break;
                    case 'u': // Unicode escape (simplified: just consume hex digits for now)
                        if (current_pos_ + 4 > json_str_.length()) throw std::runtime_error("Incomplete unicode escape sequence at position " + std::to_string(current_pos_));
                        current_pos_ += 4; // Skip 4 hex digits
                        break;
                    default: throw std::runtime_error("Invalid escape sequence: \\" + std::string(1, escaped_char) + " at position " + std::to_string(current_pos_ - 1));
                }
            } else {
                result += c;
            }
        }
        throw std::runtime_error("Unterminated string (missing closing '\"').");
    }

    double parse_number() {
        skip_whitespace();
        size_t start_pos = current_pos_;
        // Simple number parsing: optional sign, digits, optional decimal, optional exponent
        if (current_pos_ < json_str_.length() && json_str_[current_pos_] == '-') current_pos_++;
        while (current_pos_ < json_str_.length() && std::isdigit(json_str_[current_pos_])) current_pos_++;
        if (current_pos_ < json_str_.length() && json_str_[current_pos_] == '.') {
            current_pos_++;
            while (current_pos_ < json_str_.length() && std::isdigit(json_str_[current_pos_])) current_pos_++;
        }
        if (current_pos_ < json_str_.length() && (json_str_[current_pos_] == 'e' || json_str_[current_pos_] == 'E')) {
            current_pos_++;
            if (current_pos_ < json_str_.length() && (json_str_[current_pos_] == '+' || json_str_[current_pos_] == '-')) current_pos_++;
            while (current_pos_ < json_str_.length() && std::isdigit(json_str_[current_pos_])) current_pos_++;
        }
        if (current_pos_ == start_pos) throw std::runtime_error("Expected a number at position " + std::to_string(current_pos_));
        return std::stod(json_str_.substr(start_pos, current_pos_ - start_pos));
    }

    bool parse_boolean() {
        skip_whitespace();
        if (json_str_.substr(current_pos_, 4) == "true") {
            current_pos_ += 4;
            return true;
        } else if (json_str_.substr(current_pos_, 5) == "false") {
            current_pos_ += 5;
            return false;
        }
        throw std::runtime_error("Expected 'true' or 'false' at position " + std::to_string(current_pos_));
    }

    std::nullptr_t parse_null() {
        skip_whitespace();
        if (json_str_.substr(current_pos_, 4) == "null") {
            current_pos_ += 4;
            return nullptr;
        }
        throw std::runtime_error("Expected 'null' at position " + std::to_string(current_pos_));
    }

    std::vector<JsonValue> parse_array() {
        expect_char('['); // Consume opening bracket
        std::vector<JsonValue> arr;
        skip_whitespace();
        if (peek_char() == ']') { // Check for empty array
            current_pos_++; // Consume closing bracket
            return arr;
        }
        while (true) {
            arr.push_back(parse_value()); // Parse each element
            skip_whitespace();
            char next = peek_char();
            if (next == ']') {
                read_char(); // Consume ']'
                break;
            }
            if (next != ',') throw std::runtime_error("Expected ',' or ']' in array at position " + std::to_string(current_pos_));
            read_char(); // Consume ','
        }
        return arr;
    }

    std::map<std::string, JsonValue> parse_object() {
        expect_char('{'); // Consume opening brace
        std::map<std::string, JsonValue> obj;
        skip_whitespace();
        if (peek_char() == '}') { // Check for empty object
            current_pos_++; // Consume closing brace
            return obj;
        }
        while (true) {
            std::string key = parse_string(); // Parse key (must be a string)
            expect_char(':');                 // Consume colon
            obj[key] = parse_value();         // Parse value
            skip_whitespace();
            char next = peek_char();
            if (next == '}') {
                read_char(); // Consume '}'
                break;
            }
            if (next != ',') throw std::runtime_error("Expected ',' or '}' in object at position " + std::to_string(current_pos_));
            read_char(); // Consume ','
        }
        return obj;
    }

public:
    JsonParser(const std::string& json_content) : json_str_(json_content), current_pos_(0) {}

    JsonValue parse_value() {
        skip_whitespace();
        char c = peek_char();
        if (c == '"') return JsonValue(parse_string());
        if (c == '{') return JsonValue(parse_object());
        if (c == '[') return JsonValue(parse_array());
        if (c == '-' || std::isdigit(c)) return JsonValue(parse_number());
        if (c == 't' || c == 'f') return JsonValue(parse_boolean());
        if (c == 'n') return JsonValue(parse_null());
        throw std::runtime_error("Unexpected character for value: '" + std::string(1, c) + "' at position " + std::to_string(current_pos_));
    }

    JsonValue parse() {
        JsonValue root = parse_value();
        skip_whitespace();
        if (current_pos_ < json_str_.length()) {
            throw std::runtime_error("Extra characters after JSON root at position " + std::to_string(current_pos_));
        }
        return root;
    }
};

// --- Command Processor ---
class CommandProcessor {
public:
    JsonValue process_command(const JsonValue& command_json) {
        if (!command_json.is_object()) {
            return _create_error_response("Invalid command format: not a JSON object.");
        }

        try {
            const std::string& command_name = command_json["command"].as_string();

            if (command_name == "echo") {
                return _handle_echo(command_json);
            } else if (command_name == "get_time") {
                return _handle_get_time();
            } else if (command_name == "list_dir") {
                return _handle_list_dir(command_json);
            } else {
                return _create_error_response("Unknown command: " + command_name);
            }
        } catch (const std::exception& e) {
            return _create_error_response("Error processing command: " + std::string(e.what()));
        }
    }

    // Public for TCPServer to use for general errors
    JsonValue _create_error_response(const std::string& error_message) {
        std::map<std::string, JsonValue> response;
        response["status"] = JsonValue("error");
        response["message"] = JsonValue(error_message);
        return JsonValue(response);
    }

private:
    JsonValue _create_success_response(const std::string& message, const JsonValue& data = JsonValue(nullptr)) {
        std::map<std::string, JsonValue> response;
        response["status"] = JsonValue("success");
        response["message"] = JsonValue(message);
        if (!data.is_null()) {
            response["data"] = data;
        }
        return JsonValue(response);
    }

    JsonValue _handle_echo(const JsonValue& command_json) {
        const std::string& message = command_json["args"]["message"].as_string();
        return _create_success_response("Echoed message", JsonValue(message));
    }

    JsonValue _handle_get_time() {
        auto now = std::chrono::system_clock::now();
        std::time_t now_c = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;
        ss << std::put_time(std::localtime(&now_c), "%Y-%m-%d %H:%M:%S");
        return _create_success_response("Current time", JsonValue(ss.str()));
    }

    JsonValue _handle_list_dir(const JsonValue& command_json) {
        std::filesystem::path path = "."; // Default to current directory
        if (command_json.as_object().count("args") && command_json["args"].is_object() && command_json["args"].as_object().count("path")) {
            path = command_json["args"]["path"].as_string();
        }

        std::vector<JsonValue> entries;
        try {
            for (const auto& entry : std::filesystem::directory_iterator(path)) {
                std::map<std::string, JsonValue> entry_info;
                entry_info["name"] = JsonValue(entry.path().filename().string());
                entry_info["is_directory"] = JsonValue(std::filesystem::is_directory(entry.status()));
                
                // Get file size, handle potential errors for directories
                if (std::filesystem::is_regular_file(entry.status())) {
                    entry_info["size"] = JsonValue(static_cast<double>(std::filesystem::file_size(entry.path())));
                } else {
                    entry_info["size"] = JsonValue(0.0); // Directories have no meaningful file_size
                }
                entries.push_back(JsonValue(entry_info));
            }
            return _create_success_response("Directory listing for " + path.string(), JsonValue(entries));
        } catch (const std::filesystem::filesystem_error& e) {
            return _create_error_response("Failed to list directory: " + std::string(e.what()));
        }
    }
};

// --- TCPServer Class ---
class TCPServer {
public:
    TCPServer(int port) : port_(port), listen_socket_(INVALID_SOCKET), running_(false) {
#ifdef _WIN32
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
    }

    ~TCPServer() {
        stop();
#ifdef _WIN32
        WSACleanup();
#endif
    }

    void start() {
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Server]: Starting on port " << port_ << "...\n";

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

        std::cout << "[Server]: Listening for client connections.\n";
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

            client_threads_.emplace_back(std::thread(&TCPServer::_handle_client, this, client_socket));
        }
    }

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
    CommandProcessor processor_;

    void _handle_client(SOCKET client_socket) {
        char buffer[BUFFER_SIZE];
        std::string received_data;
        std::lock_guard<std::mutex> lock(g_cout_mutex);
        std::cout << "[Client Handler]: Starting for socket " << client_socket << std::endl;

        while (running_.load()) {
            int bytes_received = recv(client_socket, buffer, BUFFER_SIZE - 1, 0);
            if (bytes_received <= 0) {
                if (bytes_received == 0) {
                    std::cout << "[Client Handler]: Client disconnected from socket " << client_socket << std::endl;
                } else {
                    std::cerr << "[Client Handler]: Recv error on socket " << client_socket << ": " << get_last_error_string() << std::endl;
                }
                break;
            }
            buffer[bytes_received] = '\0';
            received_data.append(buffer, bytes_received);

            // Process messages delimited by newline
            size_t newline_pos;
            while ((newline_pos = received_data.find('\n')) != std::string::npos) {
                std::string json_str = received_data.substr(0, newline_pos);
                received_data.erase(0, newline_pos + 1); // +1 to remove the newline

                JsonValue response_json;
                try {
                    JsonParser parser(json_str);
                    JsonValue command_json = parser.parse();
                    response_json = processor_.process_command(command_json);
                } catch (const std::exception& e) {
                    response_json = processor_._create_error_response("JSON parsing or command error: " + std::string(e.what()));
                }

                std::string response_str = response_json.to_string() + "\n";
                if (send(client_socket, response_str.c_str(), response_str.length(), 0) == SOCKET_ERROR) {
                    std::cerr << "[Client Handler]: Send error on socket " << client_socket << ": " << get_last_error_string() << std::endl;
                    break;
                }
            }
        }
        close_socket(client_socket);
        std::cout << "[Client Handler]: Closed socket " << client_socket << std::endl;
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT JSON Command TCP Server ---\n\n";

    const int server_port = 8080;

    // Create a dummy directory for list_dir command testing
    std::filesystem::path dummy_dir = "server_data";
    try {
        if (!std::filesystem::exists(dummy_dir)) {
            std::filesystem::create_directory(dummy_dir);
            std::ofstream(dummy_dir / "fileA.txt") << "Content A";
            std::ofstream(dummy_dir / "fileB.log") << "Log data";
            std::filesystem::create_directory(dummy_dir / "sub_dir");
            std::ofstream(dummy_dir / "sub_dir" / "nested.txt") << "Nested content";
            std::cout << "Created dummy directory '" << dummy_dir << "' for testing list_dir command.\n";
        }
    } catch (const std::exception& e) {
        std::cerr << "Error creating dummy server data: " << e.what() << std::endl;
    }

    TCPServer server(server_port);
    std::thread server_thread([&]() {
        try {
            server.start();
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> lock(g_cout_mutex);
            std::cerr << "[Server Thread]: Error: " << e.what() << std::endl;
        }
    });

    std::cout << "\n[Main]: Server started. Press Enter to stop.\n";
    std::cout << "You can connect using netcat or a custom client:\n";
    std::cout << "  Linux/macOS: nc 127.0.0.1 " << server_port << "\n";
    std::cout << "  Windows:     ncat 127.0.0.1 " << server_port << "\n";
    std::cout << "Send JSON commands followed by a newline, e.g.:\n";
    std::cout << R"(  {"command": "echo", "args": {"message": "Hello from client!"}})" << "\n";
    std::cout << R"(  {"command": "get_time"})" << "\n";
    std::cout << R"(  {"command": "list_dir", "args": {"path": "server_data"}})" << "\n";
    std::cin.ignore();

    std::cout << "\n[Main]: Stopping server...\n";
    server.stop();
    if (server_thread.joinable()) {
        server_thread.join();
    }

    // Clean up dummy directory
    try {
        if (std::filesystem::exists(dummy_dir)) {
            std::filesystem::remove_all(dummy_dir);
            std::cout << "Cleaned up dummy directory: '" << dummy_dir << "'\n";
        }
    } catch (const std::exception& e) {
        std::cerr << "Error cleaning up dummy server data: " << e.what() << std::endl;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}