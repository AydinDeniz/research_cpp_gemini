#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string, std::getline
#include <vector>    // For std::vector
#include <map>       // For std::map (attributes)
#include <algorithm> // For std::remove_if, std::isspace
#include <stdexcept> // For std::runtime_error
#include <sstream>   // For std::stringstream
#include <set>       // For std::set (used in query to avoid duplicates)
#include <filesystem> // For std::filesystem::remove (C++17+)

// --- TinyXML2 Library (Single-file inclusion for ease of use) ---
// You would typically download tinyxml2.h and tinyxml2.cpp and compile them.
// For this example, we'll embed the necessary parts or assume they are available.
// To make this self-contained, you can place tinyxml2.h and tinyxml2.cpp
// in the same directory as this source file.
// For compilation, you'd then compile both:
// g++ xml_parser.cpp tinyxml2.cpp -o xml_parser -std=c++17

// Forward declarations for TinyXML2 (assuming tinyxml2.h is available)
namespace tinyxml2 {
    class XMLDocument;
    class XMLElement;
    class XMLAttribute;
}

// --- Helper function to trim whitespace from both ends of a string ---
std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\n\r\f\v");
    if (std::string::npos == first) {
        return str; // String contains only whitespace or is empty
    }
    size_t last = str.find_last_not_of(" \t\n\r\f\v");
    return str.substr(first, (last - first + 1));
}

// --- Structure to represent a matched XML node ---
struct XmlNode {
    std::string name;
    std::string text;
    std::map<std::string, std::string> attributes;

    void print() const {
        std::cout << "  Node: <" << name;
        for (const auto& attr : attributes) {
            std::cout << " " << attr.first << "=\"" << attr.second << "\"";
        }
        std::cout << ">";
        if (!text.empty()) {
            std::cout << " Text: \"" << text << "\"";
        }
        std::cout << std::endl;
    }
};

/**
 * @brief Manages XML parsing and XPath-like querying using TinyXML2.
 */
class XmlParser {
public:
    XmlParser() : doc_(nullptr) {
        // Initialize TinyXML2 document
        doc_ = new tinyxml2::XMLDocument();
    }

    ~XmlParser() {
        delete doc_; // Clean up the XMLDocument object
    }

    /**
     * @brief Loads an XML file into the parser.
     * @param filename The path to the XML file.
     * @throws std::runtime_error if the file cannot be loaded or parsed.
     */
    void load(const std::string& filename) {
        if (doc_->LoadFile(filename.c_str()) != tinyxml2::XML_SUCCESS) {
            throw std::runtime_error("Failed to load XML file: " + filename + " - " + doc_->ErrorStr());
        }
        std::cout << "Successfully loaded XML file: " << filename << std::endl;
    }

    /**
     * @brief Executes an XPath-like query on the loaded XML document.
     *        Supports:
     *        - Absolute paths: `/root/child`
     *        - Descendant-or-self: `//element`
     *        - Attribute filtering: `element[@attribute='value']`
     * @param xpath_query The XPath-like query string.
     * @return A vector of XmlNode structures matching the query.
     */
    std::vector<XmlNode> query(const std::string& xpath_query) const {
        std::vector<XmlNode> results;
        if (!doc_ || doc_->Error()) {
            std::cerr << "Error: XML document not loaded or contains errors." << std::endl;
            return results;
        }

        // Split the query into parts, handling // and /
        std::vector<std::string> query_parts;
        std::string current_part;
        bool is_descendant = false;

        for (size_t i = 0; i < xpath_query.length(); ++i) {
            if (xpath_query[i] == '/') {
                if (i + 1 < xpath_query.length() && xpath_query[i+1] == '/') {
                    // Found "//"
                    if (!current_part.empty()) {
                        query_parts.push_back(current_part);
                    }
                    query_parts.push_back("//"); // Special marker for descendant
                    current_part.clear();
                    i++; // Skip next '/'
                } else {
                    // Found "/"
                    if (!current_part.empty()) {
                        query_parts.push_back(current_part);
                    }
                    current_part.clear();
                }
            } else {
                current_part += xpath_query[i];
            }
        }
        if (!current_part.empty()) {
            query_parts.push_back(current_part);
        }

        // The first part must be the root element if it's an absolute path
        tinyxml2::XMLElement* root = doc_->RootElement();
        if (!root) {
            std::cerr << "Error: XML document has no root element." << std::endl;
            return results;
        }

        // Start the recursive search
        std::set<tinyxml2::XMLElement*> visited_elements; // To avoid processing same element multiple times with //
        find_elements_recursive(root, query_parts, 0, results, visited_elements);
        
        return results;
    }

private:
    tinyxml2::XMLDocument* doc_;

    // Helper to parse attribute filter like [@attr='value']
    bool parse_attribute_filter(const std::string& part, std::string& element_name, std::string& attr_name, std::string& attr_value) const {
        size_t bracket_open = part.find("[@");
        if (bracket_open == std::string::npos) {
            element_name = part;
            return false; // No attribute filter
        }

        element_name = part.substr(0, bracket_open);
        size_t equals_pos = part.find("='", bracket_open);
        size_t bracket_close = part.find("']", equals_pos);

        if (equals_pos == std::string::npos || bracket_close == std::string::npos || bracket_close < equals_pos) {
            std::cerr << "Warning: Malformed attribute filter in query part: " << part << std::endl;
            return false;
        }

        attr_name = part.substr(bracket_open + 2, equals_pos - (bracket_open + 2));
        attr_value = part.substr(equals_pos + 2, bracket_close - (equals_pos + 2));
        return true;
    }

    // Recursive function to find elements matching the query parts
    void find_elements_recursive(tinyxml2::XMLElement* current_element,
                                 const std::vector<std::string>& query_parts,
                                 size_t current_query_index,
                                 std::vector<XmlNode>& results,
                                 std::set<tinyxml2::XMLElement*>& visited_elements) const {
        if (!current_element || current_query_index >= query_parts.size()) {
            return; // Base case: no element or end of query
        }

        std::string query_part = query_parts[current_query_index];
        bool is_descendant_op = (query_part == "//");

        if (is_descendant_op) {
            // If it's a descendant operator, move to the next query part
            // and search all children/descendants for it.
            find_elements_recursive(current_element, query_parts, current_query_index + 1, results, visited_elements);

            // Also search all children as potential starting points for the next part
            for (tinyxml2::XMLElement* child = current_element->FirstChildElement(); child != nullptr; child = child->NextSiblingElement()) {
                if (visited_elements.find(child) == visited_elements.end()) {
                    visited_elements.insert(child);
                    find_elements_recursive(child, query_parts, current_query_index, results, visited_elements); // Re-evaluate with current query part
                }
            }
            return;
        }

        std::string element_name_to_match;
        std::string attr_name_filter;
        std::string attr_value_filter;
        bool has_attr_filter = parse_attribute_filter(query_part, element_name_to_match, attr_name_filter, attr_value_filter);

        // Check if the current element matches the current query part
        bool name_matches = (current_element->Name() && element_name_to_match == current_element->Name());
        bool attr_matches = true; // Assume true if no filter or filter matches

        if (has_attr_filter) {
            const char* attr_val_c_str = current_element->Attribute(attr_name_filter.c_str());
            attr_matches = (attr_val_c_str && attr_value_filter == attr_val_c_str);
        }

        if (name_matches && attr_matches) {
            if (current_query_index == query_parts.size() - 1) {
                // This element is the final match
                XmlNode node;
                node.name = current_element->Name();
                if (current_element->GetText()) {
                    node.text = current_element->GetText();
                }
                for (const tinyxml2::XMLAttribute* attr = current_element->FirstAttribute(); attr != nullptr; attr = attr->Next()) {
                    node.attributes[attr->Name()] = attr->Value();
                }
                results.push_back(node);
            } else {
                // Not the final part, continue searching in children
                for (tinyxml2::XMLElement* child = current_element->FirstChildElement(); child != nullptr; child = child->NextSiblingElement()) {
                    find_elements_recursive(child, query_parts, current_query_index + 1, results, visited_elements);
                }
            }
        } else if (is_descendant_op && current_query_index > 0) {
            // If we are in a descendant search, and this element didn't match,
            // continue searching in its children with the SAME query part
            // (e.g., for //a/b, if current is 'x' and query is 'b', we look for 'b' in children of 'x')
            for (tinyxml2::XMLElement* child = current_element->FirstChildElement(); child != nullptr; child = child->NextSiblingElement()) {
                 find_elements_recursive(child, query_parts, current_query_index, results, visited_elements);
            }
        }
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT XML Parser with XPath-like Queries ---\n\n";

    const std::string xml_filename = "config.xml";

    // --- Create a dummy XML file for demonstration ---
    std::ofstream xml_file(xml_filename);
    if (xml_file.is_open()) {
        xml_file << R"(<?xml version="1.0" encoding="UTF-8"?>
<configuration>
    <application name="SiemensApp" version="1.0">
        <settings>
            <log level="INFO" file="app.log"/>
            <database type="PostgreSQL" host="localhost" port="5432"/>
            <feature enabled="true" id="F001">
                <name>Advanced Analytics</name>
                <description>Enables real-time data processing.</description>
            </feature>
            <feature enabled="false" id="F002">
                <name>Reporting Module</name>
                <description>Generates daily reports.</description>
            </feature>
        </settings>
        <modules>
            <module id="M101" status="active">
                <name>Core Services</name>
            </module>
            <module id="M102" status="inactive">
                <name>Legacy Interface</name>
            </module>
        </modules>
    </application>
    <users>
        <user id="u1" role="admin">John Doe</user>
        <user id="u2" role="guest">Jane Smith</user>
    </users>
</configuration>)";
        xml_file.close();
        std::cout << "Created dummy XML file: '" << xml_filename << "'\n\n";
    } else {
        std::cerr << "Error: Could not create dummy XML file. Aborting demo.\n";
        return 1;
    }

    XmlParser parser;

    try {
        parser.load(xml_filename);

        std::cout << "\n--- Query 1: All 'feature' elements ---\n";
        auto results1 = parser.query("//feature");
        if (results1.empty()) { std::cout << "No results.\n"; }
        for (const auto& node : results1) { node.print(); }

        std::cout << "\n--- Query 2: 'feature' elements with enabled='true' ---\n";
        auto results2 = parser.query("//feature[@enabled='true']");
        if (results2.empty()) { std::cout << "No results.\n"; }
        for (const auto& node : results2) { node.print(); }

        std::cout << "\n--- Query 3: 'name' of features with enabled='false' ---\n";
        auto results3 = parser.query("//feature[@enabled='false']/name");
        if (results3.empty()) { std::cout << "No results.\n"; }
        for (const auto& node : results3) { node.print(); }

        std::cout << "\n--- Query 4: All 'user' elements ---\n";
        auto results4 = parser.query("/configuration/users/user");
        if (results4.empty()) { std::cout << "No results.\n"; }
        for (const auto& node : results4) { node.print(); }
        
        std::cout << "\n--- Query 5: 'user' with role='admin' ---\n";
        auto results5 = parser.query("//user[@role='admin']");
        if (results5.empty()) { std::cout << "No results.\n"; }
        for (const auto& node : results5) { node.print(); }

        std::cout << "\n--- Query 6: 'log' element's level attribute ---\n";
        auto results6 = parser.query("/configuration/application/settings/log");
        if (results6.empty()) { std::cout << "No results.\n"; }
        for (const auto& node : results6) { node.print(); }

        std::cout << "\n--- Query 7: Non-existent element ---\n";
        auto results7 = parser.query("//nonexistent");
        if (results7.empty()) { std::cout << "No results.\n"; }
        for (const auto& node : results7) { node.print(); }

    } catch (const std::runtime_error& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    // --- Clean up dummy file ---
    std::filesystem::remove(xml_filename);
    std::cout << "\nCleaned up dummy XML file.\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}