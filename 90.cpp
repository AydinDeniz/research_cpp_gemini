#include <iostream>
#include <string>
#include <vector>
#include <random>
#include <chrono>
#include <stdexcept>
#include <sstream>
#include <algorithm> // For std::transform
#include <cstdint>   // For uint16_t, uint32_t
#include <numeric>   // For std::iota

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

// --- DNS Packet Structures (simplified) ---
// All multi-byte fields are assumed to be in network byte order (big-endian).

// DNS Header (12 bytes)
struct DNSHeader {
    uint16_t id;      // Identification number
    uint16_t flags;   // Query/Response flags
    uint16_t qdcount; // Number of question entries
    uint16_t ancount; // Number of answer entries
    uint16_t nscount; // Number of authority entries
    uint16_t arcount; // Number of resource entries
};

// DNS Question (variable length)
// QNAME (variable length, encoded domain name)
// QTYPE (2 bytes)
// QCLASS (2 bytes)

// DNS Resource Record (Answer, Authority, Additional - variable length)
// NAME (variable length, encoded domain name or pointer)
// TYPE (2 bytes)
// CLASS (2 bytes)
// TTL (4 bytes)
// RDLENGTH (2 bytes)
// RDATA (variable length)

// --- DNSClient Class ---
class DNSClient {
public:
    DNSClient() {
#ifdef _WIN32
        WSADATA wsa_data;
        int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (result != 0) {
            throw std::runtime_error("WSAStartup failed: " + std::to_string(result));
        }
#endif
    }

    ~DNSClient() {
#ifdef _WIN32
        WSACleanup();
#endif
    }

    /**
     * @brief Resolves IPv4 addresses for a given hostname using a specified DNS server.
     * @param hostname The domain name to resolve (e.g., "www.google.com").
     * @param dns_server_ip The IP address of the DNS server (e.g., "8.8.8.8").
     * @param timeout_ms The timeout for the UDP response in milliseconds.
     * @return A vector of resolved IPv4 addresses.
     * @throws std::runtime_error on network errors, timeouts, or malformed responses.
     */
    std::vector<std::string> resolve_hostname(const std::string& hostname, const std::string& dns_server_ip, int timeout_ms = 5000) {
        std::vector<std::string> ips;
        SOCKET sock = INVALID_SOCKET;

        try {
            sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (sock == INVALID_SOCKET) {
                throw std::runtime_error("Socket creation failed: " + get_last_error_string());
            }

            // Set receive timeout
#ifdef _WIN32
            DWORD tv = timeout_ms;
            setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
#else
            struct timeval tv;
            tv.tv_sec = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
#endif

            sockaddr_in server_addr;
            memset(&server_addr, 0, sizeof(server_addr));
            server_addr.sin_family = AF_INET;
            server_addr.sin_port = htons(53); // DNS uses port 53

            if (inet_pton(AF_INET, dns_server_ip.c_str(), &(server_addr.sin_addr)) <= 0) {
                throw std::runtime_error("Invalid DNS server IP address: " + dns_server_ip);
            }

            // Generate a random query ID
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<uint16_t> distrib(0, 0xFFFF);
            uint16_t query_id = distrib(gen);

            // Build DNS query
            std::vector<uint8_t> query_packet = _build_query(hostname, query_id);

            // Send query
            if (sendto(sock, (const char*)query_packet.data(), query_packet.size(), 0,
                       (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
                throw std::runtime_error("Sendto failed: " + get_last_error_string());
            }

            // Receive response
            std::vector<uint8_t> response_buffer(512); // Max UDP DNS packet size is 512 bytes
            sockaddr_in sender_addr;
            socklen_t sender_addr_len = sizeof(sender_addr);
            int bytes_received = recvfrom(sock, (char*)response_buffer.data(), response_buffer.size(), 0,
                                          (sockaddr*)&sender_addr, &sender_addr_len);

            if (bytes_received == SOCKET_ERROR) {
#ifdef _WIN32
                if (WSAGetLastError() == WSAETIMEDOUT) {
                    throw std::runtime_error("DNS query timed out.");
                }
#else
                if (errno == EWOULDBLOCK || errno == EAGAIN) {
                    throw std::runtime_error("DNS query timed out.");
                }
#endif
                throw std::runtime_error("Recvfrom failed: " + get_last_error_string());
            }
            response_buffer.resize(bytes_received); // Trim buffer to actual received size

            // Parse response
            ips = _parse_response(response_buffer, query_id);

        } catch (const std::exception& e) {
            if (sock != INVALID_SOCKET) close_socket(sock);
            throw; // Re-throw the exception
        }

        if (sock != INVALID_SOCKET) close_socket(sock);
        return ips;
    }

private:
    /**
     * @brief Converts a hostname (e.g., "www.example.com") to DNS label format (e.g., "3www7example3com0").
     * @param hostname The input hostname.
     * @return A vector of bytes representing the DNS label format.
     */
    std::vector<uint8_t> _to_dns_format(const std::string& hostname) const {
        std::vector<uint8_t> dns_format;
        std::string current_label;
        std::stringstream ss(hostname);

        while (std::getline(ss, current_label, '.')) {
            if (current_label.length() > 63) { // Max label length is 63
                throw std::runtime_error("DNS label too long: " + current_label);
            }
            dns_format.push_back(static_cast<uint8_t>(current_label.length()));
            for (char c : current_label) {
                dns_format.push_back(static_cast<uint8_t>(c));
            }
        }
        dns_format.push_back(0); // Null terminator for the root label
        return dns_format;
    }

    /**
     * @brief Builds a raw DNS query packet for an A record.
     * @param hostname The hostname to query.
     * @param query_id The transaction ID for this query.
     * @return A vector of bytes representing the complete DNS query packet.
     */
    std::vector<uint8_t> _build_query(const std::string& hostname, uint16_t query_id) const {
        std::vector<uint8_t> query_packet;
        query_packet.reserve(512); // Pre-allocate for efficiency

        // 1. DNS Header
        DNSHeader header;
        header.id = htons(query_id);
        header.flags = htons(0x0100); // Standard query, recursion desired (RD)
        header.qdcount = htons(1);    // One question
        header.ancount = htons(0);
        header.nscount = htons(0);
        header.arcount = htons(0);

        // Copy header bytes
        const uint8_t* header_ptr = reinterpret_cast<const uint8_t*>(&header);
        query_packet.insert(query_packet.end(), header_ptr, header_ptr + sizeof(DNSHeader));

        // 2. DNS Question
        std::vector<uint8_t> dns_hostname = _to_dns_format(hostname);
        query_packet.insert(query_packet.end(), dns_hostname.begin(), dns_hostname.end());

        uint16_t qtype = htons(1); // A record (IPv4 address)
        uint16_t qclass = htons(1); // IN (Internet)

        const uint8_t* qtype_ptr = reinterpret_cast<const uint8_t*>(&qtype);
        query_packet.insert(query_packet.end(), qtype_ptr, qtype_ptr + sizeof(uint16_t));
        const uint8_t* qclass_ptr = reinterpret_cast<const uint8_t*>(&qclass);
        query_packet.insert(query_packet.end(), qclass_ptr, qclass_ptr + sizeof(uint16_t));

        return query_packet;
    }

    /**
     * @brief Extracts a domain name from a DNS message buffer, handling name compression.
     * @param buffer The DNS message buffer.
     * @param offset The starting offset for the name in the buffer.
     * @return A pair: first is the extracted name, second is the new offset after reading the name.
     */
    std::pair<std::string, size_t> _extract_name(const std::vector<uint8_t>& buffer, size_t offset) const {
        std::string name;
        size_t original_offset = offset;
        bool jumped = false;

        while (offset < buffer.size()) {
            uint8_t length = buffer[offset];
            if ((length & 0xC0) == 0xC0) { // Pointer (name compression)
                if (!jumped) original_offset = offset + 2; // Store where to continue reading if we jumped
                offset = (static_cast<size_t>(length & 0x3F) << 8) | buffer[offset + 1];
                jumped = true;
                // If we jump, we don't advance the original_offset for the return value,
                // as the pointer itself only occupies 2 bytes.
            } else if (length == 0) { // Null terminator
                offset++;
                break;
            } else { // Literal label
                offset++;
                if (!name.empty()) name += ".";
                if (offset + length > buffer.size()) {
                    throw std::runtime_error("Malformed DNS response: label goes beyond buffer size.");
                }
                name.append(reinterpret_cast<const char*>(buffer.data() + offset), length);
                offset += length;
            }
        }
        return {name, jumped ? original_offset : offset};
    }

    /**
     * @brief Parses a raw DNS response packet.
     * @param response_packet The raw byte vector of the DNS response.
     * @param expected_query_id The ID of the query we sent.
     * @return A vector of resolved IPv4 addresses.
     * @throws std::runtime_error on malformed responses or ID mismatch.
     */
    std::vector<std::string> _parse_response(const std::vector<uint8_t>& response_packet, uint16_t expected_query_id) const {
        if (response_packet.size() < sizeof(DNSHeader)) {
            throw std::runtime_error("Malformed DNS response: too short for header.");
        }

        const DNSHeader* header = reinterpret_cast<const DNSHeader*>(response_packet.data());
        uint16_t id = ntohs(header->id);
        uint16_t flags = ntohs(header->flags);
        uint16_t qdcount = ntohs(header->qdcount);
        uint16_t ancount = ntohs(header->ancount);

        if (id != expected_query_id) {
            throw std::runtime_error("DNS response ID mismatch. Expected " + std::to_string(expected_query_id) + ", got " + std::to_string(id));
        }
        if ((flags & 0x8000) == 0) { // QR bit (bit 15) should be 1 for response
            throw std::runtime_error("DNS response is not a response packet (QR bit not set).");
        }
        if ((flags & 0x000F) != 0) { // RCODE (bits 0-3) should be 0 for no error
            throw std::runtime_error("DNS response indicates error (RCODE: " + std::to_string(flags & 0x000F) + ").");
        }

        std::vector<std::string> ips;
        size_t offset = sizeof(DNSHeader);

        // Skip Question section(s)
        for (uint16_t i = 0; i < qdcount; ++i) {
            if (offset >= response_packet.size()) throw std::runtime_error("Malformed DNS response: unexpected end in question section.");
            std::pair<std::string, size_t> qname_info = _extract_name(response_packet, offset);
            offset = qname_info.second; // Update offset after reading name
            if (offset + 4 > response_packet.size()) throw std::runtime_error("Malformed DNS response: unexpected end after QNAME.");
            offset += 4; // Skip QTYPE (2 bytes) and QCLASS (2 bytes)
        }

        // Parse Answer section(s)
        for (uint16_t i = 0; i < ancount; ++i) {
            if (offset >= response_packet.size()) throw std::runtime_error("Malformed DNS response: unexpected end in answer section.");
            
            // Read NAME (can be a pointer)
            std::pair<std::string, size_t> name_info = _extract_name(response_packet, offset);
            offset = name_info.second;

            if (offset + 10 > response_packet.size()) throw std::runtime_error("Malformed DNS response: unexpected end after NAME in answer.");

            uint16_t type = ntohs(*reinterpret_cast<const uint16_t*>(response_packet.data() + offset)); offset += 2;
            uint16_t dns_class = ntohs(*reinterpret_cast<const uint16_t*>(response_packet.data() + offset)); offset += 2;
            uint32_t ttl = ntohl(*reinterpret_cast<const uint32_t*>(response_packet.data() + offset)); offset += 4;
            uint16_t rdlength = ntohs(*reinterpret_cast<const uint16_t*>(response_packet.data() + offset)); offset += 2;

            if (offset + rdlength > response_packet.size()) throw std::runtime_error("Malformed DNS response: RDATA goes beyond buffer size.");

            // Check if it's an A record (Type 1) and Class IN (Type 1)
            if (type == 1 && dns_class == 1) { // A record, IN class
                if (rdlength == 4) { // IPv4 address is 4 bytes
                    char ip_str[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, response_packet.data() + offset, ip_str, INET_ADDRSTRLEN);
                    ips.push_back(ip_str);
                }
            }
            offset += rdlength; // Move past RDATA for the next record
        }

        return ips;
    }
};

int main() {
    std::cout << "--- SiemensGPT Simple DNS Client ---\n\n";

    DNSClient client;
    std::string hostname;
    std::string dns_server_ip = "8.8.8.8"; // Google Public DNS

    std::cout << "Enter hostname to resolve (e.g., www.google.com): ";
    std::getline(std::cin, hostname);

    std::cout << "Using DNS server: " << dns_server_ip << std::endl;

    try {
        std::vector<std::string> ips = client.resolve_hostname(hostname, dns_server_ip);

        if (ips.empty()) {
            std::cout << "No IPv4 addresses found for " << hostname << std::endl;
        } else {
            std::cout << "Resolved IPv4 addresses for " << hostname << ":\n";
            for (const std::string& ip : ips) {
                std::cout << "- " << ip << std::endl;
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "Error resolving hostname: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}