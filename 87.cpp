#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <stdexcept>
#include <memory> // For std::unique_ptr (though not strictly used for CURL here, good practice)
#include <sstream> // For stringstream

// Include nlohmann/json library
// You need to download this single-header file and place it in your project directory
// GitHub: https://github.com/nlohmann/json
#include "json.hpp"

// Include libcurl
// You'll need to install libcurl development files for your system
// On Linux (Debian/Ubuntu): sudo apt-get install libcurl4-openssl-dev
// On macOS (Homebrew): brew install curl
// On Windows: Download pre-compiled binaries or build from source
#include <curl/curl.h>

/**
 * @brief A simple C++ REST client using libcurl and nlohmann/json.
 */
class RestClient {
public:
    RestClient() {
        // Global libcurl initialization. This should ideally be called once per application.
        // It's thread-safe to call multiple times, but unnecessary.
        curl_global_init(CURL_GLOBAL_DEFAULT);
    }

    ~RestClient() {
        // Global libcurl cleanup. This should ideally be called once at application exit.
        curl_global_cleanup();
    }

    /**
     * @brief Performs an HTTP GET request.
     * @param url The URL to request.
     * @param headers Optional map of custom headers (e.g., {"Authorization", "Bearer token"}).
     * @return The HTTP response body as a string.
     * @throws std::runtime_error on network or HTTP errors.
     */
    std::string get(const std::string& url, const std::map<std::string, std::string>& headers = {}) {
        return _perform_request("GET", url, headers, ""); // GET requests typically have no body
    }

    /**
     * @brief Performs an HTTP POST request with a JSON body.
     * @param url The URL to request.
     * @param json_body The JSON payload as a nlohmann::json object.
     * @param headers Optional map of custom headers. "Content-Type: application/json" is added automatically.
     * @return The HTTP response body as a string.
     * @throws std::runtime_error on network or HTTP errors.
     */
    std::string post(const std::string& url, const nlohmann::json& json_body, const std::map<std::string, std::string>& headers = {}) {
        std::map<std::string, std::string> post_headers = headers;
        // Ensure Content-Type is set for JSON POST requests
        post_headers["Content-Type"] = "application/json";
        return _perform_request("POST", url, post_headers, json_body.dump()); // Serialize JSON object to string
    }

    /**
     * @brief Parses a JSON string into a nlohmann::json object.
     * @param json_string The string containing JSON data.
     * @return A nlohmann::json object. Returns a null JSON object if input is empty.
     * @throws nlohmann::json::parse_error if the string is not valid JSON.
     */
    nlohmann::json parse_json_response(const std::string& json_string) {
        if (json_string.empty()) {
            return nlohmann::json(); // Return empty/null JSON object for empty response
        }
        return nlohmann::json::parse(json_string); // nlohmann::json::parse handles parsing
    }

    /**
     * @brief Pretty-prints a nlohmann::json object to the console.
     * @param json_data The JSON object to print.
     */
    void print_json(const nlohmann::json& json_data) {
        if (json_data.is_null()) {
            std::cout << "(null JSON response)\n";
        } else if (json_data.empty() && json_data.is_object()) { // Differentiate empty object from empty array
            std::cout << "{}\n";
        } else if (json_data.empty() && json_data.is_array()) {
            std::cout << "[]\n";
        }
        else {
            std::cout << json_data.dump(2) << std::endl; // Dump with 2-space indentation for readability
        }
    }

private:
    // libcurl requires a static callback function for writing received data.
    // This function appends data chunks to a std::string buffer.
    static size_t _curl_write_callback(void* contents, size_t size, size_t nmemb, void* userp) {
        ((std::string*)userp)->append((char*)contents, size * nmemb);
        return size * nmemb;
    }

    // Buffer to store libcurl error messages.
    char error_buffer_[CURL_ERROR_SIZE];

    /**
     * @brief Generic method to perform an HTTP request (GET, POST, etc.).
     * @param method The HTTP method (e.g., "GET", "POST", "PUT", "DELETE").
     * @param url The URL to request.
     * @param headers Optional map of custom headers.
     * @param body The request body (for POST/PUT), empty for GET.
     * @return The HTTP response body as a string.
     * @throws std::runtime_error on network or HTTP errors.
     */
    std::string _perform_request(const std::string& method, const std::string& url,
                                 const std::map<std::string, std::string>& headers, const std::string& body) {
        CURL* curl = curl_easy_init(); // Initialize a curl session handle
        if (!curl) {
            throw std::runtime_error("Failed to initialize libcurl.");
        }

        std::string response_buffer;
        long http_code = 0;
        struct curl_slist* curl_headers = nullptr; // Pointer to a linked list for custom headers

        try {
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, _curl_write_callback); // Set callback for response data
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_buffer);       // Pass response_buffer to callback
            curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error_buffer_);        // Set error buffer for detailed errors
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);                // Automatically follow HTTP redirects
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);                      // Set a timeout for the request (10 seconds)

            // Configure HTTP method
            if (method == "POST") {
                curl_easy_setopt(curl, CURLOPT_POST, 1L);
                curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
                curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, body.length());
            } else if (method == "GET") {
                // GET is the default, no specific option needed unless it's a HEAD or other
            } else {
                // For other methods like PUT, DELETE, PATCH, etc.
                curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
                if (!body.empty()) { // Allow body for PUT/PATCH etc.
                    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
                    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, body.length());
                }
            }

            // Add custom headers to the request
            for (const auto& pair : headers) {
                std::string header_str = pair.first + ": " + pair.second;
                curl_headers = curl_slist_append(curl_headers, header_str.c_str());
            }
            if (curl_headers) {
                curl_easy_setopt(curl, CURLOPT_HTTPHEADER, curl_headers);
            }

            CURLcode res = curl_easy_perform(curl); // Execute the HTTP request

            if (res != CURLE_OK) {
                // If libcurl itself encountered an error (e.g., network issue, timeout)
                std::string error_msg = "libcurl error: " + std::string(error_buffer_);
                throw std::runtime_error(error_msg);
            }

            // Get the HTTP response code (e.g., 200, 404, 500)
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

            if (http_code >= 400) { // Check for HTTP error status codes (4xx or 5xx)
                std::stringstream ss;
                ss << "HTTP Error: " << http_code << ". Response: " << response_buffer;
                throw std::runtime_error(ss.str());
            }

        } catch (const std::exception& e) {
            // Ensure cleanup even if an exception occurs
            curl_easy_cleanup(curl); // Clean up curl handle
            if (curl_headers) curl_slist_free_all(curl_headers); // Free the linked list of headers
            throw; // Re-throw the caught exception
        }

        curl_easy_cleanup(curl); // Clean up curl handle
        if (curl_headers) curl_slist_free_all(curl_headers); // Free the linked list of headers

        return response_buffer;
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT REST Client ---\n\n";

    RestClient client;

    // --- Example 1: GET Request ---
    std::cout << "--- Performing GET request to JSONPlaceholder (todos/1) ---\n";
    try {
        std::string get_url = "https://jsonplaceholder.typicode.com/todos/1";
        std::cout << "Requesting: " << get_url << std::endl;
        std::string get_response = client.get(get_url);
        std::cout << "GET Response Body:\n";
        client.print_json(client.parse_json_response(get_response));
    } catch (const std::exception& e) {
        std::cerr << "GET Request Error: " << e.what() << std::endl;
    }

    std::cout << "\n";

    // --- Example 2: POST Request with JSON Body ---
    std::cout << "--- Performing POST request to JSONPlaceholder (posts) ---\n";
    try {
        std::string post_url = "https://jsonplaceholder.typicode.com/posts";
        nlohmann::json post_data = {
            {"title", "foo"},
            {"body", "bar"},
            {"userId", 1}
        };
        std::cout << "Requesting: " << post_url << std::endl;
        std::cout << "POST Request Body:\n";
        client.print_json(post_data);

        std::string post_response = client.post(post_url, post_data);
        std::cout << "POST Response Body:\n";
        client.print_json(client.parse_json_response(post_response));
    } catch (const std::exception& e) {
        std::cerr << "POST Request Error: " << e.what() << std::endl;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}