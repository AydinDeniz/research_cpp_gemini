#include <iostream> // For input/output operations

// Define the structure for a singly linked list node
struct ListNode {
    int val;        // Value stored in the node
    ListNode* next; // Pointer to the next node in the list

    // Constructor to initialize a new node
    ListNode(int x) : val(x), next(nullptr) {}
};

/**
 * @brief Reverses a singly linked list in place.
 *
 * This function iterates through the list, changing the 'next' pointer
 * of each node to point to its previous node. It uses three pointers:
 * 'prev', 'current', and 'next_node' to keep track of the nodes.
 *
 * @param head A pointer to the head of the linked list.
 * @return A pointer to the new head of the reversed linked list.
 */
ListNode* reverseList(ListNode* head) {
    ListNode* prev = nullptr;    // Pointer to the previous node, initially null
    ListNode* current = head;    // Pointer to the current node, starts at the head
    ListNode* next_node = nullptr; // Pointer to temporarily store the next node

    // Iterate through the list until 'current' becomes null
    while (current != nullptr) {
        // 1. Store the next node before modifying current->next
        next_node = current->next;

        // 2. Reverse the current node's pointer
        // Make current->next point to the previous node
        current->next = prev;

        // 3. Move 'prev' and 'current' one step forward
        // 'prev' becomes the current node (which is now reversed)
        prev = current;
        // 'current' moves to the next original node
        current = next_node;
    }

    // When the loop finishes, 'prev' will be pointing to the last node
    // of the original list, which is the new head of the reversed list.
    return prev;
}

/**
 * @brief Helper function to print the linked list.
 * @param head A pointer to the head of the linked list.
 */
void printList(ListNode* head) {
    ListNode* temp = head;
    while (temp != nullptr) {
        std::cout << temp->val;
        if (temp->next != nullptr) {
            std::cout << " -> ";
        }
        temp = temp->next;
    }
    std::cout << std::endl;
}

/**
 * @brief Helper function to clean up the linked list memory.
 * @param head A pointer to the head of the linked list.
 */
void deleteList(ListNode* head) {
    ListNode* current = head;
    while (current != nullptr) {
        ListNode* next = current->next;
        delete current;
        current = next;
    }
}

// --- Main function for demonstration ---
int main() {
    std::cout << "--- Linked List Reversal Demonstration ---\n\n";

    // Create an example linked list: 1 -> 2 -> 3 -> 4 -> 5
    ListNode* head = new ListNode(1);
    head->next = new ListNode(2);
    head->next->next = new ListNode(3);
    head->next->next->next = new ListNode(4);
    head->next->next->next->next = new ListNode(5);

    std::cout << "Original List: ";
    printList(head);

    // Reverse the list
    head = reverseList(head);

    std::cout << "Reversed List: ";
    printList(head);

    // --- Test with an empty list ---
    std::cout << "\nTesting with an empty list:\n";
    ListNode* emptyHead = nullptr;
    std::cout << "Original Empty List: ";
    printList(emptyHead);
    emptyHead = reverseList(emptyHead);
    std::cout << "Reversed Empty List: ";
    printList(emptyHead);

    // --- Test with a single-node list ---
    std::cout << "\nTesting with a single-node list:\n";
    ListNode* singleNodeHead = new ListNode(100);
    std::cout << "Original Single-Node List: ";
    printList(singleNodeHead);
    singleNodeHead = reverseList(singleNodeHead);
    std::cout << "Reversed Single-Node List: ";
    printList(singleNodeHead);
    deleteList(singleNodeHead); // Clean up

    // Clean up memory for the first list
    deleteList(head);

    std::cout << "\n--- End of Demonstration ---\n";

    return 0;
}