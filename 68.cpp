#include <iostream>  // For std::cout, std::cerr
#include <fstream>   // For std::ifstream
#include <string>    // For std::string, std::getline
#include <vector>    // For std::vector
#include <sstream>   // For std::stringstream
#include <iomanip>   // For std::fixed, std::setprecision
#include <numeric>   // For std::accumulate (though not used directly for column sum here)

const std::string CSV_FILENAME = "data.csv";

int main() {
    std::cout << "--- SiemensGPT CSV Column Averages Calculator ---\n\n";
    std::cout << "Reading numeric data from '" << CSV_FILENAME << "'...\n\n";

    std::ifstream input_file(CSV_FILENAME);

    // Check if the file was opened successfully
    if (!input_file.is_open()) {
        std::cerr << "Error: Could not open CSV file: " << CSV_FILENAME << std::endl;
        std::cerr << "Please ensure '" << CSV_FILENAME << "' exists in the same directory." << std::endl;
        return 1; // Indicate an error
    }

    std::vector<std::vector<double>> data; // To store the numeric data
    std::string line;
    int row_count = 0;
    int column_count = 0;

    // Read the CSV file line by line
    while (std::getline(input_file, line)) {
        std::stringstream ss(line);
        std::string cell;
        std::vector<double> row_data;
        int current_col_count = 0;

        // Parse each cell in the line, separated by commas
        while (std::getline(ss, cell, ',')) {
            try {
                row_data.push_back(std::stod(cell)); // Convert string to double
                current_col_count++;
            } catch (const std::invalid_argument& e) {
                std::cerr << "Warning: Invalid numeric data '" << cell << "' found in row " << row_count + 1 << ". Skipping." << std::endl;
                // Decide how to handle non-numeric data: skip, default to 0, or throw error.
                // For this example, we skip it for the current cell.
            } catch (const std::out_of_range& e) {
                std::cerr << "Warning: Numeric data '" << cell << "' out of range in row " << row_count + 1 << ". Skipping." << std::endl;
            }
        }

        if (!row_data.empty()) {
            // Ensure all rows have the same number of columns
            if (row_count == 0) {
                column_count = current_col_count;
            } else if (current_col_count != column_count) {
                std::cerr << "Warning: Row " << row_count + 1 << " has " << current_col_count
                          << " columns, expected " << column_count << ". Skipping this row." << std::endl;
                continue; // Skip rows with inconsistent column counts
            }
            data.push_back(row_data);
            row_count++;
        }
    }

    input_file.close(); // Close the file

    if (row_count == 0 || column_count == 0) {
        std::cout << "No valid numeric data found in the CSV file to process.\n";
        return 0;
    }

    std::cout << "Successfully read " << row_count << " rows and " << column_count << " columns.\n\n";
    std::cout << "Calculating column averages...\n";

    // Calculate averages for each column
    std::vector<double> column_sums(column_count, 0.0);
    for (const auto& row : data) {
        for (int j = 0; j < column_count; ++j) {
            column_sums[j] += row[j];
        }
    }

    std::cout << std::fixed << std::setprecision(2); // Format output to 2 decimal places

    for (int j = 0; j < column_count; ++j) {
        double average = column_sums[j] / row_count;
        std::cout << "Average for Column " << j + 1 << ": " << average << std::endl;
    }

    std::cout << "\n--- Calculation Complete ---\n";

    return 0;
}