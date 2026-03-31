#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string
#include <utility>      // For std::move

// --- Platform-specific includes and type definitions ---
#ifdef _WIN32
    #include <winsock2.h>   // For SOCKET, WSADATA, WSAStartup, WSACleanup, closesocket
    #include <ws2tcpip.h>   // For sockaddr_in, etc. (though not directly used in this minimal example)
    // Link with Ws2_32.lib
    using NativeSocketType = SOCKET;
    const NativeSocketType INVALID_NATIVE_SOCKET = INVALID_SOCKET;
#else
    #include <sys/socket.h> // For socket, AF_INET, SOCK_STREAM
    #include <unistd.h>     // For close
    #include <netinet/in.h> // For sockaddr_in, etc.
    #include <arpa/inet.h>  // For inet_pton (though not directly used in this minimal example)
    using NativeSocketType = int;
    const NativeSocketType INVALID_NATIVE_SOCKET = -1;
#endif

// --- Winsock RAII Guard (Windows-specific) ---
#ifdef _WIN32
class WinsockGuard {
public:
    WinsockGuard() {
        WSADATA wsaData;
        int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);
        if (iResult != 0) {
            std::cerr << "WSAStartup failed: " << iResult << "\n";
            // In a real application, you might throw an exception here
        } else {
            std::cout << "Winsock initialized.\n";
        }
    }
    ~WinsockGuard() {
        WSACleanup();
        std::cout << "Winsock cleaned up.\n";
    }
};
#endif

// --- Socket RAII Wrapper Class ---
class Socket {
private:
    NativeSocketType socket_fd_; // The raw socket descriptor/handle

    // Disable copy constructor and copy assignment operator
    // Sockets represent unique resources and cannot be copied.
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

public:
    // Default constructor: Creates an invalid socket.
    Socket() : socket_fd_(INVALID_NATIVE_SOCKET) {}

    // Constructor to wrap an existing native socket descriptor.
    explicit Socket(NativeSocketType fd) : socket_fd_(fd) {}

    // Move constructor: Transfers ownership from 'other' to this object.
    // 'other' is left in an invalid state.
    Socket(Socket&& other) noexcept : socket_fd_(other.socket_fd_) {
        other.socket_fd_ = INVALID_NATIVE_SOCKET; // Invalidate the source socket
        std::cout << "Socket (FD: " << (void*)socket_fd_ << ") moved from another object.\n";
    }

    // Move assignment operator: Transfers ownership from 'other' to this object.
    // Closes the current socket (if valid) before taking ownership.
    // 'other' is left in an invalid state.
    Socket& operator=(Socket&& other) noexcept {
        if (this != &other) { // Prevent self-assignment
            close(); // Close current socket if it's valid
            socket_fd_ = other.socket_fd_;
            other.socket_fd_ = INVALID_NATIVE_SOCKET; // Invalidate the source socket
            std::cout << "Socket (FD: " << (void*)socket_fd_ << ") moved via assignment.\n";
        }
        return *this;
    }

    // Destructor: Ensures the socket is closed when the object is destroyed.
    ~Socket() {
        close();
    }

    // Explicitly closes the socket if it's valid.
    void close() {
        if (socket_fd_ != INVALID_NATIVE_SOCKET) {
            NativeSocketType fd_to_close = socket_fd_; // Capture FD before invalidating
#ifdef _WIN32
            closesocket(socket_fd_);
#else
            ::close(socket_fd_); // Use ::close to avoid conflicts with potential user-defined close
#endif
            socket_fd_ = INVALID_NATIVE_SOCKET;
            std::cout << "Socket " << (void*)fd_to_close << " closed.\n";
        }
    }

    // Returns the raw socket descriptor.
    NativeSocketType get_fd() const {
        return socket_fd_;
    }

    // Checks if the socket is currently valid (not INVALID_NATIVE_SOCKET).
    bool is_valid() const {
        return socket_fd_ != INVALID_NATIVE_SOCKET;
    }

    // Static factory method to create a new TCP socket.
    // Returns a Socket object wrapping the newly created raw socket.
    static Socket create_tcp_socket() {
        NativeSocketType s_fd = INVALID_NATIVE_SOCKET;
#ifdef _WIN32
        s_fd = WSASocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, 0);
#else
        s_fd = socket(AF_INET, SOCK_STREAM, 0);
#endif
        if (s_fd == INVALID_NATIVE_SOCKET) {
            std::cerr << "Error creating TCP socket.\n";
        } else {
            std::cout << "Created new TCP socket: " << (void*)s_fd << "\n";
        }
        return Socket(s_fd); // Returns a temporary Socket object, which will be moved
    }
};

// --- Main Demonstration ---
int main() {
    std::cout << "--- Socket RAII Wrapper Demonstration ---\n\n";

#ifdef _WIN32
    WinsockGuard winsock_guard; // Initialize Winsock for Windows, automatically cleaned up at main exit
#endif

    // 1. Automatic cleanup via scope (RAII)
    std::cout << "Entering scope 1 (sock1 will be created and automatically closed)...\n";
    {
        Socket sock1 = Socket::create_tcp_socket();
        if (sock1.is_valid()) {
            std::cout << "Socket 1 (FD: " << (void*)sock1.get_fd() << ") is valid.\n";
            // Imagine doing some network operations here...
        }
    } // sock1 goes out of scope, its destructor is called, and the socket is closed.
    std::cout << "Exited scope 1. Socket 1 should be closed.\n\n";

    // 2. Explicit close
    std::cout << "Entering scope 2 (sock2 will be created and explicitly closed)...\n";
    {
        Socket sock2 = Socket::create_tcp_socket();
        if (sock2.is_valid()) {
            std::cout << "Socket 2 (FD: " << (void*)sock2.get_fd() << ") is valid.\n";
            std::cout << "Explicitly closing Socket 2.\n";
            sock2.close(); // Socket is closed here
            std::cout << "Is Socket 2 still valid after explicit close? " << (sock2.is_valid() ? "Yes" : "No") << "\n";
        }
    } // sock2 goes out of scope. Its destructor is called, but the socket is already closed. No harm.
    std::cout << "Exited scope 2. Socket 2 should be closed (already was).\n\n";

    // 3. Move semantics (Move Constructor)
    std::cout << "Demonstrating move constructor...\n";
    Socket sock3 = Socket::create_tcp_socket(); // Creates a socket
    if (sock3.is_valid()) {
        std::cout << "Socket 3 (FD: " << (void*)sock3.get_fd() << ") created.\n";
    }

    Socket sock4 = std::move(sock3); // Move constructor: sock4 now owns the descriptor, sock3 is invalid.
    std::cout << "Moved Socket 3 to Socket 4.\n";
    std::cout << "Is Socket 3 valid after move? " << (sock3.is_valid() ? "Yes" : "No") << "\n"; // Should be No
    if (sock4.is_valid()) {
        std::cout << "Socket 4 (FD: " << (void*)sock4.get_fd() << ") is valid (now owns the descriptor).\n";
    }
    std::cout << "----------------------------------------\n\n";

    // 4. Move semantics (Move Assignment Operator)
    std::cout << "Demonstrating move assignment operator...\n";
    Socket sock5; // Default constructed, initially invalid
    std::cout << "Socket 5 (FD: " << (void*)sock5.get_fd() << ") created (initially invalid).\n";
    sock5 = Socket::create_tcp_socket(); // Move assignment from a temporary Socket object
    if (sock5.is_valid()) {
        std::cout << "Socket 5 (FD: " << (void*)sock5.get_fd() << ") now valid after move assignment.\n";
    }

    Socket sock6 = Socket::create_tcp_socket(); // Creates another socket
    std::cout << "Socket 6 (FD: " << (void*)sock6.get_fd() << ") created.\n";
    sock6 = std::move(sock5); // Move assignment: sock6 closes its old socket, then takes sock5's. sock5 is invalid.
    std::cout << "Moved Socket 5 to Socket 6.\n";
    std::cout << "Is Socket 5 valid after move? " << (sock5.is_valid() ? "Yes" : "No") << "\n"; // Should be No
    if (sock6.is_valid()) {
        std::cout << "Socket 6 (FD: " << (void*)sock6.get_fd() << ") is now valid (owns the descriptor from sock5).\n";
    }
    std::cout << "----------------------------------------\n\n";

    std::cout << "End of main. Remaining valid sockets (sock4, sock6) will be closed by their destructors.\n";
    return 0;
} // sock4 and sock6 go out of scope, their destructors are called, and their sockets are closed.