#include <iostream>
#include <string>
#include <vector>
#include <memory> // For std::unique_ptr
#include <stdexcept>
#include <optional> // For C++17 std::optional
#include <sqlite3.h> // SQLite3 library

// --- Helper for SQLite error checking ---
// This macro simplifies error checking for SQLite API calls.
#define SQLITE_CHECK(rc, db, msg) \
    if (rc != SQLITE_OK) { \
        std::string error_msg = msg; \
        if (db) { \
            error_msg += ": " + std::string(sqlite3_errmsg(db)); \
        } \
        throw std::runtime_error(error_msg); \
    }

// Forward declaration of SQLiteStatement to allow SQLiteDBManager to use it.
class SQLiteStatement;

// --- SQLiteDBManager Class ---
// Manages the SQLite database connection and provides core functionalities.
class SQLiteDBManager {
public:
    /**
     * @brief Constructor: Opens the database connection.
     * @param db_path The file path to the SQLite database.
     */
    explicit SQLiteDBManager(const std::string& db_path) : db_(nullptr) {
        open(db_path);
    }

    /**
     * @brief Destructor: Closes the database connection.
     */
    ~SQLiteDBManager() {
        close();
    }

    /**
     * @brief Opens the database connection.
     * @param db_path The file path to the SQLite database.
     */
    void open(const std::string& db_path) {
        int rc = sqlite3_open(db_path.c_str(), &db_);
        SQLITE_CHECK(rc, db_, "Failed to open database");
        std::cout << "Database opened successfully: " << db_path << std::endl;
    }

    /**
     * @brief Closes the database connection.
     */
    void close() {
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
            std::cout << "Database closed." << std::endl;
        }
    }

    /**
     * @brief Executes a non-query SQL statement (e.g., CREATE TABLE, INSERT, UPDATE, DELETE without parameters).
     * @param sql The SQL statement to execute.
     */
    void execute(const std::string& sql) {
        char* err_msg = nullptr;
        int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err_msg);
        if (rc != SQLITE_OK) {
            std::string error_str = "SQL error in execute: " + std::string(err_msg);
            sqlite3_free(err_msg); // Free the error message buffer
            throw std::runtime_error(error_str);
        }
        sqlite3_free(err_msg); // Always free the error message buffer
    }

    /**
     * @brief Prepares an SQL statement for later binding and execution.
     * @param sql The SQL statement string.
     * @return A unique pointer to an SQLiteStatement object.
     */
    std::unique_ptr<SQLiteStatement> prepare(const std::string& sql);

    /**
     * @brief Begins a database transaction.
     */
    void beginTransaction() {
        execute("BEGIN TRANSACTION;");
        std::cout << "Transaction started." << std::endl;
    }

    /**
     * @brief Commits the current database transaction.
     */
    void commitTransaction() {
        execute("COMMIT;");
        std::cout << "Transaction committed." << std::endl;
    }

    /**
     * @brief Rolls back the current database transaction.
     */
    void rollbackTransaction() {
        execute("ROLLBACK;");
        std::cout << "Transaction rolled back." << std::endl;
    }

    /**
     * @brief Returns the row ID of the last successful INSERT operation.
     * @return The row ID.
     */
    long long getLastInsertRowId() const {
        return sqlite3_last_insert_rowid(db_);
    }

    /**
     * @brief Returns the underlying sqlite3* handle.
     *        Useful for advanced usage or direct SQLite API calls.
     * @return A pointer to the sqlite3 database handle.
     */
    sqlite3* getDbHandle() const {
        return db_;
    }

private:
    sqlite3* db_; // Pointer to the SQLite database connection.

    // Disable copy and assignment to prevent accidental resource sharing/double-free.
    SQLiteDBManager(const SQLiteDBManager&) = delete;
    SQLiteDBManager& operator=(const SQLiteDBManager&) = delete;
};

// --- SQLiteStatement Class ---
// Encapsulates a prepared SQLite statement for safe and efficient parameter binding and execution.
class SQLiteStatement {
public:
    /**
     * @brief Constructor: Prepares the SQL statement.
     * @param db A pointer to the SQLite database connection.
     * @param sql The SQL statement string to prepare.
     */
    SQLiteStatement(sqlite3* db, const std::string& sql) : db_(db), stmt_(nullptr) {
        int rc = sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt_, nullptr);
        SQLITE_CHECK(rc, db_, "Failed to prepare statement: " + sql);
    }

    /**
     * @brief Destructor: Finalizes the prepared statement.
     */
    ~SQLiteStatement() {
        if (stmt_) {
            sqlite3_finalize(stmt_);
        }
    }

    /**
     * @brief Binds an integer parameter to the statement.
     * @param index The 1-based index of the parameter.
     * @param value The integer value to bind.
     */
    void bind(int index, int value) {
        int rc = sqlite3_bind_int(stmt_, index, value);
        SQLITE_CHECK(rc, db_, "Failed to bind int parameter at index " + std::to_string(index));
    }

    /**
     * @brief Binds a double parameter to the statement.
     * @param index The 1-based index of the parameter.
     * @param value The double value to bind.
     */
    void bind(int index, double value) {
        int rc = sqlite3_bind_double(stmt_, index, value);
        SQLITE_CHECK(rc, db_, "Failed to bind double parameter at index " + std::to_string(index));
    }

    /**
     * @brief Binds a string parameter to the statement.
     * @param index The 1-based index of the parameter.
     * @param value The string value to bind.
     */
    void bind(int index, const std::string& value) {
        // SQLITE_TRANSIENT tells SQLite to make a private copy of the string.
        int rc = sqlite3_bind_text(stmt_, index, value.c_str(), -1, SQLITE_TRANSIENT);
        SQLITE_CHECK(rc, db_, "Failed to bind string parameter at index " + std::to_string(index));
    }

    /**
     * @brief Binds a blob parameter to the statement.
     * @param index The 1-based index of the parameter.
     * @param value The vector of characters representing the blob data.
     */
    void bind(int index, const std::vector<char>& value) {
        // SQLITE_TRANSIENT tells SQLite to make a private copy of the blob.
        int rc = sqlite3_bind_blob(stmt_, index, value.data(), value.size(), SQLITE_TRANSIENT);
        SQLITE_CHECK(rc, db_, "Failed to bind blob parameter at index " + std::to_string(index));
    }

    /**
     * @brief Executes the statement (for INSERT, UPDATE, DELETE operations).
     * @return The number of rows modified by the statement.
     */
    int execute() {
        int rc = sqlite3_step(stmt_);
        if (rc != SQLITE_DONE) {
            SQLITE_CHECK(rc, db_, "Statement execution failed");
        }
        int changes = sqlite3_changes(db_); // Number of rows modified
        reset(); // Reset for potential re-execution
        return changes;
    }

    /**
     * @brief Steps through results (for SELECT statements).
     * @return SQLITE_ROW if a row is available, SQLITE_DONE if no more rows, or an error code.
     */
    int step() {
        return sqlite3_step(stmt_);
    }

    /**
     * @brief Retrieves an integer column value from the current row.
     * @param index The 0-based index of the column.
     * @return The integer value.
     */
    int getColumnInt(int index) const {
        return sqlite3_column_int(stmt_, index);
    }

    /**
     * @brief Retrieves a double column value from the current row.
     * @param index The 0-based index of the column.
     * @return The double value.
     */
    double getColumnDouble(int index) const {
        return sqlite3_column_double(stmt_, index);
    }

    /**
     * @brief Retrieves a string column value from the current row.
     * @param index The 0-based index of the column.
     * @return The string value. Returns an empty string if the column is NULL.
     */
    std::string getColumnString(int index) const {
        const unsigned char* text = sqlite3_column_text(stmt_, index);
        return text ? reinterpret_cast<const char*>(text) : "";
    }

    /**
     * @brief Retrieves a blob column value from the current row.
     * @param index The 0-based index of the column.
     * @return A vector of characters representing the blob data. Returns an empty vector if the column is NULL.
     */
    std::vector<char> getColumnBlob(int index) const {
        const void* blob_data = sqlite3_column_blob(stmt_, index);
        int blob_size = sqlite3_column_bytes(stmt_, index);
        if (blob_data && blob_size > 0) {
            return std::vector<char>(static_cast<const char*>(blob_data), static_cast<const char*>(blob_data) + blob_size);
        }
        return {};
    }

    /**
     * @brief Resets the statement to its initial state, ready for re-execution with new bindings.
     */
    void reset() {
        sqlite3_reset(stmt_);
        clearBindings();
    }

    /**
     * @brief Clears all parameter bindings from the statement.
     */
    void clearBindings() {
        sqlite3_clear_bindings(stmt_);
    }

private:
    sqlite3* db_;       // Pointer to the database connection.
    sqlite3_stmt* stmt_; // Pointer to the prepared statement.

    // Disable copy and assignment to prevent accidental resource sharing/double-free.
    SQLiteStatement(const SQLiteStatement&) = delete;
    SQLiteStatement& operator=(const SQLiteStatement&) = delete;
};

// Implementation of prepare method for SQLiteDBManager (needs SQLiteStatement definition)
std::unique_ptr<SQLiteStatement> SQLiteDBManager::prepare(const std::string& sql) {
    return std::make_unique<SQLiteStatement>(db_, sql);
}

// --- ORM-style Example: User Struct and Mapper ---

/**
 * @brief Represents a User object, mapping to a 'users' table in the database.
 */
struct User {
    int id = 0; // 0 indicates not yet in DB or auto-generated by AUTOINCREMENT
    std::string name;
    std::string email;
    int age;

    // For easy printing of User objects.
    friend std::ostream& operator<<(std::ostream& os, const User& user) {
        os << "User {ID: " << user.id << ", Name: " << user.name
           << ", Email: " << user.email << ", Age: " << user.age << "}";
        return os;
    }
};

/**
 * @brief UserMapper: Provides ORM-like operations for the User struct.
 *        This class encapsulates all database interactions for the 'users' table.
 */
class UserMapper {
public:
    /**
     * @brief Creates the 'users' table if it doesn't already exist.
     * @param db The SQLiteDBManager instance.
     */
    static void createTable(SQLiteDBManager& db) {
        db.execute(
            "CREATE TABLE IF NOT EXISTS users ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "name TEXT NOT NULL,"
            "email TEXT UNIQUE NOT NULL,"
            "age INTEGER"
            ");"
        );
        std::cout << "Table 'users' ensured to exist.\n";
    }

    /**
     * @brief Inserts a new User into the database.
     *        The user's ID will be updated with the last insert row ID.
     * @param db The SQLiteDBManager instance.
     * @param user The User object to insert (its ID will be updated).
     */
    static void insertUser(SQLiteDBManager& db, User& user) {
        auto stmt = db.prepare("INSERT INTO users (name, email, age) VALUES (?, ?, ?);");
        stmt->bind(1, user.name);
        stmt->bind(2, user.email);
        stmt->bind(3, user.age);
        stmt->execute();
        user.id = db.getLastInsertRowId(); // Update user object with generated ID
        std::cout << "Inserted user: " << user << std::endl;
    }

    /**
     * @brief Updates an existing User in the database.
     * @param db The SQLiteDBManager instance.
     * @param user The User object with updated data (must have a valid ID).
     * @return The number of rows changed (0 or 1).
     */
    static int updateUser(SQLiteDBManager& db, const User& user) {
        if (user.id == 0) {
            throw std::runtime_error("Cannot update user with ID 0. User must exist in DB.");
        }
        auto stmt = db.prepare("UPDATE users SET name = ?, email = ?, age = ? WHERE id = ?;");
        stmt->bind(1, user.name);
        stmt->bind(2, user.email);
        stmt->bind(3, user.age);
        stmt->bind(4, user.id);
        int changes = stmt->execute();
        std::cout << "Updated user ID " << user.id << ". Rows changed: " << changes << std::endl;
        return changes;
    }

    /**
     * @brief Deletes a User from the database by ID.
     * @param db The SQLiteDBManager instance.
     * @param id The ID of the user to delete.
     * @return The number of rows changed (0 or 1).
     */
    static int deleteUser(SQLiteDBManager& db, int id) {
        auto stmt = db.prepare("DELETE FROM users WHERE id = ?;");
        stmt->bind(1, id);
        int changes = stmt->execute();
        std::cout << "Deleted user ID " << id << ". Rows changed: " << changes << std::endl;
        return changes;
    }

    /**
     * @brief Retrieves a User from the database by ID.
     * @param db The SQLiteDBManager instance.
     * @param id The ID of the user to retrieve.
     * @return An std::optional<User> containing the user if found, or std::nullopt otherwise.
     */
    static std::optional<User> getUserById(SQLiteDBManager& db, int id) {
        auto stmt = db.prepare("SELECT id, name, email, age FROM users WHERE id = ?;");
        stmt->bind(1, id);
        if (stmt->step() == SQLITE_ROW) {
            User user;
            user.id = stmt->getColumnInt(0);
            user.name = stmt->getColumnString(1);
            user.email = stmt->getColumnString(2);
            user.age = stmt->getColumnInt(3);
            return user;
        }
        return std::nullopt; // User not found
    }

    /**
     * @brief Retrieves all Users from the database.
     * @param db The SQLiteDBManager instance.
     * @return A vector of all User objects found in the table.
     */
    static std::vector<User> getAllUsers(SQLiteDBManager& db) {
        std::vector<User> users;
        auto stmt = db.prepare("SELECT id, name, email, age FROM users;");
        while (stmt->step() == SQLITE_ROW) {
            User user;
            user.id = stmt->getColumnInt(0);
            user.name = stmt->getColumnString(1);
            user.email = stmt->getColumnString(2);
            user.age = stmt->getColumnInt(3);
            users.push_back(user);
        }
        return users;
    }
};

// --- Main Function for Demonstration ---
int main() {
    std::cout << "--- SiemensGPT Lightweight ORM-style SQLite Connector ---\n\n";

    const std::string db_file = "siemens_users.db";

    try {
        // 1. Initialize DB Manager (this will open the database connection)
        SQLiteDBManager db_manager(db_file);

        // 2. Create the 'users' table (if it doesn't already exist)
        UserMapper::createTable(db_manager);

        // 3. Insert some User objects
        std::cout << "\n--- Inserting Users ---\n";
        User user1{"", "Alice Smith", "alice.smith@example.com", 30};
        UserMapper::insertUser(db_manager, user1);

        User user2{"", "Bob Johnson", "bob.j@example.com", 25};
        UserMapper::insertUser(db_manager, user2);

        User user3{"", "Charlie Brown", "charlie.b@example.com", 35};
        UserMapper::insertUser(db_manager, user3);

        // 4. Select a User by their ID
        std::cout << "\n--- Fetching User by ID ---\n";
        if (auto fetched_user = UserMapper::getUserById(db_manager, user1.id)) {
            std::cout << "Found user: " << *fetched_user << std::endl;
        } else {
            std::cout << "User with ID " << user1.id << " not found.\n";
        }

        // 5. Update an existing User's details
        std::cout << "\n--- Updating User ---\n";
        user2.age = 26;
        user2.email = "bob.johnson@example.com"; // Update email
        UserMapper::updateUser(db_manager, user2);

        // 6. Select All Users to see the current state
        std::cout << "\n--- All Users in DB (after update) ---\n";
        std::vector<User> all_users = UserMapper::getAllUsers(db_manager);
        for (const auto& user : all_users) {
            std::cout << user << std::endl;
        }

        // 7. Demonstrate Transactions
        std::cout << "\n--- Demonstrating Transactions ---\n";
        db_manager.beginTransaction();
        try {
            User user4{"", "David Lee", "david.lee@example.com", 40};
            UserMapper::insertUser(db_manager, user4);

            User user5{"", "Eve White", "eve.white@example.com", 28};
            UserMapper::insertUser(db_manager, user5);

            // Uncomment the following lines to test transaction rollback
            // This will attempt to insert a user with a duplicate email,
            // triggering an exception and rolling back the entire transaction.
            /*
            std::cout << "\nAttempting to insert a user with a duplicate email (will fail and rollback)...\n";
            User user_duplicate_email{"", "Fake Name", "alice.smith@example.com", 99};
            UserMapper::insertUser(db_manager, user_duplicate_email);
            */

            std::cout << "Users David and Eve inserted within transaction.\n";
            db_manager.commitTransaction(); // If no errors, commit changes
            std::cout << "Transaction committed successfully.\n";
        } catch (const std::exception& e) {
            std::cerr << "Transaction failed: " << e.what() << ". Rolling back.\n";
            db_manager.rollbackTransaction(); // Rollback if any error occurred
            std::cout << "Transaction rolled back.\n";
        }

        std::cout << "\n--- All Users after Transaction Demo ---\n";
        all_users = UserMapper::getAllUsers(db_manager);
        for (const auto& user : all_users) {
            std::cout << user << std::endl;
        }

        // 8. Delete a User
        std::cout << "\n--- Deleting User ---\n";
        UserMapper::deleteUser(db_manager, user3.id);

        // 9. Final check of users in the database
        std::cout << "\n--- Final Users in DB ---\n";
        all_users = UserMapper::getAllUsers(db_manager);
        for (const auto& user : all_users) {
            std::cout << user << std::endl;
        }

    } catch (const std::exception& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}