#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <thread>
#include <atomic>
#include <future> // For std::async and std::future
#include <stdexcept>
#include <algorithm> // For std::min
#include <chrono>    // For std::chrono::duration_cast
#include <iomanip>   // For std::fixed, std::setprecision
#include <filesystem> // C++17 for path operations

// libcurl headers
#include <curl/curl.h>

// --- Helper Functions and Callbacks for libcurl ---

// Callback function for libcurl to write received data to a file stream
size_t write_data_callback(void* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t written = 0;
    try {
        std::pair<std::ofstream*, std::atomic<long long>*>* data =
            static_cast<std::pair<std::ofstream*, std::atomic<long long>*>*>(userdata);

        std::ofstream* file_stream = data->first;
        std::atomic<long long>* total_bytes_downloaded = data->second;

        written = file_stream->write(static_cast<char*>(ptr), size * nmemb).gcount();
        if (written > 0) {
            total_bytes_downloaded->fetch_add(written, std::memory_order_relaxed);
        }
    } catch (const std::exception& e) {
        std::cerr << "Error in write_data_callback: " << e.what() << "\n";
        return 0; // Indicate error to curl
    }
    return written;
}

// --- MultiThreadedDownloader Class ---

class MultiThreadedDownloader {
public:
    /**
     * @brief Constructs a MultiThreadedDownloader.
     * @param url The URL of the file to download.
     * @param output_filename The name of the file to save the download to.
     * @param num_threads The number of concurrent threads to use for downloading.
     */
    MultiThreadedDownloader(const std::string& url, const std::string& output_filename, int num_threads)
        : url_(url), output_filename_(output_filename), num_threads_(num_threads),
          file_size_(0), total_bytes_downloaded_(0) {
        if (num_threads_ <= 0) {
            throw std::invalid_argument("Number of threads must be positive.");
        }
        // Initialize libcurl globally once
        CURLcode res = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (res != CURLE_OK) {
            throw std::runtime_error("Failed to initialize libcurl: " + std::string(curl_easy_strerror(res)));
        }
    }

    /**
     * @brief Destructor. Cleans up libcurl global resources.
     */
    ~MultiThreadedDownloader() {
        curl_global_cleanup();
    }

    /**
     * @brief Initiates the multi-threaded download.
     * @return True if the download was successful, false otherwise.
     */
    bool download() {
        std::cout << "Starting download of: " << url_ << "\n";
        std::cout << "Saving to: " << output_filename_ << "\n";

        try {
            // 1. Get file size using a HEAD request
            file_size_ = getFileSize();
            if (file_size_ <= 0) {
                std::cerr << "Error: Could not determine file size or file is empty.\n";
                return false;
            }
            std::cout << "File size: " << file_size_ << " bytes\n";

            // 2. Prepare output file (create/truncate)
            // Open in binary, read/write mode. This creates the file or truncates it.
            // We don't need to keep this stream open in the main thread; each worker opens its own.
            std::ofstream output_file(output_filename_, std::ios::binary | std::ios::out | std::ios::trunc);
            if (!output_file.is_open()) {
                throw std::runtime_error("Failed to open output file for writing: " + output_filename_);
            }
            output_file.close(); // Close it, workers will open their own streams

            // 3. Calculate chunk ranges and launch threads
            std::vector<std::future<bool>> futures;
            long long bytes_per_thread = file_size_ / num_threads_;
            int actual_threads = 0;

            auto start_time = std::chrono::high_resolution_clock::now();

            for (int i = 0; i < num_threads_; ++i) {
                long long start_byte = i * bytes_per_thread;
                long long end_byte = (i == num_threads_ - 1) ? file_size_ - 1 : (start_byte + bytes_per_thread - 1);

                if (start_byte > file_size_ - 1) { // No more data to download
                    break;
                }
                if (end_byte >= file_size_) { // Last chunk might be larger
                    end_byte = file_size_ - 1;
                }

                // Launch download_chunk in a separate thread using std::async
                futures.push_back(std::async(std::launch::async, &MultiThreadedDownloader::downloadChunk, this, i, start_byte, end_byte));
                actual_threads++;
            }

            if (actual_threads == 0 && file_size_ > 0) { // Handle very small files
                 futures.push_back(std::async(std::launch::async, &MultiThreadedDownloader::downloadChunk, this, 0, 0, file_size_ - 1));
                 actual_threads = 1;
            } else if (actual_threads == 0 && file_size_ == 0) { // Empty file
                std::cout << "File is empty, nothing to download.\n";
                return true;
            }

            std::cout << "Launched " << actual_threads << " download threads.\n";

            // 4. Monitor progress and wait for threads to complete
            bool all_successful = true;
            while (total_bytes_downloaded_.load() < file_size_ &&
                   std::any_of(futures.begin(), futures.end(), [](const std::future<bool>& f){ return f.wait_for(std::chrono::seconds(0)) == std::future_status::timeout; })) {
                printProgress();
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
            printProgress(); // Final progress update

            for (auto& f : futures) {
                if (!f.get()) { // Blocks until thread completes and gets its result
                    all_successful = false;
                }
            }

            auto end_time = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double> elapsed_seconds = end_time - start_time;

            if (all_successful) {
                std::cout << "\nDownload completed successfully in "
                          << std::fixed << std::setprecision(2) << elapsed_seconds.count()
                          << " seconds.\n";
            } else {
                std::cerr << "\nDownload failed for one or more chunks.\n";
            }
            return all_successful;

        } catch (const std::exception& e) {
            std::cerr << "Download error: " << e.what() << "\n";
            return false;
        }
    }

private:
    std::string url_;
    std::string output_filename_;
    int num_threads_;
    long long file_size_;
    std::atomic<long long> total_bytes_downloaded_;

    /**
     * @brief Performs an HTTP HEAD request to get the Content-Length of the file.
     * @return The file size in bytes, or -1 if unable to determine.
     */
    long long getFileSize() {
        CURL* curl = curl_easy_init();
        if (!curl) {
            throw std::runtime_error("Failed to initialize CURL easy handle for HEAD request.");
        }

        curl_easy_setopt(curl, CURLOPT_URL, url_.c_str());
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L); // HEAD request
        curl_easy_setopt(curl, CURLOPT_HEADER, 1L); // Get headers
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // Follow redirects
        curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L); // Fail on HTTP 4xx/5xx

        CURLcode res = curl_easy_perform(curl);
        long long size = -1;

        if (res == CURLE_OK) {
            double content_length;
            curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &content_length);
            size = static_cast<long long>(content_length);
        } else {
            std::cerr << "CURL HEAD request failed: " << curl_easy_strerror(res) << "\n";
        }
        curl_easy_cleanup(curl);
        return size;
    }

    /**
     * @brief Downloads a specific byte range of the file.
     *        This function is executed by a separate thread.
     * @param thread_id A unique ID for the thread.
     * @param start_byte The starting byte offset for this chunk.
     * @param end_byte The ending byte offset for this chunk.
     * @return True if the chunk download was successful, false otherwise.
     */
    bool downloadChunk(int thread_id, long long start_byte, long long end_byte) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            std::cerr << "Thread " << thread_id << ": Failed to initialize CURL easy handle.\n";
            return false;
        }

        std::string range_header = std::to_string(start_byte) + "-" + std::to_string(end_byte);
        std::cout << "Thread " << thread_id << ": Downloading range " << range_header << "\n";

        // Open output file for this thread, at the correct offset
        // std::ios::in | std::ios::out allows seeking and writing to an existing file
        std::ofstream output_stream(output_filename_, std::ios::binary | std::ios::in | std::ios::out);
        if (!output_stream.is_open()) {
            std::cerr << "Thread " << thread_id << ": Failed to open output file for writing chunk.\n";
            curl_easy_cleanup(curl);
            return false;
        }
        output_stream.seekp(start_byte); // Seek to the correct position for this chunk

        // Pair of stream and atomic counter for the write callback
        std::pair<std::ofstream*, std::atomic<long long>*> callback_data = {&output_stream, &total_bytes_downloaded_};

        curl_easy_setopt(curl, CURLOPT_URL, url_.c_str());
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_data_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &callback_data);
        curl_easy_setopt(curl, CURLOPT_RANGE, range_header.c_str());
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // Follow redirects
        curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L); // Fail on HTTP 4xx/5xx

        CURLcode res = curl_easy_perform(curl);
        long http_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

        output_stream.close(); // Close the stream for this thread

        if (res != CURLE_OK || (http_code >= 400 && http_code < 600)) {
            std::cerr << "Thread " << thread_id << ": Download failed. CURL error: "
                      << curl_easy_strerror(res) << ", HTTP code: " << http_code << "\n";
            curl_easy_cleanup(curl);
            return false;
        }

        std::cout << "Thread " << thread_id << ": Chunk " << range_header << " downloaded successfully.\n";
        curl_easy_cleanup(curl);
        return true;
    }

    /**
     * @brief Prints the current download progress to the console.
     */
    void printProgress() const {
        if (file_size_ == 0) return;
        long long downloaded = total_bytes_downloaded_.load();
        double progress = static_cast<double>(downloaded) / file_size_ * 100.0;
        std::cout << "\rProgress: " << std::fixed << std::setprecision(2) << progress
                  << "% (" << downloaded << " / " << file_size_ << " bytes)   ";
        std::flush(std::cout);
    }
};

// --- Main function for demonstration ---
int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Multi-threaded Downloader ---\n\n";

    if (argc != 4) {
        std::cerr << "Usage: " << argv[0] << " <URL> <output_filename> <num_threads>\n";
        std::cerr << "Example: " << argv[0] << " https://speed.hetzner.de/100MB.bin test_file.bin 4\n";
        std::cerr << "         (Use a URL that supports HTTP Range requests, like a static file server)\n";
        return 1;
    }

    std::string url = argv[1];
    std::string output_filename = argv[2];
    int num_threads = std::stoi(argv[3]);

    try {
        MultiThreadedDownloader downloader(url, output_filename, num_threads);
        bool success = downloader.download();

        if (success) {
            std::cout << "Download finished successfully!\n";
        } else {
            std::cerr << "Download failed.\n";
        }

        // Optional: Clean up the downloaded file for repeated runs of the demo
        if (std::filesystem::exists(output_filename)) {
            // std::filesystem::remove(output_filename);
            // std::cout << "Cleaned up downloaded file: " << output_filename << "\n";
        }

    } catch (const std::exception& e) {
        std::cerr << "Application error: " << e.what() << "\n";
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}