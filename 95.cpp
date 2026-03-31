#include <iostream>
#include <string>
#include <vector>
#include <stdexcept>
#include <cstdio> // For remove()
#include <sqlite3.h> // SQLite3 C API header

// --- Callback function for sqlite3_exec to collect results ---
// This function is called for each row returned by a SELECT statement.
static int _callback(void* data, int argc, char** argv, char** azColName) {
    auto* results = static_cast<std::vector<std::vector<std::string>>*>(data);
    std::vector<std::string> row;
    for (int i = 0; i < argc; i++) {
        row.push_back(argv[i] ? argv[i] : "NULL"); // Handle NULL values
    }
    results->push_back(row);
    return 0; // Return 0 to continue processing rows
}

// --- DatabaseManager Class ---
class DatabaseManager {
public:
    /**
     * @brief Constructs a DatabaseManager and connects to the specified SQLite database.
     * @param db_path The path to the SQLite database file.
     * @param username (Ignored by SQLite, but included for API consistency with other DBs)
     * @param password (Ignored by SQLite, but included for API consistency with other DBs)
     * @throws std::runtime_error if connection fails.
     */
    DatabaseManager(const std::string& db_path, const std::string& username = "", const std::string& password = "")
        : db_(nullptr), db_path_(db_path) {
        
        // SQLite does not use username/password for file-based databases.
        // For other databases (MySQL, PostgreSQL), these would be used in the connection string.
        if (!username.empty() || !password.empty()) {
            std::cout << "[DB Manager]: Note: Username/password are ignored for SQLite file-based databases.\n";
        }

        // Open the database connection. SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE
        // means open for read/write, and create if it doesn't exist.
        int rc = sqlite3_open_v2(db_path_.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
        if (rc != SQLITE_OK) {
            std::string error_msg = "Failed to open database: " + std::string(sqlite3_errmsg(db_));
            sqlite3_close_v2(db_); // Close the partially opened connection
            throw std::runtime_error(error_msg);
        }
        std::cout << "[DB Manager]: Connected to database: " << db_path_ << std::endl;
    }

    /**
     * @brief Destructor. Closes the database connection.
     */
    ~DatabaseManager() {
        if (db_) {
            sqlite3_close_v2(db_);
            std::cout << "[DB Manager]: Disconnected from database: " << db_path_ << std::endl;
        }
    }

    // Delete copy constructor and assignment operator to prevent issues with db_ handle
    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    /**
     * @brief Executes an SQL query and returns the results.
     * @param query_string The SQL query to execute.
     * @return A vector of vectors of strings, where each inner vector is a row.
     *         For non-SELECT queries (e.g., INSERT, UPDATE), the outer vector will be empty.
     * @throws std::runtime_error if the query fails.
     */
    std::vector<std::vector<std::string>> execute_query(const std::string& query_string) {
        std::vector<std::vector<std::string>> results;
        char* err_msg = nullptr;

        std::cout << "[DB Manager]: Executing query: " << query_string << std::endl;

        // sqlite3_exec executes SQL statement(s).
        // The _callback function is invoked for each result row.
        int rc = sqlite3_exec(db_, query_string.c_str(), _callback, &results, &err_msg);

        if (rc != SQLITE_OK) {
            std::string error_detail = "SQL error: " + std::string(err_msg);
            sqlite3_free(err_msg); // Free the error message memory
            throw std::runtime_error(error_detail);
        }
        sqlite3_free(err_msg); // Free if no error, as err_msg might still be allocated
        return results;
    }

    /**
     * @brief Helper to create a sample table.
     */
    void create_table() {
        std::string create_sql = R"(
            CREATE TABLE IF NOT EXISTS users (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                email TEXT UNIQUE,
                age INTEGER
            );
        )";
        execute_query(create_sql);
        std::cout << "[DB Manager]: Table 'users' ensured to exist.\n";
    }

    /**
     * @brief Helper to insert sample data.
     */
    void insert_data() {
        execute_query("INSERT OR IGNORE INTO users (name, email, age) VALUES ('Alice', 'alice@example.com', 30);");
        execute_query("INSERT OR IGNORE INTO users (name, email, age) VALUES ('Bob', 'bob@example.com', 24);");
        execute_query("INSERT OR IGNORE INTO users (name, email, age) VALUES ('Charlie', 'charlie@example.com', 35);");
        std::cout << "[DB Manager]: Sample data inserted (or ignored if already present).\n";
    }

    /**
     * @brief Helper to print query results.
     */
    void print_results(const std::vector<std::vector<std::string>>& results) {
        if (results.empty()) {
            std::cout << "  (No rows returned)\n";
            return;
        }
        for (const auto& row : results) {
            std::cout << "  ";
            for (size_t i = 0; i < row.size(); ++i) {
                std::cout << row[i] << (i == row.size() - 1 ? "" : " | ");
            }
            std::cout << "\n";
        }
    }

private:
    sqlite3* db_; // SQLite database connection handle
    std::string db_path_;
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Database Connector (SQLite3) ---\n\n";

    const std::string db_filepath = "test.db";

    // Clean up previous database file if it exists
    std::remove(db_filepath.c_str());
    std::cout << "Cleaned up previous '" << db_filepath << "' (if any).\n";

    try {
        // Connect to the database
        DatabaseManager db_manager(db_filepath, "user", "pass");

        // Create table and insert data
        db_manager.create_table();
        db_manager.insert_data();

        // --- Execute SELECT queries ---
        std::cout << "\n--- Query 1: Select all users ---\n";
        std::vector<std::vector<std::string>> all_users = db_manager.execute_query("SELECT id, name, email, age FROM users;");
        db_manager.print_results(all_users);

        std::cout << "\n--- Query 2: Select users older than 25 ---\n";
        std::vector<std::vector<std::string>> older_users = db_manager.execute_query("SELECT name, age FROM users WHERE age > 25;");
        db_manager.print_results(older_users);

        std::cout << "\n--- Query 3: Select a specific user by email ---\n";
        std::vector<std::vector<std::string>> specific_user = db_manager.execute_query("SELECT name, email FROM users WHERE email = 'bob@example.com';");
        db_manager.print_results(specific_user);

        // --- Execute an UPDATE query ---
        std::cout << "\n--- Query 4: Update Alice's age ---\n";
        db_manager.execute_query("UPDATE users SET age = 31 WHERE name = 'Alice';");
        std::cout << "  Alice's age updated.\n";
        std::vector<std::vector<std::string>> alice_updated = db_manager.execute_query("SELECT name, age FROM users WHERE name = 'Alice';");
        db_manager.print_results(alice_updated);

        // --- Demonstrating error handling for a bad query ---
        std::cout << "\n--- Query 5: Malformed query (expected error) ---\n";
        try {
            db_manager.execute_query("SELECT non_existent_column FROM users;");
        } catch (const std::runtime_error& e) {
            std::cerr << "Caught expected error: " << e.what() << std::endl;
        }

    } catch (const std::exception& e) {
        std::cerr << "Database Error: " << e.what() << std::endl;
        // Clean up the database file even on error
        std::remove(db_filepath.c_str());
        return 1;
    }

    // The DatabaseManager destructor will automatically close the connection.
    // The test.db file will remain after execution, you can inspect it with a SQLite browser.

    std::cout << "\n--- Demo Complete ---\n";
    std::cout << "The database file '" << db_filepath << "' remains for inspection.\n";
    return 0;
}