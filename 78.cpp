#include <iostream>  // For std::cout, std::cerr
#include <fstream>   // For std::fstream
#include <string>    // For std::string
#include <map>       // For std::map (in-memory index)
#include <vector>    // For std::vector (reading key/value data)
#include <stdexcept> // For std::runtime_error
#include <filesystem> // For std::filesystem::exists, std::filesystem::remove (C++17+)
#include <mutex>     // For std::mutex, std::unique_lock

// --- Constants ---
const uint8_t RECORD_ACTIVE = 0;
const uint8_t RECORD_DELETED = 1;

// --- Record Header Structure ---
// This struct defines the metadata stored at the beginning of each record in the binary file.
// It's crucial for parsing and navigating the file.
struct RecordHeader {
    uint8_t is_deleted;     // Flag: 0 for active, 1 for deleted
    uint32_t key_length;    // Length of the key in bytes
    uint32_t value_length;  // Length of the value in bytes

    // Default constructor for initialization
    RecordHeader() : is_deleted(RECORD_ACTIVE), key_length(0), value_length(0) {}
};

// Ensure the header size is consistent
const size_t RECORD_HEADER_DISK_SIZE = sizeof(RecordHeader);

// --- In-Memory Index Entry ---
// This struct stores information about a record's location in the file,
// allowing for quick lookups without scanning the entire file.
struct IndexEntry {
    uint64_t offset;            // Byte offset from the beginning of the file where the record header starts
    uint32_t total_record_size; // Total size of the record (header + key + value)
};

/**
 * @brief A simple key-value database that stores records in a binary file.
 *        Supports insert, update, delete, and lookup operations.
 *        Uses an in-memory index for efficient lookups.
 *        Deletion is handled by marking records as deleted; file compaction is not implemented.
 *        Updates are handled by marking old record as deleted and appending a new one,
 *        unless the new value has the exact same length as the old one, in which case it's overwritten.
 */
class KeyValueDatabase {
public:
    /**
     * @brief Constructor. Initializes the database with a given file path.
     * @param filename The path to the binary file where data will be stored.
     */
    KeyValueDatabase(const std::string& filename)
        : filename_(filename), file_stream_(), index_() {
        open();
    }

    /**
     * @brief Destructor. Ensures the database file is closed.
     */
    ~KeyValueDatabase() {
        close();
    }

    /**
     * @brief Inserts a new key-value pair into the database.
     * @param key The key string.
     * @param value The value string.
     * @return True if insertion was successful, false if the key already exists.
     * @throws std::runtime_error if file I/O errors occur.
     */
    bool insert(const std::string& key, const std::string& value) {
        std::unique_lock<std::mutex> lock(db_mutex_); // Protect shared resources

        if (index_.count(key)) {
            std::cerr << "Error: Key '" << key << "' already exists. Use update instead.\n";
            return false;
        }

        // Create record header
        RecordHeader header;
        header.is_deleted = RECORD_ACTIVE;
        header.key_length = static_cast<uint32_t>(key.length());
        header.value_length = static_cast<uint32_t>(value.length());

        uint32_t total_record_size = RECORD_HEADER_DISK_SIZE + header.key_length + header.value_length;

        // Append to the end of the file
        file_stream_.seekp(0, std::ios::end);
        uint64_t current_offset = file_stream_.tellp();

        // Write header
        file_stream_.write(reinterpret_cast<const char*>(&header), RECORD_HEADER_DISK_SIZE);
        // Write key
        file_stream_.write(key.c_str(), header.key_length);
        // Write value
        file_stream_.write(value.c_str(), header.value_length);

        if (!file_stream_.good()) {
            throw std::runtime_error("Failed to write data to file during insert.");
        }

        // Update in-memory index
        index_[key] = {current_offset, total_record_size};
        std::cout << "Inserted key '" << key << "' at offset " << current_offset << std::endl;
        return true;
    }

    /**
     * @brief Updates the value associated with an existing key.
     *        If the new value has the exact same length, it's overwritten.
     *        Otherwise, the old record is marked as deleted, and a new record is appended.
     * @param key The key to update.
     * @param new_value The new value.
     * @return True if update was successful, false if the key does not exist.
     * @throws std::runtime_error if file I/O errors occur.
     */
    bool update(const std::string& key, const std::string& new_value) {
        std::unique_lock<std::mutex> lock(db_mutex_); // Protect shared resources

        auto it = index_.find(key);
        if (it == index_.end()) {
            std::cerr << "Error: Key '" << key << "' not found for update.\n";
            return false;
        }

        IndexEntry old_entry = it->second;

        // Read the old header to check value length
        file_stream_.seekg(old_entry.offset);
        RecordHeader old_header;
        file_stream_.read(reinterpret_cast<char*>(&old_header), RECORD_HEADER_DISK_SIZE);
        if (!file_stream_.good()) {
            throw std::runtime_error("Failed to read old header during update for key '" + key + "'.");
        }

        if (old_header.value_length == new_value.length()) {
            // New value has same length, can overwrite in place
            file_stream_.seekp(old_entry.offset + RECORD_HEADER_DISK_SIZE + old_header.key_length);
            file_stream_.write(new_value.c_str(), new_value.length());
            if (!file_stream_.good()) {
                throw std::runtime_error("Failed to overwrite value for key '" + key + "'.");
            }
            std::cout << "Updated key '" << key << "' in place at offset " << old_entry.offset << std::endl;
        } else {
            // New value has different length, mark old record as deleted and append new one
            mark_record_as_deleted(old_entry.offset);
            
            // Now insert the new record
            RecordHeader new_header;
            new_header.is_deleted = RECORD_ACTIVE;
            new_header.key_length = static_cast<uint32_t>(key.length());
            new_header.value_length = static_cast<uint32_t>(new_value.length());

            uint32_t new_total_record_size = RECORD_HEADER_DISK_SIZE + new_header.key_length + new_header.value_length;

            file_stream_.seekp(0, std::ios::end);
            uint64_t new_offset = file_stream_.tellp();

            file_stream_.write(reinterpret_cast<const char*>(&new_header), RECORD_HEADER_DISK_SIZE);
            file_stream_.write(key.c_str(), new_header.key_length);
            file_stream_.write(new_value.c_str(), new_value.length());

            if (!file_stream_.good()) {
                throw std::runtime_error("Failed to write new data during update for key '" + key + "'.");
            }
            // Update in-memory index to point to the new record
            index_[key] = {new_offset, new_total_record_size};
            std::cout << "Updated key '" << key << "' by appending new record at offset " << new_offset << " (old record at " << old_entry.offset << " marked deleted).\n";
        }
        return true;
    }

    /**
     * @brief Deletes a key-value pair from the database.
     *        The record is marked as deleted in the file but not physically removed.
     * @param key The key to delete.
     * @return True if deletion was successful, false if the key does not exist.
     * @throws std::runtime_error if file I/O errors occur.
     */
    bool del(const std::string& key) {
        std::unique_lock<std::mutex> lock(db_mutex_); // Protect shared resources

        auto it = index_.find(key);
        if (it == index_.end()) {
            std::cerr << "Error: Key '" << key << "' not found for deletion.\n";
            return false;
        }

        mark_record_as_deleted(it->second.offset);
        index_.erase(it); // Remove from in-memory index
        std::cout << "Deleted key '" << key << "' (marked as deleted in file).\n";
        return true;
    }

    /**
     * @brief Looks up a value by its key.
     * @param key The key to look up.
     * @param value_out Reference to a string where the retrieved value will be stored.
     * @return True if the key was found and value retrieved, false otherwise.
     * @throws std::runtime_error if file I/O errors occur.
     */
    bool lookup(const std::string& key, std::string& value_out) {
        std::unique_lock<std::mutex> lock(db_mutex_); // Protect shared resources

        auto it = index_.find(key);
        if (it == index_.end()) {
            return false; // Key not found in index
        }

        IndexEntry entry = it->second;

        // Seek to the record header
        file_stream_.seekg(entry.offset);
        RecordHeader header;
        file_stream_.read(reinterpret_cast<char*>(&header), RECORD_HEADER_DISK_SIZE);

        if (!file_stream_.good() || header.is_deleted == RECORD_DELETED) {
            // This case should ideally not happen if index is kept consistent with deleted flag
            // However, it's a good safeguard. If it's deleted, remove from index and return false.
            if (header.is_deleted == RECORD_DELETED) {
                std::cerr << "Warning: Index points to a deleted record for key '" << key << "'. Cleaning up index.\n";
                index_.erase(it);
            } else {
                throw std::runtime_error("Failed to read header for key '" + key + "' during lookup.");
            }
            return false;
        }

        // Skip key data
        file_stream_.seekg(entry.offset + RECORD_HEADER_DISK_SIZE + header.key_length);

        // Read value data
        std::vector<char> value_buffer(header.value_length);
        file_stream_.read(value_buffer.data(), header.value_length);

        if (!file_stream_.good()) {
            throw std::runtime_error("Failed to read value data for key '" + key + "' during lookup.");
        }

        value_out.assign(value_buffer.begin(), value_buffer.end());
        return true;
    }

    /**
     * @brief Checks if a key exists in the database.
     * @param key The key to check.
     * @return True if the key exists, false otherwise.
     */
    bool contains(const std::string& key) const {
        std::unique_lock<std::mutex> lock(db_mutex_); // Protect shared resources
        return index_.count(key) > 0;
    }

    /**
     * @brief Prints all active keys and their values (for debugging/demonstration).
     *        This operation can be slow for large databases as it iterates the index.
     */
    void print_all() {
        std::unique_lock<std::mutex> lock(db_mutex_); // Protect shared resources
        std::cout << "\n--- Database Contents (" << index_.size() << " active entries) ---\n";
        if (index_.empty()) {
            std::cout << "Database is empty.\n";
            return;
        }
        for (const auto& pair : index_) {
            std::string key = pair.first;
            std::string value;
            // Re-lookup to get the actual value from disk.
            // This is safe because the mutex is already held.
            if (lookup_internal(key, value)) {
                std::cout << "  Key: '" << key << "', Value: '" << value << "'\n";
            } else {
                std::cout << "  Key: '" << key << "' (Error or deleted during lookup? This shouldn't happen if index is consistent)\n";
            }
        }
        std::cout << "-------------------------------------------\n";
    }

private:
    std::string filename_;
    std::fstream file_stream_;
    std::map<std::string, IndexEntry> index_; // In-memory index: key -> {offset, total_record_size}
    mutable std::mutex db_mutex_; // Mutex to protect concurrent access to file_stream_ and index_

    /**
     * @brief Internal lookup function that assumes mutex is already held.
     *        Used by print_all to avoid re-locking.
     */
    bool lookup_internal(const std::string& key, std::string& value_out) {
        auto it = index_.find(key);
        if (it == index_.end()) {
            return false;
        }

        IndexEntry entry = it->second;
        file_stream_.seekg(entry.offset);
        RecordHeader header;
        file_stream_.read(reinterpret_cast<char*>(&header), RECORD_HEADER_DISK_SIZE);

        if (!file_stream_.good() || header.is_deleted == RECORD_DELETED) {
            if (header.is_deleted == RECORD_DELETED) {
                index_.erase(it); // Clean up inconsistent index entry
            }
            return false;
        }

        file_stream_.seekg(entry.offset + RECORD_HEADER_DISK_SIZE + header.key_length);
        std::vector<char> value_buffer(header.value_length);
        file_stream_.read(value_buffer.data(), header.value_length);

        if (!file_stream_.good()) {
            return false;
        }

        value_out.assign(value_buffer.begin(), value_buffer.end());
        return true;
    }

    /**
     * @brief Opens the database file and builds the in-memory index.
     * @throws std::runtime_error if the file cannot be opened or parsed.
     */
    void open() {
        // Open file in binary mode for both reading and writing, and append mode for new records
        file_stream_.open(filename_, std::ios::binary | std::ios::in | std::ios::out);

        if (!file_stream_.is_open()) {
            // If file doesn't exist, create it
            file_stream_.open(filename_, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
            if (!file_stream_.is_open()) {
                throw std::runtime_error("Failed to create or open database file: " + filename_);
            }
            std::cout << "Created new database file: " << filename_ << std::endl;
            return; // New file, no index to build
        }

        std::cout << "Opened existing database file: " << filename_ << std::endl;
        build_index(); // Build index from existing file
    }

    /**
     * @brief Closes the database file.
     */
    void close() {
        if (file_stream_.is_open()) {
            file_stream_.close();
            std::cout << "Database file closed: " << filename_ << std::endl;
        }
    }

    /**
     * @brief Iterates through the database file to build the in-memory index.
     *        This is done once when the database is opened.
     * @throws std::runtime_error if file parsing fails.
     */
    void build_index() {
        index_.clear();
        file_stream_.seekg(0, std::ios::end);
        uint64_t file_size = file_stream_.tellg();
        file_stream_.seekg(0, std::ios::beg);

        uint64_t current_offset = 0;
        while (current_offset < file_size) {
            file_stream_.seekg(current_offset);
            if (file_stream_.peek() == EOF) { // Check for EOF before reading header
                break;
            }

            RecordHeader header;
            file_stream_.read(reinterpret_cast<char*>(&header), RECORD_HEADER_DISK_SIZE);
            if (!file_stream_.good()) {
                std::cerr << "Warning: Incomplete record header at offset " << current_offset << ". Stopping index build.\n";
                break;
            }

            uint32_t total_record_size = RECORD_HEADER_DISK_SIZE + header.key_length + header.value_length;

            if (header.is_deleted == RECORD_ACTIVE) {
                // Read key data to reconstruct the key for the index
                std::vector<char> key_buffer(header.key_length);
                file_stream_.read(key_buffer.data(), header.key_length);
                if (!file_stream_.good()) {
                    std::cerr << "Warning: Incomplete key data for active record at offset " << current_offset << ". Stopping index build.\n";
                    break;
                }
                std::string key(key_buffer.begin(), key_buffer.end());
                index_[key] = {current_offset, total_record_size};
            }
            // Move to the next record
            current_offset += total_record_size;
        }
        std::cout << "Index built with " << index_.size() << " active entries.\n";
    }

    /**
     * @brief Marks a record at a given offset as deleted in the file.
     * @param offset The file offset of the record header to mark.
     * @throws std::runtime_error if file I/O errors occur.
     */
    void mark_record_as_deleted(uint64_t offset) {
        file_stream_.seekp(offset);
        uint8_t deleted_flag = RECORD_DELETED;
        file_stream_.write(reinterpret_cast<const char*>(&deleted_flag), sizeof(deleted_flag));
        if (!file_stream_.good()) {
            throw std::runtime_error("Failed to mark record at offset " + std::to_string(offset) + " as deleted.");
        }
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Key-Value Database ---\n\n";

    const std::string db_filename = "siemens_kv.db";

    // Clean up previous database file if it exists for a fresh start
    if (std::filesystem::exists(db_filename)) {
        std::filesystem::remove(db_filename);
        std::cout << "Removed existing database file: " << db_filename << std::endl;
    }

    try {
        KeyValueDatabase db(db_filename);

        // --- Insert Operations ---
        std::cout << "\n--- Insert Operations ---\n";
        db.insert("application_name", "SiemensApp");
        db.insert("version", "1.0.0");
        db.insert("log_level", "INFO");
        db.insert("database_host", "localhost");
        db.insert("database_port", "5500");
        db.insert("feature_flags", "analytics,reporting");
        db.insert("user_count", "100");

        // Try to insert an existing key (should fail)
        db.insert("version", "2.0.0");

        db.print_all();

        // --- Lookup Operations ---
        std::cout << "\n--- Lookup Operations ---\n";
        std::string value;
        if (db.lookup("application_name", value)) {
            std::cout << "Lookup 'application_name': " << value << std::endl;
        } else {
            std::cout << "Lookup 'application_name': Not found.\n";
        }

        if (db.lookup("database_port", value)) {
            std::cout << "Lookup 'database_port': " << value << std::endl;
        } else {
            std::cout << "Lookup 'database_port': Not found.\n";
        }

        if (db.lookup("non_existent_key", value)) {
            std::cout << "Lookup 'non_existent_key': " << value << std::endl;
        } else {
            std::cout << "Lookup 'non_existent_key': Not found.\n";
        }

        // --- Update Operations ---
        std::cout << "\n--- Update Operations ---\n";
        db.update("version", "1.0.1"); // Same length, should overwrite
        db.update("log_level", "DEBUG_VERBOSE"); // Longer length, should mark old as deleted and append new
        db.update("database_port", "5432"); // Shorter length, should mark old as deleted and append new
        
        // Try to update a non-existent key (should fail)
        db.update("non_existent_key", "new_value");

        db.print_all(); // Observe updated values and potentially more file growth

        // --- Delete Operations ---
        std::cout << "\n--- Delete Operations ---\n";
        db.del("feature_flags");
        db.del("user_count");

        // Try to delete a non-existent key (should fail)
        db.del("another_non_existent_key");

        db.print_all(); // Observe deleted keys are gone from the index

        // --- Verify after restart (re-open database) ---
        std::cout << "\n--- Re-opening database to verify persistence ---\n";
        db.close(); // Close current instance
        KeyValueDatabase db_reopened(db_filename); // Create new instance, which will rebuild index
        db_reopened.print_all(); // Should show the same active keys as before close

    } catch (const std::runtime_error& e) {
        std::cerr << "Database Error: " << e.what() << std::endl;
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "An unexpected error occurred: " << e.what() << std::endl;
        return 1;
    }

    // Clean up the database file at the end of the demo
    if (std::filesystem::exists(db_filename)) {
        std::filesystem::remove(db_filename);
        std::cout << "\nCleaned up database file: " << db_filename << std::endl;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}