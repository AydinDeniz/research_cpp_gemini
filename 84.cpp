#include <iostream>
#include <string>
#include <vector>
#include <algorithm> // For std::clamp
#include <fstream>   // For file existence check
#include <optional>  // For std::optional
#include <sstream>   // For parsing filter commands
#include <stdexcept> // For std::out_of_range

// Define STB_IMAGE_IMPLEMENTATION and STB_IMAGE_WRITE_IMPLEMENTATION
// in one .cpp file to include the library implementations.
// These must be defined *before* including the headers.
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

// --- Image Class ---
class Image {
public:
    int width, height, channels;
    std::vector<unsigned char> data; // Pixel data (e.g., R, G, B, R, G, B, ...)

    Image(int w, int h, int c) : width(w), height(h), channels(c), data(w * h * c) {}
    Image(int w, int h, int c, const std::vector<unsigned char>& d) : width(w), height(h), channels(c), data(d) {}
    Image(const Image& other) = default; // Copy constructor
    Image& operator=(const Image& other) = default; // Copy assignment

    // Get a reference to a pixel component (R, G, B, A)
    // x: column, y: row, c: channel (0=R, 1=G, 2=B, 3=A)
    unsigned char& get_pixel(int x, int y, int c) {
        // Basic bounds check. For performance-critical loops, this might be optimized
        // by handling boundary conditions at the loop level.
        if (x < 0 || x >= width || y < 0 || y >= height || c < 0 || c >= channels) {
            throw std::out_of_range("Pixel access out of bounds.");
        }
        return data[(y * width + x) * channels + c];
    }
    const unsigned char& get_pixel(int x, int y, int c) const {
        if (x < 0 || x >= width || y < 0 || y >= height || c < 0 || c >= channels) {
            throw std::out_of_range("Pixel access out of bounds.");
        }
        return data[(y * width + x) * channels + c];
    }
};

// --- ImageProcessor Class ---
class ImageProcessor {
public:
    /**
     * @brief Loads an image from the specified file path.
     * @param filepath The path to the image file.
     * @return An std::optional<Image> containing the loaded image if successful, std::nullopt otherwise.
     */
    std::optional<Image> load_image(const std::string& filepath) {
        int w, h, c;
        // stbi_load returns a pointer to the image data, or NULL on failure.
        // The last parameter '0' means "let stb_image determine the number of channels".
        unsigned char* img_data = stbi_load(filepath.c_str(), &w, &h, &c, 0); 
        if (!img_data) {
            std::cerr << "Error: Could not load image from " << filepath << ". " << stbi_failure_reason() << std::endl;
            return std::nullopt;
        }
        std::cout << "Loaded image: " << filepath << " (" << w << "x" << h << ", " << c << " channels)\n";
        
        // Copy the raw C-array data into a C++ std::vector
        std::vector<unsigned char> data_vec(img_data, img_data + (static_cast<size_t>(w) * h * c));
        stbi_image_free(img_data); // Free the memory allocated by stb_image_load to prevent leaks

        return Image(w, h, c, data_vec);
    }

    /**
     * @brief Saves an image to the specified file path.
     *        Currently supports PNG format.
     * @param filepath The path to save the image to (e.g., "output.png").
     * @param img The Image object to save.
     * @return True if saved successfully, false otherwise.
     */
    bool save_image(const std::string& filepath, const Image& img) {
        // For simplicity, we'll use stbi_write_png. 
        // For more robust handling, one would check the filepath extension (e.g., .jpg, .bmp) 
        // and call the appropriate stbi_write_* function.
        // The last parameter (stride_in_bytes) is 0 for contiguous data, which is our case.
        int result = stbi_write_png(filepath.c_str(), img.width, img.height, img.channels, img.data.data(), 0);
        if (result == 0) {
            std::cerr << "Error: Could not save image to " << filepath << std::endl;
            return false;
        }
        std::cout << "Saved image to: " << filepath << std::endl;
        return true;
    }

    /**
     * @brief Applies a grayscale filter to the image.
     *        Converts each pixel to its luminance value.
     * @param img The image to process.
     */
    void apply_grayscale(Image& img) {
        if (img.channels < 3) {
            std::cerr << "Warning: Grayscale filter typically operates on RGB channels. Image has " << img.channels << " channels. Skipping.\n";
            return;
        }
        std::cout << "Applying Grayscale filter...\n";
        for (int y = 0; y < img.height; ++y) {
            for (int x = 0; x < img.width; ++x) {
                // Calculate luminance using a common formula for perceived brightness
                unsigned char r = img.get_pixel(x, y, 0);
                unsigned char g = img.get_pixel(x, y, 1);
                unsigned char b = img.get_pixel(x, y, 2);
                unsigned char gray = static_cast<unsigned char>(0.299 * r + 0.587 * g + 0.114 * b);

                img.get_pixel(x, y, 0) = gray; // Set Red channel to gray
                img.get_pixel(x, y, 1) = gray; // Set Green channel to gray
                img.get_pixel(x, y, 2) = gray; // Set Blue channel to gray
                // Alpha channel (if present) is left unchanged
            }
        }
    }

    /**
     * @brief Applies a box blur filter to the image.
     * @param img The image to process.
     * @param kernel_size The size of the blur kernel (e.g., 3 for 3x3, 5 for 5x5). Must be an odd positive integer.
     */
    void apply_blur(Image& img, int kernel_size) {
        if (kernel_size % 2 == 0 || kernel_size < 1) {
            std::cerr << "Error: Blur kernel size must be an odd positive integer. Skipping blur.\n";
            return;
        }
        if (img.channels < 3) {
            std::cerr << "Note: Blur filter works on all channels. Image has " << img.channels << " channels.\n";
        }
        std::cout << "Applying Blur filter with kernel size " << kernel_size << "...\n";

        // Create a temporary image to store the blurred result.
        // This is crucial because blur calculations depend on original pixel values.
        Image output_image(img.width, img.height, img.channels);
        int kernel_half = kernel_size / 2; // e.g., for 3x3, half is 1 (neighbors from -1 to +1)

        for (int y = 0; y < img.height; ++y) {
            for (int x = 0; x < img.width; ++x) {
                for (int c = 0; c < img.channels; ++c) {
                    long long sum = 0;
                    int count = 0;

                    // Iterate over the kernel window
                    for (int ky = -kernel_half; ky <= kernel_half; ++ky) {
                        for (int kx = -kernel_half; kx <= kernel_half; ++kx) {
                            int nx = x + kx; // Neighbor x-coordinate
                            int ny = y + ky; // Neighbor y-coordinate

                            // Handle boundary conditions: clamp neighbor coordinates to stay within image bounds
                            nx = std::clamp(nx, 0, img.width - 1);
                            ny = std::clamp(ny, 0, img.height - 1);

                            sum += img.get_pixel(nx, ny, c);
                            count++;
                        }
                    }
                    // Calculate average and assign to the output image
                    output_image.get_pixel(x, y, c) = static_cast<unsigned char>(sum / count);
                }
            }
        }
        img.data = output_image.data; // Replace original image data with the blurred data
    }

    /**
     * @brief Applies a sharpening filter to the image using a 3x3 convolution kernel.
     *        The kernel used is: [[0, -1, 0], [-1, 5, -1], [0, -1, 0]]
     * @param img The image to process.
     */
    void apply_sharpen(Image& img) {
        if (img.channels < 3) {
            std::cerr << "Note: Sharpen filter works on all channels. Image has " << img.channels << " channels.\n";
        }
        std::cout << "Applying Sharpen filter...\n";

        // Create a temporary image for the sharpened result
        Image output_image(img.width, img.height, img.channels);
        
        // Define the 3x3 sharpening kernel
        const int kernel[3][3] = {
            {0, -1, 0},
            {-1, 5, -1},
            {0, -1, 0}
        };
        // The sum of kernel elements is 1 (0 - 1 - 1 + 5 - 1 - 1 + 0 = 1).
        // If the sum were not 1, we would divide by the sum to maintain overall brightness.
        const int kernel_sum = 1; 

        for (int y = 0; y < img.height; ++y) {
            for (int x = 0; x < img.width; ++x) {
                for (int c = 0; c < img.channels; ++c) {
                    long long sum = 0;
                    // Iterate over the 3x3 kernel window
                    for (int ky = -1; ky <= 1; ++ky) {
                        for (int kx = -1; kx <= 1; ++kx) {
                            int nx = x + kx; // Neighbor x-coordinate
                            int ny = y + ky; // Neighbor y-coordinate

                            // Handle boundary conditions: clamp neighbor coordinates
                            nx = std::clamp(nx, 0, img.width - 1);
                            ny = std::clamp(ny, 0, img.height - 1);

                            // Apply kernel weight to neighbor pixel value
                            sum += img.get_pixel(nx, ny, c) * kernel[ky + 1][kx + 1];
                        }
                    }
                    // Clamp the final result to the valid 0-255 range
                    output_image.get_pixel(x, y, c) = static_cast<unsigned char>(std::clamp(sum / kernel_sum, 0LL, 255LL));
                }
            }
        }
        img.data = output_image.data; // Replace original image data with the sharpened data
    }
};

// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Image Processor ---\n\n";

    ImageProcessor processor;
    std::string input_filepath, output_filepath, filters_str;
    int blur_kernel_size = 3; // Default blur kernel size

    // Get input file path from user
    std::cout << "Enter input image file path (e.g., input.png or input.jpg): ";
    std::getline(std::cin, input_filepath);

    // Basic check if input file exists
    std::ifstream test_file(input_filepath);
    if (!test_file.is_open()) {
        std::cerr << "Error: Input file '" << input_filepath << "' does not exist or cannot be opened.\n";
        return 1;
    }
    test_file.close();

    // Get output file path from user
    std::cout << "Enter output image file path (e.g., output.png): ";
    std::getline(std::cin, output_filepath);

    // Get filters to apply from user
    std::cout << "Enter filters to apply (e.g., 'grayscale blur sharpen'). Available: grayscale, blur, sharpen.\n"
              << "For blur, you can specify kernel size like 'blur:5'. Default is 3.\n"
              << "Filters are applied in the order you list them.\n"
              << "Your choice: ";
    std::getline(std::cin, filters_str);

    // Load the image
    std::optional<Image> img_opt = processor.load_image(input_filepath);
    if (!img_opt) {
        return 1; // Error already reported by load_image
    }
    Image original_image = *img_opt; // Extract the loaded Image object

    // Parse the filter string and apply filters sequentially
    std::stringstream ss(filters_str);
    std::string filter_name;
    while (ss >> filter_name) {
        if (filter_name == "grayscale") {
            processor.apply_grayscale(original_image);
        } else if (filter_name.rfind("blur", 0) == 0) { // Checks if string starts with "blur"
            int current_kernel_size = blur_kernel_size; // Start with default
            size_t colon_pos = filter_name.find(':');
            if (colon_pos != std::string::npos) { // If a kernel size is specified (e.g., "blur:5")
                try {
                    current_kernel_size = std::stoi(filter_name.substr(colon_pos + 1));
                } catch (const std::exception& e) {
                    std::cerr << "Warning: Invalid blur kernel size specified '" << filter_name.substr(colon_pos + 1)
                              << "'. Using default " << blur_kernel_size << ". Error: " << e.what() << std::endl;
                }
            }
            processor.apply_blur(original_image, current_kernel_size);
        } else if (filter_name == "sharpen") {
            processor.apply_sharpen(original_image);
        } else {
            std::cerr << "Warning: Unknown filter '" << filter_name << "'. Skipping.\n";
        }
    }

    // Save the final processed image
    if (!processor.save_image(output_filepath, original_image)) {
        return 1; // Error already reported by save_image
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}