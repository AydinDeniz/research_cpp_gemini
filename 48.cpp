#ifndef PLUGIN_INTERFACE_H
#define PLUGIN_INTERFACE_H

#include <string>

// Using extern "C" to prevent C++ name mangling.
// This ensures that the function names in the compiled shared library
// are exactly what the dynamic loader (dlsym/GetProcAddress) expects.
extern "C" {
    // A simple function that takes an int and returns an int.
    typedef int (*SimplePluginFunction)(int);

    // A function that takes a C-style string and returns a new C-style string.
    // IMPORTANT: In a real-world scenario, memory management for the returned
    // char* would need careful consideration (e.g., who owns the memory and frees it).
    // For this example, the plugin internally manages a static string.
    typedef const char* (*ProcessStringFunction)(const char*);

    // A function to get the plugin's name.
    typedef const char* (*GetPluginNameFunction)();
}

#endif // PLUGIN_INTERFACE_H
#include "plugin_interface.h" // Include the common interface
#include <iostream>
#include <string>

// Macro to handle platform-specific function export directives
#ifdef _WIN32
#define PLUGIN_API __declspec(dllexport)
#else
#define PLUGIN_API
#endif

// A static string to hold the result of process_string_function.
// This simplifies memory management for the example.
// In production, consider returning std::string by value (if C++ ABI compatible)
// or using a shared memory allocator/buffer passing.
static std::string last_processed_string_storage;

extern "C" {

// Implements the SimplePluginFunction signature
PLUGIN_API int simple_plugin_function(int input_value) {
    std::cout << "[my_plugin] simple_plugin_function called with: " << input_value << std::endl;
    return input_value * 2;
}

// Implements the ProcessStringFunction signature
PLUGIN_API const char* process_string_function(const char* input_str) {
    if (!input_str) {
        return "";
    }
    std::cout << "[my_plugin] process_string_function called with: \"" << input_str << "\"" << std::endl;
    last_processed_string_storage = "Processed: " + std::string(input_str) + " (from plugin)";
    return last_processed_string_storage.c_str();
}

// Implements the GetPluginNameFunction signature
PLUGIN_API const char* get_plugin_name() {
    return "MyAwesomePlugin";
}

} // extern "C"
#ifndef DYNAMIC_MODULE_LOADER_H
#define DYNAMIC_MODULE_LOADER_H

#include <iostream>
#include <string>
#include <map>
#include <stdexcept>
#include <optional> // C++17 for std::optional

// Platform-specific includes and definitions
#ifdef _WIN32
#include <windows.h> // For HMODULE, LoadLibraryA, GetProcAddress, FreeLibrary, GetLastError, FormatMessageA, LocalFree
#else // POSIX (Linux, macOS)
#include <dlfcn.h>   // For dlopen, dlsym, dlclose, dlerror
#endif

/**
 * @brief Manages dynamic loading, symbol retrieval, and unloading of shared libraries (.so/.dll/.dylib).
 *        This class is platform-aware and uses appropriate APIs for Windows and POSIX systems.
 */
class DynamicModuleLoader {
public:
    DynamicModuleLoader() = default;

    // Prevent copying and assignment to avoid issues with module handles
    DynamicModuleLoader(const DynamicModuleLoader&) = delete;
    DynamicModuleLoader& operator=(const DynamicModuleLoader&) = delete;

    /**
     * @brief Destructor. Unloads all currently loaded modules to prevent resource leaks.
     */
    ~DynamicModuleLoader() {
        unloadAllModules();
    }

    /**
     * @brief Loads a shared library (module) from the specified path.
     *        If the module is already loaded, it's considered a successful operation.
     * @param module_path The file path to the shared library (e.g., "my_plugin.so", "my_plugin.dll").
     * @return true if the module was loaded successfully or was already loaded, false otherwise.
     */
    bool loadModule(const std::string& module_path) {
        if (modules_.count(module_path)) {
            last_error_ = "Module '" + module_path + "' is already loaded.";
            return true; // Already loaded, consider it successful
        }

        #ifdef _WIN32
        HMODULE handle = LoadLibraryA(module_path.c_str());
        if (!handle) {
            last_error_ = "Failed to load module '" + module_path + "': " + getPlatformErrorString();
            return false;
        }
        #else // POSIX (Linux, macOS)
        // RTLD_LAZY: Resolve undefined symbols as code from the dynamic library is executed.
        // RTLD_LOCAL: Symbols are not made available to other dynamically loaded libraries.
        void* handle = dlopen(module_path.c_str(), RTLD_LAZY | RTLD_LOCAL);
        if (!handle) {
            // dlerror() returns a pointer to a string describing the last error
            last_error_ = "Failed to load module '" + module_path + "': " + (dlerror() ? std::string(dlerror()) : "Unknown dlopen error");
            return false;
        }
        #endif

        modules_[module_path] = handle;
        last_error_ = ""; // Clear error on success
        return true;
    }

    /**
     * @brief Retrieves a function pointer from a loaded module.
     * @tparam T The type of the function pointer (e.g., `int (*)(int)`).
     * @param module_path The path of the module where the function is located.
     * @param function_name The name of the function to retrieve.
     * @return An `std::optional<T>` containing the function pointer if found,
     *         or `std::nullopt` if the module is not loaded or the function is not found.
     */
    template<typename T>
    std::optional<T> getFunction(const std::string& module_path, const std::string& function_name) {
        auto it = modules_.find(module_path);
        if (it == modules_.end()) {
            last_error_ = "Module '" + module_path + "' is not loaded.";
            return std::nullopt;
        }

        #ifdef _WIN32
        FARPROC func_ptr_raw = GetProcAddress(it->second, function_name.c_str());
        if (!func_ptr_raw) {
            last_error_ = "Failed to find function '" + function_name + "' in module '" + module_path + "': " + getPlatformErrorString();
            return std::nullopt;
        }
        #else // POSIX
        // Clear any previous error state from dlerror() before calling dlsym
        dlerror();
        void* func_ptr_raw = dlsym(it->second, function_name.c_str());
        const char* dlsym_error = dlerror(); // Check for errors after dlsym
        if (dlsym_error) {
            last_error_ = "Failed to find function '" + function_name + "' in module '" + module_path + "': " + std::string(dlsym_error);
            return std::nullopt;
        }
        #endif

        last_error_ = ""; // Clear error on success
        return reinterpret_cast<T>(func_ptr_raw);
    }

    /**
     * @brief Unloads a specific shared library.
     * @param module_path The path of the module to unload.
     * @return true if the module was unloaded successfully or was not loaded, false on error.
     */
    bool unloadModule(const std::string& module_path) {
        auto it = modules_.find(module_path);
        if (it == modules_.end()) {
            last_error_ = "Module '" + module_path + "' is not loaded.";
            return true; // Not loaded, consider it successful
        }

        #ifdef _WIN32
        if (!FreeLibrary(it->second)) {
            last_error_ = "Failed to unload module '" + module_path + "': " + getPlatformErrorString();
            return false;
        }
        #else // POSIX
        if (dlclose(it->second) != 0) {
            last_error_ = "Failed to unload module '" + module_path + "': " + (dlerror() ? std::string(dlerror()) : "Unknown dlclose error");
            return false;
        }
        #endif

        modules_.erase(it);
        last_error_ = ""; // Clear error on success
        return true;
    }

    /**
     * @brief Unloads all currently loaded modules.
     *        Errors during unloading are printed to stderr but do not stop the process.
     */
    void unloadAllModules() {
        for (auto const& [path, handle] : modules_) {
            #ifdef _WIN32
            if (!FreeLibrary(handle)) {
                std::cerr << "Warning: Failed to unload module '" << path << "': " << getPlatformErrorString() << std::endl;
            }
            #else // POSIX
            if (dlclose(handle) != 0) {
                std::cerr << "Warning: Failed to unload module '" << path << "': " << (dlerror() ? std::string(dlerror()) : "Unknown dlclose error") << std::endl;
            }
            #endif
        }
        modules_.clear();
        last_error_ = ""; // Clear error
    }

    /**
     * @brief Returns the last error message from a loader operation.
     * @return A string containing the last error message, or an empty string if no error.
     */
    const std::string& getLastError() const {
        return last_error_;
    }

private:
    // Map to store module handles, keyed by their path
    #ifdef _WIN32
    std::map<std::string, HMODULE> modules_;
    #else // POSIX
    std::map<std::string, void*> modules_;
    #endif

    std::string last_error_; // Stores the last error message

    /**
     * @brief Retrieves a platform-specific error string (Windows only).
     *        On POSIX, dlerror() is called directly after dlfcn functions.
     * @return A string describing the last platform error.
     */
    std::string getPlatformErrorString() {
        #ifdef _WIN32
        DWORD error_code = GetLastError();
        if (error_code == 0) return "No error."; // No error, or error already handled by specific API

        LPSTR message_buffer = nullptr;
        size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                     NULL, error_code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                     (LPSTR)&message_buffer, 0, NULL);
        std::string message(message_buffer, size);
        LocalFree(message_buffer); // Free the buffer allocated by FormatMessageA
        // Remove trailing newline/carriage return from FormatMessage output
        if (!message.empty() && message.back() == '\n') message.pop_back();
        if (!message.empty() && message.back() == '\r') message.pop_back();
        return "Error " + std::to_string(error_code) + ": " + message;
        #else // POSIX
        // For POSIX, dlerror() is called immediately after the failing dlfcn call.
        // This function is primarily for Windows-specific error retrieval.
        return "Not applicable for POSIX (errors captured by dlerror() directly).";
        #endif
    }
};

#endif // DYNAMIC_MODULE_LOADER_H