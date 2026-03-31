#include <iostream>     // For std::cout, std::cerr
#include <string>       // For std::string, std::getline
#include <sstream>      // For std::stringstream (to simulate network stream)
#include <vector>       // For std::vector
#include <optional>     // For std::optional (C++17)
#include <set>          // For std::set (for enum validation)

// Include the nlohmann/json header
// Make sure json.hpp is in your include path, e.g., in a folder named 'nlohmann'
#include "nlohmann/json.hpp"

// Alias for convenience
using json = nlohmann::json;

/**
 * @brief Validates a parsed JSON configuration against a predefined schema.
 * @param config The JSON object to validate.
 * @param errorMessage A reference to a string where validation errors will be appended.
 * @return true if the configuration is valid, false otherwise.
 */
bool validateDeviceConfig(const json& config, std::string& errorMessage) {
    bool isValid = true;

    // 1. Root element must be an object
    if (!config.is_object()) {
        errorMessage += "Validation Error: Root element must be a JSON object.\n";
        return false; // Critical error, no further validation makes sense
    }

    // 2. Validate 'deviceName' (Required, string, non-empty)
    if (!config.contains("deviceName")) {
        errorMessage += "Validation Error: Missing required field 'deviceName'.\n";
        isValid = false;
    } else if (!config["deviceName"].is_string()) {
        errorMessage += "Validation Error: 'deviceName' must be a string.\n";
        isValid = false;
    } else if (config["deviceName"].get<std::string>().empty()) {
        errorMessage += "Validation Error: 'deviceName' cannot be empty.\n";
        isValid = false;
    }

    // 3. Validate 'deviceId' (Required, integer, positive)
    if (!config.contains("deviceId")) {
        errorMessage += "Validation Error: Missing required field 'deviceId'.\n";
        isValid = false;
    } else if (!config["deviceId"].is_number_integer()) {
        errorMessage += "Validation Error: 'deviceId' must be an integer.\n";
        isValid = false;
    } else if (config["deviceId"].get<int>() <= 0) {
        errorMessage += "Validation Error: 'deviceId' must be a positive integer.\n";
        isValid = false;
    }

    // 4. Validate 'isActive' (Required, boolean)
    if (!config.contains("isActive")) {
        errorMessage += "Validation Error: Missing required field 'isActive'.\n";
        isValid = false;
    } else if (!config["isActive"].is_boolean()) {
        errorMessage += "Validation Error: 'isActive' must be a boolean.\n";
        isValid = false;
    }

    // 5. Validate 'sensors' (Optional, array of strings)
    if (config.contains("sensors")) {
        if (!config["sensors"].is_array()) {
            errorMessage += "Validation Error: 'sensors' must be an array if present.\n";
            isValid = false;
        } else {
            for (size_t i = 0; i < config["sensors"].size(); ++i) {
                if (!config["sensors"][i].is_string()) {
                    errorMessage += "Validation Error: All elements in 'sensors' array must be strings.\n";
                    isValid = false;
                    break; // No need to check further elements
                }
            }
        }
    }

    // 6. Validate 'firmwareVersion' (Optional, string, non-empty if present)
    if (config.contains("firmwareVersion")) {
        if (!config["firmwareVersion"].is_string()) {
            errorMessage += "Validation Error: 'firmwareVersion' must be a string if present.\n";
            isValid = false;
        } else if (config["firmwareVersion"].get<std::string>().empty()) {
            errorMessage += "Validation Error: 'firmwareVersion' cannot be empty if present.\n";
            isValid = false;
        }
    }

    // 7. Validate 'settings' (Optional, object with nested fields)
    if (config.contains("settings")) {
        const json& settings = config["settings"];
        if (!settings.is_object()) {
            errorMessage += "Validation Error: 'settings' must be an object if present.\n";
            isValid = false;
        } else {
            // Validate 'settings.timeout' (Optional, integer, positive)
            if (settings.contains("timeout")) {
                if (!settings["timeout"].is_number_integer()) {
                    errorMessage += "Validation Error: 'settings.timeout' must be an integer if present.\n";
                    isValid = false;
                } else if (settings["timeout"].get<int>() <= 0) {
                    errorMessage += "Validation Error: 'settings.timeout' must be a positive integer if present.\n";
                    isValid = false;
                }
            }

            // Validate 'settings.logLevel' (Optional, string, enum)
            if (settings.contains("logLevel")) {
                if (!settings["logLevel"].is_string()) {
                    errorMessage += "Validation Error: 'settings.logLevel' must be a string if present.\n";
                    isValid = false;
                } else {
                    static const std::set<std::string> validLogLevels = {"INFO", "WARN", "ERROR"};
                    if (validLogLevels.find(settings["logLevel"].get<std::string>()) == validLogLevels.end()) {
                        errorMessage += "Validation Error: 'settings.logLevel' must be one of 'INFO', 'WARN', 'ERROR' if present.\n";
                        isValid = false;
                    }
                }
            }
        }
    }

    return isValid;
}

/**
 * @brief Reads JSON-formatted configuration data from a network stream, parses it,
 *        and validates it against a predefined schema.
 * @param networkStream An input stream representing the network data.
 * @param validationErrors A reference to a string where parsing and validation errors will be stored.
 * @return An optional `nlohmann::json` object containing the validated configuration,
 *         or `std::nullopt` if parsing or validation fails.
 */
std::optional<json> readAndValidateConfigFromStream(
    std::istream& networkStream,
    std::string& validationErrors) {

    std::string jsonData;
    std::string line;

    // Read all data from the stream
    while (std::getline(networkStream, line)) {
        jsonData += line;
        if (networkStream.eof()) break; // Handle cases where the last line doesn't have a newline
        jsonData += "\n"; // Re-add newline if it was present in the stream
    }

    if (jsonData.empty()) {
        validationErrors = "Error: No data received from the stream.\n";
        return std::nullopt;
    }

    json parsedConfig;
    try {
        parsedConfig = json::parse(jsonData);
    } catch (const json::parse_error& e) {
        validationErrors = "JSON Parsing Error: " + std::string(e.what()) + "\n";
        return std::nullopt;
    }

    // Perform validation
    if (!validateDeviceConfig(parsedConfig, validationErrors)) {
        // validationErrors already contains the details
        return std::nullopt;
    }

    return parsedConfig; // Validation successful
}

int main() {
    std::cout << "--- SiemensGPT Configuration Validator ---\n\n";

    // --- Test Case 1: Valid Configuration ---
    std::cout << "Test Case 1: Valid Configuration\n";
    std::string validJson = R"({
        "deviceName": "TurbineController_A1",
        "deviceId": 1001,
        "isActive": true,
        "sensors": [
            "TemperatureSensor_01",
            "PressureSensor_02"
        ],
        "firmwareVersion": "1.2.5-beta",
        "settings": {
            "timeout": 30000,
            "logLevel": "INFO"
        }
    })";
    std::stringstream validStream(validJson);
    std::string errors1;
    std::optional<json> config1 = readAndValidateConfigFromStream(validStream, errors1);

    if (config1) {
        std::cout << "  SUCCESS: Configuration is valid.\n";
        std::cout << "  Parsed Config:\n" << config1->dump(2) << "\n\n";
    } else {
        std::cerr << "  FAILURE: Configuration is invalid.\n" << errors1 << "\n\n";
    }

    // --- Test Case 2: Missing Required Field ('deviceId') ---
    std::cout << "Test Case 2: Missing Required Field ('deviceId')\n";
    std::string missingFieldJson = R"({
        "deviceName": "TurbineController_B2",
        "isActive": false
    })";
    std::stringstream missingFieldStream(missingFieldJson);
    std::string errors2;
    std::optional<json> config2 = readAndValidateConfigFromStream(missingFieldStream, errors2);

    if (config2) {
        std::cout << "  SUCCESS: Configuration is valid.\n";
    } else {
        std::cerr << "  FAILURE: Configuration is invalid.\n" << errors2 << "\n\n";
    }

    // --- Test Case 3: Invalid Type ('deviceId' as string) ---
    std::cout << "Test Case 3: Invalid Type ('deviceId' as string)\n";
    std::string invalidTypeJson = R"({
        "deviceName": "ValveActuator_C3",
        "deviceId": "1003",
        "isActive": true
    })";
    std::stringstream invalidTypeStream(invalidTypeJson);
    std::string errors3;
    std::optional<json> config3 = readAndValidateConfigFromStream(invalidTypeStream, errors3);

    if (config3) {
        std::cout << "  SUCCESS: Configuration is valid.\n";
    } else {
        std::cerr << "  FAILURE: Configuration is invalid.\n" << errors3 << "\n\n";
    }

    // --- Test Case 4: Invalid Value ('deviceId' negative, 'logLevel' unknown) ---
    std::cout << "Test Case 4: Invalid Value ('deviceId' negative, 'logLevel' unknown)\n";
    std::string invalidValueJson = R"({
        "deviceName": "SensorHub_D4",
        "deviceId": -5,
        "isActive": true,
        "settings": {
            "timeout": 1000,
            "logLevel": "DEBUG"
        }
    })";
    std::stringstream invalidValueStream(invalidValueJson);
    std::string errors4;
    std::optional<json> config4 = readAndValidateConfigFromStream(invalidValueStream, errors4);

    if (config4) {
        std::cout << "  SUCCESS: Configuration is valid.\n";
    } else {
        std::cerr << "  FAILURE: Configuration is invalid.\n" << errors4 << "\n\n";
    }

    // --- Test Case 5: Invalid JSON format ---
    std::cout << "Test Case 5: Invalid JSON format\n";
    std::string malformedJson = R"({
        "deviceName": "BrokenDevice",
        "deviceId": 123,
        "isActive": true,
    )"; // Missing closing brace
    std::stringstream malformedStream(malformedJson);
    std::string errors5;
    std::optional<json> config5 = readAndValidateConfigFromStream(malformedStream, errors5);

    if (config5) {
        std::cout << "  SUCCESS: Configuration is valid.\n";
    } else {
        std::cerr << "  FAILURE: Configuration is invalid.\n" << errors5 << "\n\n";
    }

    // --- Test Case 6: Empty 'firmwareVersion' (invalid if present) ---
    std::cout << "Test Case 6: Empty 'firmwareVersion' (invalid if present)\n";
    std::string emptyFirmwareJson = R"({
        "deviceName": "EmptyFW",
        "deviceId": 10,
        "isActive": true,
        "firmwareVersion": ""
    })";
    std::stringstream emptyFirmwareStream(emptyFirmwareJson);
    std::string errors6;
    std::optional<json> config6 = readAndValidateConfigFromStream(emptyFirmwareStream, errors6);

    if (config6) {
        std::cout << "  SUCCESS: Configuration is valid.\n";
    } else {
        std::cerr << "  FAILURE: Configuration is invalid.\n" << errors6 << "\n\n";
    }

    return 0;
}