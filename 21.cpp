#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <vector>       // For std::vector
#include <string>       // For std::string, std::to_string, std::stoi
#include <unistd.h>     // For fork, pipe, read, write, close, getpid, getppid
#include <sys/wait.h>   // For waitpid, WIFEXITED, WEXITSTATUS
#include <cstring>      // For strlen (though not strictly needed with std::string.length())
#include <sstream>      // For std::stringstream (alternative to to_string/stoi if needed)

// Buffer size for inter-process communication via pipes
const int BUFFER_SIZE = 256;

/**
 * @brief Logic executed by each child process.
 *
 * Reads a number from the parent via 'read_fd', squares it, and sends the result
 * back to the parent via 'write_fd'.
 *
 * @param child_id A unique identifier for the child (for logging purposes).
 * @param read_fd The file descriptor for reading data from the parent.
 * @param write_fd The file descriptor for writing data to the parent.
 */
void child_process_logic(int child_id, int read_fd, int write_fd) {
    char buffer[BUFFER_SIZE];
    pid_t my_pid = getpid();
    pid_t parent_pid = getppid(); // Get parent's PID

    std::cout << "[Child " << child_id << " (PID: " << my_pid << ", Parent PID: " << parent_pid << ")] Starting...\n";

    // Read message from parent
    ssize_t bytes_read = read(read_fd, buffer, BUFFER_SIZE - 1);
    if (bytes_read > 0) {
        buffer[bytes_read] = '\0'; // Null-terminate the received string
        std::string received_str(buffer);
        int number_to_process = 0;
        try {
            number_to_process = std::stoi(received_str); // Convert string to int
        } catch (const std::invalid_argument& e) {
            std::cerr << "[Child " << child_id << "] Error converting received data to int: " << e.what() << "\n";
            exit(1);
        } catch (const std::out_of_range& e) {
            std::cerr << "[Child " << child_id << "] Received data out of int range: " << e.what() << "\n";
            exit(1);
        }


        std::cout << "[Child " << child_id << "] Received: " << number_to_process << " from parent.\n";

        // Simulate some computation: square the number
        int result = number_to_process * number_to_process;
        std::string result_str = std::to_string(result);

        // Write result back to parent
        std::cout << "[Child " << child_id << "] Sending result: " << result << " to parent.\n";
        write(write_fd, result_str.c_str(), result_str.length());
    } else if (bytes_read == 0) {
        std::cerr << "[Child " << child_id << "] Parent closed read pipe unexpectedly (EOF).\n";
    } else {
        perror("[Child] read failed");
        exit(1);
    }

    // Close pipe ends that were used by this child process
    close(read_fd);
    close(write_fd);
    std::cout << "[Child " << child_id << "] Exiting.\n";
    exit(0); // Important: child process exits here, preventing it from running parent's code
}

int main() {
    std::cout << "--- Inter-Process Communication with fork() and pipes() ---\n\n";

    const int NUM_CHILDREN = 3;
    pid_t parent_pid = getpid();
    std::cout << "[Parent (PID: " << parent_pid << ")] Starting...\n";

    std::vector<pid_t> child_pids(NUM_CHILDREN);

    // Vectors to store file descriptors for pipes.
    // Each child will have its own pair of pipes for dedicated communication with the parent.
    // p2c_pipes[i][0] is the read end of parent-to-child pipe for child i
    // p2c_pipes[i][1] is the write end of parent-to-child pipe for child i
    std::vector<int[2]> p2c_pipes(NUM_CHILDREN); // Parent-to-Child pipes
    // c2p_pipes[i][0] is the read end of child-to-parent pipe for child i
    // c2p_pipes[i][1] is the write end of child-to-parent pipe for child i
    std::vector<int[2]> c2p_pipes(NUM_CHILDREN); // Child-to-Parent pipes

    std::cout << "[Parent] Creating " << NUM_CHILDREN << " child processes...\n";

    for (int i = 0; i < NUM_CHILDREN; ++i) {
        // Create parent-to-child pipe
        if (pipe(p2c_pipes[i]) == -1) {
            perror("[Parent] Error creating parent-to-child pipe");
            return 1;
        }
        // Create child-to-parent pipe
        if (pipe(c2p_pipes[i]) == -1) {
            perror("[Parent] Error creating child-to-parent pipe");
            return 1;
        }

        pid_t pid = fork();

        if (pid < 0) {
            perror("[Parent] Error during fork");
            // Clean up pipes that might have been created before the failed fork
            for (int j = 0; j <= i; ++j) {
                close(p2c_pipes[j][0]); close(p2c_pipes[j][1]);
                close(c2p_pipes[j][0]); close(c2p_pipes[j][1]);
            }
            return 1;
        } else if (pid == 0) { // Child process
            // Close pipe ends NOT used by the child
            // Child reads from p2c_pipes[i][0], so close p2c_pipes[i][1] (write end)
            close(p2c_pipes[i][1]);
            // Child writes to c2p_pipes[i][1], so close c2p_pipes[i][0] (read end)
            close(c2p_pipes[i][0]);

            // Close all other pipe ends that belong to other children, as this child doesn't need them
            // This is crucial to avoid deadlocks if parent waits for EOF and child holds open a write end
            for (int j = 0; j < NUM_CHILDREN; ++j) {
                if (j != i) { // Close all pipe ends not belonging to this child's communication
                    close(p2c_pipes[j][0]); close(p2c_pipes[j][1]);
                    close(c2p_pipes[j][0]); close(c2p_pipes[j][1]);
                }
            }

            // Call the child logic function with its specific read and write FDs
            child_process_logic(i + 1, p2c_pipes[i][0], c2p_pipes[i][1]);
            // child_process_logic will call exit(0)
        } else { // Parent process
            child_pids[i] = pid;
            // Close pipe ends NOT used by the parent for this child's pipes
            // Parent writes to p2c_pipes[i][1], so close p2c_pipes[i][0] (read end)
            close(p2c_pipes[i][0]);
            // Parent reads from c2p_pipes[i][0], so close c2p_pipes[i][1] (write end)
            close(c2p_pipes[i][1]);
        }
    }

    // Parent process continues here after all children are forked
    std::cout << "\n[Parent] All children forked. Sending tasks and collecting results...\n";

    std::vector<int> results(NUM_CHILDREN);

    for (int i = 0; i < NUM_CHILDREN; ++i) {
        int data_to_send = (i + 1) * 10; // Simple data for each child (10, 20, 30...)
        std::string data_str = std::to_string(data_to_send);

        // Send data to child
        std::cout << "[Parent] Sending " << data_to_send << " to Child " << i + 1 << " (PID: " << child_pids[i] << ")...\n";
        if (write(p2c_pipes[i][1], data_str.c_str(), data_str.length()) == -1) {
            perror("[Parent] Error writing to child pipe");
        }

        // Close parent's write end to this child immediately after writing
        // This signals EOF to the child if the child is reading in a loop
        close(p2c_pipes[i][1]);

        // Read result from child
        char buffer[BUFFER_SIZE];
        ssize_t bytes_read = read(c2p_pipes[i][0], buffer, BUFFER_SIZE - 1);
        if (bytes_read > 0) {
            buffer[bytes_read] = '\0';
            std::string received_str(buffer);
            try {
                results[i] = std::stoi(received_str);
            } catch (const std::invalid_argument& e) {
                std::cerr << "[Parent] Error converting received data from child " << i + 1 << " to int: " << e.what() << "\n";
                results[i] = -1; // Indicate error
            } catch (const std::out_of_range& e) {
                std::cerr << "[Parent] Received data from child " << i + 1 << " out of int range: " << e.what() << "\n";
                results[i] = -1; // Indicate error
            }
            std::cout << "[Parent] Received result " << results[i] << " from Child " << i + 1 << ".\n";
        } else if (bytes_read == 0) {
            std::cerr << "[Parent] Child " << i + 1 << " closed write pipe unexpectedly (EOF).\n";
            results[i] = -1; // Indicate error
        } else {
            perror("[Parent] Error reading from child pipe");
            results[i] = -1; // Indicate error
        }

        // Close parent's read end from this child after reading
        close(c2p_pipes[i][0]);
    }

    std::cout << "\n[Parent] Waiting for children to terminate...\n";
    for (int i = 0; i < NUM_CHILDREN; ++i) {
        int status;
        // waitpid blocks until the child process specified by child_pids[i] changes state
        waitpid(child_pids[i], &status, 0);
        if (WIFEXITED(status)) { // Check if child exited normally
            std::cout << "[Parent] Child " << i + 1 << " (PID " << child_pids[i] << ") exited with status " << WEXITSTATUS(status) << ".\n";
        } else { // Child terminated abnormally (e.g., crashed, killed by signal)
            std::cout << "[Parent] Child " << i + 1 << " (PID " << child_pids[i] << ") terminated abnormally.\n";
        }
    }

    std::cout << "\n--- Final Results from Children ---\n";
    for (int i = 0; i < NUM_CHILDREN; ++i) {
        int initial_value = (i + 1) * 10;
        std::cout << "Child " << i + 1 << " (processed " << initial_value << "): Result = " << results[i] << "\n";
    }

    std::cout << "\n--- End of IPC Demonstration ---\n";

    return 0;
}