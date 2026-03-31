#include <iostream>
#include <string>
#include <cstdlib> // For std::system

int main() {
    std::string command;
    while (true) {
        std::cout << "> "; // Prompt for command
        std::getline(std::cin, command); // Read the entire line

        // Check for exit commands
        if (command == "exit" || command == "quit") {
            std::cout << "Exiting interpreter.\n";
            break;
        }

        // Execute the command
        // std::system returns an int, which is the exit status of the command.
        // For this simple interpreter, we just call it and let its output go to stdout/stderr.
        std::system(command.c_str());
    }

    return 0;
}