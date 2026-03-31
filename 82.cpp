#include <iostream>
#include <string>
#include <map>
#include <vector>
#include <chrono>
#include <thread>
#include <mutex>
#include <atomic>
#include <fstream>
#include <optional>
#include <filesystem>
#include <iomanip> // For std::put_time

// Include nlohmann/json library
// You need to download this single-header file and place it in your project directory
// GitHub: https://github.com/nlohmann/json
#include "json.hpp"

// --- Session Data Structure ---
struct SessionData {
    std::string user_id;
    std::chrono::system_clock::time_point last_activity;
    bool is_logged_in;
    std::map<std::string, std::string> custom_data;

    // Default constructor
    SessionData() : user_id(""), is_logged_in(false), last_activity(std::chrono::system_clock::now()) {}

    // Parameterized constructor
    SessionData(std::string uid, bool logged_in = true)
        : user_id(std::move(uid)), is_logged_in(logged_in), last_activity(std::chrono::system_clock::now()) {}

    // Helper to update activity time
    void update_activity() {
        last_activity = std::chrono::system_clock::now();
    }
};

// --- JSON Serialization/Deserialization for SessionData ---
// These functions allow nlohmann::json to convert SessionData to/from JSON.
void to_json(nlohmann::json& j, const SessionData& s) {
    j["user_id"] = s.user_id;
    j["last_activity"] = std::chrono::duration_cast<std::chrono::seconds>(s.last_activity.time_since_epoch()).count();
    j["is_logged_in"] = s.is_logged_in;
    j["custom_data"] = s.custom_data;
}

void from_json(const nlohmann::json& j, SessionData& s) {
    j.at("user_id").get_to(s.user_id);
    long long last_activity_seconds;
    j.at("last_activity").get_to(last_activity_seconds);
    s.last_activity = std::chrono::system_clock::time_point(std::chrono::seconds(last_activity_seconds));
    j.at("is_logged_in").get_to(s.is_logged_in);
    j.at("custom_data").get_to(s.custom_data);
}

/**
 * @brief Manages user session data in memory and periodically saves it to disk.
 */
class SessionManager {
public:
    /**
     * @brief Constructor. Initializes the session manager and starts the backup thread.
     * @param backup_filename The file path to save session data to.
     * @param backup_interval The interval at which to perform backups.
     */
    SessionManager(const std::string& backup_filename, std::chrono::seconds backup_interval)
        : backup_filename_(backup_filename), backup_interval_(backup_interval), running_(true) {
        
        _load_sessions_from_backup(); // Attempt to load existing sessions
        backup_thread_ = std::thread(&SessionManager::_backup_loop, this);
        std::cout << "[SessionManager]: Initialized. Backup interval: " << backup_interval_.count() << "s.\n";
    }

    /**
     * @brief Destructor. Stops the backup thread and joins it.
     */
    ~SessionManager() {
        running_ = false; // Signal backup thread to stop
        if (backup_thread_.joinable()) {
            backup_thread_.join(); // Wait for it to finish
        }
        _perform_backup(); // Perform a final backup on shutdown
        std::cout << "[SessionManager]: Shutting down.\n";
    }

    /**
     * @brief Creates a new user session.
     * @param session_id Unique identifier for the session.
     * @param user_id The ID of the user associated with this session.
     * @return True if session was created, false if session_id already exists.
     */
    bool create_session(const std::string& session_id, const std::string& user_id) {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        if (sessions_.count(session_id)) {
            std::cerr << "[SessionManager]: Session ID '" << session_id << "' already exists.\n";
            return false;
        }
        sessions_[session_id] = SessionData(user_id);
        std::cout << "[SessionManager]: Created session '" << session_id << "' for user '" << user_id << "'.\n";
        return true;
    }

    /**
     * @brief Updates a custom data field for a session.
     * @param session_id The ID of the session to update.
     * @param key The key for the custom data field.
     * @param value The new value for the custom data field.
     * @return True if session was found and updated, false otherwise.
     */
    bool update_session_data(const std::string& session_id, const std::string& key, const std::string& value) {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        auto it = sessions_.find(session_id);
        if (it == sessions_.end()) {
            std::cerr << "[SessionManager]: Session ID '" << session_id << "' not found for update.\n";
            return false;
        }
        it->second.custom_data[key] = value;
        it->second.update_activity();
        std::cout << "[SessionManager]: Updated session '" << session_id << "': set '" << key << "' to '" << value << "'.\n";
        return true;
    }

    /**
     * @brief Retrieves session data.
     * @param session_id The ID of the session to retrieve.
     * @return An std::optional<SessionData> containing the data if found, otherwise std::nullopt.
     */
    std::optional<SessionData> get_session_data(const std::string& session_id) {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        auto it = sessions_.find(session_id);
        if (it != sessions_.end()) {
            it->second.update_activity(); // Update activity on access
            return it->second;
        }
        return std::nullopt;
    }

    /**
     * @brief Deletes a session.
     * @param session_id The ID of the session to delete.
     * @return True if session was deleted, false if not found.
     */
    bool delete_session(const std::string& session_id) {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        if (sessions_.erase(session_id)) {
            std::cout << "[SessionManager]: Deleted session '" << session_id << "'.\n";
            return true;
        }
        std::cerr << "[SessionManager]: Session ID '" << session_id << "' not found for deletion.\n";
        return false;
    }

    /**
     * @brief Returns the current number of active sessions.
     */
    size_t get_active_session_count() const {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        return sessions_.size();
    }

    /**
     * @brief Forces an immediate backup of session data to disk.
     */
    void force_backup() {
        std::cout << "[SessionManager]: Forcing immediate backup...\n";
        _perform_backup();
    }

private:
    std::string backup_filename_;
    std::chrono::seconds backup_interval_;
    std::map<std::string, SessionData> sessions_;
    mutable std::mutex sessions_mutex_; // Protects sessions_ map
    std::thread backup_thread_;
    std::atomic<bool> running_;

    /**
     * @brief The main loop for the background backup thread.
     *        Periodically calls _perform_backup().
     */
    void _backup_loop() {
        std::cout << "[Backup Thread]: Started. Will backup every " << backup_interval_.count() << "s.\n";
        while (running_.load()) {
            std::this_thread::sleep_for(backup_interval_);
            if (running_.load()) { // Check again after sleep in case destructor signaled stop
                _perform_backup();
            }
        }
        std::cout << "[Backup Thread]: Stopped.\n";
    }

    /**
     * @brief Performs the actual serialization and writing of session data to the backup file.
     */
    void _perform_backup() {
        std::lock_guard<std::mutex> lock(sessions_mutex_); // Lock sessions for backup
        try {
            nlohmann::json j_sessions = sessions_; // Serialize map directly
            std::ofstream ofs(backup_filename_);
            if (!ofs.is_open()) {
                std::cerr << "[Backup Thread Error]: Failed to open backup file for writing: " << backup_filename_ << std::endl;
                return;
            }
            ofs << std::setw(4) << j_sessions << std::endl; // Pretty print JSON
            ofs.close();
            std::cout << "[Backup Thread]: Sessions backed up to '" << backup_filename_ << "'. Total sessions: " << sessions_.size() << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "[Backup Thread Error]: Failed to perform backup: " << e.what() << std::endl;
        }
    }

    /**
     * @brief Loads session data from the backup file into memory.
     */
    void _load_sessions_from_backup() {
        std::lock_guard<std::mutex> lock(sessions_mutex_); // Lock sessions for loading
        if (!std::filesystem::exists(backup_filename_)) {
            std::cout << "[SessionManager]: No existing backup file found: " << backup_filename_ << ". Starting fresh.\n";
            return;
        }

        try {
            std::ifstream ifs(backup_filename_);
            if (!ifs.is_open()) {
                std::cerr << "[SessionManager Error]: Failed to open backup file for reading: " << backup_filename_ << std::endl;
                return;
            }
            nlohmann::json j_sessions;
            ifs >> j_sessions;
            sessions_ = j_sessions.get<std::map<std::string, SessionData>>();
            ifs.close();
            std::cout << "[SessionManager]: Loaded " << sessions_.size() << " sessions from backup file: " << backup_filename_ << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "[SessionManager Error]: Failed to load sessions from backup: " << e.what() << ". Starting fresh.\n";
            sessions_.clear(); // Clear any partially loaded or corrupted data
        }
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Session Manager with Periodic Backup ---\n\n";

    const std::string backup_file = "siemens_sessions.json";
    const std::chrono::seconds backup_interval = std::chrono::seconds(3); // Backup every 3 seconds

    // Clean up previous backup file for a fresh start
    if (std::filesystem::exists(backup_file)) {
        std::filesystem::remove(backup_file);
        std::cout << "Removed existing backup file: " << backup_file << std::endl;
    }

    try {
        // Create session manager
        SessionManager session_mgr(backup_file, backup_interval);

        // --- Simulate session activity ---
        std::cout << "\n--- Simulating Session Activity ---\n";
        session_mgr.create_session("sess_123", "john.doe");
        session_mgr.create_session("sess_456", "jane.smith");
        session_mgr.create_session("sess_789", "admin_user");

        std::this_thread::sleep_for(std::chrono::seconds(1)); // Wait a bit

        session_mgr.update_session_data("sess_123", "theme", "dark");
        session_mgr.update_session_data("sess_456", "pref_lang", "en-US");

        std::cout << "Active sessions: " << session_mgr.get_active_session_count() << std::endl;

        // Wait to allow a backup to happen
        std::cout << "\nWaiting for first automatic backup (approx " << backup_interval.count() << "s)...\n";
        std::this_thread::sleep_for(backup_interval + std::chrono::seconds(1)); // Wait a bit longer than interval

        // Retrieve and display some session data
        std::optional<SessionData> s1_data = session_mgr.get_session_data("sess_123");
        if (s1_data) {
            std::time_t t = std::chrono::system_clock::to_time_t(s1_data->last_activity);
            std::cout << "\nRetrieved sess_123 data: UserID=" << s1_data->user_id
                      << ", LoggedIn=" << (s1_data->is_logged_in ? "true" : "false")
                      << ", LastActivity=" << std::put_time(std::localtime(&t), "%Y-%m-%d %H:%M:%S")
                      << ", CustomData[theme]=" << s1_data->custom_data["theme"] << std::endl;
        }

        // Delete a session
        session_mgr.delete_session("sess_789");
        std::cout << "Active sessions after deletion: " << session_mgr.get_active_session_count() << std::endl;

        // Force another backup
        session_mgr.force_backup();

        std::cout << "\nSimulating application shutdown and restart...\n";
    } catch (const std::exception& e) {
        std::cerr << "Application Error: " << e.what() << std::endl;
        return 1;
    }

    // --- Simulate application restart (load from backup) ---
    std::cout << "\n--- Restarting Session Manager (Loading from Backup) ---\n";
    try {
        SessionManager restarted_session_mgr(backup_file, backup_interval);
        std::cout << "Active sessions after restart: " << restarted_session_mgr.get_active_session_count() << std::endl;

        std::optional<SessionData> s1_data_reloaded = restarted_session_mgr.get_session_data("sess_123");
        if (s1_data_reloaded) {
            std::time_t t = std::chrono::system_clock::to_time_t(s1_data_reloaded->last_activity);
            std::cout << "Retrieved sess_123 data after reload: UserID=" << s1_data_reloaded->user_id
                      << ", LoggedIn=" << (s1_data_reloaded->is_logged_in ? "true" : "false")
                      << ", LastActivity=" << std::put_time(std::localtime(&t), "%Y-%m-%d %H:%M:%S")
                      << ", CustomData[theme]=" << s1_data_reloaded->custom_data["theme"] << std::endl;
        }

        std::optional<SessionData> s7_data_reloaded = restarted_session_mgr.get_session_data("sess_789");
        if (!s7_data_reloaded) {
            std::cout << "sess_789 (deleted session) correctly not found after reload.\n";
        }

        std::cout << "\nLetting the restarted manager run for a bit to show further backups...\n";
        std::this_thread::sleep_for(backup_interval + std::chrono::seconds(1)); // Allow another backup

    } catch (const std::exception& e) {
        std::cerr << "Restart Application Error: " << e.what() << std::endl;
        return 1;
    }

    // Clean up the backup file at the end of the demo
    if (std::filesystem::exists(backup_file)) {
        std::filesystem::remove(backup_file);
        std::cout << "\nCleaned up backup file: " << backup_file << std::endl;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}