#include <iostream>
#include <vector>
#include <string>
#include <map>
#include <memory> // For std::unique_ptr
#include <stdexcept>
#include <typeinfo> // For typeid (though not strictly used for serialization here)
#include <algorithm> // For std::min

// --- 1. BinaryStream: Low-level Read/Write Operations ---
class BinaryStream {
public:
    BinaryStream() : read_pos_(0) {}

    // --- Write Operations ---
    void write(const void* data, size_t size) {
        if (size == 0) return;
        size_t current_size = buffer_.size();
        buffer_.resize(current_size + size);
        std::memcpy(buffer_.data() + current_size, data, size);
    }

    template<typename T>
    void write(const T& value) {
        write(&value, sizeof(T));
    }

    void write_string(const std::string& str) {
        write<size_t>(str.length());
        write(str.data(), str.length());
    }

    void write_vector_char(const std::vector<char>& vec) {
        write<size_t>(vec.size());
        if (!vec.empty()) {
            write(vec.data(), vec.size());
        }
    }

    template<typename T>
    void write_vector_primitive(const std::vector<T>& vec) {
        write<size_t>(vec.size());
        if (!vec.empty()) {
            write(vec.data(), vec.size() * sizeof(T));
        }
    }

    // --- Read Operations ---
    void read(void* data, size_t size) {
        if (read_pos_ + size > buffer_.size()) {
            throw std::runtime_error("BinaryStream: Read past end of buffer.");
        }
        std::memcpy(data, buffer_.data() + read_pos_, size);
        read_pos_ += size;
    }

    template<typename T>
    T read() {
        T value;
        read(&value, sizeof(T));
        return value;
    }

    std::string read_string() {
        size_t length = read<size_t>();
        std::string str(length, '\0');
        read(str.data(), length);
        return str;
    }

    std::vector<char> read_vector_char() {
        size_t size = read<size_t>();
        std::vector<char> vec(size);
        if (size > 0) {
            read(vec.data(), size);
        }
        return vec;
    }

    template<typename T>
    std::vector<T> read_vector_primitive() {
        size_t size = read<size_t>();
        std::vector<T> vec(size);
        if (size > 0) {
            read(vec.data(), size * sizeof(T));
        }
        return vec;
    }

    // --- Buffer Management ---
    const std::vector<char>& get_buffer() const { return buffer_; }
    void set_buffer(std::vector<char>&& buffer) {
        buffer_ = std::move(buffer);
        read_pos_ = 0;
    }
    void clear() {
        buffer_.clear();
        read_pos_ = 0;
    }
    size_t size() const { return buffer_.size(); }
    size_t bytes_read() const { return read_pos_; }

private:
    std::vector<char> buffer_;
    size_t read_pos_;
};

// --- Forward Declarations for Serializer/Deserializer ---
class Serializer;
class Deserializer;

// --- 2. ISerializable Interface ---
// Base class for all objects that can be serialized.
class ISerializable {
public:
    virtual ~ISerializable() = default;

    // Unique identifier for the class type.
    virtual uint32_t get_class_id() const = 0;
    // Version of the class's data structure.
    virtual uint32_t get_version() const = 0;

    // Writes object's data to the stream.
    virtual void serialize_data(Serializer& s) const = 0;
    // Reads object's data from the stream, handling versioning.
    virtual void deserialize_data(Deserializer& d, uint32_t stored_version) = 0;

    // For debugging/display
    virtual void print() const = 0;
};

// --- Special object IDs for graph handling ---
const size_t NULL_OBJECT_ID = 0; // Represents a nullptr
const size_t NEW_OBJECT_ID_START = 1; // Start assigning IDs from here

// --- 3. Serializer Class ---
class Serializer {
public:
    Serializer(BinaryStream& stream) : stream_(stream), next_object_id_(NEW_OBJECT_ID_START) {}

    // Main entry point for serializing an object (handles graph traversal)
    void serialize_object(const ISerializable* obj) {
        if (obj == nullptr) {
            stream_.write<size_t>(NULL_OBJECT_ID);
            return;
        }

        // Check if object has already been serialized
        auto it = object_to_id_.find(obj);
        if (it != object_to_id_.end()) {
            stream_.write<size_t>(it->second); // Write existing ID
            return;
        }

        // Object is new, assign an ID and serialize its contents
        size_t current_obj_id = next_object_id_++;
        object_to_id_[obj] = current_obj_id;

        stream_.write<size_t>(current_obj_id); // Write the newly assigned ID
        stream_.write<uint32_t>(obj->get_class_id());
        stream_.write<uint32_t>(obj->get_version());

        obj->serialize_data(*this); // Delegate to object's specific serialization
    }

    // --- Helper methods for serializing primitive types and containers ---
    template<typename T>
    void write(const T& value) {
        stream_.write(value);
    }

    void write_string(const std::string& str) {
        stream_.write_string(str);
    }

    template<typename T>
    void write_vector(const std::vector<T>& vec) {
        stream_.write<size_t>(vec.size());
        for (const auto& item : vec) {
            write(item); // Recursively handle items in vector
        }
    }

    // Specialization for vector of ISerializable pointers
    void write_vector(const std::vector<ISerializable*>& vec) {
        stream_.write<size_t>(vec.size());
        for (const auto& item : vec) {
            serialize_object(item); // Recursively serialize objects
        }
    }
    void write_vector(const std::vector<std::unique_ptr<ISerializable>>& vec) {
        stream_.write<size_t>(vec.size());
        for (const auto& item : vec) {
            serialize_object(item.get()); // Recursively serialize objects
        }
    }

private:
    BinaryStream& stream_;
    std::map<const ISerializable*, size_t> object_to_id_; // Tracks serialized objects
    size_t next_object_id_; // Counter for assigning unique IDs
};

// --- 4. Deserializer Class ---
class Deserializer {
public:
    Deserializer(BinaryStream& stream) : stream_(stream) {}

    // Main entry point for deserializing an object (handles graph reconstruction)
    ISerializable* deserialize_object() {
        size_t obj_id = stream_.read<size_t>();

        if (obj_id == NULL_OBJECT_ID) {
            return nullptr;
        }

        // Check if object has already been deserialized
        auto it = id_to_object_.find(obj_id);
        if (it != id_to_object_.end()) {
            return it->second; // Return existing object
        }

        // Object is new, read its metadata and create it
        uint32_t class_id = stream_.read<uint32_t>();
        uint32_t stored_version = stream_.read<uint32_t>();

        // Factory function to create the correct derived class instance
        ISerializable* new_obj = create_object_by_id(class_id);
        if (!new_obj) {
            throw std::runtime_error("Deserializer: Unknown class ID: " + std::to_string(class_id));
        }

        id_to_object_[obj_id] = new_obj; // Store object before deserializing its data (important for cycles)
        new_obj->deserialize_data(*this, stored_version); // Delegate to object's specific deserialization
        return new_obj;
    }

    // --- Helper methods for deserializing primitive types and containers ---
    template<typename T>
    T read() {
        return stream_.read<T>();
    }

    std::string read_string() {
        return stream_.read_string();
    }

    template<typename T>
    void read_vector(std::vector<T>& vec) {
        size_t size = stream_.read<size_t>();
        vec.resize(size);
        for (size_t i = 0; i < size; ++i) {
            vec[i] = read<T>(); // Recursively handle items in vector
        }
    }

    // Specialization for vector of ISerializable pointers
    void read_vector(std::vector<ISerializable*>& vec) {
        size_t size = stream_.read<size_t>();
        vec.resize(size);
        for (size_t i = 0; i < size; ++i) {
            vec[i] = deserialize_object(); // Recursively deserialize objects
        }
    }
    void read_vector(std::vector<std::unique_ptr<ISerializable>>& vec) {
        size_t size = stream_.read<size_t>();
        vec.resize(size);
        for (size_t i = 0; i < size; ++i) {
            // New unique_ptr will take ownership of the dynamically created object
            vec[i].reset(deserialize_object());
        }
    }

    // Clean up all dynamically allocated objects during deserialization
    void cleanup_deserialized_objects() {
        for (auto const& [id, obj_ptr] : id_to_object_) {
            delete obj_ptr;
        }
        id_to_object_.clear();
    }

private:
    BinaryStream& stream_;
    std::map<size_t, ISerializable*> id_to_object_; // Tracks deserialized objects

    // Factory function to create objects based on their class ID
    // MUST BE IMPLEMENTED FOR EACH SERIALIZABLE CLASS
    ISerializable* create_object_by_id(uint32_t class_id);
};


// --- Example Serializable Classes ---

// Class IDs (unique identifiers for each serializable type)
enum class ClassID : uint32_t {
    Address = 1001,
    Person = 1002,
    Company = 1003
};

// Forward declarations
class Address;
class Person;
class Company;


// Address Class
class Address : public ISerializable {
public:
    static const uint32_t CURRENT_VERSION = 1;

    std::string street;
    std::string city;
    std::string zip_code;

    Address() = default;
    Address(const std::string& s, const std::string& c, const std::string& z)
        : street(s), city(c), zip_code(z) {}

    uint32_t get_class_id() const override { return static_cast<uint32_t>(ClassID::Address); }
    uint32_t get_version() const override { return CURRENT_VERSION; }

    void serialize_data(Serializer& s) const override {
        s.write_string(street);
        s.write_string(city);
        s.write_string(zip_code);
    }

    void deserialize_data(Deserializer& d, uint32_t stored_version) override {
        if (stored_version > CURRENT_VERSION) {
            std::cerr << "Warning: Deserializing Address (v" << CURRENT_VERSION
                      << ") from newer version (v" << stored_version << ")." << std::endl;
            // In a real scenario, you might try to skip unknown fields,
            // or throw an error if the difference is too great.
        }

        // Versioning logic for Address (CURRENT_VERSION = 1)
        if (stored_version >= 1) {
            street = d.read_string();
            city = d.read_string();
            zip_code = d.read_string();
        }
    }

    void print() const override {
        std::cout << "  Address: " << street << ", " << city << " " << zip_code << std::endl;
    }
};


// Person Class
class Person : public ISerializable {
public:
    static const uint32_t CURRENT_VERSION = 2; // Increased version for new field 'email'

    std::string name;
    int age;
    // New field in version 2
    std::string email;
    // Pointer to an Address object (handled as part of the object graph)
    Address* home_address;

    Person() : age(0), home_address(nullptr) {}
    Person(const std::string& n, int a, const std::string& e, Address* addr)
        : name(n), age(a), email(e), home_address(addr) {}

    uint32_t get_class_id() const override { return static_cast<uint32_t>(ClassID::Person); }
    uint32_t get_version() const override { return CURRENT_VERSION; }

    void serialize_data(Serializer& s) const override {
        s.write_string(name);
        s.write(age);
        s.write_string(email); // New in version 2
        s.serialize_object(home_address); // Serialize the Address object
    }

    void deserialize_data(Deserializer& d, uint32_t stored_version) override {
        if (stored_version > CURRENT_VERSION) {
            std::cerr << "Warning: Deserializing Person (v" << CURRENT_VERSION
                      << ") from newer version (v" << stored_version << ")." << std::endl;
        }

        // Versioning logic for Person
        if (stored_version >= 1) {
            name = d.read_string();
            age = d.read<int>();
        }
        if (stored_version >= 2) { // Handle new 'email' field
            email = d.read_string();
        } else {
            email = "unknown@example.com"; // Default value for older versions
        }
        // Always attempt to deserialize home_address, as it existed in v1
        home_address = static_cast<Address*>(d.deserialize_object());
    }

    void print() const override {
        std::cout << "  Person: " << name << " (Age: " << age << ", Email: " << email << ")" << std::endl;
        if (home_address) {
            home_address->print();
        } else {
            std::cout << "    No home address." << std::endl;
        }
    }
};


// Company Class
class Company : public ISerializable {
public:
    static const uint32_t CURRENT_VERSION = 1;

    std::string company_name;
    std::vector<ISerializable*> employees; // Vector of pointers to ISerializable (e.g., Person)
    std::vector<std::string> products;
    Address* headquarters; // Pointer to an Address object

    Company() : headquarters(nullptr) {}
    Company(const std::string& name, Address* hq) : company_name(name), headquarters(hq) {}

    ~Company() {
        // Clean up employees if owned by Company (for this example, they are)
        for (ISerializable* emp : employees) {
            delete emp;
        }
        delete headquarters; // Clean up headquarters if owned by Company
    }

    uint32_t get_class_id() const override { return static_cast<uint32_t>(ClassID::Company); }
    uint32_t get_version() const override { return CURRENT_VERSION; }

    void serialize_data(Serializer& s) const override {
        s.write_string(company_name);
        s.write_vector(employees); // Serialize vector of ISerializable pointers
        s.write_vector(products);  // Serialize vector of strings
        s.serialize_object(headquarters); // Serialize the Address object
    }

    void deserialize_data(Deserializer& d, uint32_t stored_version) override {
        if (stored_version > CURRENT_VERSION) {
            std::cerr << "Warning: Deserializing Company (v" << CURRENT_VERSION
                      << ") from newer version (v" << stored_version << ")." << std::endl;
        }

        // Versioning logic for Company (CURRENT_VERSION = 1)
        if (stored_version >= 1) {
            company_name = d.read_string();
            d.read_vector(employees); // Deserialize vector of ISerializable pointers
            d.read_vector(products);  // Deserialize vector of strings
            headquarters = static_cast<Address*>(d.deserialize_object()); // Deserialize Address
        }
    }

    void print() const override {
        std::cout << "Company: " << company_name << std::endl;
        if (headquarters) {
            std::cout << "  Headquarters: ";
            headquarters->print();
        }
        std::cout << "  Products: ";
        for (const auto& p : products) {
            std::cout << p << ", ";
        }
        std::cout << std::endl;
        std::cout << "  Employees (" << employees.size() << "):" << std::endl;
        for (const auto& emp : employees) {
            if (emp) emp->print();
        }
    }
};


// --- Deserializer Factory Implementation ---
// This is where you register all your serializable types.
ISerializable* Deserializer::create_object_by_id(uint32_t class_id) {
    switch (static_cast<ClassID>(class_id)) {
        case ClassID::Address: return new Address();
        case ClassID::Person: return new Person();
        case ClassID::Company: return new Company();
        default: return nullptr; // Unknown class ID
    }
}


// --- Main Function for Demonstration ---
int main() {
    std::cout << "--- SiemensGPT Binary Serializer with Object Graph and Versioning ---\n\n";

    // --- 1. Create a complex object graph ---
    std::cout << "--- Creating Original Object Graph ---\n";

    // Addresses
    Address* hq_addr = new Address("Siemensstr. 1", "Munich", "80333");
    Address* alice_addr = new Address("Main St 10", "Erlangen", "91052");
    Address* bob_addr = new Address("Park Ave 5", "Munich", "80330");

    // Persons (employees)
    Person* alice = new Person("Alice", 30, "alice@siemens.com", alice_addr);
    Person* bob = new Person("Bob", 25, "bob@siemens.com", bob_addr);
    Person* charlie = new Person("Charlie", 40, "charlie@siemens.com", hq_addr); // Charlie shares HQ address

    // Company
    Company* siemens_company = new Company("Siemens AG", hq_addr); // Company shares HQ address
    siemens_company->employees.push_back(alice);
    siemens_company->employees.push_back(bob);
    siemens_company->employees.push_back(charlie);
    siemens_company->products.push_back("Industrial Automation");
    siemens_company->products.push_back("Healthcare Technology");
    siemens_company->products.push_back("Mobility Solutions");

    std::cout << "\nOriginal Company Structure:\n";
    siemens_company->print();
    std::cout << "\n------------------------------------------------\n";

    // --- 2. Serialize the object graph ---
    std::cout << "--- Serializing Object Graph ---\n";
    BinaryStream output_stream;
    Serializer serializer(output_stream);
    serializer.serialize_object(siemens_company);

    std::cout << "Serialization complete. Binary data size: " << output_stream.size() << " bytes.\n";
    std::cout << "------------------------------------------------\n";

    // --- 3. Clean up original objects (simulate program exit or scope end) ---
    // Note: In a real scenario, unique_ptr or shared_ptr would manage ownership.
    // Here, Company's destructor cleans up its owned employees and headquarters.
    delete siemens_company;
    // alice_addr, bob_addr are cleaned by their respective Person destructors.
    // hq_addr is cleaned by Company destructor (only once due to shared pointer logic)
    std::cout << "Original objects deleted.\n";
    std::cout << "------------------------------------------------\n";

    // --- 4. Deserialize the object graph ---
    std::cout << "--- Deserializing Object Graph ---\n";
    BinaryStream input_stream;
    input_stream.set_buffer(std::move(output_stream.get_buffer())); // Move data from output to input stream
    Deserializer deserializer(input_stream);

    ISerializable* deserialized_root = deserializer.deserialize_object();
    Company* deserialized_company = static_cast<Company*>(deserialized_root);

    std::cout << "\nDeserialization complete. Reconstructed Company Structure:\n";
    if (deserialized_company) {
        deserialized_company->print();
    } else {
        std::cout << "Failed to deserialize company.\n";
    }
    std::cout << "\n------------------------------------------------\n";

    // --- 5. Verify object graph integrity (e.g., shared objects) ---
    std::cout << "--- Verifying Object Graph Integrity ---\n";
    if (deserialized_company && deserialized_company->employees.size() >= 3) {
        Person* charlie_deserialized = static_cast<Person*>(deserialized_company->employees[2]);
        std::cout << "Charlie's address: " << charlie_deserialized->home_address << std::endl;
        std::cout << "Company's headquarters address: " << deserialized_company->headquarters << std::endl;

        if (charlie_deserialized->home_address == deserialized_company->headquarters) {
            std::cout << "Verification: Charlie's address and Company's headquarters are the SAME object (correctly handled shared object).\n";
        } else {
            std::cout << "Verification: ERROR! Charlie's address and Company's headquarters are DIFFERENT objects (shared object not handled).\n";
        }
    }
    std::cout << "------------------------------------------------\n";

    // --- 6. Clean up deserialized objects ---
    // Deserializer owns the root object, and the root object (Company) owns its members.
    // So, deleting the root object will trigger a cascade.
    // Alternatively, Deserializer can clean up all objects it created.
    deserializer.cleanup_deserialized_objects(); // Cleans up all objects created during deserialization
    std::cout << "Deserialized objects cleaned up.\n";

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}