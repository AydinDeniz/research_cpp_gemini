#include <iostream>
#include <string>
#include <vector>
#include <stack>
#include <map>
#include <algorithm> // For std::remove_if
#include <cmath>     // For std::pow
#include <stdexcept> // For std::runtime_error
#include <iomanip>   // For std::fixed, std::setprecision

// --- 1. Token Structure ---
enum class TokenType {
    NUMBER,
    OPERATOR,
    PAREN_OPEN,
    PAREN_CLOSE
};

struct Token {
    TokenType type;
    std::string value;
    int precedence; // For operators
    bool right_associative; // For operators (e.g., power is right-associative)

    Token(TokenType t, const std::string& v, int p = 0, bool ra = false)
        : type(t), value(v), precedence(p), right_associative(ra) {}

    friend std::ostream& operator<<(std::ostream& os, const Token& t) {
        switch (t.type) {
            case TokenType::NUMBER: os << "NUM(" << t.value << ")"; break;
            case TokenType::OPERATOR: os << "OP(" << t.value << ")"; break;
            case TokenType::PAREN_OPEN: os << "PAREN_OPEN"; break;
            case TokenType::PAREN_CLOSE: os << "PAREN_CLOSE"; break;
        }
        return os;
    }
};

// --- 2. Tokenizer Class ---
class Tokenizer {
public:
    std::vector<Token> tokenize(const std::string& expression) {
        std::vector<Token> tokens;
        std::string cleaned_expression = expression;
        // Remove all whitespace
        cleaned_expression.erase(std::remove_if(cleaned_expression.begin(), cleaned_expression.end(), ::isspace), cleaned_expression.end());

        if (cleaned_expression.empty()) {
            throw std::runtime_error("Empty expression.");
        }

        for (size_t i = 0; i < cleaned_expression.length(); ++i) {
            char c = cleaned_expression[i];

            if (isdigit(c) || c == '.') {
                std::string num_str;
                while (i < cleaned_expression.length() && (isdigit(cleaned_expression[i]) || cleaned_expression[i] == '.')) {
                    num_str += cleaned_expression[i];
                    i++;
                }
                i--; // Adjust index as loop increments it one too many times
                tokens.emplace_back(TokenType::NUMBER, num_str);
            } else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^') {
                // Handle unary minus: if '-' is at the beginning or after an open parenthesis or another operator
                if (c == '-' && (tokens.empty() || tokens.back().type == TokenType::PAREN_OPEN || tokens.back().type == TokenType::OPERATOR)) {
                    // Treat as unary minus, e.g., -5, 1 + (-2)
                    // For simplicity, we'll convert it to 0 - number
                    // This requires a lookahead or more complex parsing.
                    // For this demo, let's assume valid expressions don't start with unary minus
                    // directly, or handle it by adding a 0.
                    // Example: "-5" -> "0-5"
                    // Example: "1+(-2)" -> "1+(0-2)"
                    // This is a simplification and might not cover all unary minus cases perfectly.
                    tokens.emplace_back(TokenType::NUMBER, "0");
                    tokens.emplace_back(TokenType::OPERATOR, "-", 2, false); // Precedence for subtraction
                } else {
                    tokens.emplace_back(TokenType::OPERATOR, std::string(1, c), get_precedence(c), is_right_associative(c));
                }
            } else if (c == '(') {
                tokens.emplace_back(TokenType::PAREN_OPEN, "(");
            } else if (c == ')') {
                tokens.emplace_back(TokenType::PAREN_CLOSE, ")");
            } else {
                throw std::runtime_error("Invalid character in expression: " + std::string(1, c));
            }
        }
        return tokens;
    }

private:
    int get_precedence(char op) const {
        if (op == '+' || op == '-') return 2;
        if (op == '*' || op == '/') return 3;
        if (op == '^') return 4;
        return 0; // Should not happen for valid operators
    }

    bool is_right_associative(char op) const {
        return op == '^';
    }
};

// --- 3. ShuntingYard Algorithm ---
class ShuntingYard {
public:
    std::vector<Token> convert_to_rpn(const std::vector<Token>& infix_tokens) {
        std::vector<Token> output_queue;
        std::stack<Token> operator_stack;

        for (const auto& token : infix_tokens) {
            switch (token.type) {
                case TokenType::NUMBER:
                    output_queue.push_back(token);
                    break;
                case TokenType::OPERATOR:
                    while (!operator_stack.empty() && operator_stack.top().type == TokenType::OPERATOR &&
                           ((!token.right_associative && token.precedence <= operator_stack.top().precedence) ||
                            (token.right_associative && token.precedence < operator_stack.top().precedence))) {
                        output_queue.push_back(operator_stack.top());
                        operator_stack.pop();
                    }
                    operator_stack.push(token);
                    break;
                case TokenType::PAREN_OPEN:
                    operator_stack.push(token);
                    break;
                case TokenType::PAREN_CLOSE:
                    while (!operator_stack.empty() && operator_stack.top().type != TokenType::PAREN_OPEN) {
                        output_queue.push_back(operator_stack.top());
                        operator_stack.pop();
                    }
                    if (operator_stack.empty() || operator_stack.top().type != TokenType::PAREN_OPEN) {
                        throw std::runtime_error("Mismatched parentheses.");
                    }
                    operator_stack.pop(); // Pop the open parenthesis
                    break;
            }
        }

        while (!operator_stack.empty()) {
            if (operator_stack.top().type == TokenType::PAREN_OPEN || operator_stack.top().type == TokenType::PAREN_CLOSE) {
                throw std::runtime_error("Mismatched parentheses.");
            }
            output_queue.push_back(operator_stack.top());
            operator_stack.pop();
        }

        return output_queue;
    }
};

// --- 4. RPN Evaluator Class ---
class RPNEvaluator {
public:
    double evaluate(const std::vector<Token>& rpn_tokens) {
        std::stack<double> operand_stack;

        for (const auto& token : rpn_tokens) {
            if (token.type == TokenType::NUMBER) {
                operand_stack.push(std::stod(token.value));
            } else if (token.type == TokenType::OPERATOR) {
                if (operand_stack.size() < 2) {
                    throw std::runtime_error("Invalid RPN expression: not enough operands for operator " + token.value);
                }
                double op2 = operand_stack.top(); operand_stack.pop();
                double op1 = operand_stack.top(); operand_stack.pop();
                double result = apply_operator(op1, op2, token.value[0]);
                operand_stack.push(result);
            } else {
                throw std::runtime_error("Invalid token type in RPN expression.");
            }
        }

        if (operand_stack.size() != 1) {
            throw std::runtime_error("Invalid RPN expression: too many operands left on stack.");
        }

        return operand_stack.top();
    }

private:
    double apply_operator(double op1, double op2, char op) {
        switch (op) {
            case '+': return op1 + op2;
            case '-': return op1 - op2;
            case '*': return op1 * op2;
            case '/':
                if (op2 == 0) {
                    throw std::runtime_error("Division by zero.");
                }
                return op1 / op2;
            case '^': return std::pow(op1, op2);
            default: throw std::runtime_error("Unknown operator: " + std::string(1, op));
        }
    }
};

// --- Main function for demonstration ---
int main(int argc, char* argv[]) {
    std::cout << "--- SiemensGPT Command-Line Calculator ---\n\n";
    std::cout << "Enter a mathematical expression (e.g., '3 + 4 * (2 - 1)^2'):\n";
    std::cout << "Supported operators: +, -, *, /, ^ (power)\n";
    std::cout << "Type 'exit' to quit.\n\n";

    Tokenizer tokenizer;
    ShuntingYard shunting_yard;
    RPNEvaluator rpn_evaluator;

    std::string expression;
    while (true) {
        std::cout << "> ";
        std::getline(std::cin, expression);

        if (expression == "exit") {
            break;
        }

        try {
            // 1. Tokenize the expression
            std::vector<Token> infix_tokens = tokenizer.tokenize(expression);
            // std::cout << "Infix Tokens: ";
            // for (const auto& t : infix_tokens) std::cout << t << " ";
            // std::cout << "\n";

            // 2. Convert to RPN
            std::vector<Token> rpn_tokens = shunting_yard.convert_to_rpn(infix_tokens);
            // std::cout << "RPN Tokens: ";
            // for (const auto& t : rpn_tokens) std::cout << t << " ";
            // std::cout << "\n";

            // 3. Evaluate RPN
            double result = rpn_evaluator.evaluate(rpn_tokens);
            std::cout << "Result: " << std::fixed << std::setprecision(6) << result << "\n";

        } catch (const std::runtime_error& e) {
            std::cerr << "Error: " << e.what() << "\n";
        } catch (const std::exception& e) {
            std::cerr << "An unexpected error occurred: " << e.what() << "\n";
        }
    }

    std::cout << "\n--- Calculator Shut Down ---\n";
    return 0;
}