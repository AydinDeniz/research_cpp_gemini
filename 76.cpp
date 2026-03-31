// ialgorithm.h
#pragma once

#include <string>
#include <vector>
#include <iostream>

// Abstract base class for algorithms
class IAlgorithm {
public:
    virtual ~IAlgorithm() = default; // Virtual destructor is crucial for proper cleanup

    // Returns the name of the algorithm
    virtual std::string get_name() const = 0;

    // Executes the algorithm with given input and returns a result string
    virtual std::string execute(const std::vector<std::string>& input_data) = 0;

    // Factory function type definition
    // This is the signature of the function that plugins will export
    // to create an instance of their algorithm.
    using CreateAlgorithmFn = IAlgorithm* (*)();

    // Destroyer function type definition
    // This is the signature of the function that plugins will export
    // to destroy an instance of their algorithm.
    using DestroyAlgorithmFn = void (*)(IAlgorithm*);
};
// algorithm_a.cpp
#include "ialgorithm.h"
#include <numeric> // For std::accumulate

class AlgorithmA : public IAlgorithm {
public:
    std::string get_name() const override {
        return "Algorithm A (Concatenator)";
    }

    std::string execute(const std::vector<std::string>& input_data) override {
        std::string result = "Concatenated: ";
        if (input_data.empty()) {
            result += "[No input]";
        } else {
            result = std::accumulate(input_data.begin(), input_data.end(), result);
        }
        return result;
    }
};

// --- Factory function for AlgorithmA ---
// This function will be looked up by the plugin loader.
extern "C" IAlgorithm* create_algorithm() {
    return new AlgorithmA();
}

// --- Destroyer function for AlgorithmA ---
// This function will be looked up by the plugin loader for cleanup.
extern "C" void destroy_algorithm(IAlgorithm* algorithm) {
    delete algorithm;
}
// algorithm_b.cpp
#include "ialgorithm.h"
#include <algorithm> // For std::reverse

class AlgorithmB : public IAlgorithm {
public:
    std::string get_name() const override {
        return "Algorithm B (Reverser)";
    }

    std::string execute(const std::vector<std::string>& input_data) override {
        std::string result = "Reversed: ";
        if (input_data.empty()) {
            result += "[No input]";
        } else {
            for (const auto& s : input_data) {
                std::string temp = s;
                std::reverse(temp.begin(), temp.end());
                result += temp + " ";
            }
            // Remove trailing space if any
            if (result.back() == ' ') {
                result.pop_back();
            }
        }
        return result;
    }
};

// --- Factory function for AlgorithmB ---
// This function will be looked up by the plugin loader.
extern "C" IAlgorithm* create_algorithm() {
    return new AlgorithmB();
}

// --- Destroyer function for AlgorithmB ---
// This function will be looked up by the plugin loader for cleanup.
extern "C" void destroy_algorithm(IAlgorithm* algorithm) {
    delete algorithm;
}
// plugin_loader.cpp
#include "ialgorithm.h" // Include the interface header
#include <iostream>
#include <string>
#include <vector>
#include <stdexcept>
#include <memory> // For std::unique_ptr

// Platform-specific headers for dynamic loading
#ifdef _WIN32
    #include <windows.h> // For LoadLibrary, GetProcAddress, FreeLibrary
    #define DL_HANDLE HMODULE
    #define DL_OPEN(path) LoadLibraryA(path)
    #define DL_SYM(handle, name) GetProcAddress(handle, name)
    #define DL_CLOSE(handle) FreeLibrary(handle)
    #define DL_ERROR() std::to_string(GetLastError())
    #define PLUGIN_EXTENSION ".dll"
#else // POSIX (Linux, macOS)
    #include <dlfcn.h>   // For dlopen, dlsym, dlclose
    #define DL_HANDLE void*
    #define DL_OPEN(path) dlopen(path, RTLD_LAZY) // RTLD_LAZY: resolve symbols as needed
    #define DL_SYM(handle, name) dlsym(handle, name)
    #define DL_CLOSE(handle) dlclose(handle)
    #define DL_ERROR() dlerror()
    #define PLUGIN_EXTENSION ".so" // For Linux, .dylib for macOS
#endif

// Helper function to load a plugin
bool load_and_execute_plugin(const std::string& plugin_filename, const std::vector<std::string>& input_data) {
    std::cout << "\n--- Attempting to load plugin: " << plugin_filename << " ---\n";

    // 1. Load the shared library
    DL_HANDLE plugin_handle = DL_OPEN(plugin_filename.c_str());
    if (!plugin_handle) {
        std::cerr << "Error: Could not load library " << plugin_filename << ": " << DL_ERROR() << std::endl;
        return false;
    }

    // 2. Get the factory function pointer
    IAlgorithm::CreateAlgorithmFn create_algorithm_fn = 
        reinterpret_cast<IAlgorithm::CreateAlgorithmFn>(DL_SYM(plugin_handle, "create_algorithm"));
    
    if (!create_algorithm_fn) {
        std::cerr << "Error: Could not find 'create_algorithm' function in " << plugin_filename << ": " << DL_ERROR() << std::endl;
        DL_CLOSE(plugin_handle);
        return false;
    }

    // 3. Get the destroyer function pointer
    IAlgorithm::DestroyAlgorithmFn destroy_algorithm_fn = 
        reinterpret_cast<IAlgorithm::DestroyAlgorithmFn>(DL_SYM(plugin_handle, "destroy_algorithm"));
    
    if (!destroy_algorithm_fn) {
        std::cerr << "Error: Could not find 'destroy_algorithm' function in " << plugin_filename << ": " << DL_ERROR() << std::endl;
        DL_CLOSE(plugin_handle);
        return false;
    }

    // 4. Create an instance of the algorithm
    IAlgorithm* algorithm = create_algorithm_fn();
    if (!algorithm) {
        std::cerr << "Error: Factory function 'create_algorithm' returned nullptr in " << plugin_filename << std::endl;
        DL_CLOSE(plugin_handle);
        return false;
    }

    // Use std::unique_ptr with a custom deleter for RAII-style cleanup
    std::unique_ptr<IAlgorithm, IAlgorithm::DestroyAlgorithmFn> 
        scoped_algorithm(algorithm, [destroy_algorithm_fn](IAlgorithm* alg) {
            destroy_algorithm_fn(alg);
        });

    // 5. Execute the algorithm
    std::cout << "  Loaded Algorithm: " << scoped_algorithm->get_name() << std::endl;
    std::string result = scoped_algorithm->execute(input_data);
    std::cout << "  Execution Result: " << result << std::endl;

    // 6. Algorithm instance is automatically destroyed by unique_ptr
    // 7. Unload the shared library
    if (DL_CLOSE(plugin_handle) != 0) {
        std::cerr << "Warning: Error closing library " << plugin_filename << ": " << DL_ERROR() << std::endl;
    } else {
        std::cout << "  Successfully unloaded library " << plugin_filename << std::endl;
    }

    return true;
}

int main() {
    std::cout << "--- SiemensGPT Plugin Loader ---\n";
    std::cout << "This program dynamically loads and executes algorithms from shared libraries.\n";

    std::vector<std::string> test_input = {"Hello", "Siemens", "GPT", "!"};

    std::cout << "\nInput data for algorithms: ";
    for (const auto& s : test_input) {
        std::cout << "'" << s << "' ";
    }
    std::cout << std::endl;

    // Attempt to load and execute Algorithm A
    load_and_execute_plugin("algorithm_a" PLUGIN_EXTENSION, test_input);

    // Attempt to load and execute Algorithm B
    load_and_execute_plugin("algorithm_b" PLUGIN_EXTENSION, test_input);

    // Attempt to load a non-existent plugin
    load_and_execute_plugin("non_existent_plugin" PLUGIN_EXTENSION, test_input);

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}