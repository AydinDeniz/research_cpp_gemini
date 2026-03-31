#include <iostream>     // For standard input/output (std::cout, std::cerr)
#include <fstream>      // For file stream operations (std::ifstream, std::ofstream)
#include <string>       // For std::string, std::stoi
#include <sstream>      // For std::stringstream (to split string)
#include <queue>        // For std::queue (to hold tokens for deserialization)
#include <stdexcept>    // For std::runtime_error (optional, for more robust error handling)

// Define the TreeNode structure
struct TreeNode {
    int val;
    TreeNode *left;
    TreeNode *right;

    // Constructor to initialize a new node
    TreeNode(int x) : val(x), left(nullptr), right(nullptr) {}
};

// Constants for serialization/deserialization
const std::string NULL_MARKER = "#"; // Represents a null child in the serialized string
const char DELIMITER = ' ';          // Separator between node values/markers
const std::string FILENAME = "binary_tree.txt"; // Name of the file for serialization

// --- Helper Functions ---

/**
 * @brief Performs an in-order traversal of the tree and prints node values.
 *        Used to verify the tree structure.
 * @param node The current node to process.
 */
void print_inorder(TreeNode* node) {
    if (!node) {
        return;
    }
    print_inorder(node->left);
    std::cout << node->val << " ";
    print_inorder(node->right);
}

/**
 * @brief Recursively deletes all nodes in the tree to free memory.
 * @param node The current node to delete.
 */
void delete_tree(TreeNode* node) {
    if (!node) {
        return;
    }
    delete_tree(node->left);
    delete_tree(node->right);
    delete node; // Delete the current node after its children
}

// --- Serialization ---

/**
 * @brief Recursive helper function for serializing the binary tree using pre-order traversal.
 * @param node The current node to serialize.
 * @param out The output file stream to write to.
 */
void serialize_tree_helper(TreeNode* node, std::ofstream& out) {
    if (!node) {
        out << NULL_MARKER << DELIMITER; // Write null marker for empty nodes
        return;
    }
    out << node->val << DELIMITER; // Write current node's value
    serialize_tree_helper(node->left, out); // Recurse for left child
    serialize_tree_helper(node->right, out); // Recurse for right child
}

/**
 * @brief Serializes a binary tree to a specified file.
 * @param root The root of the binary tree.
 * @param filename The name of the file to write the serialized tree to.
 * @return True if serialization was successful, false otherwise.
 */
bool serialize_tree(TreeNode* root, const std::string& filename) {
    std::ofstream outfile(filename);
    if (!outfile.is_open()) {
        std::cerr << "Error: Could not open file for writing: " << filename << std::endl;
        return false;
    }
    serialize_tree_helper(root, outfile);
    outfile.close();
    return true;
}

// --- Deserialization ---

/**
 * @brief Recursive helper function for deserializing the binary tree.
 *        It consumes tokens from the queue in pre-order.
 * @param nodes_data A queue containing the serialized node values and null markers.
 * @return The root of the reconstructed subtree.
 */
TreeNode* deserialize_tree_helper(std::queue<std::string>& nodes_data) {
    if (nodes_data.empty()) {
        // This should ideally not happen if the serialized data is well-formed.
        // It might indicate an issue with the input data or parsing.
        return nullptr;
    }

    std::string val_str = nodes_data.front(); // Get the next token
    nodes_data.pop(); // Remove it from the queue

    if (val_str == NULL_MARKER) {
        return nullptr; // If it's a null marker, this branch ends
    }

    // Otherwise, create a new node with the value
    TreeNode* node = new TreeNode(std::stoi(val_str));
    // Recursively build the left and right subtrees
    node->left = deserialize_tree_helper(nodes_data);
    node->right = deserialize_tree_helper(nodes_data);

    return node;
}

/**
 * @brief Deserializes a binary tree from a specified file.
 * @param filename The name of the file to read the serialized tree from.
 * @return The root of the reconstructed binary tree, or nullptr if deserialization fails.
 */
TreeNode* deserialize_tree(const std::string& filename) {
    std::ifstream infile(filename);
    if (!infile.is_open()) {
        std::cerr << "Error: Could not open file for reading: " << filename << std::endl;
        return nullptr;
    }

    std::string line;
    std::getline(infile, line); // Read the entire serialized string from the file
    infile.close();

    if (line.empty()) {
        std::cout << "File is empty or no data to deserialize.\n";
        return nullptr;
    }

    // Split the string by the DELIMITER and populate a queue with tokens
    std::queue<std::string> nodes_data;
    std::stringstream ss(line);
    std::string token;
    while (std::getline(ss, token, DELIMITER)) {
        if (!token.empty()) { // Ensure no empty tokens are added (e.g., from trailing delimiters)
            nodes_data.push(token);
        }
    }
    
    if (nodes_data.empty()) {
        std::cout << "No valid tokens found in the file for deserialization.\n";
        return nullptr;
    }

    // Start the recursive deserialization process
    return deserialize_tree_helper(nodes_data);
}

// --- Main Demonstration ---
int main() {
    std::cout << "--- Binary Tree Serialization and Deserialization ---\n\n";

    // 1. Create a sample binary tree
    // Structure:
    //       1
    //      / \
    //     2   3
    //    /     \
    //   4       5
    //  / \
    // 6   7
    TreeNode* root = new TreeNode(1);
    root->left = new TreeNode(2);
    root->right = new TreeNode(3);
    root->left->left = new TreeNode(4);
    root->right->right = new TreeNode(5);
    root->left->left->left = new TreeNode(6);
    root->left->left->right = new TreeNode(7);


    std::cout << "Original Tree (In-order traversal): ";
    print_inorder(root);
    std::cout << std::endl;

    // 2. Serialize the tree to a file
    std::cout << "\nSerializing tree to '" << FILENAME << "'...\n";
    if (serialize_tree(root, FILENAME)) {
        std::cout << "Serialization successful.\n";
    } else {
        std::cerr << "Serialization failed. Aborting.\n";
        delete_tree(root); // Clean up original tree
        return 1;
    }

    // 3. Deserialize the tree from the file
    std::cout << "\nDeserializing tree from '" << FILENAME << "'...\n";
    TreeNode* reconstructed_root = deserialize_tree(FILENAME);

    if (reconstructed_root) {
        std::cout << "Deserialization successful.\n";
        std::cout << "Reconstructed Tree (In-order traversal): ";
        print_inorder(reconstructed_root);
        std::cout << std::endl;
    } else {
        std::cerr << "Deserialization failed. Aborting.\n";
        delete_tree(root); // Clean up original tree
        return 1;
    }

    // 4. Verification
    std::cout << "\n--- Verification ---\n";
    std::cout << "If the 'Original Tree' and 'Reconstructed Tree' in-order traversals match, "
              << "the serialization and deserialization were successful.\n";

    // 5. Clean up memory
    std::cout << "\nCleaning up memory...\n";
    delete_tree(root); // Delete the original tree
    delete_tree(reconstructed_root); // Delete the reconstructed tree
    std::cout << "Memory cleaned.\n";

    std::cout << "\n--- End of Demonstration ---\n";

    return 0;
}