#include <iostream>  // For std::cout, std::cerr, std::cin, std::getline
#include <fstream>   // For std::ifstream, std::ofstream
#include <string>    // For std::string
#include <map>       // For std::map to store configuration data
#include <algorithm> // For std::remove_if, std::isspace
#include <stdexcept> // For std::runtime_error
#include <filesystem> // For std::filesystem::remove (C++17+)

// Helper function to trim whitespace from both ends of a string
std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\n\r\f\v");
    if (std::string::npos == first) {
        return str; // String contains only whitespace or is empty
    }
    size_t last = str.find_last_not_of(" \t\n\r\f\v");
    return str.substr(first, (last - first + 1));
}

/**
 * @brief Manages configuration data loaded from INI files.
 *        Supports sections and key-value pairs, and treats dot-separated section names
 *        (e.g., [App.Settings]) as distinct sections for hierarchical organization.
 */
class IniConfigManager {
public:
    // Stores configuration data: map of section names to map of key-value pairs
    using ConfigData = std::map<std::string, std::map<std::string, std::string>>;

    /**
     * @brief Loads configuration from an INI file.
     *        Clears any previously loaded configuration.
     * @param filename The path to the INI file.
     * @throws std::runtime_error if the file cannot be opened or if parsing errors occur.
     */
    void load(const std::string& filename) {
        std::ifstream file(filename);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open INI file: " + filename);
        }

        config_data_.clear(); // Clear existing configuration before loading new one
        std::string current_section; // Keeps track of the section being parsed
        std::string line;
        int line_num = 0;

        while (std::getline(file, line)) {
            line_num++;
            std::string trimmed_line = trim(line);

            if (trimmed_line.empty() || trimmed_line[0] == ';' || trimmed_line[0] == '#') {
                // Ignore empty lines and comments
                continue;
            }

            if (trimmed_line[0] == '[' && trimmed_line.back() == ']') {
                // Section header: [SectionName]
                current_section = trimmed_line.substr(1, trimmed_line.length() - 2);
                current_section = trim(current_section); // Trim whitespace within section name
                if (current_section.empty()) {
                    throw std::runtime_error("Invalid empty section name at line " + std::to_string(line_num) + " in " + filename);
                }
                config_data_[current_section]; // Ensure the section exists in the map
            } else {
                // Key-value pair: key=value
                size_t equals_pos = trimmed_line.find('=');
                if (equals_pos != std::string::npos) {
                    if (current_section.empty()) {
                        throw std::runtime_error("Key-value pair found before any section header at line " + std::to_string(line_num) + " in " + filename);
                    }
                    std::string key = trim(trimmed_line.substr(0, equals_pos));
                    std::string value = trim(trimmed_line.substr(equals_pos + 1));
                    if (key.empty()) {
                         throw std::runtime_error("Empty key found in section '" + current_section + "' at line " + std::to_string(line_num) + " in " + filename);
                    }
                    config_data_[current_section][key] = value;
                } else {
                    // Line is not a section and not a key-value pair.
                    // For robustness, we'll issue a warning for unparsable lines.
                    if (!current_section.empty()) {
                         std::cerr << "Warning: Unparsable line in section '" << current_section << "' at line " << line_num << " in " << filename << ": '" << line << "'" << std::endl;
                    } else {
                         std::cerr << "Warning: Unparsable line outside any section at line " << line_num << " in " << filename << ": '" << line << "'" << std::endl;
                    }
                }
            }
        }
        file.close();
        std::cout << "Successfully loaded configuration from: " << filename << std::endl;
    }

    /**
     * @brief Retrieves a value from the configuration.
     * @param section The name of the section (e.g., "Database", "Application.Settings").
     * @param key The key within the section (e.g., "Host", "LogLevel").
     * @param default_value The value to return if the section or key is not found.
     * @return The configuration value as a string, or the default_value if not found.
     */
    std::string get_value(const std::string& section, const std::string& key, const std::string& default_value = "") const {
        auto section_it = config_data_.find(section);
        if (section_it != config_data_.end()) {
            auto key_it = section_it->second.find(key);
            if (key_it != section_it->second.end()) {
                return key_it->second;
            }
        }
        return default_value;
    }

    /**
     * @brief Checks if a specific section exists in the loaded configuration.
     * @param section The name of the section.
     * @return true if the section exists, false otherwise.
     */
    bool has_section(const std::string& section) const {
        return config_data_.count(section) > 0;
    }

    /**
     * @brief Checks if a specific key exists within a given section.
     * @param section The name of the section.
     * @param key The key to check.
     * @return true if the key exists in the section, false otherwise.
     */
    bool has_key(const std::string& section, const std::string& key) const {
        auto section_it = config_data_.find(section);
        if (section_it != config_data_.end()) {
            return section_it->second.count(key) > 0;
        }
        return false;
    }

    /**
     * @brief Prints the entire loaded configuration to standard output for debugging.
     */
    void print_config() const {
        std::cout << "\n--- Loaded Configuration ---\n";
        if (config_data_.empty()) {
            std::cout << "No configuration loaded.\n";
            return;
        }
        for (const auto& section_pair : config_data_) {
            std::cout << "[" << section_pair.first << "]\n";
            if (section_pair.second.empty()) {
                std::cout << "  (Empty section)\n";
            } else {
                for (const auto& key_value_pair : section_pair.second) {
                    std::cout << "  " << key_value_pair.first << " = " << key_value_pair.second << "\n";
                }
            }
        }
        std::cout << "----------------------------\n";
    }

private:
    ConfigData config_data_; // The main data structure holding all configuration
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT INI Configuration Manager ---\n\n";

    const std::string ini_filename = "app_config.ini";

    // --- Create a dummy INI file for demonstration ---
    std::ofstream ini_file(ini_filename);
    if (ini_file.is_open()) {
        ini_file << "; This is a comment for the database section\n";
        ini_file << "[Database]\n";
        ini_file << "Host=localhost\n";
        ini_file << "Port=5432\n";
        ini_file << "User=admin\n";
        ini_file << "Password=securepassword\n";
        ini_file << "\n"; // Empty line
        ini_file << "# Another comment for application settings\n";
        ini_file << "[Application.Settings]\n"; // Nested section using dot notation
        ini_file << "LogLevel=INFO\n";
        ini_file << "MaxConnections=100\n";
        ini_file << "EnableFeatureX=true\n";
        ini_file << "  \n"; // Empty line with whitespace
        ini_file << "[Application.Settings.Advanced]\n"; // Another nested section
        ini_file << "TimeoutMs=5000\n";
        ini_file << "RetryCount=3\n";
        ini_file << "UnknownKey\n"; // Malformed line (will generate a warning)
        ini_file << "[EmptySection]\n"; // An explicitly empty section
        ini_file.close();
        std::cout << "Created dummy INI file: '" << ini_filename << "'\n\n";
    } else {
        std::cerr << "Error: Could not create dummy INI file. Aborting demo.\n";
        return 1;
    }

    IniConfigManager config_manager;

    // --- Load the configuration ---
    try {
        config_manager.load(ini_filename);
        config_manager.print_config(); // Display the parsed configuration

        // --- Querying values ---
        std::cout << "\n--- Querying Configuration Values ---\n";
        std::cout << "Database Host: " << config_manager.get_value("Database", "Host", "127.0.0.1") << std::endl;
        std::cout << "Database Port: " << config_manager.get_value("Database", "Port", "3306") << std::endl;
        std::cout << "Database User: " << config_manager.get_value("Database", "User") << std::endl;
        std::cout << "Database Password: " << config_manager.get_value("Database", "Password", "default_pass") << std::endl;
        std::cout << "Database Connection Timeout (default): " << config_manager.get_value("Database", "ConnectionTimeout", "3000") << std::endl; // Key not found, returns default

        std::cout << "\nApplication Log Level: " << config_manager.get_value("Application.Settings", "LogLevel") << std::endl;
        std::cout << "Application Max Connections: " << config_manager.get_value("Application.Settings", "MaxConnections") << std::endl;
        std::cout << "Application Enable Feature X: " << config_manager.get_value("Application.Settings", "EnableFeatureX") << std::endl;
        std::cout << "Application Enable Feature Y (default): " << config_manager.get_value("Application.Settings", "EnableFeatureY", "false") << std::endl; // Key not found, returns default

        std::cout << "\nAdvanced TimeoutMs: " << config_manager.get_value("Application.Settings.Advanced", "TimeoutMs") << std::endl;
        std::cout << "Advanced RetryCount: " << config_manager.get_value("Application.Settings.Advanced", "RetryCount") << std::endl;
        std::cout << "Non-existent Section Key: " << config_manager.get_value("NonExistentSection", "Key", "SECTION_NOT_FOUND") << std::endl; // Section not found, returns default

        // --- Check for existence ---
        std::cout << "\n--- Checking Section/Key Existence ---\n";
        std::cout << "Has section 'Database': " << (config_manager.has_section("Database") ? "Yes" : "No") << std::endl;
        std::cout << "Has section 'Application.Settings': " << (config_manager.has_section("Application.Settings") ? "Yes" : "No") << std::endl;
        std::cout << "Has section 'NonExistentSection': " << (config_manager.has_section("NonExistentSection") ? "Yes" : "No") << std::endl;

        std::cout << "Has key 'Port' in 'Database': " << (config_manager.has_key("Database", "Port") ? "Yes" : "No") << std::endl;
        std::cout << "Has key 'NonExistentKey' in 'Database': " << (config_manager.has_key("Database", "NonExistentKey") ? "Yes" : "No") << std::endl;
        std::cout << "Has key 'LogLevel' in 'Application.Settings': " << (config_manager.has_key("Application.Settings", "LogLevel") ? "Yes" : "No") << std::endl;

    } catch (const std::runtime_error& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    // --- Clean up dummy file ---
    std::filesystem::remove(ini_filename);
    std::cout << "\nCleaned up dummy INI file.\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}