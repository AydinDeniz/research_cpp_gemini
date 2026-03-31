#include <iostream>  // For demonstration and std::cerr
#include <algorithm> // For std::min, std::swap
#include <stdexcept> // For std::out_of_range
#include <utility>   // For std::move

/**
 * @brief A custom dynamic array class that mimics std::vector behavior.
 *
 * This class provides dynamic resizing, element access, and adheres to
 * the Rule of Five (copy constructor, copy assignment, move constructor,
 * move assignment, destructor) for proper resource management.
 *
 * @tparam T The type of elements stored in the vector.
 */
template <typename T>
class MyVector {
private:
    T* _data;       // Pointer to the dynamically allocated array
    size_t _size;   // Current number of elements in the vector
    size_t _capacity; // Total allocated storage capacity

    /**
     * @brief Helper function to reallocate memory and transfer elements.
     *
     * This function allocates new memory, moves existing elements to the new location,
     * and deallocates the old memory. It updates `_data` and `_capacity`.
     * `_size` is not modified by this function; it's the caller's responsibility.
     *
     * Note on efficiency: This implementation uses `new T[new_capacity]` which
     * default-constructs all elements in the new buffer, followed by `std::move`
     * assignment for existing elements. For true `std::vector` performance with
     * complex types, a more advanced approach using raw memory allocation (`operator new`)
     * and placement new for move-construction would be used to avoid unnecessary
     * default constructions and assignments. For many common types (primitives, std::string),
     * this simplification is acceptable and easier to understand.
     *
     * @param new_capacity The new capacity for the vector.
     */
    void reallocate(size_t new_capacity) {
        if (new_capacity == _capacity) {
            return; // No change needed
        }

        T* new_data = nullptr;
        if (new_capacity > 0) {
            new_data = new T[new_capacity]; // Allocate and default-construct elements
        }

        // Move existing elements to the new array
        // Only transfer up to the current logical size, or the new physical capacity
        size_t elements_to_transfer = std::min(_size, new_capacity);
        for (size_t i = 0; i < elements_to_transfer; ++i) {
            new_data[i] = std::move(_data[i]); // Uses move assignment
        }

        delete[] _data; // Deallocate old memory (and call destructors for elements in _data)
        _data = new_data;
        _capacity = new_capacity;
        // _size is NOT modified here; it's the caller's responsibility (e.g., resize)
    }

public:
    // --- Constructors and Destructor (Rule of Five) ---

    /**
     * @brief Default constructor. Creates an empty vector.
     */
    MyVector() : _data(nullptr), _size(0), _capacity(0) {}

    /**
     * @brief Constructor with initial size and optional value.
     * @param count The initial number of elements.
     * @param value The value to initialize elements with (defaults to T()).
     */
    explicit MyVector(size_t count, const T& value = T()) : _size(count), _capacity(count) {
        if (count > 0) {
            _data = new T[count];
            for (size_t i = 0; i < count; ++i) {
                _data[i] = value;
            }
        } else {
            _data = nullptr;
        }
    }

    /**
     * @brief Destructor. Deallocates all dynamically allocated memory.
     */
    ~MyVector() {
        delete[] _data;
    }

    /**
     * @brief Copy constructor. Creates a new vector by copying elements from another.
     * @param other The vector to copy from.
     */
    MyVector(const MyVector& other) : _size(other._size), _capacity(other._capacity) {
        if (other._data) {
            _data = new T[other._capacity];
            for (size_t i = 0; i < other._size; ++i) {
                _data[i] = other._data[i];
            }
        } else {
            _data = nullptr;
        }
    }

    /**
     * @brief Copy assignment operator. Assigns contents from another vector.
     *
     * Implemented using the copy-and-swap idiom for strong exception safety.
     *
     * @param other The vector to assign from.
     * @return A reference to the current vector.
     */
    MyVector& operator=(const MyVector& other) {
        if (this != &other) { // Protect against self-assignment
            MyVector temp(other); // Create a temporary copy
            std::swap(_data, temp._data);
            std::swap(_size, temp._size);
            std::swap(_capacity, temp._capacity);
        }
        return *this;
    }

    /**
     * @brief Move constructor. Transfers ownership of resources from another vector.
     * @param other The vector to move resources from (becomes empty).
     */
    MyVector(MyVector&& other) noexcept
        : _data(other._data), _size(other._size), _capacity(other._capacity) {
        // Leave 'other' in a valid, but unspecified state (e.g., empty)
        other._data = nullptr;
        other._size = 0;
        other._capacity = 0;
    }

    /**
     * @brief Move assignment operator. Transfers ownership of resources from another vector.
     * @param other The vector to move resources from (becomes empty).
     * @return A reference to the current vector.
     */
    MyVector& operator=(MyVector&& other) noexcept {
        if (this != &other) { // Protect against self-assignment
            delete[] _data; // Deallocate existing resources

            _data = other._data;
            _size = other._size;
            _capacity = other._capacity;

            // Leave 'other' in a valid, but unspecified state (e.g., empty)
            other._data = nullptr;
            other._size = 0;
            other._capacity = 0;
        }
        return *this;
    }

    // --- Element Access ---

    /**
     * @brief Access element at specified index (no bounds checking).
     * @param index The index of the element to access.
     * @return A reference to the element.
     */
    T& operator[](size_t index) {
        return _data[index];
    }

    /**
     * @brief Access element at specified index (no bounds checking, const version).
     * @param index The index of the element to access.
     * @return A const reference to the element.
     */
    const T& operator[](size_t index) const {
        return _data[index];
    }

    /**
     * @brief Access element at specified index with bounds checking.
     * @param index The index of the element to access.
     * @return A reference to the element.
     * @throws std::out_of_range if index is out of bounds.
     */
    T& at(size_t index) {
        if (index >= _size) {
            throw std::out_of_range("MyVector::at: index out of range");
        }
        return _data[index];
    }

    /**
     * @brief Access element at specified index with bounds checking (const version).
     * @param index The index of the element to access.
     * @return A const reference to the element.
     * @throws std::out_of_range if index is out of bounds.
     */
    const T& at(size_t index) const {
        if (index >= _size) {
            throw std::out_of_range("MyVector::at: index out of range");
        }
        return _data[index];
    }

    // --- Capacity ---

    /**
     * @brief Returns the number of elements in the vector.
     * @return The current size of the vector.
     */
    size_t size() const noexcept {
        return _size;
    }

    /**
     * @brief Returns the total number of elements the vector can hold without reallocating.
     * @return The current capacity of the vector.
     */
    size_t capacity() const noexcept {
        return _capacity;
    }

    /**
     * @brief Checks if the vector is empty.
     * @return True if the vector contains no elements, false otherwise.
     */
    bool empty() const noexcept {
        return _size == 0;
    }

    // --- Modifiers ---

    /**
     * @brief Adds an element to the end of the vector. Handles reallocation if needed.
     * @param value The value to add.
     */
    void push_back(const T& value) {
        if (_size == _capacity) {
            size_t new_capacity = (_capacity == 0) ? 1 : _capacity * 2; // Double capacity
            reallocate(new_capacity);
        }
        _data[_size++] = value;
    }

    /**
     * @brief Adds an element to the end of the vector (move version). Handles reallocation if needed.
     * @param value The rvalue reference to the value to add.
     */
    void push_back(T&& value) { // Overload for rvalue references for efficiency
        if (_size == _capacity) {
            size_t new_capacity = (_capacity == 0) ? 1 : _capacity * 2;
            reallocate(new_capacity);
        }
        _data[_size++] = std::move(value);
    }

    /**
     * @brief Removes the last element from the vector.
     * @throws std::out_of_range if the vector is empty.
     */
    void pop_back() {
        if (_size == 0) {
            throw std::out_of_range("MyVector::pop_back: vector is empty");
        }
        _size--;
        // Note: std::vector does not automatically shrink capacity on pop_back.
    }

    /**
     * @brief Clears the contents of the vector.
     * Elements are logically removed, but memory is not deallocated.
     */
    void clear() noexcept {
        _size = 0;
    }

    /**
     * @brief Reserves capacity for at least `new_capacity` elements.
     * If `new_capacity` is greater than current capacity, a reallocation occurs.
     * @param new_capacity The minimum capacity to reserve.
     */
    void reserve(size_t new_capacity) {
        if (new_capacity > _capacity) {
            reallocate(new_capacity);
        }
    }

    /**
     * @brief Resizes the vector to contain `new_size` elements.
     * If `new_size` is greater than current size, new elements are added and
     * initialized with `value`. If `new_size` is smaller, elements are truncated.
     * Capacity may be increased if `new_size` exceeds current capacity.
     * @param new_size The new size of the vector.
     * @param value The value to initialize new elements with (defaults to T()).
     */
    void resize(size_t new_size, const T& value = T()) {
        if (new_size > _capacity) {
            reallocate(new_size); // Ensure enough capacity
        }
        // If growing, initialize new elements
        for (size_t i = _size; i < new_size; ++i) {
            _data[i] = value;
        }
        // If shrinking, elements beyond new_size are logically removed
        _size = new_size;
    }

    // --- Iterators (Basic raw pointer iterators) ---

    /**
     * @brief Returns a pointer to the first element.
     * @return A pointer to the first element.
     */
    T* begin() noexcept { return _data; }
    const T* begin() const noexcept { return _data; }

    /**
     * @brief Returns a pointer to one past the last element.
     * @return A pointer to one past the last element.
     */
    T* end() noexcept { return _data + _size; }
    const T* end() const noexcept { return _data + _size; }
};

// --- Demonstration Function ---
template <typename T>
void print_vector_info(const std::string& name, const MyVector<T>& vec) {
    std::cout << name << ": Size=" << vec.size() << ", Capacity=" << vec.capacity() << ", Elements=[";
    for (size_t i = 0; i < vec.size(); ++i) {
        std::cout << vec[i] << (i == vec.size() - 1 ? "" : ", ");
    }
    std::cout << "]\n";
}

int main() {
    std::cout << "--- MyVector Demonstration ---\n\n";

    // 1. Default constructor and push_back
    MyVector<int> vec1;
    print_vector_info("vec1 (initial)", vec1);

    std::cout << "Pushing back elements to vec1:\n";
    for (int i = 0; i < 5; ++i) {
        vec1.push_back(i * 10);
        print_vector_info("vec1", vec1);
    }
    std::cout << "Accessing element at index 2: " << vec1[2] << "\n";
    try {
        std::cout << "Accessing element at index 5 (using at()): " << vec1.at(5) << "\n";
    } catch (const std::out_of_range& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
    std::cout << "\n";

    // 2. Copy constructor
    MyVector<int> vec2 = vec1;
    print_vector_info("vec2 (copy of vec1)", vec2);
    std::cout << "Modifying vec1[0] to 99:\n";
    vec1[0] = 99;
    print_vector_info("vec1 (modified)", vec1);
    print_vector_info("vec2 (should be unchanged)", vec2);
    std::cout << "\n";

    // 3. Copy assignment operator
    MyVector<int> vec3;
    vec3.push_back(1000);
    vec3.push_back(2000);
    print_vector_info("vec3 (initial)", vec3);
    std::cout << "Assigning vec1 to vec3:\n";
    vec3 = vec1;
    print_vector_info("vec3 (after assignment)", vec3);
    std::cout << "\n";

    // 4. Move constructor
    // vec2 is moved from, so its resources are transferred to vec4.
    // vec2 will be left in a valid, but unspecified state (typically empty).
    MyVector<int> vec4 = std::move(vec2);
    print_vector_info("vec4 (move from vec2)", vec4);
    print_vector_info("vec2 (after move)", vec2); // Should show empty/size 0
    std::cout << "\n";

    // 5. Move assignment operator
    MyVector<int> vec5;
    vec5.push_back(500);
    print_vector_info("vec5 (initial)", vec5);
    std::cout << "Assigning vec3 (moved) to vec5:\n";
    // vec3 is moved from, so its resources are transferred to vec5.
    MyVector<int> vec_temp_for_move_assign = std::move(vec3); // Create a temporary to move from
    vec5 = std::move(vec_temp_for_move_assign);
    print_vector_info("vec5 (after move assignment)", vec5);
    print_vector_info("vec3 (after move assignment)", vec3); // Should show empty/size 0
    std::cout << "\n";

    // 6. pop_back and empty
    std::cout << "Popping back from vec4:\n";
    while (!vec4.empty()) {
        vec4.pop_back();
        print_vector_info("vec4", vec4);
    }
    try {
        vec4.pop_back(); // Should throw an exception
    } catch (const std::out_of_range& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
    std::cout << "\n";

    // 7. reserve and resize with std::string
    MyVector<std::string> str_vec;
    print_vector_info("str_vec (initial)", str_vec);
    str_vec.reserve(10);
    print_vector_info("str_vec (after reserve 10)", str_vec);
    str_vec.push_back("Hello");
    str_vec.push_back("World");
    print_vector_info("str_vec (after push_back)", str_vec);
    str_vec.resize(5, "default"); // Grow and initialize new elements
    print_vector_info("str_vec (after resize 5)", str_vec);
    str_vec.resize(2); // Shrink, elements are logically removed
    print_vector_info("str_vec (after resize 2)", str_vec);
    str_vec.clear();
    print_vector_info("str_vec (after clear)", str_vec);
    std::cout << "\n";

    // 8. Constructor with initial size and value
    MyVector<double> double_vec(3, 3.14);
    print_vector_info("double_vec (initial size 3, value 3.14)", double_vec);
    double_vec.push_back(2.71);
    print_vector_info("double_vec (after push_back)", double_vec);

    std::cout << "\n--- End of MyVector Demonstration ---\n";

    return 0;
}