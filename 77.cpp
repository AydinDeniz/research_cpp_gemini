#include <iostream>  // For std::cout, std::cerr
#include <string>    // For std::string
#include <fstream>   // For std::ifstream, std::ofstream
#include <vector>    // For std::vector (as buffer)
#include <stdexcept> // For std::runtime_error
#include <chrono>    // For timing
#include <iomanip>   // For std::fixed, std::setprecision

// Include zlib header
#include <zlib.h>

// Define a buffer size for reading/writing chunks
const size_t CHUNK_SIZE = 16384; // 16 KB

/**
 * @brief Handles zlib errors and throws a runtime_error.
 * @param ret The return code from a zlib function.
 * @param msg A descriptive message for the error context.
 */
void handle_zlib_error(int ret, const std::string& msg) {
    std::string error_str;
    switch (ret) {
        case Z_ERRNO:
            error_str = "Z_ERRNO (file I/O error)";
            break;
        case Z_STREAM_ERROR:
            error_str = "Z_STREAM_ERROR (invalid compression/decompression stream)";
            break;
        case Z_DATA_ERROR:
            error_str = "Z_DATA_ERROR (invalid or incomplete deflate data)";
            break;
        case Z_MEM_ERROR:
            error_str = "Z_MEM_ERROR (out of memory)";
            break;
        case Z_BUF_ERROR:
            error_str = "Z_BUF_ERROR (no progress possible)";
            break;
        case Z_VERSION_ERROR:
            error_str = "Z_VERSION_ERROR (zlib library version mismatch)";
            break;
        default:
            error_str = "Unknown zlib error (" + std::to_string(ret) + ")";
            break;
    }
    throw std::runtime_error("Zlib error during " + msg + ": " + error_str);
}

/**
 * @brief Compresses a file using zlib's deflate algorithm.
 * @param input_filename Path to the file to compress.
 * @param output_filename Path to save the compressed file.
 * @throws std::runtime_error if any file or zlib operation fails.
 */
void compress_file(const std::string& input_filename, const std::string& output_filename) {
    std::cout << "Compressing '" << input_filename << "' to '" << output_filename << "'...\n";
    auto start_time = std::chrono::high_resolution_clock::now();

    std::ifstream input_file(input_filename, std::ios::binary);
    if (!input_file.is_open()) {
        throw std::runtime_error("Failed to open input file: " + input_filename);
    }

    std::ofstream output_file(output_filename, std::ios::binary | std::ios::trunc);
    if (!output_file.is_open()) {
        throw std::runtime_error("Failed to open output file: " + output_filename);
    }

    z_stream strm;
    strm.zalloc = Z_NULL;
    strm.zfree = Z_NULL;
    strm.opaque = Z_NULL;

    // Initialize deflate stream (compression)
    // Z_DEFAULT_COMPRESSION (or 1-9 for speed/ratio trade-off)
    // Z_DEFLATED (compression method)
    // 15 (window bits for zlib format, +16 for gzip format)
    // 8 (memory level, 1-9)
    // Z_DEFAULT_STRATEGY (compression strategy)
    int ret = deflateInit(&strm, Z_DEFAULT_COMPRESSION);
    if (ret != Z_OK) {
        handle_zlib_error(ret, "deflateInit");
    }

    std::vector<char> in_buffer(CHUNK_SIZE);
    std::vector<char> out_buffer(CHUNK_SIZE);
    long long total_in = 0;
    long long total_out = 0;
    int flush;

    do {
        input_file.read(in_buffer.data(), CHUNK_SIZE);
        strm.avail_in = input_file.gcount(); // Number of bytes read
        total_in += strm.avail_in;

        if (strm.avail_in == 0) {
            flush = Z_FINISH; // No more input, finish compression
        } else {
            flush = Z_NO_FLUSH;
        }

        strm.next_in = reinterpret_cast<Bytef*>(in_buffer.data());

        do {
            strm.avail_out = CHUNK_SIZE;
            strm.next_out = reinterpret_cast<Bytef*>(out_buffer.data());
            ret = deflate(&strm, flush);
            if (ret == Z_STREAM_ERROR) {
                deflateEnd(&strm);
                handle_zlib_error(ret, "deflate");
            }

            size_t bytes_written = CHUNK_SIZE - strm.avail_out;
            output_file.write(out_buffer.data(), bytes_written);
            total_out += bytes_written;

            if (output_file.bad()) {
                deflateEnd(&strm);
                throw std::runtime_error("Error writing to output file: " + output_filename);
            }
        } while (strm.avail_out == 0); // Loop if output buffer was full

    } while (flush != Z_FINISH); // Loop until compression is finished

    // Check for any remaining errors
    if (ret != Z_STREAM_END) {
        deflateEnd(&strm);
        handle_zlib_error(ret, "deflate (final check)");
    }

    deflateEnd(&strm); // Clean up zlib stream

    input_file.close();
    output_file.close();

    auto end_time = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double> elapsed = end_time - start_time;

    std::cout << "Compression complete! "
              << "Input: " << total_in << " bytes, "
              << "Output: " << total_out << " bytes. "
              << "Ratio: " << std::fixed << std::setprecision(2) << (static_cast<double>(total_out) / total_in * 100.0) << "%. "
              << "Time: " << std::fixed << std::setprecision(3) << elapsed.count() << "s\n";
}

/**
 * @brief Decompresses a file using zlib's inflate algorithm.
 * @param input_filename Path to the compressed file.
 * @param output_filename Path to save the decompressed file.
 * @throws std::runtime_error if any file or zlib operation fails.
 */
void decompress_file(const std::string& input_filename, const std::string& output_filename) {
    std::cout << "Decompressing '" << input_filename << "' to '" << output_filename << "'...\n";
    auto start_time = std::chrono::high_resolution_clock::now();

    std::ifstream input_file(input_filename, std::ios::binary);
    if (!input_file.is_open()) {
        throw std::runtime_error("Failed to open input file: " + input_filename);
    }

    std::ofstream output_file(output_filename, std::ios::binary | std::ios::trunc);
    if (!output_file.is_open()) {
        throw std::runtime_error("Failed to open output file: " + output_filename);
    }

    z_stream strm;
    strm.zalloc = Z_NULL;
    strm.zfree = Z_NULL;
    strm.opaque = Z_NULL;
    strm.avail_in = 0;
    strm.next_in = Z_NULL;

    // Initialize inflate stream (decompression)
    // 15 (window bits for zlib format, +32 for auto-detection of zlib/gzip)
    int ret = inflateInit(&strm);
    if (ret != Z_OK) {
        handle_zlib_error(ret, "inflateInit");
    }

    std::vector<char> in_buffer(CHUNK_SIZE);
    std::vector<char> out_buffer(CHUNK_SIZE);
    long long total_in = 0;
    long long total_out = 0;

    do {
        input_file.read(in_buffer.data(), CHUNK_SIZE);
        strm.avail_in = input_file.gcount();
        total_in += strm.avail_in;

        if (strm.avail_in == 0) {
            break; // End of input file
        }
        strm.next_in = reinterpret_cast<Bytef*>(in_buffer.data());

        do {
            strm.avail_out = CHUNK_SIZE;
            strm.next_out = reinterpret_cast<Bytef*>(out_buffer.data());
            ret = inflate(&strm, Z_NO_FLUSH);

            if (ret == Z_NEED_DICT || ret == Z_DATA_ERROR || ret == Z_MEM_ERROR) {
                inflateEnd(&strm);
                handle_zlib_error(ret, "inflate");
            }

            size_t bytes_written = CHUNK_SIZE - strm.avail_out;
            output_file.write(out_buffer.data(), bytes_written);
            total_out += bytes_written;

            if (output_file.bad()) {
                inflateEnd(&strm);
                throw std::runtime_error("Error writing to output file: " + output_filename);
            }
        } while (strm.avail_out == 0); // Loop if output buffer was full

    } while (ret != Z_STREAM_END); // Loop until decompression is finished

    inflateEnd(&strm); // Clean up zlib stream

    input_file.close();
    output_file.close();

    auto end_time = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double> elapsed = end_time - start_time;

    std::cout << "Decompression complete! "
              << "Input: " << total_in << " bytes, "
              << "Output: " << total_out << " bytes. "
              << "Time: " << std::fixed << std::setprecision(3) << elapsed.count() << "s\n";
}

int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Zlib Compression/Decompression Tool ---\n\n";

    if (argc != 4) {
        std::cerr << "Usage:\n";
        std::cerr << "  " << argv[0] << " -c <input_file> <output_file>  (Compress)\n";
        std::cerr << "  " << argv[0] << " -d <input_file> <output_file>  (Decompress)\n";
        return 1;
    }

    std::string mode = argv[1];
    std::string input_file = argv[2];
    std::string output_file = argv[3];

    try {
        if (mode == "-c") {
            compress_file(input_file, output_file);
        } else if (mode == "-d") {
            decompress_file(input_file, output_file);
        } else {
            std::cerr << "Invalid mode. Use -c for compress or -d for decompress.\n";
            return 1;
        }
    } catch (const std::runtime_error& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}