#include <iostream> // For standard input/output (std::cout)
#include <vector>   // For std::vector
#include <string>   // For std::string (though not directly used in logic, good practice)
#include <utility>  // For std::pair

// Helper function to print a single path
void printPath(const std::vector<std::pair<int, int>>& path) {
    for (size_t i = 0; i < path.size(); ++i) {
        std::cout << "(" << path[i].first << "," << path[i].second << ")";
        if (i < path.size() - 1) {
            std::cout << " -> ";
        }
    }
    std::cout << "\n";
}

/**
 * @brief Recursive helper function to find all unique paths from top-left to bottom-right.
 *
 * This function uses backtracking to explore all possible paths by moving only down or right.
 *
 * @param rows The number of rows in the matrix.
 * @param cols The number of columns in the matrix.
 * @param current_row The current row index.
 * @param current_col The current column index.
 * @param current_path A vector storing the cells in the current path being explored.
 * @param all_paths A vector of vectors to store all unique paths found.
 */
void findAllPaths(int rows, int cols, int current_row, int current_col,
                  std::vector<std::pair<int, int>>& current_path,
                  std::vector<std::vector<std::pair<int, int>>>& all_paths) {

    // Base Case 1: Out of bounds
    // If the current position is outside the matrix, this path is invalid.
    if (current_row >= rows || current_col >= cols) {
        return;
    }

    // Add the current cell to the path being explored
    current_path.push_back({current_row, current_col});

    // Base Case 2: Reached the destination (bottom-right corner)
    // If we are at the target cell, we've found a complete unique path.
    if (current_row == rows - 1 && current_col == cols - 1) {
        all_paths.push_back(current_path); // Store the found path
        current_path.pop_back();           // Backtrack: Remove the current cell for other paths
        return;
    }

    // Recursive Step: Explore possible moves (down and right)

    // Try moving Down
    findAllPaths(rows, cols, current_row + 1, current_col, current_path, all_paths);

    // Try moving Right
    findAllPaths(rows, cols, current_row, current_col + 1, current_path, all_paths);

    // Backtrack: Remove the current cell from the path
    // This is crucial. After exploring all paths from (current_row, current_col),
    // we remove it from the current_path so that other recursive calls
    // (e.g., from a different parent cell) can use current_path for their own branches.
    current_path.pop_back();
}

/**
 * @brief Finds all unique paths from the top-left (0,0) to the bottom-right (rows-1, cols-1)
 *        corner of a matrix, moving only down or right.
 *
 * @param rows The number of rows in the matrix.
 * @param cols The number of columns in the matrix.
 * @return A vector of vectors, where each inner vector represents a unique path
 *         as a sequence of (row, col) pairs. Returns an empty vector if dimensions are invalid.
 */
std::vector<std::vector<std::pair<int, int>>> findUniquePaths(int rows, int cols) {
    std::vector<std::vector<std::pair<int, int>>> all_paths;

    // Basic validation for matrix dimensions
    if (rows <= 0 || cols <= 0) {
        std::cout << "Error: Matrix dimensions must be positive.\n";
        return all_paths; // Return empty if invalid dimensions
    }

    std::vector<std::pair<int, int>> current_path; // Path being built during recursion
    // Start the recursive search from the top-left corner (0,0)
    findAllPaths(rows, cols, 0, 0, current_path, all_paths);
    return all_paths;
}

// --- Main Function for Demonstration ---
int main() {
    std::cout << "--- Finding All Unique Paths in a Matrix (Down/Right Only) ---\n\n";

    // Example 1: 2x2 matrix
    int rows1 = 2;
    int cols1 = 2;
    std::cout << "Matrix: " << rows1 << "x" << cols1 << "\n";
    std::vector<std::vector<std::pair<int, int>>> paths1 = findUniquePaths(rows1, cols1);
    std::cout << "Total unique paths: " << paths1.size() << "\n";
    for (size_t i = 0; i < paths1.size(); ++i) {
        std::cout << "Path " << i + 1 << ": ";
        printPath(paths1[i]);
    }
    std::cout << "\n----------------------------------------\n\n";

    // Example 2: 3x3 matrix
    int rows2 = 3;
    int cols2 = 3;
    std::cout << "Matrix: " << rows2 << "x" << cols2 << "\n";
    std::vector<std::vector<std::pair<int, int>>> paths2 = findUniquePaths(rows2, cols2);
    std::cout << "Total unique paths: " << paths2.size() << "\n";
    for (size_t i = 0; i < paths2.size(); ++i) {
        std::cout << "Path " << i + 1 << ": ";
        printPath(paths2[i]);
    }
    std::cout << "\n----------------------------------------\n\n";

    // Example 3: 1x1 matrix (start is also end)
    int rows3 = 1;
    int cols3 = 1;
    std::cout << "Matrix: " << rows3 << "x" << cols3 << "\n";
    std::vector<std::vector<std::pair<int, int>>> paths3 = findUniquePaths(rows3, cols3);
    std::cout << "Total unique paths: " << paths3.size() << "\n";
    for (size_t i = 0; i < paths3.size(); ++i) {
        std::cout << "Path " << i + 1 << ": ";
        printPath(paths3[i]);
    }
    std::cout << "\n----------------------------------------\n\n";

    // Example 4: 1x3 matrix
    int rows4 = 1;
    int cols4 = 3;
    std::cout << "Matrix: " << rows4 << "x" << cols4 << "\n";
    std::vector<std::vector<std::pair<int, int>>> paths4 = findUniquePaths(rows4, cols4);
    std::cout << "Total unique paths: " << paths4.size() << "\n";
    for (size_t i = 0; i < paths4.size(); ++i) {
        std::cout << "Path " << i + 1 << ": ";
        printPath(paths4[i]);
    }
    std::cout << "\n----------------------------------------\n\n";

    // Example 5: 3x1 matrix
    int rows5 = 3;
    int cols5 = 1;
    std::cout << "Matrix: " << rows5 << "x" << cols5 << "\n";
    std::vector<std::vector<std::pair<int, int>>> paths5 = findUniquePaths(rows5, cols5);
    std::cout << "Total unique paths: " << paths5.size() << "\n";
    for (size_t i = 0; i < paths5.size(); ++i) {
        std::cout << "Path " << i + 1 << ": ";
        printPath(paths5[i]);
    }
    std::cout << "\n----------------------------------------\n\n";

    // Example 6: Invalid dimensions
    int rows6 = 0;
    int cols6 = 5;
    std::cout << "Matrix: " << rows6 << "x" << cols6 << "\n";
    std::vector<std::vector<std::pair<int, int>>> paths6 = findUniquePaths(rows6, cols6);
    std::cout << "Total unique paths: " << paths6.size() << "\n";
    if (paths6.empty()) {
        std::cout << "As expected, no paths found for invalid dimensions.\n";
    }
    std::cout << "\n----------------------------------------\n\n";

    std::cout << "--- End of Demonstration ---\n";

    return 0;
}