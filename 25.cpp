#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <string>       // For std::string
#include <vector>       // For std::vector
#include <sys/inotify.h>// For inotify_init, inotify_add_watch, inotify_rm_watch
#include <unistd.h>     // For read, close
#include <limits.h>     // For PATH_MAX (for buffer size)
#include <csignal>      // For signal handling (SIGINT)

// Define a buffer size for reading inotify events.
// Each event is a struct inotify_event plus its name.
// We allocate enough for a few events to be read at once.
#define EVENT_BUF_LEN (1024 * (sizeof(struct inotify_event) + NAME_MAX + 1))

// Global variables for inotify file descriptor and watch descriptor
// so they can be cleaned up by the signal handler.
int inotify_fd = -1;
int watch_descriptor = -1;

// Signal handler for graceful exit (e.g., Ctrl+C)
void signal_handler(int signum) {
    std::cout << "\nReceived signal " << signum << ". Exiting gracefully...\n";
    if (watch_descriptor != -1) {
        inotify_rm_watch(inotify_fd, watch_descriptor);
    }
    if (inotify_fd != -1) {
        close(inotify_fd);
    }
    exit(signum);
}

int main(int argc, char* argv[]) {
    std::cout << "--- Linux Directory Watcher (inotify) ---\n\n";

    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <directory_to_watch>\n";
        return 1;
    }

    std::string directory_to_watch = argv[1];
    char buffer[EVENT_BUF_LEN];

    // Register signal handler for Ctrl+C
    std::signal(SIGINT, signal_handler);

    // 1. Initialize inotify instance
    inotify_fd = inotify_init();
    if (inotify_fd < 0) {
        perror("inotify_init");
        return 1;
    }

    // 2. Add a watch to the directory
    // IN_CREATE: A file/directory was created in the watched directory.
    // IN_DELETE: A file/directory was deleted from the watched directory.
    // IN_MOVED_FROM: A file/directory was moved out of the watched directory.
    // IN_MOVED_TO: A file/directory was moved into the watched directory.
    watch_descriptor = inotify_add_watch(inotify_fd, directory_to_watch.c_str(),
                                         IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO);
    if (watch_descriptor < 0) {
        perror("inotify_add_watch");
        close(inotify_fd);
        return 1;
    }

    std::cout << "Watching directory: '" << directory_to_watch << "' for creation, deletion, and move events.\n";
    std::cout << "Press Ctrl+C to stop.\n\n";

    // 3. Loop indefinitely to read events
    while (true) {
        // Read events from the inotify file descriptor.
        // This call blocks until an event occurs.
        ssize_t length = read(inotify_fd, buffer, EVENT_BUF_LEN);
        if (length < 0) {
            perror("read");
            signal_handler(1); // Simulate error exit
        }

        // Process all events in the buffer
        ssize_t i = 0;
        while (i < length) {
            struct inotify_event* event = (struct inotify_event*)&buffer[i];

            std::string event_type;
            if (event->mask & IN_CREATE) {
                event_type = "CREATED";
            } else if (event->mask & IN_DELETE) {
                event_type = "DELETED";
            } else if (event->mask & IN_MOVED_FROM) {
                event_type = "MOVED_FROM";
            } else if (event->mask & IN_MOVED_TO) {
                event_type = "MOVED_TO";
            } else {
                event_type = "UNKNOWN_EVENT";
            }

            if (event->len) { // Event has a name associated with it
                std::cout << "[" << event_type << "] " << event->name << "\n";
            } else { // Event is for the directory itself (e.g., directory deleted)
                std::cout << "[" << event_type << "] (on watched directory itself)\n";
            }

            i += sizeof(struct inotify_event) + event->len;
        }
    }

    // Cleanup (though signal_handler should catch Ctrl+C)
    inotify_rm_watch(inotify_fd, watch_descriptor);
    close(inotify_fd);

    return 0;
}