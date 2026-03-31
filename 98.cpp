#include <iostream>
#include <string>
#include <vector>
#include <filesystem> // C++17 filesystem
#include <fstream>
#include <stdexcept>
#include <chrono>     // For timestamp in zip entry
#include <algorithm>  // For std::replace

// --- Minizip Headers (requires minizip and zlib source files) ---
// To compile this code, you need to download and place the following files
// in your project directory:
//
// 1. From zlib (https://www.zlib.net/):
//    - zlib.h
//    - zconf.h
//    - zlib.c
//
// 2. From minizip-ng (https://github.com/zlib-ng/minizip-ng):
//    - zip.h
//    - ioapi.h
//    - zip.c
//    - ioapi.c
//
// The code below uses forward declarations for minizip types and functions
// to avoid directly including the full headers here, but the actual source
// files (zlib.c, zip.c, ioapi.c) MUST be compiled alongside this .cpp file.

// Forward declarations for minizip types and functions
// These are minimal definitions to allow the C++ code to compile without full headers.
// The actual definitions will come from the compiled .c files.
extern "C" {
    // Basic types often defined in zlib.h or minizip headers
    #ifndef ZEXPORT
    #define ZEXPORT
    #endif
    #ifndef uInt
    #define uInt unsigned int
    #endif
    #ifndef uLong
    #define uLong unsigned long
    #endif
    #ifndef Z_DEFAULT_COMPRESSION
    #define Z_DEFAULT_COMPRESSION (-1) // Standard zlib default compression
    #endif
    #ifndef ZIP_OK
    #define ZIP_OK (0) // Standard minizip success code
    #endif

    // Dummy structs for compilation without full headers.
    // In a real setup, these would come from zip.h.
    typedef struct tm_zip_s {
        uInt tm_sec;
        uInt tm_min;
        uInt tm_hour;
        uInt tm_mday;
        uInt tm_mon;
        uInt tm_year;
    } tm_zip;

    typedef struct {
        tm_zip      tmz_date;
        uLong       dosDate;
        uLong       internal_fa;
        uLong       external_fa;
        uLong       compression_method;
        uLong       crc;
        uLong       compressed_size;
        uLong       uncompressed_size;
        uLong       disk_num_start;
        uLong       flag;
        uLong       version;
        uLong       version_needed;
        uLong       size_extrafield;
        uLong       size_comment;
    } zip_fileinfo;

    typedef struct {
        uLong number_entry;
        uLong size_comment;
    } zip_globalinfo;

    // Minizip function declarations (from zip.h)
    struct zipFile_s;
    typedef zipFile_s* zipFile;

    zipFile ZEXPORT zipOpen(const char* pathname, int append);
    int ZEXPORT zipOpenNewFileInZip(zipFile file, const char* szFileName, const zip_fileinfo* zipfi,
                                    const void* extrafield_local, uInt size_extrafield_local,
                                    const void* extrafield_global, uInt size_extrafield_global,
                                    const char* szComment, int method, int level);
    uLong ZEXPORT zipWriteInFileInZip(zipFile file, const void* buf, uInt len);
    int ZEXPORT zipCloseFileInZip(zipFile file);
    int ZEXPORT zipClose(zipFile file, const zip_globalinfo* pglobalinfo);
}

// --- DirectoryZipper Class ---
class DirectoryZipper {
public:
    /**
     * @brief Zips all files and subdirectories within a source directory into an archive.
     * @param source_dir_path The path to the directory to zip.
     * @param output_zip_path The path for the output .zip file.
     * @param compression_level Compression level (0-9, 0=no compression, 9=best).
     * @throws std::runtime_error if any operation fails.
     */
    void zip_directory(const std::filesystem::path& source_dir_path,
                       const std::filesystem::path& output_zip_path,
                       int compression_level = Z_DEFAULT_COMPRESSION) {
        if (!std::filesystem::exists(source_dir_path) || !std::filesystem::is_directory(source_dir_path)) {
            throw std::runtime_error("Source path is not a valid directory: " + source_dir_path.string());
        }

        // Open zip file for writing (0 for overwrite if exists)
        zipFile zf = zipOpen(output_zip_path.string().c_str(), 0);
        if (!zf) {
            throw std::runtime_error("Could not create zip file: " + output_zip_path.string());
        }

        std::cout << "Creating zip archive: " << output_zip_path << " from " << source_dir_path << std::endl;

        try {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(source_dir_path)) {
                if (std::filesystem::is_regular_file(entry)) {
                    std::filesystem::path file_path = entry.path();
                    // Calculate relative path for the zip entry
                    std::string relative_path_str = std::filesystem::relative(file_path, source_dir_path).string();

                    // Convert path separators to '/' for zip compatibility
                    std::replace(relative_path_str.begin(), relative_path_str.end(), '\\', '/');

                    std::cout << "  Adding: " << relative_path_str << std::endl;

                    zip_fileinfo zi = {0};
                    // Set modification time (optional, but good practice)
                    // Convert std::filesystem::file_time_type to std::time_t
                    auto ftime = std::filesystem::last_write_time(file_path);
                    auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
                    std::time_t cftime = std::chrono::system_clock::to_time_t(sctp);
                    std::tm* lt = std::localtime(&cftime);
                    if (lt) {
                        zi.tmz_date.tm_year = lt->tm_year + 1900;
                        zi.tmz_date.tm_mon = lt->tm_mon + 1;
                        zi.tmz_date.tm_mday = lt->tm_mday;
                        zi.tmz_date.tm_hour = lt->tm_hour;
                        zi.tmz_date.tm_min = lt->tm_min;
                        zi.tmz_date.tm_sec = lt->tm_sec;
                    }

                    // Open new file entry in zip archive
                    if (zipOpenNewFileInZip(zf, relative_path_str.c_str(), &zi,
                                            NULL, 0, NULL, 0, NULL, Z_DEFLATED, compression_level) != ZIP_OK) {
                        throw std::runtime_error("Could not open new file in zip: " + relative_path_str);
                    }

                    // Read source file content and write to zip entry
                    std::ifstream ifs(file_path, std::ios::binary);
                    if (!ifs.is_open()) {
                        zipCloseFileInZip(zf); // Close current entry before throwing
                        throw std::runtime_error("Could not open source file for reading: " + file_path.string());
                    }

                    std::vector<char> buffer(4096); // Read in 4KB chunks
                    while (ifs.read(buffer.data(), buffer.size())) {
                        if (zipWriteInFileInZip(zf, buffer.data(), ifs.gcount()) < 0) {
                            ifs.close();
                            zipCloseFileInZip(zf);
                            throw std::runtime_error("Could not write file to zip: " + relative_path_str);
                        }
                    }
                    if (ifs.gcount() > 0) { // Write last partial chunk if any
                         if (zipWriteInFileInZip(zf, buffer.data(), ifs.gcount()) < 0) {
                            ifs.close();
                            zipCloseFileInZip(zf);
                            throw std::runtime_error("Could not write final file chunk to zip: " + relative_path_str);
                        }
                    }
                    ifs.close();

                    if (zipCloseFileInZip(zf) != ZIP_OK) {
                        throw std::runtime_error("Could not close file in zip: " + relative_path_str);
                    }
                }
            }
        } catch (const std::exception& e) {
            zipClose(zf, NULL); // Ensure zip file is closed even on error
            throw; // Re-throw the exception
        }

        if (zipClose(zf, NULL) != ZIP_OK) {
            throw std::runtime_error("Could not close zip file cleanly.");
        }
        std::cout << "Zip archive created successfully: " << output_zip_path << std::endl;
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Directory Zipper ---\n\n";

    std::filesystem::path source_dir = "test_data_to_zip";
    std::filesystem::path output_zip = "archive.zip";

    // 1. Create dummy data for zipping
    try {
        if (std::filesystem::exists(source_dir)) {
            std::filesystem::remove_all(source_dir); // Clean up previous test data
        }
        std::filesystem::create_directory(source_dir);
        std::filesystem::create_directory(source_dir / "subdir1");
        std::filesystem::create_directory(source_dir / "subdir2");

        std::ofstream(source_dir / "file1.txt") << "This is file 1.";
        std::ofstream(source_dir / "subdir1" / "file2.log") << "Log entry 1\nLog entry 2";
        std::ofstream(source_dir / "subdir2" / "empty.dat"); // Create an empty file
        std::ofstream(source_dir / "subdir2" / "another.txt") << "Some more text here.";

        std::cout << "Created dummy directory structure in '" << source_dir << "'\n";
    } catch (const std::exception& e) {
        std::cerr << "Error creating dummy data: " << e.what() << std::endl;
        return 1;
    }

    // 2. Perform the zipping
    DirectoryZipper zipper;
    try {
        zipper.zip_directory(source_dir, output_zip);
    } catch (const std::exception& e) {
        std::cerr << "Error zipping directory: " << e.what() << std::endl;
        // Clean up dummy data and zip file on error
        std::filesystem::remove_all(source_dir);
        if (std::filesystem::exists(output_zip)) {
            std::filesystem::remove(output_zip);
        }
        return 1;
    }

    // 3. Clean up dummy data
    try {
        std::filesystem::remove_all(source_dir);
        std::cout << "\nCleaned up dummy directory: '" << source_dir << "'\n";
    } catch (const std::exception& e) {
        std::cerr << "Error cleaning up dummy data: " << e.what() << std::endl;
    }

    std::cout << "\n--- Demo Complete ---\n";
    std::cout << "You can find the created archive at: " << output_zip << std::endl;
    return 0;
}