#include <iostream> // For standard input/output (std::cout, std::cerr)
#include <string>   // For std::string
#include <vector>   // For demonstration purposes (optional, could use raw array)
#include <cmath>    // For std::round (though static_cast + 0.5 works for positive numbers)

// --- STB_IMAGE Library Includes ---
// To use stb_image, you need to define STB_IMAGE_IMPLEMENTATION in *one* .cpp file
// before including it. This tells the preprocessor to include the actual function
// definitions, not just the declarations.
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

// To use stb_image_write, you need to define STB_IMAGE_WRITE_IMPLEMENTATION in *one* .cpp file
// before including it.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
// ----------------------------------

/**
 * @brief Loads an image file, converts it to grayscale, and returns the pixel data.
 *
 * This function uses the stb_image library to load an image. It then converts
 * the RGB/RGBA pixel data to a single-channel grayscale format using a
 * luminance formula. The resulting grayscale pixels are stored in a newly
 * allocated dynamic array.
 *
 * @param imagePath The file path to the image to be loaded.
 * @param width Reference to an integer that will store the image width.
 * @param height Reference to an integer that will store the image height.
 * @return A pointer to a dynamically allocated array of unsigned char,
 *         where each element represents a grayscale pixel (0-255).
 *         Returns nullptr if the image cannot be loaded or processed.
 *         The caller is responsible for deallocating this array using `delete[]`.
 */
unsigned char* loadImageAndConvertToGrayscale(const std::string& imagePath, int& width, int& height) {
    int original_channels; // To store the number of channels in the original image

    // Load the image data. We request 3 channels (RGB) for consistent processing.
    // - If the original image is grayscale (1 channel), stb_image will convert it to RGB (R=G=B).
    // - If the original image is RGBA (4 channels), stb_image will discard the alpha channel.
    // This simplifies the grayscale conversion loop.
    unsigned char* img_data = stbi_load(imagePath.c_str(), &width, &height, &original_channels, 3);

    if (!img_data) {
        std::cerr << "Error: Could not load image from " << imagePath << ".\n";
        std::cerr << "stb_image error: " << stbi_failure_reason() << "\n";
        width = 0;
        height = 0;
        return nullptr;
    }

    if (width <= 0 || height <= 0) {
        std::cerr << "Error: Invalid image dimensions (width: " << width << ", height: " << height << ").\n";
        stbi_image_free(img_data);
        width = 0;
        height = 0;
        return nullptr;
    }

    // Dynamically allocate memory for the grayscale pixels.
    // Grayscale images have 1 channel, so total size is width * height.
    unsigned char* grayscale_pixels = new (std::nothrow) unsigned char[width * height];
    if (!grayscale_pixels) {
        std::cerr << "Error: Failed to allocate memory for grayscale pixels.\n";
        stbi_image_free(img_data);
        width = 0;
        height = 0;
        return nullptr;
    }

    // Convert RGB data to grayscale
    // The img_data now has 3 channels per pixel (R, G, B)
    for (int i = 0; i < width * height; ++i) {
        // Calculate indices for R, G, B components of the current pixel
        int r_idx = i * 3;
        int g_idx = i * 3 + 1;
        int b_idx = i * 3 + 2;

        unsigned char r = img_data[r_idx];
        unsigned char g = img_data[g_idx];
        unsigned char b = img_data[b_idx];

        // Apply luminance formula for grayscale conversion
        // Add 0.5 before casting to round to the nearest integer
        grayscale_pixels[i] = static_cast<unsigned char>(0.2989 * r + 0.5870 * g + 0.1140 * b + 0.5);
    }

    // Free the original image data loaded by stb_image
    stbi_image_free(img_data);

    return grayscale_pixels;
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- Grayscale Image Conversion Demonstration ---\n\n";

    // IMPORTANT: Place a sample image file (e.g., "input.png" or "input.jpg")
    // in the same directory as your compiled executable.
    const std::string inputImagePath = "input.png"; // Or "input.jpg", "input.bmp", etc.
    const std::string outputImagePath = "output_grayscale.png";

    int imgWidth = 0;
    int imgHeight = 0;

    std::cout << "Attempting to load and convert: " << inputImagePath << "\n";

    // Call the function to load and convert the image
    unsigned char* grayscalePixels = loadImageAndConvertToGrayscale(inputImagePath, imgWidth, imgHeight);

    if (grayscalePixels) {
        std::cout << "Image loaded and converted successfully!\n";
        std::cout << "Dimensions: " << imgWidth << "x" << imgHeight << " pixels.\n";
        std::cout << "Total grayscale pixels: " << imgWidth * imgHeight << "\n";

        // Optional: Save the grayscale image to a new file for verification
        // The last parameter 'imgWidth' is the stride (bytes per row).
        int result = stbi_write_png(outputImagePath.c_str(), imgWidth, imgHeight, 1, grayscalePixels, imgWidth);
        if (result) {
            std::cout << "Grayscale image saved to: " << outputImagePath << "\n";
        } else {
            std::cerr << "Error: Could not save grayscale image to " << outputImagePath << ".\n";
        }

        // --- Example: Accessing a pixel value ---
        if (imgWidth > 10 && imgHeight > 10) {
            // Access pixel at (10, 10) - 0-indexed
            unsigned char pixel_value = grayscalePixels[10 * imgWidth + 10];
            std::cout << "Grayscale value of pixel at (10, 10): " << static_cast<int>(pixel_value) << "\n";
        }

        // Remember to deallocate the dynamically allocated memory
        delete[] grayscalePixels;
        grayscalePixels = nullptr;
        std::cout << "\nMemory for grayscale pixels deallocated.\n";

    } else {
        std::cout << "Failed to load or convert image.\n";
    }

    std::cout << "\n--- End of Demonstration ---\n";
    return 0;
}