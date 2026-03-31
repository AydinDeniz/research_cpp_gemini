#include <iostream>  // For standard input/output (std::cout, std::cerr)
#include <string>    // For std::string
#include <stdexcept> // For std::runtime_error
#include <fcntl.h>   // For O_CREAT, O_EXCL, O_RDWR
#include <sys/mman.h> // For shm_open, shm_unlink, mmap, munmap
#include <sys/stat.h> // For mode constants (S_IRUSR, S_IWUSR)
#include <unistd.h>  // For ftruncate, close, sleep
#include <semaphore.h> // For sem_open, sem_close, sem_unlink, sem_wait, sem_post
#include <cstring>   // For strcpy, memset, strerror
#include <cerrno>    // For errno

// Define the structure that will be placed in shared memory
struct SharedMessageBuffer {
    char message[256]; // Buffer for the message (fixed size)
    size_t message_len; // Actual length of the message
};

// Unique names for the shared memory segment and semaphores
// These names must start with a slash '/' and should be unique system-wide.
const char* SHM_NAME = "/siemensgpt_shm_example";
const char* SEM_FILL_NAME = "/siemensgpt_sem_fill_example";  // Signals data is available
const char* SEM_EMPTY_NAME = "/siemensgpt_sem_empty_example"; // Signals space is available

/**
 * @brief A C++ class to manage shared memory and semaphore-based synchronization
 *        between multiple processes using POSIX IPC.
 *        Implements a single-slot producer-consumer pattern.
 */
class SharedMemoryIPC {
public:
    /**
     * @brief Constructor for SharedMemoryIPC.
     * @param is_creator True if this process is responsible for creating and initializing
     *                   the shared resources (shared memory content, initial semaphore values).
     *                   Only one process should be designated as the creator.
     * @throws std::runtime_error on failure to initialize IPC resources.
     */
    SharedMemoryIPC(bool is_creator);

    /**
     * @brief Destructor. Closes all opened shared resources.
     */
    ~SharedMemoryIPC();

    /**
     * @brief Writes a message to the shared memory buffer.
     *        It first waits for an empty slot, then writes the message,
     *        and finally signals that data is available.
     * @param msg The message string to write.
     * @throws std::runtime_error if the message is too long or semaphore operations fail.
     */
    void writeMessage(const std::string& msg);

    /**
     * @brief Reads a message from the shared memory buffer.
     *        It first waits for data to be available, then reads the message,
     *        and finally signals that the slot is now empty.
     * @return The message read from shared memory.
     * @throws std::runtime_error if semaphore operations fail.
     */
    std::string readMessage();

    /**
     * @brief Unlinks (removes) the shared memory and semaphores from the system.
     *        This should only be called by one process (typically the designated creator)
     *        to ensure resources are properly released and avoid leaks.
     */
    void cleanup();

private:
    bool is_creator_; // Flag to indicate if this instance is the creator process

    int shm_fd_; // File descriptor for the shared memory object
    SharedMessageBuffer* shared_buffer_; // Pointer to the shared memory buffer
    sem_t* sem_fill_;  // Semaphore to signal when data is available (producer posts, consumer waits)
    sem_t* sem_empty_; // Semaphore to signal when the buffer is empty (consumer posts, producer waits)

    /**
     * @brief Initializes (creates or opens) the shared memory segment.
     * @throws std::runtime_error if shm_open, ftruncate, or mmap fails.
     */
    void initSharedMemory();

    /**
     * @brief Initializes (creates or opens) the named semaphores.
     * @throws std::runtime_error if sem_open fails.
     */
    void initSemaphores();

    /**
     * @brief Closes all opened shared resources (shared memory mapping, file descriptor, semaphores).
     *        Does not unlink them from the system.
     */
    void closeResources();
};

// --- Implementation of SharedMemoryIPC Methods ---

SharedMemoryIPC::SharedMemoryIPC(bool is_creator)
    : is_creator_(is_creator),
      shm_fd_(-1),
      shared_buffer_(nullptr),
      sem_fill_(SEM_FAILED),
      sem_empty_(SEM_FAILED) {

    std::cout << (is_creator_ ? "[Creator]" : "[Attacher]") << " Initializing IPC resources...\n";

    try {
        initSharedMemory(); // Initialize shared memory
        initSemaphores();   // Initialize semaphores

        if (is_creator_) {
            // Only the creator process should initialize the content of the shared buffer.
            // This ensures a consistent initial state and avoids race conditions on first access.
            std::cout << "[Creator] Initializing shared buffer content.\n";
            std::memset(shared_buffer_->message, 0, sizeof(shared_buffer_->message));
            shared_buffer_->message_len = 0;
        }
    } catch (const std::runtime_error& e) {
        std::cerr << "Error during IPC initialization: " << e.what() << "\n";
        closeResources(); // Attempt to close any resources that might have been opened
        throw; // Re-throw the exception to indicate failure
    }
}

SharedMemoryIPC::~SharedMemoryIPC() {
    std::cout << (is_creator_ ? "[Creator]" : "[Attacher]") << " Closing IPC resources...\n";
    closeResources(); // Close all opened resources in the destructor
}

void SharedMemoryIPC::initSharedMemory() {
    // Open/Create shared memory segment with read/write access and permissions 0666
    shm_fd_ = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
    if (shm_fd_ == -1) {
        throw std::runtime_error("shm_open failed: " + std::string(strerror(errno)));
    }

    // Set the size of the shared memory segment. This should only be done by the creator.
    // If an attacher tries to ftruncate, it might resize an already-in-use segment, which is problematic.
    if (is_creator_) {
        if (ftruncate(shm_fd_, sizeof(SharedMessageBuffer)) == -1) {
            close(shm_fd_); // Close FD before throwing
            throw std::runtime_error("ftruncate failed: " + std::string(strerror(errno)));
        }
        std::cout << "[Creator] Shared memory '" << SHM_NAME << "' created and sized to " << sizeof(SharedMessageBuffer) << " bytes.\n";
    } else {
        std::cout << "[Attacher] Shared memory '" << SHM_NAME << "' opened.\n";
    }

    // Map the shared memory segment into the process's address space
    shared_buffer_ = static_cast<SharedMessageBuffer*>(mmap(NULL, sizeof(SharedMessageBuffer), PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd_, 0));
    if (shared_buffer_ == MAP_FAILED) {
        close(shm_fd_); // Close FD before throwing
        throw std::runtime_error("mmap failed: " + std::string(strerror(errno)));
    }
    std::cout << (is_creator_ ? "[Creator]" : "[Attacher]") << " Shared memory mapped at " << static_cast<void*>(shared_buffer_) << ".\n";
}

void SharedMemoryIPC::initSemaphores() {
    // `sem_open` with O_CREAT will create the semaphore if it doesn't exist,
    // using the provided initial value. If it already exists, it just opens it,
    // ignoring the initial value. This ensures both creator and attacher
    // reliably get access to the semaphore with its intended initial state.

    // sem_empty_: Initial value 1 (buffer is empty, ready for producer to write)
    sem_empty_ = sem_open(SEM_EMPTY_NAME, O_CREAT, 0666, 1);
    if (sem_empty_ == SEM_FAILED) {
        throw std::runtime_error("sem_open (empty) failed: " + std::string(strerror(errno)));
    }
    std::cout << (is_creator_ ? "[Creator]" : "[Attacher]") << " Semaphore '" << SEM_EMPTY_NAME << "' opened/created.\n";

    // sem_fill_: Initial value 0 (buffer is empty, no data for consumer to read)
    sem_fill_ = sem_open(SEM_FILL_NAME, O_CREAT, 0666, 0);
    if (sem_fill_ == SEM_FAILED) {
        sem_close(sem_empty_); // Clean up the already opened semaphore before throwing
        throw std::runtime_error("sem_open (fill) failed: " + std::string(strerror(errno)));
    }
    std::cout << (is_creator_ ? "[Creator]" : "[Attacher]") << " Semaphore '" << SEM_FILL_NAME << "' opened/created.\n";
}

void SharedMemoryIPC::writeMessage(const std::string& msg) {
    // Check if the message fits within the buffer
    if (msg.length() >= sizeof(shared_buffer_->message)) {
        throw std::runtime_error("Message too long for shared buffer (max " + std::to_string(sizeof(shared_buffer_->message) - 1) + " chars).");
    }

    // Wait for an empty slot to become available (decrement sem_empty)
    std::cout << "[Writer] Waiting for empty slot...\n";
    if (sem_wait(sem_empty_) == -1) {
        throw std::runtime_error("sem_wait (empty) failed: " + std::string(strerror(errno)));
    }
    std::cout << "[Writer] Empty slot acquired.\n";

    // Write the message to shared memory
    // Use strncpy to prevent buffer overflow, and ensure null termination
    std::strncpy(shared_buffer_->message, msg.c_str(), sizeof(shared_buffer_->message) - 1);
    shared_buffer_->message[sizeof(shared_buffer_->message) - 1] = '\0'; // Explicit null termination
    shared_buffer_->message_len = msg.length(); // Store actual length

    std::cout << "[Writer] Wrote: \"" << msg << "\"\n";

    // Signal that data is now available (increment sem_fill)
    if (sem_post(sem_fill_) == -1) {
        throw std::runtime_error("sem_post (fill) failed: " + std::string(strerror(errno)));
    }
    std::cout << "[Writer] Signaled data available.\n";
}

std::string SharedMemoryIPC::readMessage() {
    // Wait for data to become available (decrement sem_fill)
    std::cout << "[Reader] Waiting for data...\n";
    if (sem_wait(sem_fill_) == -1) {
        throw std::runtime_error("sem_wait (fill) failed: " + std::string(strerror(errno)));
    }
    std::cout << "[Reader] Data acquired.\n";

    // Read the message from shared memory
    // Use message_len to construct the string, avoiding uninitialized parts of the buffer
    std::string msg(shared_buffer_->message, shared_buffer_->message_len);
    std::cout << "[Reader] Read: \"" << msg << "\"\n";

    // Signal that the slot is now empty (increment sem_empty)
    if (sem_post(sem_empty_) == -1) {
        throw std::runtime_error("sem_post (empty) failed: " + std::string(strerror(errno)));
    }
    std::cout << "[Reader] Signaled space available.\n";
    return msg;
}

void SharedMemoryIPC::closeResources() {
    // Unmap shared memory if it was successfully mapped
    if (shared_buffer_ != MAP_FAILED && shared_buffer_ != nullptr) {
        if (munmap(shared_buffer_, sizeof(SharedMessageBuffer)) == -1) {
            std::cerr << "Warning: munmap failed for " << SHM_NAME << ": " << strerror(errno) << "\n";
        }
        shared_buffer_ = nullptr; // Reset pointer
    }
    // Close shared memory file descriptor if it was opened
    if (shm_fd_ != -1) {
        if (close(shm_fd_) == -1) {
            std::cerr << "Warning: close shm_fd failed for " << SHM_NAME << ": " << strerror(errno) << "\n";
        }
        shm_fd_ = -1; // Reset FD
    }
    // Close semaphores if they were opened
    if (sem_fill_ != SEM_FAILED) {
        if (sem_close(sem_fill_) == -1) {
            std::cerr << "Warning: sem_close (fill) failed for " << SEM_FILL_NAME << ": " << strerror(errno) << "\n";
        }
        sem_fill_ = SEM_FAILED; // Reset semaphore pointer
    }
    if (sem_empty_ != SEM_FAILED) {
        if (sem_close(sem_empty_) == -1) {
            std::cerr << "Warning: sem_close (empty) failed for " << SEM_EMPTY_NAME << ": " << strerror(errno) << "\n";
        }
        sem_empty_ = SEM_FAILED; // Reset semaphore pointer
    }
}

void SharedMemoryIPC::cleanup() {
    // Only the designated creator process should unlink shared resources
    // to avoid race conditions or attempting to unlink non-existent resources.
    if (is_creator_) {
        std::cout << "[Creator] Performing cleanup (unlinking shared memory and semaphores).\n";
        if (shm_unlink(SHM_NAME) == -1) {
            std::cerr << "Warning: shm_unlink failed for " << SHM_NAME << ": " << strerror(errno) << "\n";
        } else {
            std::cout << "[Creator] Shared memory '" << SHM_NAME << "' unlinked.\n";
        }
        if (sem_unlink(SEM_FILL_NAME) == -1) {
            std::cerr << "Warning: sem_unlink (fill) failed for " << SEM_FILL_NAME << ": " << strerror(errno) << "\n";
        } else {
            std::cout << "[Creator] Semaphore '" << SEM_FILL_NAME << "' unlinked.\n";
        }
        if (sem_unlink(SEM_EMPTY_NAME) == -1) {
            std::cerr << "Warning: sem_unlink (empty) failed for " << SEM_EMPTY_NAME << ": " << strerror(errno) << "\n";
        } else {
            std::cout << "[Creator] Semaphore '" << SEM_EMPTY_NAME << "' unlinked.\n";
        }
    } else {
        std::cout << "[Attacher] Not performing cleanup as not the creator.\n";
    }
}

// --- Main function for demonstration ---
int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <creator|attacher>\n";
        return 1;
    }

    std::string role = argv[1];
    bool is_creator = (role == "creator");

    try {
        // Create an instance of the IPC manager
        SharedMemoryIPC ipc_manager(is_creator);

        if (is_creator) {
            std::cout << "\n--- Creator Process Actions ---\n";
            // Creator writes a message
            ipc_manager.writeMessage("Hello from Creator!");
            sleep(1); // Give attacher a chance to start and wait for the message

            // Creator reads a message (from attacher)
            ipc_manager.readMessage();

            // Creator writes another message
            ipc_manager.writeMessage("Creator sending a second message.");
            sleep(1);

            // Creator reads another message (from attacher)
            ipc_manager.readMessage();

            std::cout << "\nCreator finished its communication. Waiting a bit before cleanup...\n";
            sleep(2); // Give attacher time to finish its last read/write

            ipc_manager.cleanup(); // Creator is responsible for unlinking resources
        } else { // Attacher process
            std::cout << "\n--- Attacher Process Actions ---\n";
            sleep(1); // Give creator a chance to initialize and write the first message

            // Attacher reads a message (from creator)
            ipc_manager.readMessage();

            // Attacher writes a message
            ipc_manager.writeMessage("Greetings from Attacher!");
            sleep(1);

            // Attacher reads another message (from creator)
            ipc_manager.readMessage();

            // Attacher writes a final message
            ipc_manager.writeMessage("Attacher signing off!");

            std::cout << "\nAttacher finished its communication.\n";
            // Attacher does not call cleanup, as the creator handles it.
        }
    } catch (const std::runtime_error& e) {
        std::cerr << "Process failed: " << e.what() << "\n";
        return 1;
    }

    return 0;
}