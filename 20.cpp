#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <fstream>      // For file input/output (std::ifstream)
#include <vector>       // For std::vector
#include <string>       // For std::string
#include <sstream>      // For std::stringstream to parse CSV lines
#include <iomanip>      // For std::fixed, std::setprecision for formatting output
#include <algorithm>    // For std::sort
#include <numeric>      // For std::accumulate

// --- 1. Student Structure ---
// Represents a single student with their grades, calculated average, and rank.
struct Student {
    std::string name;
    std::vector<int> grades;
    double average_grade;
    int rank;

    // Constructor to initialize a student with a name
    Student(std::string n) : name(std::move(n)), average_grade(0.0), rank(0) {}

    // Method to calculate the student's average grade
    void calculateAverage() {
        if (grades.empty()) {
            average_grade = 0.0;
            return;
        }
        // Use std::accumulate to sum all grades
        double sum = std::accumulate(grades.begin(), grades.end(), 0.0);
        average_grade = sum / grades.size();
    }
};

// --- Main Program ---
int main() {
    std::cout << "--- Student Grade Analysis and Ranking ---\n\n";

    const std::string FILENAME = "grades.csv"; // Name of the CSV file
    std::vector<Student> students;             // STL vector to store all student records

    // --- 2. Read CSV Data ---
    std::ifstream file(FILENAME); // Open the CSV file

    // Check if the file was opened successfully
    if (!file.is_open()) {
        std::cerr << "Error: Could not open the file '" << FILENAME << "'. "
                  << "Please ensure it exists in the same directory as the executable.\n";
        return 1; // Indicate an error
    }

    std::string line;
    int line_num = 0;
    while (std::getline(file, line)) { // Read the file line by line
        line_num++;
        std::stringstream ss(line); // Use stringstream to parse the line
        std::string segment;

        // Get student name (first segment before the first comma)
        if (!std::getline(ss, segment, ',')) {
            std::cerr << "Warning: Skipping malformed line " << line_num << " (no name found).\n";
            continue;
        }
        Student current_student(segment); // Create a new Student object

        // Get grades (remaining segments)
        while (std::getline(ss, segment, ',')) {
            try {
                current_student.grades.push_back(std::stoi(segment)); // Convert string to int
            } catch (const std::invalid_argument& e) {
                std::cerr << "Warning: Invalid grade '" << segment << "' for " << current_student.name
                          << " on line " << line_num << ". Skipping this grade.\n";
            } catch (const std::out_of_range& e) {
                std::cerr << "Warning: Grade '" << segment << "' out of range for " << current_student.name
                          << " on line " << line_num << ". Skipping this grade.\n";
            }
        }

        // --- 3. Calculate Average ---
        current_student.calculateAverage();
        students.push_back(current_student); // Add the student to our vector
    }
    file.close(); // Close the file

    if (students.empty()) {
        std::cout << "No student data found in '" << FILENAME << "'. Exiting.\n";
        return 0;
    }

    // --- 4. Calculate Ranks ---
    // Sort students by average grade in descending order
    std::sort(students.begin(), students.end(), [](const Student& a, const Student& b) {
        return a.average_grade > b.average_grade; // Sort from highest average to lowest
    });

    // Assign ranks, handling ties
    if (!students.empty()) {
        students[0].rank = 1; // The top student is rank 1
        for (size_t i = 1; i < students.size(); ++i) {
            // If current student's average is same as previous, they share the same rank
            if (students[i].average_grade == students[i-1].average_grade) {
                students[i].rank = students[i-1].rank;
            } else {
                students[i].rank = static_cast<int>(i + 1); // Otherwise, rank is their position + 1
            }
        }
    }

    // --- 5. Output Results ---
    std::cout << "\n--- Student Grade Report ---\n";
    std::cout << std::setw(5) << "Rank"
              << std::setw(20) << "Name"
              << std::setw(15) << "Avg. Grade"
              << "\n";
    std::cout << std::string(40, '-') << "\n"; // Separator line

    for (const auto& student : students) {
        std::cout << std::setw(5) << student.rank
                  << std::setw(20) << student.name
                  << std::setw(15) << std::fixed << std::setprecision(2) << student.average_grade
                  << "\n";
    }
    std::cout << std::string(40, '-') << "\n";
    std::cout << "\n--- End of Report ---\n";

    return 0;
}