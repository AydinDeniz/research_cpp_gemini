#include <iostream>
#include <string>
#include <fstream>
#include <vector>
#include <stdexcept>
#include <memory> // For std::unique_ptr

// For JSON parsing
#include "nlohmann/json.hpp" // Make sure this header is available

// For HTTP requests
#include <curl/curl.h> // Make sure libcurl development libraries are installed

using json = nlohmann::json;

// --- Helper for libcurl to write received data ---
size_t curl_write_callback(void* contents, size_t size, size_t nmemb, void* userp) {
    ((std::string*)userp)->append((char*)contents, size * nmemb);
    return size * nmemb;
}

// --- ConfigLoader Class ---
class ConfigLoader {
public:
    ConfigLoader() {
        // Initialize libcurl globally once
        CURLcode res = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (res != CURLE_OK) {
            throw std::runtime_error("Failed to initialize libcurl: " + std::string(curl_easy_strerror(res)));
        }
    }

    ~ConfigLoader() {
        curl_global_cleanup();
    }

    /**
     * @brief Loads configuration from a local JSON file.
     * @param file_path The path to the JSON file.
     * @return A JSON object containing the loaded configuration. Returns empty if file not found or invalid.
     */
    json load_local_config(const std::string& file_path) {
        std::ifstream file(file_path);
        if (!file.is_open()) {
            std::cerr << "ConfigLoader: Warning: Local config file not found: " << file_path << std::endl;
            return json::object();
        }

        try {
            json config;
            file >> config;
            std::cout << "ConfigLoader: Successfully loaded local config from: " << file_path << std::endl;
            return config;
        } catch (const json::parse_error& e) {
            std::cerr << "ConfigLoader: Error parsing local config file " << file_path << ": " << e.what() << std::endl;
            return json::object();
        }
    }

    /**
     * @brief Loads configuration from a remote REST API endpoint.
     * @param url The URL of the remote API.
     * @return A JSON object containing the loaded configuration. Returns empty if API call fails or response is invalid.
     */
    json load_remote_config(const std::string& url) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            throw std::runtime_error("ConfigLoader: Failed to initialize CURL easy handle for remote config.");
        }

        std::string response_string;
        long http_code = 0;

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_string);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L); // Timeout after 10 seconds
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // Follow redirects

        CURLcode res = curl_easy_perform(curl);
        if (res != CURLE_OK) {
            std::cerr << "ConfigLoader: Error fetching remote config from " << url << ": " << curl_easy_strerror(res) << std::endl;
            curl_easy_cleanup(curl);
            return json::object();
        }

        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_easy_cleanup(curl);

        if (http_code != 200) {
            std::cerr << "ConfigLoader: Remote config API returned HTTP " << http_code << " from " << url << std::endl;
            return json::object();
        }

        try {
            json config = json::parse(response_string);
            std::cout << "ConfigLoader: Successfully loaded remote config from: " << url << std::endl;
            return config;
        } catch (const json::parse_error& e) {
            std::cerr << "ConfigLoader: Error parsing remote config JSON from " << url << ": " << e.what() << std::endl;
            return json::object();
        }
    }

    /**
     * @brief Recursively merges `override_config` into `base_config`.
     *        Values in `override_config` will overwrite values in `base_config`.
     *        If both are objects, they are merged recursively.
     * @param base_config The base configuration to be modified.
     * @param override_config The configuration to apply as overrides.
     */
    void merge_configs(json& base_config, const json& override_config) {
        for (json::const_iterator it = override_config.begin(); it != override_config.end(); ++it) {
            if (base_config.contains(it.key()) && base_config[it.key()].is_object() && it.value().is_object()) {
                // Both are objects, merge recursively
                merge_configs(base_config[it.key()], it.value());
            } else {
                // Override or add the value
                base_config[it.key()] = it.value();
            }
        }
    }

    /**
     * @brief Loads and merges configurations from local and remote sources.
     * @param local_file_path Path to the local JSON config file.
     * @param remote_url URL of the remote REST API config endpoint.
     * @param remote_overrides_local If true, remote config overrides local; otherwise, local overrides remote.
     * @return The final merged configuration.
     */
    json load_and_merge(const std::string& local_file_path, const std::string& remote_url, bool remote_overrides_local = true) {
        json local_cfg = load_local_config(local_file_path);
        json remote_cfg = load_remote_config(remote_url);

        if (remote_overrides_local) {
            // Start with local, then apply remote overrides
            merged_config_ = local_cfg;
            merge_configs(merged_config_, remote_cfg);
            std::cout << "ConfigLoader: Merged config (remote overrides local)." << std::endl;
        } else {
            // Start with remote, then apply local overrides
            merged_config_ = remote_cfg;
            merge_configs(merged_config_, local_cfg);
            std::cout << "ConfigLoader: Merged config (local overrides remote)." << std::endl;
        }
        return merged_config_;
    }

    /**
     * @brief Returns the currently loaded and merged configuration.
     * @return The merged JSON configuration.
     */
    const json& get_config() const {
        return merged_config_;
    }

private:
    json merged_config_;
};


// --- Main Function for Demonstration ---
int main() {
    std::cout << "--- SiemensGPT Configuration Loader and Merger ---\n\n";

    // --- Setup: Create dummy local config file ---
    const std::string local_config_file = "local_config.json";
    std::ofstream local_file(local_config_file);
    if (local_file.is_open()) {
        local_file << R"({
            "app_name": "SiemensApp",
            "version": "1.0.0",
            "database": {
                "host": "localhost",
                "port": 5432,
                "user": "admin"
            },
            "features": {
                "featureA": true,
                "featureB": false
            },
            "log_level": "INFO"
        })";
        local_file.close();
        std::cout << "Created dummy local config file: " << local_config_file << "\n";
    } else {
        std::cerr << "Error: Could not create local_config.json\n";
        return 1;
    }

    // --- Setup: Define a dummy remote API endpoint ---
    // You can use a service like 'JSONPlaceholder' or 'Mocky' for testing.
    // For a quick test, you can use a public JSON endpoint.
    // Example: https://jsonplaceholder.typicode.com/posts/1 (not a config, but valid JSON)
    // Or a custom mock API like: https://run.mocky.io/v3/YOUR_MOCK_ID
    // For this demo, let's use a mock service.
    // Create a mock JSON response at a service like https://designer.mocky.io/
    // Example JSON for remote:
    // {
    //   "version": "1.1.0",
    //   "database": {
    //     "port": 5433,
    //     "password": "remote_password"
    //   },
    //   "features": {
    //     "featureB": true,
    //     "featureC": true
    //   },
    //   "log_level": "DEBUG",
    //   "remote_setting": "enabled"
    // }
    // Replace with your actual mock URL if you create one.
    // For a quick demonstration, I'll use a hardcoded string to simulate a remote response.
    // In a real scenario, this would be a live URL.
    const std::string remote_config_url = "https://run.mocky.io/v3/4211a7a2-f852-4467-93ae-c923d3876e5d"; // Example Mocky URL

    std::cout << "Attempting to load config from local: " << local_config_file
              << " and remote: " << remote_config_url << "\n\n";

    try {
        ConfigLoader loader;

        // --- Scenario 1: Remote overrides Local (typical) ---
        std::cout << "--- Merging (Remote Overrides Local) ---\n";
        json final_config_remote_override = loader.load_and_merge(local_config_file, remote_config_url, true);
        std::cout << "\nFinal Merged Configuration (Remote overrides Local):\n";
        std::cout << final_config_remote_override.dump(2) << "\n\n";

        // --- Scenario 2: Local overrides Remote (less common, but possible) ---
        // Reset loader state for a fresh merge demo
        loader = ConfigLoader(); // Reinitialize to clear previous merged_config_
        std::cout << "--- Merging (Local Overrides Remote) ---\n";
        json final_config_local_override = loader.load_and_merge(local_config_file, remote_config_url, false);
        std::cout << "\nFinal Merged Configuration (Local overrides Remote):\n";
        std::cout << final_config_local_override.dump(2) << "\n\n";


    } catch (const std::exception& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    }

    // --- Cleanup ---
    std::remove(local_config_file.c_str());
    std::cout << "Cleaned up dummy local config file: " << local_config_file << "\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}