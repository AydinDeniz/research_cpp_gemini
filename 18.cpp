#include <iostream> // For standard input/output
#include <string>   // For std::string example
#include <algorithm> // For std::max (not strictly needed but useful for height calc)

// --- 1. Node Structure (Templated) ---
// Represents a single node in the Binary Search Tree.
template <typename T>
struct Node {
    T data;
    Node* left;
    Node* right;

    // Constructor to initialize a new node
    Node(T val) : data(val), left(nullptr), right(nullptr) {}
};

// --- 2. BinarySearchTree Class (Templated) ---
template <typename T>
class BinarySearchTree {
private:
    Node<T>* root; // Pointer to the root of the tree

    // --- Private Helper Functions (for recursive operations) ---

    // Helper for inserting a value into the tree
    Node<T>* _insert(Node<T>* node, T value) {
        // If the current node is null, we've found the insertion point
        if (node == nullptr) {
            return new Node<T>(value);
        }

        // If value is less than current node's data, go left
        if (value < node->data) {
            node->left = _insert(node->left, value);
        }
        // If value is greater than current node's data, go right
        else if (value > node->data) {
            node->right = _insert(node->right, value);
        }
        // If value is equal, it's a duplicate (we'll ignore duplicates for simplicity)
        // You could also handle duplicates by storing them in a list at the node,
        // or by allowing them to go to one side (e.g., always right).
        return node; // Return the (possibly updated) current node
    }

    // Helper for searching a value in the tree
    bool _search(Node<T>* node, T value) const {
        // If node is null, value is not found
        if (node == nullptr) {
            return false;
        }
        // If value matches current node's data, found!
        if (value == node->data) {
            return true;
        }
        // If value is less, search in the left subtree
        else if (value < node->data) {
            return _search(node->left, value);
        }
        // If value is greater, search in the right subtree
        else {
            return _search(node->right, value);
        }
    }

    // Helper to find the node with the minimum value in a given subtree
    Node<T>* _findMin(Node<T>* node) const {
        if (node == nullptr) {
            return nullptr;
        }
        // The minimum value is always the leftmost node
        while (node->left != nullptr) {
            node = node->left;
        }
        return node;
    }

    // Helper for removing a value from the tree
    Node<T>* _remove(Node<T>* node, T value) {
        // Base case: If the node is null, the value is not in the tree
        if (node == nullptr) {
            return nullptr;
        }

        // Traverse the tree to find the node to be deleted
        if (value < node->data) {
            node->left = _remove(node->left, value);
        } else if (value > node->data) {
            node->right = _remove(node->right, value);
        } else { // Found the node to be deleted (value == node->data)
            // Case 1: Node has no children (leaf node) or only one child
            if (node->left == nullptr) {
                Node<T>* temp = node->right;
                delete node;
                return temp; // Return the single child (or nullptr if no child)
            } else if (node->right == nullptr) {
                Node<T>* temp = node->left;
                delete node;
                return temp; // Return the single child
            }

            // Case 3: Node has two children
            // Find the in-order successor (smallest node in the right subtree)
            Node<T>* temp = _findMin(node->right);
            // Copy the successor's data to this node
            node->data = temp->data;
            // Delete the in-order successor from its original position
            node->right = _remove(node->right, temp->data);
        }
        return node; // Return the (possibly updated) current node
    }

    // Helper for in-order traversal (prints elements in sorted order)
    void _inOrderTraversal(Node<T>* node) const {
        if (node == nullptr) {
            return;
        }
        _inOrderTraversal(node->left);      // Traverse left subtree
        std::cout << node->data << " ";     // Visit current node
        _inOrderTraversal(node->right);     // Traverse right subtree
    }

    // Helper for post-order traversal to delete all nodes (for destructor)
    void _destroyTree(Node<T>* node) {
        if (node == nullptr) {
            return;
        }
        _destroyTree(node->left);
        _destroyTree(node->right);
        delete node; // Delete node after its children are deleted
    }

public:
    // Constructor
    BinarySearchTree() : root(nullptr) {}

    // Destructor: Cleans up all allocated memory
    ~BinarySearchTree() {
        _destroyTree(root);
    }

    // --- Public Interface Functions ---

    // Inserts a value into the BST
    void insert(T value) {
        root = _insert(root, value);
    }

    // Searches for a value in the BST
    bool search(T value) const {
        return _search(root, value);
    }

    // Removes a value from the BST
    void remove(T value) {
        root = _remove(root, value);
    }

    // Prints the elements of the BST in in-order (sorted)
    void printInOrder() const {
        if (root == nullptr) {
            std::cout << "Tree is empty.\n";
            return;
        }
        std::cout << "In-order traversal: ";
        _inOrderTraversal(root);
        std::cout << "\n";
    }

    // Checks if the tree is empty
    bool isEmpty() const {
        return root == nullptr;
    }
};

// --- Main Function for Demonstration ---
int main() {
    std::cout << "--- Templated Binary Search Tree Demonstration ---\n\n";

    // --- Example 1: BST with integers ---
    std::cout << "--- Integer BST ---\n";
    BinarySearchTree<int> int_bst;

    std::cout << "Inserting values: 50, 30, 70, 20, 40, 60, 80, 75, 85, 10...\n";
    int_bst.insert(50);
    int_bst.insert(30);
    int_bst.insert(70);
    int_bst.insert(20);
    int_bst.insert(40);
    int_bst.insert(60);
    int_bst.insert(80);
    int_bst.insert(75);
    int_bst.insert(85);
    int_bst.insert(10);
    int_bst.insert(50); // Duplicate, should be ignored

    int_bst.printInOrder(); // Expected: 10 20 30 40 50 60 70 75 80 85

    std::cout << "\nSearching for 40: " << (int_bst.search(40) ? "Found" : "Not Found") << "\n"; // Found
    std::cout << "Searching for 99: " << (int_bst.search(99) ? "Found" : "Not Found") << "\n"; // Not Found

    std::cout << "\nRemoving 20 (leaf node)...\n";
    int_bst.remove(20);
    int_bst.printInOrder(); // Expected: 10 30 40 50 60 70 75 80 85

    std::cout << "Removing 70 (node with two children)...\n";
    int_bst.remove(70);
    int_bst.printInOrder(); // Expected: 10 30 40 50 60 75 80 85 (75 replaces 70)

    std::cout << "Removing 30 (node with one child)...\n";
    int_bst.remove(30);
    int_bst.printInOrder(); // Expected: 10 40 50 60 75 80 85 (40 replaces 30)

    std::cout << "Removing 50 (root node)...\n";
    int_bst.remove(50);
    int_bst.printInOrder(); // Expected: 10 40 60 75 80 85 (60 replaces 50)

    std::cout << "Searching for 50 after removal: " << (int_bst.search(50) ? "Found" : "Not Found") << "\n"; // Not Found

    // --- Example 2: BST with strings ---
    std::cout << "\n--- String BST ---\n";
    BinarySearchTree<std::string> string_bst;

    std::cout << "Inserting values: \"Siemens\", \"GPT\", \"C++\", \"Engineer\", \"Automation\", \"Productivity\"...\n";
    string_bst.insert("Siemens");
    string_bst.insert("GPT");
    string_bst.insert("C++");
    string_bst.insert("Engineer");
    string_bst.insert("Automation");
    string_bst.insert("Productivity");

    string_bst.printInOrder(); // Expected: Automation C++ Engineer GPT Productivity Siemens

    std::cout << "\nSearching for \"Siemens\": " << (string_bst.search("Siemens") ? "Found" : "Not Found") << "\n"; // Found
    std::cout << "Searching for \"Innovation\": " << (string_bst.search("Innovation") ? "Found" : "Not Found") << "\n"; // Not Found

    std::cout << "\nRemoving \"GPT\"...\n";
    string_bst.remove("GPT");
    string_bst.printInOrder(); // Expected: Automation C++ Engineer Productivity Siemens

    std::cout << "\n--- End of Demonstration ---\n";

    return 0;
}