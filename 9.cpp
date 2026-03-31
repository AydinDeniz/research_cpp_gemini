#include <iostream> // For input/output operations

// Define the structure for a singly linked list node
struct ListNode {
    int val;        // Value stored in the node
    ListNode* next; // Pointer to the next node in the list

    // Constructor to initialize a new node
    ListNode(int x) : val(x), next(nullptr) {}
};

/**
 * @brief Merges two sorted singly linked lists into a single sorted list.
 *
 * This function takes two sorted linked lists and combines them into one
 * new sorted linked list. It does this by iteratively comparing the values
 * of the current nodes from both lists and appending the smaller one to
 * the merged list.
 *
 * @param l1 A pointer to the head of the first sorted linked list.
 * @param l2 A pointer to the head of the second sorted linked list.
 * @return A pointer to the head of the new merged sorted linked list.
 */
ListNode* mergeTwoLists(ListNode* l1, ListNode* l2) {
    // Handle edge cases where one or both lists are empty
    if (l1 == nullptr) {
        return l2;
    }
    if (l2 == nullptr) {
        return l1;
    }

    // Create a dummy head node for the merged list.
    // This simplifies the logic, especially for handling the very first node.
    ListNode dummyHead(0);
    ListNode* currentMerged = &dummyHead; // Pointer to the last node of the merged list

    // Iterate while both lists have nodes
    while (l1 != nullptr && l2 != nullptr) {
        if (l1->val <= l2->val) {
            currentMerged->next = l1;   // Append node from l1
            l1 = l1->next;               // Move l1's pointer forward
        } else {
            currentMerged->next = l2;   // Append node from l2
            l2 = l2->next;               // Move l2's pointer forward
        }
        currentMerged = currentMerged->next; // Move merged list's pointer forward
    }

    // If one list still has remaining elements, append them to the merged list.
    // Since both input lists are sorted, the remaining elements are already sorted.
    if (l1 != nullptr) {
        currentMerged->next = l1;
    } else if (l2 != nullptr) {
        currentMerged->next = l2;
    }

    // The actual head of the merged list is the node after the dummyHead.
    return dummyHead.next;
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
    std::cout << "--- Merging Two Sorted Linked Lists Demonstration ---\n\n";

    // --- Test Case 1: Standard merge ---
    // List 1: 1 -> 3 -> 5
    ListNode* l1_1 = new ListNode(1);
    l1_1->next = new ListNode(3);
    l1_1->next->next = new ListNode(5);

    // List 2: 2 -> 4 -> 6
    ListNode* l2_1 = new ListNode(2);
    l2_1->next = new ListNode(4);
    l2_1->next->next = new ListNode(6);

    std::cout << "Test Case 1:\n";
    std::cout << "List 1: "; printList(l1_1);
    std::cout << "List 2: "; printList(l2_1);

    ListNode* mergedList1 = mergeTwoLists(l1_1, l2_1);
    std::cout << "Merged: "; printList(mergedList1);
    deleteList(mergedList1); // Clean up merged list memory
    std::cout << "\n";

    // --- Test Case 2: One list is empty ---
    // List 1: 10 -> 20
    ListNode* l1_2 = new ListNode(10);
    l1_2->next = new ListNode(20);

    // List 2: Empty
    ListNode* l2_2 = nullptr;

    std::cout << "Test Case 2 (One list empty):\n";
    std::cout << "List 1: "; printList(l1_2);
    std::cout << "List 2: "; printList(l2_2);

    ListNode* mergedList2 = mergeTwoLists(l1_2, l2_2);
    std::cout << "Merged: "; printList(mergedList2);
    deleteList(mergedList2);
    std::cout << "\n";

    // --- Test Case 3: Both lists are empty ---
    ListNode* l1_3 = nullptr;
    ListNode* l2_3 = nullptr;

    std::cout << "Test Case 3 (Both lists empty):\n";
    std::cout << "List 1: "; printList(l1_3);
    std::cout << "List 2: "; printList(l2_3);

    ListNode* mergedList3 = mergeTwoLists(l1_3, l2_3);
    std::cout << "Merged: "; printList(mergedList3);
    deleteList(mergedList3);
    std::cout << "\n";

    // --- Test Case 4: Lists with different lengths and values ---
    // List 1: 1 -> 2 -> 7 -> 8
    ListNode* l1_4 = new ListNode(1);
    l1_4->next = new ListNode(2);
    l1_4->next->next = new ListNode(7);
    l1_4->next->next->next = new ListNode(8);

    // List 2: 3 -> 4 -> 5 -> 6 -> 9
    ListNode* l2_4 = new ListNode(3);
    l2_4->next = new ListNode(4);
    l2_4->next->next = new ListNode(5);
    l2_4->next->next->next = new ListNode(6);
    l2_4->next->next->next->next = new ListNode(9);

    std::cout << "Test Case 4 (Different lengths/values):\n";
    std::cout << "List 1: "; printList(l1_4);
    std::cout << "List 2: "; printList(l2_4);

    ListNode* mergedList4 = mergeTwoLists(l1_4, l2_4);
    std::cout << "Merged: "; printList(mergedList4);
    deleteList(mergedList4);
    std::cout << "\n";

    std::cout << "--- End of Demonstration ---\n";

    return 0;
}