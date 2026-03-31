#include <iostream>
#include <vector>
#include <stdexcept> // For std::invalid_argument, std::out_of_range
#include <iomanip>   // For std::setw

/**
 * @brief A templated Matrix class supporting basic operations with operator overloading.
 * @tparam T The data type of the matrix elements (e.g., int, double, float).
 */
template<typename T>
class Matrix {
private:
    size_t rows_;
    size_t cols_;
    std::vector<T> data_; // Stored in row-major order

public:
    // --- Constructors ---

    /**
     * @brief Constructs a matrix with specified dimensions, initialized to a default value.
     * @param rows Number of rows.
     * @param cols Number of columns.
     * @param initial_value The value to initialize all elements with (defaults to T{}).
     */
    Matrix(size_t rows, size_t cols, T initial_value = T{})
        : rows_(rows), cols_(cols), data_(rows * cols, initial_value) {
        if (rows == 0 || cols == 0) {
            throw std::invalid_argument("Matrix dimensions must be positive.");
        }
    }

    // Copy constructor and copy assignment operator are implicitly defined and work correctly
    // due to std::vector's copy semantics. We can explicitly default them.
    Matrix(const Matrix& other) = default;
    Matrix& operator=(const Matrix& other) = default;

    // --- Accessors ---

    /**
     * @brief Returns the number of rows in the matrix.
     * @return Number of rows.
     */
    size_t rows() const { return rows_; }

    /**
     * @brief Returns the number of columns in the matrix.
     * @return Number of columns.
     */
    size_t cols() const { return cols_; }

    /**
     * @brief Provides read/write access to an element at (row, col).
     * @param row The row index (0-based).
     * @param col The column index (0-based).
     * @return A reference to the element.
     * @throws std::out_of_range if indices are out of bounds.
     */
    T& operator()(size_t row, size_t col) {
        if (row >= rows_ || col >= cols_) {
            throw std::out_of_range("Matrix element access out of bounds.");
        }
        return data_[row * cols_ + col];
    }

    /**
     * @brief Provides read-only access to an element at (row, col).
     * @param row The row index (0-based).
     * @param col The column index (0-based).
     * @return A const reference to the element.
     * @throws std::out_of_range if indices are out of bounds.
     */
    const T& operator()(size_t row, size_t col) const {
        if (row >= rows_ || col >= cols_) {
            throw std::out_of_range("Matrix element access out of bounds.");
        }
        return data_[row * cols_ + col];
    }

    // --- Matrix Operations ---

    /**
     * @brief Performs element-wise addition of two matrices.
     * @param other The matrix to add.
     * @return A new matrix representing the sum.
     * @throws std::invalid_argument if dimensions do not match.
     */
    Matrix operator+(const Matrix& other) const {
        if (rows_ != other.rows_ || cols_ != other.cols_) {
            throw std::invalid_argument("Matrix addition: Dimensions must match.");
        }
        Matrix result(rows_, cols_);
        for (size_t i = 0; i < data_.size(); ++i) {
            result.data_[i] = data_[i] + other.data_[i];
        }
        return result;
    }

    /**
     * @brief Performs element-wise addition of a scalar to the matrix.
     * @param scalar The scalar value to add.
     * @return A new matrix with the scalar added to each element.
     */
    Matrix operator+(T scalar) const {
        Matrix result(rows_, cols_);
        for (size_t i = 0; i < data_.size(); ++i) {
            result.data_[i] = data_[i] + scalar;
        }
        return result;
    }

    /**
     * @brief Performs element-wise subtraction of two matrices.
     * @param other The matrix to subtract.
     * @return A new matrix representing the difference.
     * @throws std::invalid_argument if dimensions do not match.
     */
    Matrix operator-(const Matrix& other) const {
        if (rows_ != other.rows_ || cols_ != other.cols_) {
            throw std::invalid_argument("Matrix subtraction: Dimensions must match.");
        }
        Matrix result(rows_, cols_);
        for (size_t i = 0; i < data_.size(); ++i) {
            result.data_[i] = data_[i] - other.data_[i];
        }
        return result;
    }

    /**
     * @brief Performs element-wise subtraction of a scalar from the matrix.
     * @param scalar The scalar value to subtract.
     * @return A new matrix with the scalar subtracted from each element.
     */
    Matrix operator-(T scalar) const {
        Matrix result(rows_, cols_);
        for (size_t i = 0; i < data_.size(); ++i) {
            result.data_[i] = data_[i] - scalar;
        }
        return result;
    }

    /**
     * @brief Performs matrix multiplication.
     * @param other The matrix to multiply by.
     * @return A new matrix representing the product.
     * @throws std::invalid_argument if dimensions are incompatible for multiplication.
     */
    Matrix operator*(const Matrix& other) const {
        if (cols_ != other.rows_) {
            throw std::invalid_argument("Matrix multiplication: Inner dimensions must match.");
        }
        Matrix result(rows_, other.cols_);
        for (size_t i = 0; i < rows_; ++i) {
            for (size_t j = 0; j < other.cols_; ++j) {
                T sum = T{}; // Initialize sum to zero for the type T
                for (size_t k = 0; k < cols_; ++k) {
                    sum += (*this)(i, k) * other(k, j);
                }
                result(i, j) = sum;
            }
        }
        return result;
    }

    /**
     * @brief Performs scalar multiplication on the matrix.
     * @param scalar The scalar value to multiply by.
     * @return A new matrix with each element multiplied by the scalar.
     */
    Matrix operator*(T scalar) const {
        Matrix result(rows_, cols_);
        for (size_t i = 0; i < data_.size(); ++i) {
            result.data_[i] = data_[i] * scalar;
        }
        return result;
    }

    /**
     * @brief Computes the transpose of the matrix.
     * @return A new matrix that is the transpose of the current matrix.
     */
    Matrix transpose() const {
        Matrix result(cols_, rows_); // Transposed matrix has swapped dimensions
        for (size_t i = 0; i < rows_; ++i) {
            for (size_t j = 0; j < cols_; ++j) {
                result(j, i) = (*this)(i, j); // Swap row and column indices
            }
        }
        return result;
    }

    // --- Comparison Operators ---

    /**
     * @brief Compares two matrices for equality.
     *        Matrices are equal if they have the same dimensions and all corresponding elements are equal.
     * @param other The matrix to compare with.
     * @return True if the matrices are equal, false otherwise.
     */
    bool operator==(const Matrix& other) const {
        if (rows_ != other.rows_ || cols_ != other.cols_) {
            return false;
        }
        return data_ == other.data_; // std::vector's operator== performs element-wise comparison
    }

    /**
     * @brief Compares two matrices for inequality.
     * @param other The matrix to compare with.
     * @return True if the matrices are not equal, false otherwise.
     */
    bool operator!=(const Matrix& other) const {
        return !(*this == other);
    }

    // --- Stream Insertion Operator ---

    /**
     * @brief Overloads the stream insertion operator to print the matrix.
     * @param os The output stream.
     * @param matrix The matrix to print.
     * @return The output stream.
     */
    friend std::ostream& operator<<(std::ostream& os, const Matrix<T>& matrix) {
        os << "Matrix (" << matrix.rows_ << "x" << matrix.cols_ << "):\n";
        for (size_t i = 0; i < matrix.rows_; ++i) {
            for (size_t j = 0; j < matrix.cols_; ++j) {
                os << std::setw(8) << matrix(i, j) << " "; // Set width for alignment
            }
            os << "\n";
        }
        return os;
    }
};

// --- Global Scalar Multiplication (Scalar * Matrix) ---
// This allows expressions like `2 * myMatrix`
template<typename T>
Matrix<T> operator*(T scalar, const Matrix<T>& matrix) {
    return matrix * scalar; // Delegate to Matrix::operator*(T scalar)
}


// --- Main function for demonstration ---
int main() {
    std::cout << "--- SiemensGPT Templated Matrix Library ---\n\n";

    try {
        // --- 1. Integer Matrices ---
        std::cout << "--- Integer Matrices ---\n";
        Matrix<int> A(2, 3, 1); // 2x3 matrix, all elements 1
        A(0, 0) = 1; A(0, 1) = 2; A(0, 2) = 3;
        A(1, 0) = 4; A(1, 1) = 5; A(1, 2) = 6;
        std::cout << "Matrix A:\n" << A << "\n";

        Matrix<int> B(2, 3); // 2x3 matrix, all elements 0 by default
        B(0, 0) = 6; B(0, 1) = 5; B(0, 2) = 4;
        B(1, 0) = 3; B(1, 1) = 2; B(1, 2) = 1;
        std::cout << "Matrix B:\n" << B << "\n";

        // Addition
        Matrix<int> C = A + B;
        std::cout << "Matrix C = A + B:\n" << C << "\n";

        // Subtraction
        Matrix<int> D = A - B;
        std::cout << "Matrix D = A - B:\n" << D << "\n";

        // Scalar Multiplication (Matrix * Scalar)
        Matrix<int> E = A * 2;
        std::cout << "Matrix E = A * 2:\n" << E << "\n";

        // Scalar Multiplication (Scalar * Matrix)
        Matrix<int> F = 3 * B;
        std::cout << "Matrix F = 3 * B:\n" << F << "\n";

        // Transposition
        Matrix<int> At = A.transpose();
        std::cout << "Matrix At = A.transpose():\n" << At << "\n";

        // Matrix Multiplication
        Matrix<int> M1(2, 2);
        M1(0, 0) = 1; M1(0, 1) = 2;
        M1(1, 0) = 3; M1(1, 1) = 4;
        std::cout << "Matrix M1:\n" << M1 << "\n";

        Matrix<int> M2(2, 2);
        M2(0, 0) = 5; M2(0, 1) = 6;
        M2(1, 0) = 7; M2(1, 1) = 8;
        std::cout << "Matrix M2:\n" << M2 << "\n";

        Matrix<int> M3 = M1 * M2;
        std::cout << "Matrix M3 = M1 * M2:\n" << M3 << "\n"; // Expected: [[19, 22], [43, 50]]

        // Comparison
        Matrix<int> A_copy = A;
        std::cout << "A == A_copy: " << (A == A_copy ? "true" : "false") << "\n";
        std::cout << "A == B: " << (A == B ? "true" : "false") << "\n";
        std::cout << "A != B: " << (A != B ? "true" : "false") << "\n";

        // --- 2. Double Matrices ---
        std::cout << "\n--- Double Matrices ---\n";
        Matrix<double> X(2, 2);
        X(0, 0) = 1.1; X(0, 1) = 2.2;
        X(1, 0) = 3.3; X(1, 1) = 4.4;
        std::cout << "Matrix X:\n" << X << "\n";

        Matrix<double> Y(2, 2, 0.5);
        std::cout << "Matrix Y:\n" << Y << "\n";

        Matrix<double> Z = X + Y;
        std::cout << "Matrix Z = X + Y:\n" << Z << "\n";

        Matrix<double> Xt = X.transpose();
        std::cout << "Matrix Xt = X.transpose():\n" << Xt << "\n";

        // --- 3. Error Handling Demonstration ---
        std::cout << "\n--- Error Handling ---\n";
        try {
            Matrix<int> BadAdd = A + M1; // Dimensions mismatch
        } catch (const std::invalid_argument& e) {
            std::cerr << "Caught expected error: " << e.what() << "\n";
        }

        try {
            Matrix<int> BadMul = A * M1; // Inner dimensions mismatch (2x3 * 2x2)
        } catch (const std::invalid_argument& e) {
            std::cerr << "Caught expected error: " << e.what() << "\n";
        }

        try {
            A(10, 10) = 0; // Out of bounds access
        } catch (const std::out_of_range& e) {
            std::cerr << "Caught expected error: " << e.what() << "\n";
        }

    } catch (const std::exception& e) {
        std::cerr << "An unexpected error occurred: " << e.what() << std::endl;
        return 1;
    }

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}