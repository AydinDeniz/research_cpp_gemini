#ifndef IPLUGIN_H
#define IPLUGIN_H

#include <string>
#include <iostream> // For std::cout in plugin implementations

// Define the common interface that all plugins must implement
class IPlugin {
public:
    // Virtual destructor is crucial for proper cleanup of derived classes
    // when deleted via a base class pointer.
    virtual ~IPlugin() = default;

    // Pure virtual functions that all plugins must implement
    virtual std::string getName() const = 0;
    virtual void execute() = 0;
};

// Define EXPORT_API for Windows DLL export/import.
// On Linux/macOS, it's typically not needed for functions found via dlsym.
#ifdef _WIN32
    #define EXPORT_API __declspec(dllexport)
#else
    #define EXPORT_API
#endif

// Define the type for the factory function that creates plugin instances.
// This function will be exposed by each dynamic library.
// Using 'extern "C"' prevents C++ name mangling, making it easier to find.
typedef IPlugin* (EXPORT_API *CreatePluginFn)();

// Define the type for the deleter function that destroys plugin instances.
// This is important because the plugin object is allocated within the plugin's DLL/SO
// and should be deleted using its own memory management.
typedef void (EXPORT_API *DeletePluginFn)(IPlugin*);

#endif // IPLUGIN_H
#include "iplugin.h" // Include our common interface

// Concrete implementation of IPlugin for Plugin A
class PluginA : public IPlugin {
public:
    std::string getName() const override {
        return "Plugin A";
    }

    void execute() override {
        std::cout << "  " << getName() << " is executing its task: Hello from Plugin A!\n";
    }
};

// Factory function to create an instance of PluginA
// Use extern "C" and EXPORT_API to prevent name mangling and ensure export
extern "C" EXPORT_API IPlugin* createPlugin() {
    return new PluginA();
}

// Deleter function to destroy an instance of PluginA
extern "C" EXPORT_API void deletePlugin(IPlugin* plugin) {
    delete plugin;
}
#include "iplugin.h" // Include our common interface

// Concrete implementation of IPlugin for Plugin B
class PluginB : public IPlugin {
public:
    std::string getName() const override {
        return "Plugin B";
    }

    void execute() override {
        std::cout << "  " << getName() << " is executing its task: Greetings from Plugin B!\n";
    }
};

// Factory function to create an instance of PluginB
// Use extern "C" and EXPORT_API to prevent name mangling and ensure export
extern "C" EXPORT_API IPlugin* createPlugin() {
    return new PluginB();
}

// Deleter function to destroy an instance of PluginB
extern "C" EXPORT_API void deletePlugin(IPlugin* plugin) {
    delete plugin;
}
#include "iplugin.h" // Include our common interface
#include <iostream>
#include <vector>
#include <string>
#include <memory> // For std::unique_ptr
#include <stdexcept> // For std::runtime_error

// Platform-specific includes and definitions for dynamic library loading
#ifdef _WIN32
    #include <windows.h> // For LoadLibrary, GetProcAddress, FreeLibrary
    #define DL_HANDLE HMODULE
    #define DL_OPEN(path) LoadLibraryA(path)
    #define DL_GETSYM(handle, name) GetProcAddress(handle, name)
    #define DL_CLOSE(handle) FreeLibrary(handle)
    // GetLastError returns DWORD, convert to string for consistent error reporting
    #define DL_ERROR() ([&]() { \
        DWORD err = GetLastError(); \
        LPSTR messageBuffer = nullptr; \
        size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, \
                                     NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, NULL); \
        std::string msg(messageBuffer, size); \
        LocalFree(messageBuffer); \
        return msg; \
    }())
    #define PLUGIN_EXTENSION ".dll"
#else // Linux and macOS
    #include <dlfcn.h>   // For dlopen, dlsym, dlclose
    #define DL_HANDLE void*
    #define DL_OPEN(path) dlopen(path, RTLD_LAZY)
    #define DL_GETSYM(handle, name) dlsym(handle, name)
    #define DL_CLOSE(handle) dlclose(handle)
    #define DL_ERROR() dlerror() ? dlerror() : "Unknown error" // dlerror() can return NULL
    #ifdef __APPLE__
        #define PLUGIN_EXTENSION ".dylib"
    #else // Linux
        #define PLUGIN_EXTENSION ".so"
    #endif
#endif

// Custom deleter for unique_ptr to handle plugin destruction via the plugin's own deleter function
struct PluginDeleter {
    DeletePluginFn deleter_func;
    PluginDeleter(DeletePluginFn func = nullptr) : deleter_func(func) {}

    void operator()(IPlugin* p) const {
        if (p && deleter_func) {
            deleter_func(p); // Use the plugin's specific deleter
        } else if (p) {
            // Fallback: If for some reason the deleter function couldn't be loaded,
            // at least try to delete it normally. This might lead to issues if
            // the plugin's memory was allocated with a different runtime.
            std::cerr << "Warning: Plugin deleter not found or null. Attempting generic delete.\n";
            delete p;
        }
    }
};

int main() {
    std::cout << "--- Dynamic Plugin Loader ---\n\n";

    // List of plugin files to load
    std::vector<std::string> plugin_files = {
        "plugin_a" + std::string(PLUGIN_EXTENSION),
        "plugin_b" + std::string(PLUGIN_EXTENSION)
    };

    // Structure to hold information about each loaded plugin
    struct LoadedPluginInfo {
        // unique_ptr manages the plugin instance, using PluginDeleter for proper cleanup
        std::unique_ptr<IPlugin, PluginDeleter> plugin_instance;
        DL_HANDLE library_handle; // Handle to the loaded dynamic library
    };
    std::vector<LoadedPluginInfo> loaded_plugins;

    for (const std::string& plugin_file : plugin_files) {
        std::cout << "Attempting to load plugin: " << plugin_file << "\n";

        // 1. Load the dynamic library
        DL_HANDLE handle = DL_OPEN(plugin_file.c_str());
        if (!handle) {
            std::cerr << "Error: Could not load library " << plugin_file << ": " << DL_ERROR() << "\n";
            continue;
        }

        // 2. Get the address of the factory function (createPlugin)
        CreatePluginFn create_plugin = (CreatePluginFn)DL_GETSYM(handle, "createPlugin");
        if (!create_plugin) {
            std::cerr << "Error: Could not find 'createPlugin' function in " << plugin_file << ": " << DL_ERROR() << "\n";
            DL_CLOSE(handle);
            continue;
        }

        // 3. Get the address of the deleter function (deletePlugin)
        DeletePluginFn delete_plugin = (DeletePluginFn)DL_GETSYM(handle, "deletePlugin");
        if (!delete_plugin) {
            std::cerr << "Error: Could not find 'deletePlugin' function in " << plugin_file << ": " << DL_ERROR() << "\n";
            DL_CLOSE(handle);
            continue;
        }

        // 4. Create an instance of the plugin using the factory function
        IPlugin* plugin_raw_ptr = create_plugin();
        if (!plugin_raw_ptr) {
            std::cerr << "Error: 'createPlugin' returned nullptr for " << plugin_file << "\n";
            DL_CLOSE(handle);
            continue;
        }

        // Store the plugin instance with its custom deleter and the library handle
        loaded_plugins.push_back({
            std::unique_ptr<IPlugin, PluginDeleter>(plugin_raw_ptr, PluginDeleter(delete_plugin)),
            handle
        });
        std::cout << "  Successfully loaded " << plugin_raw_ptr->getName() << " from " << plugin_file << ".\n";
    }

    std::cout << "\n--- Executing Loaded Plugins ---\n";
    if (loaded_plugins.empty()) {
        std::cout << "No plugins were loaded or found.\n";
    } else {
        for (const auto& info : loaded_plugins) {
            info.plugin_instance->execute();
        }
    }

    std::cout << "\n--- Cleaning Up Plugins and Libraries ---\n";
    // The std::unique_ptr instances will automatically call their PluginDeleter
    // when they are destroyed (e.g., when 'loaded_plugins' vector clears or goes out of scope).
    // We just need to explicitly close the dynamic libraries.
    for (auto& info : loaded_plugins) {
        std::cout << "  Unloading library for " << info.plugin_instance->getName() << "...\n";
        bool close_success = false;
#ifdef _WIN32
        close_success = (DL_CLOSE(info.library_handle) != 0); // FreeLibrary returns non-zero on success
#else
        close_success = (DL_CLOSE(info.library_handle) == 0); // dlclose returns 0 on success
#endif
        if (!close_success) {
            std::cerr << "Warning: Failed to unload library for " << info.plugin_instance->getName() << ": " << DL_ERROR() << "\n";
        }
    }
    loaded_plugins.clear(); // Ensure unique_ptr destructors are called

    std::cout << "\n--- Program Finished ---\n";
    return 0;
}