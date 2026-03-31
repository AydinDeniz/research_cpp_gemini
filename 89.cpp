#include <iostream>
#include <vector>
#include <chrono>
#include <thread>
#include <string>
#include <mutex>
#include <atomic>

// --- Windows-specific headers ---
#ifdef _WIN32
#include <windows.h>
#include <winuser.h> // For keyboard and mouse events
#else
#error "This solution is Windows-specific. Keyboard/mouse automation requires OS-specific APIs."
#endif

// Global variables for the hook procedures (needed because hooks are C-style callbacks)
// We'll use a pointer to the InputRecorder instance to access its members.
static class InputRecorder* g_input_recorder = nullptr;
static HHOOK g_keyboard_hook = nullptr;
static HHOOK g_mouse_hook = nullptr;

// Mutex to protect access to the recorded events vector
static std::mutex g_events_mutex;

// --- InputEvent Structure ---
enum class EventType {
    KEYBOARD,
    MOUSE_MOVE,
    MOUSE_DOWN,
    MOUSE_UP,
    MOUSE_WHEEL
};

struct InputEvent {
    EventType type;
    long long timestamp_ms; // Time in milliseconds since recording started

    // Keyboard event data
    DWORD vkCode;
    DWORD scanCode;
    DWORD kbd_flags; // LLKHF_EXTENDED, LLKHF_INJECTED, etc.

    // Mouse event data
    LONG x;
    LONG y;
    DWORD mouse_data; // For mouse wheel, XBUTTON1/2
    DWORD mouse_flags; // MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_MOVE, etc.
};

// --- InputRecorder Class ---
class InputRecorder {
public:
    InputRecorder() : is_recording_(false) {
        g_input_recorder = this; // Set global pointer to this instance
    }

    ~InputRecorder() {
        stop_recording(); // Ensure hooks are uninstalled
        g_input_recorder = nullptr;
    }

    /**
     * @brief Starts recording keyboard and mouse events.
     * @return True if recording started successfully, false otherwise.
     */
    bool start_recording() {
        std::lock_guard<std::mutex> lock(g_events_mutex);
        if (is_recording_) {
            std::cout << "[Recorder]: Already recording.\n";
            return false;
        }

        events_.clear();
        start_time_ = std::chrono::steady_clock::now();
        is_recording_ = true;

        // Install low-level keyboard hook
        g_keyboard_hook = SetWindowsHookEx(WH_KEYBOARD_LL, _KeyboardHookProc, GetModuleHandle(NULL), 0);
        if (!g_keyboard_hook) {
            std::cerr << "[Recorder]: Failed to install keyboard hook. Error: " << GetLastError() << std::endl;
            is_recording_ = false;
            return false;
        }

        // Install low-level mouse hook
        g_mouse_hook = SetWindowsHookEx(WH_MOUSE_LL, _MouseHookProc, GetModuleHandle(NULL), 0);
        if (!g_mouse_hook) {
            std::cerr << "[Recorder]: Failed to install mouse hook. Error: " << GetLastError() << std::endl;
            UnhookWindowsHookEx(g_keyboard_hook); // Uninstall keyboard hook if mouse hook fails
            g_keyboard_hook = nullptr;
            is_recording_ = false;
            return false;
        }

        std::cout << "[Recorder]: Recording started. Perform actions now...\n";
        return true;
    }

    /**
     * @brief Stops recording events.
     */
    void stop_recording() {
        std::lock_guard<std::mutex> lock(g_events_mutex);
        if (!is_recording_) {
            return;
        }

        is_recording_ = false;

        if (g_keyboard_hook) {
            UnhookWindowsHookEx(g_keyboard_hook);
            g_keyboard_hook = nullptr;
        }
        if (g_mouse_hook) {
            UnhookWindowsHookEx(g_mouse_hook);
            g_mouse_hook = nullptr;
        }
        std::cout << "[Recorder]: Recording stopped. " << events_.size() << " events recorded.\n";
    }

    /**
     * @brief Replays the recorded events.
     */
    void replay() const {
        if (events_.empty()) {
            std::cout << "[Recorder]: No events to replay.\n";
            return;
        }

        std::cout << "[Recorder]: Replaying events...\n";
        long long prev_timestamp_ms = 0;
        for (const auto& event : events_) {
            // Calculate delay from previous event
            long long delay_ms = event.timestamp_ms - prev_timestamp_ms;
            if (delay_ms > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
            }

            // Prepare INPUT structure for SendInput
            INPUT input = {0};

            if (event.type == EventType::KEYBOARD) {
                input.type = INPUT_KEYBOARD;
                input.ki.wVk = event.vkCode;
                input.ki.dwFlags = (event.kbd_flags & LLKHF_UP) ? KEYEVENTF_KEYUP : 0; // Key up/down
                SendInput(1, &input, sizeof(INPUT));
            } else { // Mouse events
                input.type = INPUT_MOUSE;
                // Mouse movement needs absolute coordinates.
                // Map current screen coordinates to 0-65535 range.
                // GetSystemMetrics(SM_CXSCREEN) and SM_CYSCREEN give screen resolution.
                if (event.type == EventType::MOUSE_MOVE) {
                    input.mi.dx = (event.x * 65535) / GetSystemMetrics(SM_CXSCREEN);
                    input.mi.dy = (event.y * 65535) / GetSystemMetrics(SM_CYSCREEN);
                    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
                } else if (event.type == EventType::MOUSE_DOWN) {
                    if (event.mouse_flags == RI_MOUSE_LEFT_BUTTON_DOWN) input.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                    else if (event.mouse_flags == RI_MOUSE_RIGHT_BUTTON_DOWN) input.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
                    else if (event.mouse_flags == RI_MOUSE_MIDDLE_BUTTON_DOWN) input.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN;
                    // Add other buttons if needed
                } else if (event.type == EventType::MOUSE_UP) {
                    if (event.mouse_flags == RI_MOUSE_LEFT_BUTTON_UP) input.mi.dwFlags = MOUSEEVENTF_LEFTUP;
                    else if (event.mouse_flags == RI_MOUSE_RIGHT_BUTTON_UP) input.mi.dwFlags = MOUSEEVENTF_RIGHTUP;
                    else if (event.mouse_flags == RI_MOUSE_MIDDLE_BUTTON_UP) input.mi.dwFlags = MOUSEEVENTF_MIDDLEUP;
                    // Add other buttons if needed
                } else if (event.type == EventType::MOUSE_WHEEL) {
                    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
                    input.mi.mouseData = event.mouse_data; // Wheel delta
                }
                SendInput(1, &input, sizeof(INPUT));
            }
            prev_timestamp_ms = event.timestamp_ms;
        }
        std::cout << "[Recorder]: Replay finished.\n";
    }

    /**
     * @brief Checks if recording is currently active.
     * @return True if recording, false otherwise.
     */
    bool is_recording() const {
        return is_recording_;
    }

private:
    std::vector<InputEvent> events_;
    std::atomic<bool> is_recording_;
    std::chrono::steady_clock::time_point start_time_;

    // --- Static Hook Callbacks ---
    // These must be static or global functions to be compatible with SetWindowsHookEx.
    // They access the InputRecorder instance via the global g_input_recorder pointer.

    static LRESULT CALLBACK _KeyboardHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
        if (nCode >= 0 && g_input_recorder && g_input_recorder->is_recording()) {
            KBDLLHOOKSTRUCT* pKBDLLHookStruct = (KBDLLHOOKSTRUCT*)lParam;
            InputEvent event;
            event.type = EventType::KEYBOARD;
            event.timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - g_input_recorder->start_time_).count();
            event.vkCode = pKBDLLHookStruct->vkCode;
            event.scanCode = pKBDLLHookStruct->scanCode;
            event.kbd_flags = pKBDLLHookStruct->flags;

            // Only record key down and key up events, not system messages
            if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN ||
                wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
                std::lock_guard<std::mutex> lock(g_events_mutex);
                g_input_recorder->events_.push_back(event);
                // std::cout << "Recorded Key: " << pKBDLLHookStruct->vkCode << " (" << (wParam == WM_KEYDOWN ? "DOWN" : "UP") << ")\n";
            }
        }
        return CallNextHookEx(g_keyboard_hook, nCode, wParam, lParam);
    }

    static LRESULT CALLBACK _MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
        if (nCode >= 0 && g_input_recorder && g_input_recorder->is_recording()) {
            MSLLHOOKSTRUCT* pMSLLHookStruct = (MSLLHOOKSTRUCT*)lParam;
            InputEvent event;
            event.timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - g_input_recorder->start_time_).count();
            event.x = pMSLLHookStruct->pt.x;
            event.y = pMSLLHookStruct->pt.y;
            event.mouse_data = pMSLLHookStruct->mouseData;
            event.mouse_flags = 0; // Not directly used for replay flags, but good to store

            std::lock_guard<std::mutex> lock(g_events_mutex);
            switch (wParam) {
                case WM_MOUSEMOVE:
                    event.type = EventType::MOUSE_MOVE;
                    g_input_recorder->events_.push_back(event);
                    // std::cout << "Recorded Mouse Move: (" << event.x << "," << event.y << ")\n";
                    break;
                case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
                    event.type = EventType::MOUSE_DOWN;
                    event.mouse_flags = (wParam == WM_LBUTTONDOWN) ? RI_MOUSE_LEFT_BUTTON_DOWN :
                                        ((wParam == WM_RBUTTONDOWN) ? RI_MOUSE_RIGHT_BUTTON_DOWN : RI_MOUSE_MIDDLE_BUTTON_DOWN);
                    g_input_recorder->events_.push_back(event);
                    // std::cout << "Recorded Mouse Down: " << wParam << "\n";
                    break;
                case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
                    event.type = EventType::MOUSE_UP;
                    event.mouse_flags = (wParam == WM_LBUTTONUP) ? RI_MOUSE_LEFT_BUTTON_UP :
                                        ((wParam == WM_RBUTTONUP) ? RI_MOUSE_RIGHT_BUTTON_UP : RI_MOUSE_MIDDLE_BUTTON_UP);
                    g_input_recorder->events_.push_back(event);
                    // std::cout << "Recorded Mouse Up: " << wParam << "\n";
                    break;
                case WM_MOUSEWHEEL:
                    event.type = EventType::MOUSE_WHEEL;
                    g_input_recorder->events_.push_back(event);
                    // std::cout << "Recorded Mouse Wheel: " << GET_WHEEL_DELTA_WPARAM(event.mouse_data) << "\n";
                    break;
                // Add other mouse events (e.g., XBUTTON) if needed
            }
        }
        return CallNextHookEx(g_mouse_hook, nCode, wParam, lParam);
    }
};

int main() {
    std::cout << "--- SiemensGPT Input Recorder & Replayer (Windows) ---\n\n";
    std::cout << "WARNING: This program uses Windows global hooks and SendInput.\n";
    std::cout << "It might require Administrator privileges to run correctly.\n";
    std::cout << "Be prepared to terminate the program if replay goes wrong (e.g., Ctrl+Alt+Del).\n\n";

    InputRecorder recorder;

    std::cout << "Press Enter to START RECORDING for 10 seconds. Perform keyboard and mouse actions.\n";
    std::cin.ignore();

    if (recorder.start_recording()) {
        std::this_thread::sleep_for(std::chrono::seconds(10)); // Record for 10 seconds
        recorder.stop_recording();
    } else {
        std::cerr << "Failed to start recording. Exiting.\n";
        return 1;
    }

    std::cout << "\nPress Enter to START REPLAYING the recorded actions.\n";
    std::cout << "Move your mouse to a safe area (e.g., Notepad) before replaying.\n";
    std::cin.ignore();

    recorder.replay();

    std::cout << "\n--- Demo Complete ---\n";
    return 0;
}