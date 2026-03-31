#include <iostream>  // For standard input/output (std::cout, std::cerr)
#include <string>    // For std::string
#include <map>       // For std::map to store key-value pairs
#include <optional>  // For std::optional (C++17)
#include <chrono>    // For std::chrono (time management)
#include <cstdlib>   // For std::getenv
#include <stdexcept> // For std::runtime_error (JSON parsing errors)
#include <thread>    // For std::this_thread::sleep_for (for testing expiration)

// Include the nlohmann/json header
// Make sure json.hpp is in your include path, e.g., in a folder named 'nlohmann'
#include "nlohmann/json.hpp"

// Alias for convenience
using json = nlohmann::json;

// --- Helper Struct for API Credentials ---
/**
 * @brief Represents a single API credential with its value and optional expiration time.
 */
struct ApiCredential {
    std::string value;
    std::optional<std::chrono::system_clock::time_point> expires_at; // Optional expiration time

    /**
     * @brief Checks if the credential has expired. If expires_at is not set, it never expires.
     * @return true if the credential is expired, false otherwise.
     */
    bool isExpired() const {
        if (!expires_at.has_value()) {
            return false; // Credential never expires
        }
        return std::chrono::system_clock::now() >= expires_at.value();
    }

    /**
     * @brief Returns a human-readable string indicating the expiration status.
     * @return A string describing the expiration status.
     */
    std::string getExpirationStatus() const {
        if (!expires_at.has_value()) {
            return "Never expires";
        }
        if (isExpired()) {
            return "Expired";
        }
        auto now = std::chrono::system_clock::now();
        auto remaining_seconds = std::chrono::duration_cast<std::chrono::seconds>(expires_at.value() - now).count();
        return "Expires in " + std::to_string(remaining_seconds) + "s";
    }
};

// --- API Key Manager Class ---
/**
 * @brief Manages API keys and tokens, handling their loading from environment variables,
 *        expiration checks, and simulated refreshing.
 */
class ApiKeyManager {
public:
    /**
     * @brief Constructs the ApiKeyManager and attempts to load initial credentials from an environment variable.
     * @param env_var_name The name of the environment variable containing the JSON-formatted credentials.
     * @param default_refresh_lifetime_seconds The default lifetime for simulated refreshed tokens (in seconds).
     */
    ApiKeyManager(const std::string& env_var_name, int default_refresh_lifetime_seconds = 300)
        : env_var_name_(env_var_name),
          default_token_lifetime_(std::chrono::seconds(default_refresh_lifetime_seconds)) {
        std::cout << "Initializing ApiKeyManager. Loading credentials from environment variable '" << env_var_name_ << "'...\n";
        if (!loadFromEnvironment()) {
            std::cerr << "Warning: Failed to load initial credentials from environment variable. Manager may be empty.\n";
        }
    }

    /**
     * @brief Retrieves a credential by its name. If the credential is expired, it attempts to refresh it.
     * @param name The name of the credential (e.g., "my_api_key", "auth_token").
     * @return An optional string containing the credential's value if found and valid, otherwise std::nullopt.
     */
    std::optional<std::string> getCredential(const std::string& name) {
        std::cout << "Attempting to get credential: '" << name << "'\n";
        auto it = credentials_.find(name);
        if (it == credentials_.end()) {
            std::cout << "  Credential '" << name << "' not found.\n";
            return std::nullopt;
        }

        ApiCredential& cred = it->second;
        std::cout << "  Current status for '" << name << "': " << cred.getExpirationStatus() << "\n";

        if (cred.isExpired()) {
            std::cout << "  Credential '" << name << "' is expired. Attempting to refresh...\n";
            if (simulateRefresh(name)) {
                std::cout << "  Refresh successful for '" << name << "'. New status: " << cred.getExpirationStatus() << "\n";
                return cred.value;
            } else {
                std::cerr << "  Failed to refresh credential '" << name << "'.\n";
                return std::nullopt;
            }
        }

        return cred.value;
    }

    /**
     * @brief Manually triggers a refresh for all currently managed credentials.
     *        In a real scenario, this might involve re-authenticating or requesting new tokens.
     * @return true if all refreshes (simulated) were successful, false otherwise.
     */
    bool refreshAllCredentials() {
        std::cout << "\nManually refreshing all credentials...\n";
        bool all_successful = true;
        for (auto& pair : credentials_) {
            if (!simulateRefresh(pair.first)) {
                all_successful = false;
                std::cerr << "  Failed to refresh '" << pair.first << "'.\n";
            } else {
                std::cout << "  Refreshed '" << pair.first << "'. New status: " << pair.second.getExpirationStatus() << "\n";
            }
        }
        return all_successful;
    }

    /**
     * @brief Prints the current state of all managed credentials (name, partial value, and expiration status).
     */
    void printCredentialsStatus() const {
        std::cout << "\n--- Current Credential Status ---\n";
        if (credentials_.empty()) {
            std::cout << "No credentials managed.\n";
            return;
        }
        for (const auto& pair : credentials_) {
            // Print only a substring of the value for brevity and security in logs
            std::string display_value = pair.second.value.length() > 8 ? pair.second.value.substr(0, 8) + "..." : pair.second.value;
            std::cout << "  " << pair.first << ": (Value: " << display_value << ")"
                      << " Status: " << pair.second.getExpirationStatus() << "\n";
        }
        std::cout << "---------------------------------\n";
    }

private:
    std::string env_var_name_;
    std::map<std::string, ApiCredential> credentials_;
    std::chrono::seconds default_token_lifetime_;

    /**
     * @brief Loads credentials from the environment variable specified by `env_var_name_`.
     *        Expected format: JSON object where keys are credential names and values are
     *        objects with "value" (string) and optionally "expires_in_seconds" (int).
     *        If "expires_in_seconds" is 0 or missing, the credential is treated as never expiring.
     * @return true if loading was successful, false otherwise.
     */
    bool loadFromEnvironment() {
        const char* env_str = std::getenv(env_var_name_.c_str());
        if (!env_str) {
            std::cerr << "Error: Environment variable '" << env_var_name_ << "' not set.\n";
            return false;
        }

        std::string json_str(env_str);
        if (json_str.empty()) {
            std::cerr << "Error: Environment variable '" << env_var_name_ << "' is empty.\n";
            return false;
        }

        try {
            json j = json::parse(json_str);
            if (!j.is_object()) {
                std::cerr << "Error: Environment variable content is not a JSON object.\n";
                return false;
            }

            credentials_.clear(); // Clear existing credentials before loading new ones
            for (json::const_iterator it = j.begin(); it != j.end(); ++it) {
                const std::string& name = it.key();
                const json& cred_data = it.value();

                if (!cred_data.is_object() || !cred_data.contains("value") || !cred_data["value"].is_string()) {
                    std::cerr << "Warning: Credential '" << name << "' is malformed (missing 'value' or not an object). Skipping.\n";
                    continue;
                }

                ApiCredential new_cred;
                new_cred.value = cred_data["value"].get<std::string>();

                // Check for 'expires_in_seconds' and set expiration if positive
                if (cred_data.contains("expires_in_seconds") && cred_data["expires_in_seconds"].is_number_integer()) {
                    long long expires_in = cred_data["expires_in_seconds"].get<long long>();
                    if (expires_in > 0) {
                        new_cred.expires_at = std::chrono::system_clock::now() + std::chrono::seconds(expires_in);
                    }
                    // If expires_in is 0 or negative, expires_at remains nullopt (never expires)
                }
                // If expires_in_seconds is missing, expires_at remains nullopt (never expires)

                credentials_[name] = new_cred;
                std::cout << "  Loaded credential '" << name << "'. Initial status: " << new_cred.getExpirationStatus() << "\n";
            }
            return true;
        } catch (const json::parse_error& e) {
            std::cerr << "Error parsing JSON from environment variable: " << e.what() << "\n";
            return false;
        } catch (const std::exception& e) {
            std::cerr << "An unexpected error occurred during environment variable loading: " << e.what() << "\n";
            return false;
        }
    }

    /**
     * @brief Simulates the refresh process for a given credential.
     *        In a real application, this would involve making a network request to an auth server.
     *        For this demo, it generates a new placeholder value and extends the expiration.
     * @param credential_name The name of the credential to refresh.
     * @return true if the simulation was "successful", false otherwise.
     */
    bool simulateRefresh(const std::string& credential_name) {
        auto it = credentials_.find(credential_name);
        if (it == credentials_.end()) {
            std::cerr << "Error: Cannot simulate refresh for non-existent credential '" << credential_name << "'.\n";
            return false;
        }

        // Simulate generating a new token/key (e.g., by appending current time)
        std::string new_value = "refreshed_" + credential_name + "_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        it->second.value = new_value;

        // Extend expiration time based on the default refresh lifetime
        it->second.expires_at = std::chrono::system_clock::now() + default_token_lifetime_;

        // In a real scenario, you'd check HTTP response codes, parse new token/expiration, etc.
        // For this demo, we assume success.
        return true;
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT API Key Manager Demo ---\n";
    std::cout << "This program demonstrates managing API keys/tokens with expiration and refresh.\n";
    std::cout << "It reads initial configuration from an environment variable.\n\n";

    const std::string ENV_VAR_NAME = "SIEMENSGPT_API_CREDENTIALS";

    // --- IMPORTANT: How to set the environment variable for testing ---
    std::cout << "To test this program, you MUST set the environment variable '" << ENV_VAR_NAME << "'\n";
    std::cout << "before running the executable. Here are examples for different shells:\n\n";
    std::cout << "Example (Linux/macOS bash):\n";
    std::cout << "  export " << ENV_VAR_NAME << "='{\"my_api_key\":{\"value\":\"sk-initial_key_123\",\"expires_in_seconds\":5}, \"auth_token\":{\"value\":\"jwt-initial_token_abc\",\"expires_in_seconds\":10}, \"static_key\":{\"value\":\"static_value_xyz\"}, \"another_static_key\":{\"value\":\"another_static_value\", \"expires_in_seconds\":0}}'\n\n";
    std::cout << "Example (Windows Command Prompt):\n";
    std::cout << "  set " << ENV_VAR_NAME << "=\"{\\\"my_api_key\\\":{\\\"value\\\":\\\"sk-initial_key_123\\\",\\\"expires_in_seconds\\\":5}, \\\"auth_token\\\":{\\\"value\\\":\\\"jwt-initial_token_abc\\\",\\\"expires_in_seconds\\\":10}, \\\"static_key\\\":{\\\"value\\\":\\\"static_value_xyz\\\"}, \\\"another_static_key\\\":{\\\"value\\\":\\\"another_static_value\\\", \\\"expires_in_seconds\\\":0}}\"\n\n";
    std::cout << "Example (Windows PowerShell):\n";
    std::cout << "  $env:" << ENV_VAR_NAME << " = '{\"my_api_key\":{\"value\":\"sk-initial_key_123\",\"expires_in_seconds\":5}, \"auth_token\":{\"value\":\"jwt-initial_token_abc\",\"expires_in_seconds\":10}, \"static_key\":{\"value\":\"static_value_xyz\"}, \"another_static_key\":{\"value\":\"another_static_value\", \"expires_in_seconds\":0}}'\n";
    std::cout << "--------------------------------------------------------------------------\n\n";

    // Create the manager. New tokens generated by simulateRefresh will be valid for 15 seconds.
    ApiKeyManager manager(ENV_VAR_NAME, 15);

    manager.printCredentialsStatus();

    // --- Test Case 1: Get a valid, non-expired credential ---
    std::cout << "\n--- Test Case 1: Get valid 'auth_token' ---\n";
    if (auto token = manager.getCredential("auth_token")) {
        std::cout << "  Successfully retrieved 'auth_token': " << token.value().substr(0, 15) << "...\n";
    } else {
        std::cout << "  Failed to retrieve 'auth_token'.\n";
    }
    manager.printCredentialsStatus();

    // --- Test Case 2: Get a non-existent credential ---
    std::cout << "\n--- Test Case 2: Get non-existent 'non_existent_key' ---\n";
    if (auto non_existent = manager.getCredential("non_existent_key")) {
        std::cout << "  Unexpectedly retrieved 'non_existent_key': " << non_existent.value() << "\n";
    } else {
        std::cout << "  Correctly failed to retrieve 'non_existent_key'.\n";
    }
    manager.printCredentialsStatus();

    // --- Test Case 3: Get a credential that will expire soon, then wait and get again (auto-refresh) ---
    std::cout << "\n--- Test Case 3: Get 'my_api_key', wait for expiration, then get again (auto-refresh) ---\n";
    if (auto key1 = manager.getCredential("my_api_key")) {
        std::cout << "  Retrieved 'my_api_key' (initial): " << key1.value().substr(0, 10) << "...\n";
    } else {
        std::cout << "  Failed to retrieve 'my_api_key' initially.\n";
    }
    manager.printCredentialsStatus();

    std::cout << "\nWaiting for 6 seconds for 'my_api_key' to expire...\n";
    std::this_thread::sleep_for(std::chrono::seconds(6)); // Wait longer than 'my_api_key's initial 5s expiration

    if (auto key2 = manager.getCredential("my_api_key")) {
        std::cout << "  Retrieved 'my_api_key' (after wait, should be auto-refreshed): " << key2.value().substr(0, 10) << "...\n";
    } else {
        std::cout << "  Failed to retrieve 'my_api_key' after expiration.\n";
    }
    manager.printCredentialsStatus();

    // --- Test Case 4: Get a static key (never expires, implicitly) ---
    std::cout << "\n--- Test Case 4: Get 'static_key' (never expires, implicitly) ---\n";
    if (auto static_key = manager.getCredential("static_key")) {
        std::cout << "  Retrieved 'static_key': " << static_key.value() << "\n";
    } else {
        std::cout << "  Failed to retrieve 'static_key'.\n";
    }
    manager.printCredentialsStatus();

    // --- Test Case 5: Get another static key (never expires, explicitly with expires_in_seconds: 0) ---
    std::cout << "\n--- Test Case 5: Get 'another_static_key' (never expires, explicitly) ---\n";
    if (auto another_static_key = manager.getCredential("another_static_key")) {
        std::cout << "  Retrieved 'another_static_key': " << another_static_key.value() << "\n";
    } else {
        std::cout << "  Failed to retrieve 'another_static_key'.\n";
    }
    manager.printCredentialsStatus();

    // --- Test Case 6: Manual refresh of all credentials ---
    std::cout << "\n--- Test Case 6: Manual refresh of all credentials ---\n";
    manager.refreshAllCredentials();
    manager.printCredentialsStatus();

    // Get a credential after manual refresh to confirm new value/expiration
    std::cout << "\n--- Test Case 7: Get 'auth_token' after manual refresh ---\n";
    if (auto token_after_refresh = manager.getCredential("auth_token")) {
        std::cout << "  Retrieved 'auth_token' (after manual refresh): " << token_after_refresh.value().substr(0, 15) << "...\n";
    } else {
        std::cout << "  Failed to retrieve 'auth_token' after manual refresh.\n";
    }
    manager.printCredentialsStatus();

    std::cout << "\n--- Demo Finished ---\n";

    return 0;
}