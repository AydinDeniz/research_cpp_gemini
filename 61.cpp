#include <iostream>
#include <fstream>
#include <string>
#include <vector>

// Include the generated protobuf header
#include "company.pb.h"

// For protobuf library initialization/shutdown
#include <google/protobuf/message.h>
#include <google/protobuf/util/json_util.h> // Optional: For JSON conversion

// Function to create and populate a sample Company object
siemens::company::Company createSampleCompany() {
    siemens::company::Company company;
    company.set_name("Siemens AG");
    company.set_registration_number("HRB 12345");
    company.set_year_founded(1847);

    // Set Headquarters Address
    siemens::company::Address* hq_address = company.mutable_headquarters_address();
    hq_address->set_street("Werner-von-Siemens-Str. 1");
    hq_address->set_city("Munich");
    hq_address->set_zip_code("80333");
    hq_address->set_country("Germany");

    // --- Add a "Software Development" Department ---
    siemens::company::Department* dev_dept = company.add_departments();
    dev_dept->set_name("Software Development");
    dev_dept->set_department_id("DEV001");
    dev_dept->set_manager_id("EMP001"); // Manager is John Doe

    // Add Employee 1 (John Doe - Manager)
    siemens::company::Employee* john = dev_dept->add_employees();
    john->set_id("EMP001");
    john->set_first_name("John");
    john->set_last_name("Doe");
    john->set_email("john.doe@siemens.com");
    john->set_status(siemens::company::ACTIVE);
    john->set_salary(120000.00);
    john->set_is_manager(true);

    siemens::company::Skill* john_skill1 = john->add_skills();
    john_skill1->set_name("C++");
    john_skill1->set_level(5);
    siemens::company::Skill* john_skill2 = john->add_skills();
    john_skill2->set_name("Cloud Architecture");
    john_skill2->set_level(4);

    siemens::company::Address* john_address = john->mutable_home_address();
    john_address->set_street("123 Main St");
    john_address->set_city("Munich");
    john_address->set_zip_code("80335");
    john_address->set_country("Germany");

    // Add Employee 2 (Jane Smith)
    siemens::company::Employee* jane = dev_dept->add_employees();
    jane->set_id("EMP002");
    jane->set_first_name("Jane");
    jane->set_last_name("Smith");
    jane->set_email("jane.smith@siemens.com");
    jane->set_status(siemens::company::ON_LEAVE);
    jane->set_salary(95000.00);
    jane->set_is_manager(false);

    siemens::company::Skill* jane_skill1 = jane->add_skills();
    jane_skill1->set_name("Python");
    jane_skill1->set_level(4);
    siemens::company::Skill* jane_skill2 = jane->add_skills();
    jane_skill2->set_name("Machine Learning");
    jane_skill2->set_level(3);

    siemens::company::Address* jane_address = jane->mutable_home_address();
    jane_address->set_street("456 Oak Ave");
    jane_address->set_city("Munich");
    jane_address->set_zip_code("80337");
    jane_address->set_country("Germany");


    // --- Add a "Human Resources" Department ---
    siemens::company::Department* hr_dept = company.add_departments();
    hr_dept->set_name("Human Resources");
    hr_dept->set_department_id("HR001");
    hr_dept->set_manager_id("EMP003"); // Manager is Alice Brown

    // Add Employee 3 (Alice Brown - Manager)
    siemens::company::Employee* alice = hr_dept->add_employees();
    alice->set_id("EMP003");
    alice->set_first_name("Alice");
    alice->set_last_name("Brown");
    alice->set_email("alice.brown@siemens.com");
    alice->set_status(siemens::company::ACTIVE);
    alice->set_salary(110000.00);
    alice->set_is_manager(true);

    siemens::company::Skill* alice_skill1 = alice->add_skills();
    alice_skill1->set_name("Recruitment");
    alice_skill1->set_level(5);

    siemens::company::Address* alice_address = alice->mutable_home_address();
    alice_address->set_street("789 Pine Ln");
    alice_address->set_city("Erlangen");
    alice_address->set_zip_code("91052");
    alice_address->set_country("Germany");

    return company;
}

// Function to print a Company object's details (for verification)
void printCompanyDetails(const siemens::company::Company& company) {
    std::cout << "--- Company Details ---\n";
    std::cout << "Name: " << company.name() << "\n";
    std::cout << "Registration Number: " << company.registration_number() << "\n";
    std::cout << "Year Founded: " << company.year_founded() << "\n";

    if (company.has_headquarters_address()) {
        const siemens::company::Address& hq_addr = company.headquarters_address();
        std::cout << "Headquarters: " << hq_addr.street() << ", " << hq_addr.city()
                  << ", " << hq_addr.zip_code() << ", " << hq_addr.country() << "\n";
    }

    for (int i = 0; i < company.departments_size(); ++i) {
        const siemens::company::Department& dept = company.departments(i);
        std::cout << "\n  --- Department: " << dept.name() << " (" << dept.department_id() << ") ---\n";
        std::cout << "  Manager ID: " << dept.manager_id() << "\n";

        for (int j = 0; j < dept.employees_size(); ++j) {
            const siemens::company::Employee& emp = dept.employees(j);
            std::cout << "    Employee ID: " << emp.id() << "\n";
            std::cout << "      Name: " << emp.first_name() << " " << emp.last_name() << "\n";
            std::cout << "      Email: " << emp.email() << "\n";
            std::cout << "      Status: " << siemens::company::EmployeeStatus_Name(emp.status()) << "\n";
            std::cout << "      Salary: " << emp.salary() << "\n";
            std::cout << "      Manager: " << (emp.is_manager() ? "Yes" : "No") << "\n";

            if (emp.has_home_address()) {
                const siemens::company::Address& emp_addr = emp.home_address();
                std::cout << "      Address: " << emp_addr.street() << ", " << emp_addr.city()
                          << ", " << emp_addr.zip_code() << ", " << emp_addr.country() << "\n";
            }
            std::cout << "      Skills:\n";
            for (int k = 0; k < emp.skills_size(); ++k) {
                const siemens::company::Skill& skill = emp.skills(k);
                std::cout << "        - " << skill.name() << " (Level: " << skill.level() << ")\n";
            }
        }
    }
    std::cout << "-----------------------\n";
}

int main() {
    // Optional: Verify that the protobuf library is linked correctly
    GOOGLE_PROTOBUF_VERIFY_VERSION;

    std::cout << "--- SiemensGPT Protobuf Serialization/Deserialization Demo ---\n\n";

    // 1. Create and populate a complex Company object
    std::cout << "Creating sample Company object...\n";
    siemens::company::Company original_company = createSampleCompany();
    printCompanyDetails(original_company);

    // 2. Serialize the object to a binary string
    std::string serialized_data;
    if (!original_company.SerializeToString(&serialized_data)) {
        std::cerr << "Failed to serialize company to string.\n";
        return 1;
    }
    std::cout << "\nCompany object serialized to binary string. Size: " << serialized_data.length() << " bytes.\n";

    // 3. Optional: Save the serialized data to a file
    const std::string filename = "company_data.bin";
    std::ofstream output_file(filename, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!output_file.is_open()) {
        std::cerr << "Failed to open output file for writing: " << filename << "\n";
        return 1;
    }
    output_file << serialized_data;
    output_file.close();
    std::cout << "Serialized data saved to '" << filename << "'\n";

    // 4. Create a new, empty Company object for deserialization
    siemens::company::Company deserialized_company;

    // 5. Optional: Load serialized data from file (if saved)
    std::string loaded_data;
    std::ifstream input_file(filename, std::ios::in | std::ios::binary);
    if (!input_file.is_open()) {
        std::cerr << "Failed to open input file for reading: " << filename << "\n";
        return 1;
    }
    input_file.seekg(0, std::ios::end);
    loaded_data.reserve(input_file.tellg());
    input_file.seekg(0, std::ios::beg);
    loaded_data.assign((std::istreambuf_iterator<char>(input_file)), std::istreambuf_iterator<char>());
    input_file.close();
    std::cout << "Loaded " << loaded_data.length() << " bytes from '" << filename << "'\n";


    // 6. Deserialize the binary string back into the new object
    if (!deserialized_company.ParseFromString(loaded_data)) {
        std::cerr << "Failed to parse company from string.\n";
        return 1;
    }
    std::cout << "\nCompany object deserialized from binary string.\n";

    // 7. Verify the deserialized data
    std::cout << "\n--- Deserialized Company Details (for verification) ---\n";
    printCompanyDetails(deserialized_company);

    // Optional: Convert to JSON for human readability (requires google/protobuf/util/json_util.h)
    std::string json_string;
    google::protobuf::util::JsonPrintOptions json_options;
    json_options.add_whitespace = true;
    json_options.always_print_fields_with_no_presence = true; // Print all fields, even if empty
    google::protobuf::util::MessageToJsonString(deserialized_company, &json_string, json_options);
    std::cout << "\n--- Deserialized Company as JSON (for human readability) ---\n";
    std::cout << json_string << "\n";
    std::cout << "---------------------------------------------------------\n";


    // Optional: Clean up the generated binary file
    // std::remove(filename.c_str());

    // Optional: Call this to delete all global objects allocated by libprotobuf.
    // This is not strictly necessary for simple programs, but good practice for long-running apps.
    google::protobuf::ShutdownProtobufLibrary();

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}