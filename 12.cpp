#include <iostream> // For standard input/output (std::cout, std::cerr)
#include <string>   // For std::string
#include <vector>   // For potential future use, not strictly needed here

// --- cURL Includes ---
// You'll need to have libcurl installed on your system.
// On Linux (Debian/Ubuntu): sudo apt-get install libcurl4-openssl-dev
// On macOS (Homebrew): brew install curl
// On Windows: Download pre-compiled binaries or build from source.
#include <curl/curl.h>

// --- nlohmann/json Includes ---
// This is a header-only library. Just download "json.hpp" and place it
// in your project's include path or the same directory as this source file.
// GitHub: https://github.com/nlohmann/json
#include "json.hpp" // Or <nlohmann/json.hpp> if installed globally

// --- Callback function for cURL to write received data ---
// This function is called by cURL whenever it receives data from the server.
// It appends the received data to a std::string.
size_t WriteCallback(void* contents, size_t size, size_t nmemb, std::string* s) {
    size_t newLength = size * nmemb;
    try {
        s->append(static_cast<char*>(contents), newLength);
    } catch (const std::bad_alloc& e) {
        // Handle memory allocation problems
        std::cerr << "Error: Memory allocation failed in WriteCallback: " << e.what() << std::endl;
        return 0; // Returning 0 tells cURL there was an error
    }
    return newLength;
}

/**
 * @brief Connects to a remote API over HTTP, fetches the response,
 *        and attempts to print it as pretty-formatted JSON.
 *
 * @param url The URL of the remote API endpoint to connect to.
 */
void fetchAndPrintJsonResponse(const std::string& url) {
    std::cout << "Attempting to fetch data from: " << url << std::endl;

    CURL* curl;             // cURL easy handle
    CURLcode res;           // Result of cURL operations
    std::string readBuffer; // Buffer to store the HTTP response body

    // Initialize cURL
    curl = curl_easy_init();
    if (curl) {
        // Set the URL for the request
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());

        // Set the callback function to write data into our string buffer
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &readBuffer);

        // Optional: Follow HTTP redirects
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

        // Optional: Set a timeout for the entire operation (e.g., 10 seconds)
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

        // Perform the request
        res = curl_easy_perform(curl);

        // Check for cURL errors
        if (res != CURLE_OK) {
            std::cerr << "Error: curl_easy_perform() failed: " << curl_easy_strerror(res) << std::endl;
        } else {
            // Request successful, now try to parse the JSON response
            try {
                // Parse the response string into a nlohmann::json object
                nlohmann::json json_response = nlohmann::json::parse(readBuffer);

                std::cout << "\n--- JSON Response ---\n";
                // Print the JSON object, pretty-formatted with 4 spaces indentation
                std::cout << json_response.dump(4) << std::endl;
                std::cout << "---------------------\n";

            } catch (const nlohmann::json::parse_error& e) {
                std::cerr << "Error: Failed to parse JSON response: " << e.what() << std::endl;
                std::cerr << "Raw response received:\n" << readBuffer << std::endl;
            } catch (const std::exception& e) {
                std::cerr << "Error: An unexpected error occurred during JSON processing: " << e.what() << std::endl;
            }
        }

        // Clean up cURL handle
        curl_easy_cleanup(curl);
    } else {
        std::cerr << "Error: Failed to initialize cURL." << std::endl;
    }
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- Remote API HTTP GET and JSON Print Demonstration ---\n\n";

    // Example 1: A public API that returns a single post (JSONPlaceholder)
    std::string api_url_1 = "https://jsonplaceholder.typicode.com/posts/1";
    fetchAndPrintJsonResponse(api_url_1);

    std::cout << "\n------------------------------------------------------\n\n";

    // Example 2: A public API that returns a list of users (JSONPlaceholder)
    std::string api_url_2 = "https://jsonplaceholder.typicode.com/users/2";
    fetchAndPrintJsonResponse(api_url_2);

    std::cout << "\n------------------------------------------------------\n\n";

    // Example 3: An API that might return an error or non-JSON (demonstrates error handling)
    // This URL is intentionally invalid to show JSON parsing failure
    std::string api_url_3 = "https://jsonplaceholder.typicode.com/invalid_endpoint";
    fetchAndPrintJsonResponse(api_url_3);

    std::cout << "\n--- End of Demonstration ---\n";

    return 0;
}