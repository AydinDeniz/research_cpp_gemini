#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <map>
#include <stdexcept>
#include <algorithm> // For std::remove_if
#include <cctype>    // For std::isspace, std::isdigit etc.
#include <variant>   // For C++17 std::variant

// Forward declarations
class JsonParser;

// --- JsonValue Definition ---
// A variant to hold different JSON types
class JsonValue {
public:
    enum Type {
        NUL, BOOLEAN, NUMBER, STRING, ARRAY, OBJECT
    };

private:
    Type type_;
    std::variant<
        std::nullptr_t,
        bool,
        double,
        std::string,
        std::vector<JsonValue>,
        std::map<std::string, JsonValue>
    > value_;

public:
    // Default constructor: initializes to null
    JsonValue() : type_(NUL), value_(nullptr) {}

    // Constructors for different types
    JsonValue(std::nullptr_t) : type_(NUL), value_(nullptr) {}
    JsonValue(bool b) : type_(BOOLEAN), value_(b) {}
    JsonValue(double d) : type_(NUMBER), value_(d) {}
    JsonValue(const std::string& s) : type_(STRING), value_(s) {}
    JsonValue(std::string&& s) : type_(STRING), value_(std::move(s)) {}
    JsonValue(const char* s) : type_(STRING), value_(std::string(s)) {}
    JsonValue(const std::vector<JsonValue>& arr) : type_(ARRAY), value_(arr) {}
    JsonValue(std::vector<JsonValue>&& arr) : type_(ARRAY), value_(std::move(arr)) {}
    JsonValue(const std::map<std::string, JsonValue>& obj) : type_(OBJECT), value_(obj) {}
    JsonValue(std::map<std::string, JsonValue>&& obj) : type_(OBJECT), value_(std::move(obj)) {}

    // Get the type of the JSON value
    Type get_type() const { return type_; }

    // Type checking methods
    bool is_null() const { return type_ == NUL; }
    bool is_bool() const { return type_ == BOOLEAN; }
    bool is_number() const { return type_ == NUMBER; }
    bool is_string() const { return type_ == STRING; }
    bool is_array() const { return type_ == ARRAY; }
    bool is_object() const { return type_ == OBJECT; }

    // Accessors (throw std::bad_variant_access if type mismatches)
    bool as_bool() const {
        if (!is_bool()) throw std::bad_variant_access("JsonValue is not a boolean.");
        return std::get<bool>(value_);
    }
    double as_double() const {
        if (!is_number()) throw std::bad_variant_access("JsonValue is not a number.");
        return std::get<double>(value_);
    }
    int as_int() const { // Convenience accessor for integers
        if (!is_number()) throw std::bad_variant_access("JsonValue is not a number.");
        return static_cast<int>(std::get<double>(value_));
    }
    const std::string& as_string() const {
        if (!is_string()) throw std::bad_variant_access("JsonValue is not a string.");
        return std::get<std::string>(value_);
    }
    const std::vector<JsonValue>& as_array() const {
        if (!is_array()) throw std::bad_variant_access("JsonValue is not an array.");
        return std::get<std::vector<JsonValue>>(value_);
    }
    const std::map<std::string, JsonValue>& as_object() const {
        if (!is_object()) throw std::bad_variant_access("JsonValue is not an object.");
        return std::get<std::map<std::string, JsonValue>>(value_);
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

    /**
     * @brief Recursively retrieves a JsonValue at a specified dot-notation path.
     *        Supports object keys (e.g., "address.city") and array indices (e.g., "courses[0].title").
     * @param path The dot-notation path to the desired value.
     * @return A const reference to the JsonValue at the specified path.
     * @throws std::runtime_error if the path is invalid, or std::out_of_range/std::bad_variant_access if a key/index is not found or type mismatch occurs.
     */
    const JsonValue& get_value_at_path(const std::string& path) const {
        if (path.empty()) return *this;

        std::stringstream ss(path);
        std::string segment;
        const JsonValue* current_node = this;

        while (std::getline(ss, segment, '.')) {
            if (segment.empty()) throw std::runtime_error("Invalid empty path segment in '" + path + "'");

            size_t open_bracket = segment.find('[');
            if (open_bracket != std::string::npos) { // Handle array access (e.g., "key[index]")
                std::string key = segment.substr(0, open_bracket);
                std::string index_str = segment.substr(open_bracket + 1);
                size_t close_bracket = index_str.find(']');
                if (close_bracket == std::string::npos) throw std::runtime_error("Malformed array index in path: " + segment);
                
                int index;
                try {
                    index = std::stoi(index_str.substr(0, close_bracket));
                } catch (const std::exception& e) {
                    throw std::runtime_error("Invalid array index format in path: " + segment + " (" + e.what() + ")");
                }

                // First, access the object key that holds the array
                current_node = &((*current_node)[key]);
                // Then, access the element within the array by index
                current_node = &((*current_node)[index]);
            } else { // Standard object key access
                current_node = &((*current_node)[segment]);
            }
        }
        return *current_node;
    }
};

// --- JsonParser Class ---
class JsonParser {
private:
    const std::string& json_str_; // Reference to the JSON string to parse
    size_t current_pos_;          // Current position in the JSON string

    // Skips whitespace characters from the current position
    void skip_whitespace() {
        while (current_pos_ < json_str_.length() && std::isspace(json_str_[current_pos_])) {
            current_pos_++;
        }
    }

    // Peeks at the next non-whitespace character without advancing the position
    char peek_char() {
        skip_whitespace();
        if (current_pos_ < json_str_.length()) {
            return json_str_[current_pos_];
        }
        return '\0'; // End of string
    }

    // Reads the next non-whitespace character and advances the position
    char read_char() {
        skip_whitespace();
        if (current_pos_ >= json_str_.length()) {
            throw std::runtime_error("Unexpected end of JSON input at position " + std::to_string(current_pos_));
        }
        return json_str_[current_pos_++];
    }

    // Reads the next non-whitespace character and verifies it matches 'expected'
    void expect_char(char expected) {
        char actual = read_char();
        if (actual != expected) {
            throw std::runtime_error("Expected '" + std::string(1, expected) + "', but got '" + std::string(1, actual) + "' at position " + std::to_string(current_pos_ - 1));
        }
    }

    // Parses a JSON string value (e.g., "hello world")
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
                        // A full parser would convert these to actual Unicode characters.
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

    // Parses a JSON number value (e.g., 123, -4.5, 6.02e+23)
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

    // Parses a JSON boolean value ('true' or 'false')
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

    // Parses a JSON null value ('null')
    std::nullptr_t parse_null() {
        skip_whitespace();
        if (json_str_.substr(current_pos_, 4) == "null") {
            current_pos_ += 4;
            return nullptr;
        }
        throw std::runtime_error("Expected 'null' at position " + std::to_string(current_pos_));
    }

    // Parses a JSON array value (e.g., [1, "two", true])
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
            char next = read_char();
            if (next == ']') break; // End of array
            if (next != ',') throw std::runtime_error("Expected ',' or ']' in array at position " + std::to_string(current_pos_ - 1));
        }
        return arr;
    }

    // Parses a JSON object value (e.g., { "key": "value", "num": 123 })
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
            char next = read_char();
            if (next == '}') break; // End of object
            if (next != ',') throw std::runtime_error("Expected ',' or '}' in object at position " + std::to_string(current_pos_ - 1));
        }
        return obj;
    }

    /**
     * @brief Parses any JSON value based on the next character.
     * @return A JsonValue object representing the parsed data.
     * @throws std::runtime_error if an unexpected character is found.
     */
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

public:
    /**
     * @brief Constructs a JsonParser with the given JSON content.
     * @param json_content The string containing the JSON data.
     */
    JsonParser(const std::string& json_content) : json_str_(json_content), current_pos_(0) {}

    /**
     * @brief Parses the entire JSON string.
     * @return The root JsonValue object.
     * @throws std::runtime_error if the JSON is malformed or has extra characters after the root.
     */
    JsonValue parse() {
        JsonValue root = parse_value();
        skip_whitespace();
        if (current_pos_ < json_str_.length()) {
            throw std::runtime_error("Extra characters after JSON root at position " + std::to_string(current_pos_));
        }
        return root;
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Simple JSON Parser (No External Libs) ---\n\n";

    const std::string json_filename = "data.json";

    // Create a dummy JSON file for testing
    std::ofstream ofs(json_filename);
    if (!ofs.is_open()) {
        std::cerr << "Error: Could not create " << json_filename << std::endl;
        return 1;
    }
    ofs << R"({
  "name": "Alice Smith",
  "age": 30,
  "isStudent": false,
  "gpa": 3.85,
  "address": {
    "street": "123 Main St",
    "city": "Anytown",
    "zip": "12345"
  },
  "courses": [
    {"title": "Math I", "credits": 3},
    {"title": "Physics II", "credits": 4, "instructor": "Dr. Who"},
    {"title": "Chemistry", "credits": 3}
  ],
  "grades": [95, 88, 72, 91],
  "null_field": null,
  "description": "A student profile with various\n\"details\" and escaped\\/characters."
})";
    ofs.close();
    std::cout << "Created dummy JSON file: " << json_filename << "\n\n";

    // Read JSON content from file
    std::ifstream ifs(json_filename);
    if (!ifs.is_open()) {
        std::cerr << "Error: Could not open " << json_filename << std::endl;
        return 1;
    }
    std::stringstream buffer;
    buffer << ifs.rdbuf();
    std::string json_content = buffer.str();
    ifs.close();

    try {
        JsonParser parser(json_content);
        JsonValue root = parser.parse(); // Parse the entire JSON into a JsonValue tree

        std::cout << "Extracting fields using path and direct access:\n";
        std::cout << "Name: " << root.get_value_at_path("name").as_string() << std::endl;
        std::cout << "Age: " << root.get_value_at_path("age").as_int() << std::endl;
        std::cout << "Is Student: " << (root.get_value_at_path("isStudent").as_bool() ? "true" : "false") << std::endl;
        std::cout << "GPA: " << root.get_value_at_path("gpa").as_double() << std::endl;
        std::cout << "Address City: " << root.get_value_at_path("address.city").as_string() << std::endl;
        std::cout << "Address Zip: " << root.get_value_at_path("address.zip").as_string() << std::endl;
        std::cout << "Description: " << root.get_value_at_path("description").as_string() << std::endl;

        const JsonValue& courses_array = root.get_value_at_path("courses");
        std::cout << "Number of courses: " << courses_array.as_array().size() << std::endl;
        if (courses_array.is_array() && courses_array.as_array().size() > 0) {
            std::cout << "First course title: " << courses_array[0]["title"].as_string() << std::endl;
            std::cout << "Second course credits: " << courses_array[1]["credits"].as_int() << std::endl;
            std::cout << "Second course instructor: " << courses_array[1]["instructor"].as_string() << std::endl;
        }

        const JsonValue& grades_array = root.get_value_at_path("grades");
        std::cout << "Number of grades: " << grades_array.as_array().size() << std::endl;
        if (grades_array.is_array() && grades_array.as_array().size() > 1) {
            std::cout << "Second grade: " << grades_array[1].as_int() << std::endl;
        }
        std::cout << "Null field is null: " << (root.get_value_at_path("null_field").is_null() ? "true" : "false") << std::endl;


        // --- Error handling examples ---
        std::cout << "\n--- Demonstrating Error Handling ---\n";
        try {
            std::cout << "Attempting to get non-existent field: ";
            root.get_value_at_path("nonExistentField").as_string();
        } catch (const std::exception& e) {
            std::cerr << "Caught expected error: " << e.what() << std::endl;
        }

        try {
            std::cout << "Attempting to get string as int: ";
            root.get_value_at_path("name").as_int(); // Type mismatch
        } catch (const std::exception& e) {
            std::cerr << "Caught expected error: " << e.what() << std::endl;
        }

        try {
            std::cout << "Attempting to access out-of-bounds array index: ";
            root.get_value_at_path("courses[10].title").as_string();
        } catch (const std::exception& e) {
            std::cerr << "Caught expected error: " << e.what() << std::endl;
        }

        // Clean up the dummy file
        std::remove(json_filename.c_str());

    } catch (const std::exception& e) {
        std::cerr << "Parser Error: " << e.what() << std::endl;
        std::remove(json_filename.c_str()); // Clean up on error too
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}