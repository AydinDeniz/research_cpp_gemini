#include <iostream>         // For standard input/output (std::cout, std::cerr)
#include <vector>           // For std::vector
#include <thread>           // For std::thread
#include <mutex>            // For std::mutex, std::lock_guard
#include <random>           // For std::random_device, std::mt19937, std::uniform_real_distribution, std::uniform_int_distribution
#include <chrono>           // For std::chrono::milliseconds
#include <numeric>          // For std::accumulate
#include <iomanip>          // For std::fixed, std::setprecision
#include <cmath>            // For std::abs (for floating-point comparison)
#include <functional>       // For std::ref

// --- 1. BankAccount Class ---
// Represents a single bank account with a balance and a mutex for protection.
class BankAccount {
private:
    double balance;
    mutable std::mutex mtx; // Mutex to protect the balance from concurrent access

public:
    // Constructor
    BankAccount(double initial_balance = 0.0) : balance(initial_balance) {
        if (initial_balance < 0) {
            std::cerr << "Warning: Initial balance cannot be negative. Setting to 0.\n";
            balance = 0.0;
        }
    }

    // Deposit funds into the account.
    void deposit(double amount) {
        if (amount <= 0) {
            // In a real system, this would be an error or logged. For simulation, just ignore.
            return;
        }
        std::lock_guard<std::mutex> lock(mtx); // Acquire lock: ensures exclusive access to 'balance'
        balance += amount;
        // std::cout << "Thread " << std::this_thread::get_id() << ": Deposited " << amount << ". New balance: " << balance << "\n"; // Too noisy for large simulations
    }

    // Withdraw funds from the account. Returns true on success, false on insufficient funds.
    bool withdraw(double amount) {
        if (amount <= 0) {
            // In a real system, this would be an error or logged.
            return false;
        }
        std::lock_guard<std::mutex> lock(mtx); // Acquire lock: ensures exclusive access to 'balance'
        if (balance >= amount) {
            balance -= amount;
            // std::cout << "Thread " << std::this_thread::get_id() << ": Withdrew " << amount << ". New balance: " << balance << "\n"; // Too noisy
            return true;
        } else {
            // std::cout << "Thread " << std::this_thread::get_id() << ": Insufficient funds to withdraw " << amount << ". Current balance: " << balance << "\n"; // Too noisy
            return false;
        }
    }

    // Get the current balance of the account.
    // 'const' method, but needs to acquire lock to ensure a consistent read.
    double getBalance() const {
        std::lock_guard<std::mutex> lock(mtx); // Acquire lock for reading
        return balance;
    }
};

// --- 2. Transaction Simulation Function ---
// This function will be run by each concurrent thread.
void performTransactions(BankAccount& account, int num_transactions, double max_amount,
                         std::vector<double>& thread_transactions_log) {
    // Each thread needs its own random number generator for good distribution
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_real_distribution<> amount_dist(1.0, max_amount); // Random transaction amount
    std::uniform_int_distribution<> type_dist(0, 1);              // 0 for withdraw, 1 for deposit

    for (int i = 0; i < num_transactions; ++i) {
        double amount = amount_dist(gen);
        int transaction_type = type_dist(gen);

        if (transaction_type == 0) { // Withdraw
            if (account.withdraw(amount)) {
                thread_transactions_log.push_back(-amount); // Log successful withdrawal
            }
        } else { // Deposit
            account.deposit(amount);
            thread_transactions_log.push_back(amount); // Log deposit
        }
        // Simulate some delay between transactions to increase the chance of thread interleaving
        std::this_thread::sleep_for(std::chrono::milliseconds(gen() % 10));
    }
}

// --- Main Program ---
int main() {
    std::cout << "--- Banking System Simulation ---\n\n";

    const double INITIAL_BALANCE = 1000.0;
    const int NUM_THREADS = 5;                  // Number of concurrent transaction threads
    const int TRANSACTIONS_PER_THREAD = 100;    // Number of transactions each thread performs
    const double MAX_TRANSACTION_AMOUNT = 50.0; // Maximum amount for a single transaction

    BankAccount account(INITIAL_BALANCE);
    std::cout << "Initial Account Balance: " << std::fixed << std::setprecision(2) << account.getBalance() << "\n\n";

    std::vector<std::thread> threads;
    // Each thread will maintain its own log of successful transactions.
    // This allows us to independently calculate the 'expected' final balance
    // and verify the correctness of the concurrent operations.
    std::vector<std::vector<double>> all_threads_logs(NUM_THREADS);

    // Create and launch the transaction threads
    std::cout << "Launching " << NUM_THREADS << " threads, each performing up to "
              << TRANSACTIONS_PER_THREAD << " transactions...\n";
    for (int i = 0; i < NUM_THREADS; ++i) {
        // We use std::ref to pass the BankAccount object and the specific thread's log vector
        // by reference to the thread function, as std::thread copies arguments by default.
        threads.emplace_back(performTransactions, std::ref(account),
                             TRANSACTIONS_PER_THREAD, MAX_TRANSACTION_AMOUNT,
                             std::ref(all_threads_logs[i]));
    }

    // Wait for all threads to complete their transactions
    for (std::thread& t : threads) {
        t.join();
    }

    std::cout << "\nAll threads have completed their transactions.\n";

    // Calculate the expected final balance from the transaction logs
    double total_logged_change = 0.0;
    for (const auto& log : all_threads_logs) {
        total_logged_change += std::accumulate(log.begin(), log.end(), 0.0);
    }
    double expected_final_balance = INITIAL_BALANCE + total_logged_change;

    // Print the simulation results
    std::cout << "\n--- Simulation Results ---\n";
    std::cout << "Initial Balance:          " << std::fixed << std::setprecision(2) << INITIAL_BALANCE << "\n";
    std::cout << "Total Logged Change:      " << std::fixed << std::setprecision(2) << total_logged_change << "\n";
    std::cout << "Expected Final Balance:   " << std::fixed << std::setprecision(2) << expected_final_balance << "\n";
    std::cout << "Actual Final Balance:     " << std::fixed << std::setprecision(2) << account.getBalance() << "\n";

    // Compare floating-point numbers with a small epsilon to account for precision issues
    if (std::abs(expected_final_balance - account.getBalance()) < 0.01) {
        std::cout << "Result: SUCCESS! Actual balance matches expected balance due to proper synchronization.\n";
    } else {
        std::cout << "Result: FAILURE! Actual balance DOES NOT match expected balance. This indicates a race condition or logic error.\n";
    }

    std::cout << "\n\n--- End of Banking System Simulation ---\n";

    return 0;
}