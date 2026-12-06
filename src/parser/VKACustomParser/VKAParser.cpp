#include "VKAParser.hpp"
#include "VKALexer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace VKA::PARSER::CUSTOM {
namespace {
    using namespace VKA::DATA;
    constexpr uint32_t noNode = UINT32_MAX;

    bool isWhitespace(char character) { return character == ' ' || character == '\t' || character == '\n' || character == '\r'; }
    bool isIdentifierStart(char character) { return std::isalpha(static_cast<unsigned char>(character)) || character == '_'; }
    bool isIdentifierCharacter(char character) { return std::isalnum(static_cast<unsigned char>(character)) || character == '_'; }

    std::string trimText(std::string_view text) {
        size_t beginOffset = 0;
        size_t endOffset = text.size();

        while (beginOffset < endOffset && isWhitespace(text[beginOffset])) ++beginOffset;
        while (endOffset > beginOffset && isWhitespace(text[endOffset - 1])) --endOffset;

        return std::string(text.substr(beginOffset, endOffset - beginOffset));
    }

    std::string collapseToSingleLine(std::string text) {
        std::string result;
        bool pendingSpace = false;

        for (char character : text) {
            if (isWhitespace(character)) {
                pendingSpace = !result.empty();
                continue;
            }
            if (pendingSpace) {
                result.push_back(' ');
                pendingSpace = false;
            }
            result.push_back(character);
        }

        return result;
    }

    std::unordered_map<uint32_t, size_t> buildNodeIndex(const ASTTree& tree) {
        std::unordered_map<uint32_t, size_t> indexByNodeId;
        indexByNodeId.reserve(tree.astnodes.size());

        for (size_t nodeVectorIndex = 0; nodeVectorIndex < tree.astnodes.size(); ++nodeVectorIndex)
            indexByNodeId.emplace(tree.astnodes[nodeVectorIndex].id, nodeVectorIndex);

        return indexByNodeId;
    }

    struct PositionedToken {
        Token rawToken;
        uint32_t startByte = 0;
        uint32_t endByte = 0;
    };

    void skipTrivia(std::string_view source, size_t& cursor) {
        while (cursor < source.size()) {
            const char currentCharacter = source[cursor];

            if (currentCharacter == ' ' || currentCharacter == '\t' || currentCharacter == '\r' || currentCharacter == '\n') {
                ++cursor;
                continue;
            }

            if (currentCharacter == '/' && cursor + 1 < source.size() && source[cursor + 1] == '/') {
                cursor += 2;
                while (cursor < source.size() && source[cursor] != '\n') ++cursor;
                continue;
            }

            if (currentCharacter == '/' && cursor + 1 < source.size() && source[cursor + 1] == '*') {
                cursor += 2;
                while (cursor + 1 < source.size()) {
                    if (source[cursor] == '*' && source[cursor + 1] == '/') {
                        cursor += 2;
                        break;
                    }
                    ++cursor;
                }
                continue;
            }

            break;
        }
    }

    bool tokenStartsAtCursor(std::string_view source, size_t cursor, const Token& rawToken) {
        if (cursor >= source.size()) return false;

        switch (rawToken.type) {
        case Tokentype::Macro:
            return source[cursor] == '#';
        case Tokentype::StringLiteral:
            return source[cursor] == '"';
        case Tokentype::FloatLiteral:
        case Tokentype::IntegerLiteral:
            return std::isdigit(static_cast<unsigned char>(source[cursor])) != 0;
        case Tokentype::Identifier:
        case Tokentype::Vktype:
        case Tokentype::Vkcommand:
        case Tokentype::Vkenum:
            return isIdentifierStart(source[cursor]);
        default:
            return source.substr(cursor, rawToken.text.size()) == rawToken.text;
        }
    }

    PositionedToken resolveTokenPosition(std::string_view source, const Token& rawToken, size_t& cursor) {
        skipTrivia(source, cursor);

        while (cursor < source.size() && !tokenStartsAtCursor(source, cursor, rawToken)) {
            ++cursor;
            skipTrivia(source, cursor);
        }

        if (cursor >= source.size()) throw std::runtime_error("Lexer token could not be aligned with source text");

        PositionedToken positionedToken;
        positionedToken.rawToken = rawToken;
        positionedToken.startByte = static_cast<uint32_t>(cursor);

        switch (rawToken.type) {
        case Tokentype::Macro:
            while (cursor < source.size()) {
                const char currentCharacter = source[cursor];
                if (currentCharacter == ' ' || currentCharacter == '\t' || currentCharacter == '\r' || currentCharacter == '\n' || currentCharacter == '<' || currentCharacter == '"') break;
                ++cursor;
            }
            break;

        case Tokentype::StringLiteral:
            ++cursor;
            while (cursor < source.size()) {
                if (source[cursor] == '\\') {
                    ++cursor;
                    if (cursor < source.size()) ++cursor;
                    continue;
                }
                if (source[cursor] == '"') {
                    ++cursor;
                    break;
                }
                if (source[cursor] == '\n') break;
                ++cursor;
            }
            break;

        case Tokentype::FloatLiteral:
        case Tokentype::IntegerLiteral: {
            bool seenDot = false;
            while (cursor < source.size()) {
                const char currentCharacter = source[cursor];
                if (currentCharacter >= '0' && currentCharacter <= '9') {
                    ++cursor;
                    continue;
                }
                if (currentCharacter == '.' && !seenDot) {
                    seenDot = true;
                    ++cursor;
                    continue;
                }
                if ((currentCharacter == 'f' || currentCharacter == 'F' || currentCharacter == 'u' || currentCharacter == 'U') && seenDot) {
                    ++cursor;
                    break;
                }
                break;
            }
            break;
        }

        case Tokentype::Identifier:
        case Tokentype::Vktype:
        case Tokentype::Vkcommand:
        case Tokentype::Vkenum:
            while (cursor < source.size()) {
                const char currentCharacter = source[cursor];
                if (currentCharacter == ' ' || currentCharacter == '\n' || currentCharacter == '\t' || currentCharacter == '\r' ||
                    currentCharacter == '{' || currentCharacter == '}' || currentCharacter == '[' || currentCharacter == ']' ||
                    currentCharacter == ';' || currentCharacter == '(' || currentCharacter == ')' || currentCharacter == '<' || currentCharacter == '>' ||
                    currentCharacter == '.' || currentCharacter == '=' || currentCharacter == ',' || currentCharacter == '*' || currentCharacter == '&' ||
                    currentCharacter == '+' || currentCharacter == '-' || currentCharacter == '/' || currentCharacter == ':') {
                    break;
                }
                ++cursor;
            }
            break;

        default:
            cursor += rawToken.text.size();
            break;
        }

        positionedToken.endByte = static_cast<uint32_t>(cursor);
        return positionedToken;
    }

    std::vector<PositionedToken> resolveTokenPositions(const std::string& source, const std::vector<Token>& rawTokens) {
        std::vector<PositionedToken> positionedTokens;
        positionedTokens.reserve(rawTokens.size());

        size_t cursor = 0;
        for (const Token& rawToken : rawTokens)
            positionedTokens.push_back(resolveTokenPosition(source, rawToken, cursor));

        return positionedTokens;
    }

    class VulkanAstBuilder {
    public:
        VulkanAstBuilder(std::string_view sourceCode, std::string sourceFilepath, DataFromParser& parserData, ASTTree& astTree, const GraphContext* graphContext)
            : source(sourceCode), filepath(std::move(sourceFilepath)), globalData(parserData), tree(astTree), context(graphContext) {
            nextNodeId = 1;
            for (const ASTNode& existingNode : tree.astnodes) nextNodeId = std::max(nextNodeId, existingNode.id + 1);
        }

        void build() {
            VKA::PARSER::LEXER::VKALexer lexer;
            const GraphContext emptyContext{};
            const std::vector<Token> rawTokens = lexer.tokenize(std::string(source), filepath, context ? *context : emptyContext);
            tokens = resolveTokenPositions(std::string(source), rawTokens);
            const uint32_t rootNodeId = addNode(ASTNodeType::TranslationUnit, "translation_unit", 0, static_cast<uint32_t>(source.size()), noNode, "file", "", SyntaxNodeData{ "translation_unit", filepath.empty() ? "Vulkan source" : filepath });
            parseTokenRange(0, tokens.size(), rootNodeId, "");
            ++globalData.totalfilesparsed;
            globalData.totallinesparsed += static_cast<uint32_t>(std::count(source.begin(), source.end(), '\n')) + (source.empty() ? 0u : 1u);
        }

    private:
        std::string_view source;
        std::string filepath;
        DataFromParser& globalData;
        ASTTree& tree;
        const GraphContext* context;
        std::vector<PositionedToken> tokens;
        std::unordered_map<std::string, std::string> variableTypes;
        uint32_t nextNodeId = 1;

        std::string sourceSlice(uint32_t startByte, uint32_t endByte) const {
            if (startByte > endByte || endByte > source.size()) return {};
            return std::string(source.substr(startByte, endByte - startByte));
        }

        uint32_t allocatePinId() {
            if (globalData.nextpinid == noNode) throw std::overflow_error("pin id capacity exceeded");
            return globalData.nextpinid++;
        }

        size_t treeIndexOf(uint32_t nodeId) const {
            for (size_t treeIndex = tree.astnodes.size(); treeIndex-- > 0;) if (tree.astnodes[treeIndex].id == nodeId) return treeIndex;
            throw std::runtime_error("internal AST parent not found");
        }

        void setSourceLocation(ASTNode& astNode) const {
            astNode.line = 1;
            astNode.column = 1;
            astNode.end_line = 1;
            uint32_t currentLine = 1;
            uint32_t currentColumn = 1;

            for (uint32_t byteOffset = 0; byteOffset < astNode.end_byte && byteOffset < source.size(); ++byteOffset) {
                if (byteOffset == astNode.start_byte) { astNode.line = currentLine; astNode.column = currentColumn; }
                if (source[byteOffset] == '\n') { ++currentLine; currentColumn = 1; }
                else ++currentColumn;
            }

            if (astNode.start_byte == astNode.end_byte) { astNode.line = currentLine; astNode.column = currentColumn; }
            astNode.end_line = currentLine;
        }

        uint32_t addNode(ASTNodeType nodeType, std::string syntaxKind, uint32_t startByte, uint32_t endByte, uint32_t parentNodeId, std::string role, std::string scope,
            std::variant<BlockNodeData, VariableDeclNodeData, FunctionCallNodeData, ExpressionNodeData, SyntaxNodeData, VulkanStructInitNodeData, VulkanEnumRefNodeData, VulkanTypeRefNodeData> nodeData) {
            ASTNode astNode;
            astNode.id = nextNodeId++;
            astNode.parent_id = parentNodeId;
            astNode.type = nodeType;
            astNode.syntax_kind = std::move(syntaxKind);
            astNode.role = std::move(role);
            astNode.scope = std::move(scope);
            astNode.filepath = filepath;
            astNode.start_byte = startByte;
            astNode.end_byte = endByte;
            astNode.source_text = sourceSlice(startByte, endByte);
            astNode.input_pin_id = allocatePinId();
            astNode.output_pin_id = allocatePinId();
            astNode.data = std::move(nodeData);
            setSourceLocation(astNode);

            const uint32_t createdNodeId = astNode.id;
            tree.astnodes.push_back(std::move(astNode));

            if (parentNodeId != noNode) {
                ASTNode& parentNode = tree.astnodes[treeIndexOf(parentNodeId)];
                parentNode.children_indices.push_back(createdNodeId);
                if (auto* blockData = std::get_if<BlockNodeData>(&parentNode.data)) blockData->statements_indices.push_back(createdNodeId);
                if (auto* structInitData = std::get_if<VulkanStructInitNodeData>(&parentNode.data)) structInitData->member_init_indices.push_back(createdNodeId);
            }

            return createdNodeId;
        }

        bool isTypeToken(const PositionedToken& token) const { return token.rawToken.type == Tokentype::Vktype || (token.rawToken.text.size() > 2 && token.rawToken.text[0] == 'V' && token.rawToken.text[1] == 'k'); }
        bool isEnumToken(const PositionedToken& token) const { return token.rawToken.type == Tokentype::Vkenum || token.rawToken.text.rfind("VK_", 0) == 0; }
        bool isCommandToken(const PositionedToken& token) const {
            if (token.rawToken.type == Tokentype::Vkcommand || (context && context->commandspecs.count(token.rawToken.text))) return true;
            return token.rawToken.text.size() > 2 && token.rawToken.text[0] == 'v' && token.rawToken.text[1] == 'k' && std::isupper(static_cast<unsigned char>(token.rawToken.text[2]));
        }

        VulkanTypeCategory categoryOfType(const std::string& typeName) const {
            if (!context) return VulkanTypeCategory::Unknown;
            const auto categoryIterator = context->typecategories.find(typeName);
            if (categoryIterator != context->typecategories.end()) return categoryIterator->second;
            if (context->structspecs.count(typeName)) return VulkanTypeCategory::Struct;
            if (context->handlespecs.count(typeName)) return VulkanTypeCategory::Handle;
            if (context->enumtypespecs.count(typeName)) return VulkanTypeCategory::Enum;
            if (context->bitmaskspecs.count(typeName)) return VulkanTypeCategory::Bitmask;
            return VulkanTypeCategory::Unknown;
        }

        const VulkanStructSpec* findStructSpec(const std::string& typeName) const {
            if (!context) return nullptr;
            const auto structIterator = context->structspecs.find(typeName);
            return structIterator == context->structspecs.end() ? nullptr : &structIterator->second;
        }

        std::string enumOwnerName(const std::string& valueName) const {
            if (!context) return {};
            const auto ownerIterator = context->enumvalueowners.find(valueName);
            return ownerIterator == context->enumvalueowners.end() ? std::string{} : ownerIterator->second;
        }

        size_t matchingTokenForward(size_t openTokenIndex, size_t endTokenIndex, const std::string& leftToken, const std::string& rightToken) const {
            int nestingDepth = 0;
            for (size_t tokenIndex = openTokenIndex; tokenIndex < endTokenIndex; ++tokenIndex) {
                if (tokens[tokenIndex].rawToken.text == leftToken) ++nestingDepth;
                else if (tokens[tokenIndex].rawToken.text == rightToken && --nestingDepth == 0) return tokenIndex;
            }
            return endTokenIndex;
        }

        size_t statementEndToken(size_t beginTokenIndex, size_t endTokenIndex) const {
            int parenDepth = 0, braceDepth = 0, bracketDepth = 0;

            for (size_t tokenIndex = beginTokenIndex; tokenIndex < endTokenIndex; ++tokenIndex) {
                const std::string& tokenText = tokens[tokenIndex].rawToken.text;
                if (tokenText == "(") ++parenDepth; else if (tokenText == ")") --parenDepth;
                else if (tokenText == "{") ++braceDepth; else if (tokenText == "}") { if (braceDepth == 0) return tokenIndex; --braceDepth; }
                else if (tokenText == "[") ++bracketDepth; else if (tokenText == "]") --bracketDepth;
                else if (tokenText == ";" && parenDepth == 0 && braceDepth == 0 && bracketDepth == 0) return tokenIndex + 1;
            }

            return endTokenIndex;
        }

        std::string tokenTextRange(size_t beginTokenIndex, size_t endTokenIndex) const {
            if (beginTokenIndex >= endTokenIndex || beginTokenIndex >= tokens.size()) return {};
            return trimText(sourceSlice(tokens[beginTokenIndex].startByte, tokens[endTokenIndex - 1].endByte));
        }

        void parseTokenRange(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            size_t tokenIndex = beginTokenIndex;
            while (tokenIndex < endTokenIndex) {
                if (tokens[tokenIndex].rawToken.type == Tokentype::Macro) {
                    addNode(ASTNodeType::Syntax, "preprocessor", tokens[tokenIndex].startByte, tokens[tokenIndex].endByte, parentNodeId, "", scope, SyntaxNodeData{ "preprocessor", collapseToSingleLine(tokens[tokenIndex].rawToken.text) });
                    ++tokenIndex;
                    continue;
                }
                if (tokens[tokenIndex].rawToken.text == "namespace" && tokenIndex + 2 < endTokenIndex) { tokenIndex = parseNamespace(tokenIndex, endTokenIndex, parentNodeId, scope); continue; }
                if (tokens[tokenIndex].rawToken.text == "{" || tokens[tokenIndex].rawToken.text == "}") { ++tokenIndex; continue; }

                const size_t functionEndToken = tryParseFunction(tokenIndex, endTokenIndex, parentNodeId, scope);
                if (functionEndToken != tokenIndex) { tokenIndex = functionEndToken; continue; }
                if (isControlKeyword(tokens[tokenIndex].rawToken.text)) { tokenIndex = parseControlStatement(tokenIndex, endTokenIndex, parentNodeId, scope); continue; }

                const size_t currentStatementEndToken = statementEndToken(tokenIndex, endTokenIndex);
                parseStatement(tokenIndex, currentStatementEndToken, parentNodeId, scope);
                tokenIndex = std::max(currentStatementEndToken, tokenIndex + 1);
            }
        }

        bool isControlKeyword(const std::string& tokenText) const {
            static const std::unordered_set<std::string> controlKeywords{ "if", "else", "for", "while", "do", "switch", "case", "default", "return", "break", "continue" };
            return controlKeywords.count(tokenText) != 0;
        }

        size_t parseNamespace(size_t namespaceTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            size_t openBraceToken = namespaceTokenIndex + 1;
            while (openBraceToken < endTokenIndex && tokens[openBraceToken].rawToken.text != "{") ++openBraceToken;
            if (openBraceToken == endTokenIndex) return namespaceTokenIndex + 1;

            const size_t closeBraceToken = matchingTokenForward(openBraceToken, endTokenIndex, "{", "}");
            const std::string namespaceName = tokenTextRange(namespaceTokenIndex + 1, openBraceToken);
            const uint32_t namespaceNodeId = addNode(ASTNodeType::Declaration, "namespace", tokens[namespaceTokenIndex].startByte, closeBraceToken < endTokenIndex ? tokens[closeBraceToken].endByte : tokens[openBraceToken].endByte, parentNodeId, "", scope, SyntaxNodeData{ "namespace", "namespace " + namespaceName });
            const std::string childScope = scope.empty() ? namespaceName : scope + "::" + namespaceName;
            if (closeBraceToken <= endTokenIndex) parseTokenRange(openBraceToken + 1, closeBraceToken, namespaceNodeId, childScope);
            return closeBraceToken < endTokenIndex ? closeBraceToken + 1 : endTokenIndex;
        }

        size_t tryParseFunction(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            for (size_t openParenToken = beginTokenIndex; openParenToken < endTokenIndex && openParenToken < beginTokenIndex + 32; ++openParenToken) {
                if (tokens[openParenToken].rawToken.text != "(") continue;
                if (openParenToken == beginTokenIndex) return beginTokenIndex;

                const size_t closeParenToken = matchingTokenForward(openParenToken, endTokenIndex, "(", ")");
                if (closeParenToken == endTokenIndex || closeParenToken + 1 >= endTokenIndex || tokens[closeParenToken + 1].rawToken.text != "{") continue;

                const std::string functionName = tokens[openParenToken - 1].rawToken.text;
                if (functionName == "if" || functionName == "for" || functionName == "while" || functionName == "switch") return beginTokenIndex;

                const size_t openBraceToken = closeParenToken + 1;
                const size_t closeBraceToken = matchingTokenForward(openBraceToken, endTokenIndex, "{", "}");
                const uint32_t functionNodeId = addNode(ASTNodeType::FunctionDefinition, "function_definition", tokens[beginTokenIndex].startByte, closeBraceToken < endTokenIndex ? tokens[closeBraceToken].endByte : tokens[openBraceToken].endByte, parentNodeId, "", scope, SyntaxNodeData{ "function_definition", functionName });
                const std::string childScope = scope.empty() ? functionName : scope + "::" + functionName;
                const uint32_t blockNodeId = addNode(ASTNodeType::Block, "block", tokens[openBraceToken].startByte, closeBraceToken < endTokenIndex ? tokens[closeBraceToken].endByte : tokens[openBraceToken].endByte, functionNodeId, "body", childScope, BlockNodeData{});
                if (closeBraceToken <= endTokenIndex) parseTokenRange(openBraceToken + 1, closeBraceToken, blockNodeId, childScope);
                return closeBraceToken < endTokenIndex ? closeBraceToken + 1 : endTokenIndex;
            }
            return beginTokenIndex;
        }

        size_t parseControlStatement(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            const size_t controlEndToken = statementEndToken(beginTokenIndex, endTokenIndex);
            const uint32_t controlNodeId = addNode(ASTNodeType::ControlStatement, tokens[beginTokenIndex].rawToken.text + "_statement", tokens[beginTokenIndex].startByte, tokens[controlEndToken - 1].endByte, parentNodeId, "", scope, SyntaxNodeData{ tokens[beginTokenIndex].rawToken.text + "_statement", collapseToSingleLine(tokenTextRange(beginTokenIndex, controlEndToken)) });

            for (size_t tokenIndex = beginTokenIndex; tokenIndex < controlEndToken; ++tokenIndex) {
                if (tokens[tokenIndex].rawToken.text == "{") {
                    const size_t closeBraceToken = matchingTokenForward(tokenIndex, controlEndToken, "{", "}");
                    const uint32_t blockNodeId = addNode(ASTNodeType::Block, "block", tokens[tokenIndex].startByte, closeBraceToken < controlEndToken ? tokens[closeBraceToken].endByte : tokens[tokenIndex].endByte, controlNodeId, "body", scope, BlockNodeData{});
                    if (closeBraceToken <= controlEndToken) parseTokenRange(tokenIndex + 1, closeBraceToken, blockNodeId, scope);
                    break;
                }
            }

            return controlEndToken;
        }

        void parseStatement(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            if (beginTokenIndex >= endTokenIndex) return;
            if (tryParseDeclaration(beginTokenIndex, endTokenIndex, parentNodeId, scope)) return;
            if (tryParseMemberAssignment(beginTokenIndex, endTokenIndex, parentNodeId, scope)) return;

            for (size_t tokenIndex = beginTokenIndex; tokenIndex + 1 < endTokenIndex; ++tokenIndex) {
                if (isCommandToken(tokens[tokenIndex]) && tokens[tokenIndex + 1].rawToken.text == "(") {
                    parseCommandCall(tokenIndex, endTokenIndex, parentNodeId, scope, "");
                    return;
                }
            }

            const uint32_t expressionNodeId = addNode(ASTNodeType::Expression, "expression", tokens[beginTokenIndex].startByte, tokens[endTokenIndex - 1].endByte, parentNodeId, "", scope, ExpressionNodeData{ tokenTextRange(beginTokenIndex, endTokenIndex), false });
            addEnumReferenceNodes(beginTokenIndex, endTokenIndex, expressionNodeId, scope);
        }

        bool tryParseDeclaration(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            size_t typeTokenIndex = endTokenIndex;
            for (size_t tokenIndex = beginTokenIndex; tokenIndex < endTokenIndex; ++tokenIndex) {
                if (isTypeToken(tokens[tokenIndex]) || tokens[tokenIndex].rawToken.text == "auto") {
                    typeTokenIndex = tokenIndex;
                    break;
                }
            }
            if (typeTokenIndex == endTokenIndex || typeTokenIndex + 1 >= endTokenIndex) return false;

            size_t nameTokenIndex = typeTokenIndex + 1;
            while (nameTokenIndex < endTokenIndex && (tokens[nameTokenIndex].rawToken.text == "*" || tokens[nameTokenIndex].rawToken.text == "&" || tokens[nameTokenIndex].rawToken.text == "const")) ++nameTokenIndex;
            if (nameTokenIndex >= endTokenIndex || tokens[nameTokenIndex].rawToken.type != Tokentype::Identifier) return false;

            const std::string typeName = tokens[typeTokenIndex].rawToken.text;
            const std::string variableName = tokens[nameTokenIndex].rawToken.text;
            variableTypes[variableName] = typeName;

            const uint32_t declarationNodeId = addNode(ASTNodeType::VariableDecl, "vulkan_variable_decl", tokens[beginTokenIndex].startByte, tokens[endTokenIndex - 1].endByte, parentNodeId, "", scope, VariableDeclNodeData{ typeName, variableName, noNode });
            addNode(ASTNodeType::VulkanTypeRef, "vulkan_type_ref", tokens[typeTokenIndex].startByte, tokens[typeTokenIndex].endByte, declarationNodeId, "type", scope, VulkanTypeRefNodeData{ typeName, categoryOfType(typeName) });

            for (size_t tokenIndex = nameTokenIndex + 1; tokenIndex < endTokenIndex; ++tokenIndex) {
                if (tokens[tokenIndex].rawToken.text == "{" || tokens[tokenIndex].rawToken.text == "=") {
                    const size_t initializerBeginToken = (tokens[tokenIndex].rawToken.text == "=" && tokenIndex + 1 < endTokenIndex) ? tokenIndex + 1 : tokenIndex;
                    const size_t initializerEndToken = (tokens[endTokenIndex - 1].rawToken.text == ";") ? endTokenIndex - 1 : endTokenIndex;
                    const uint32_t initializerNodeId = parseInitializer(initializerBeginToken, initializerEndToken, declarationNodeId, scope, typeName, variableName);
                    if (auto* declarationData = std::get_if<VariableDeclNodeData>(&tree.astnodes[treeIndexOf(declarationNodeId)].data)) declarationData->init_expression = initializerNodeId;
                    break;
                }
            }

            return true;
        }

        uint32_t parseInitializer(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope, const std::string& typeName, const std::string& variableName) {
            if (beginTokenIndex >= endTokenIndex) return noNode;

            if (findStructSpec(typeName) && tokens[beginTokenIndex].rawToken.text == "{") {
                const uint32_t structInitNodeId = addNode(ASTNodeType::VulkanStructInit, "vulkan_struct_init", tokens[beginTokenIndex].startByte, tokens[endTokenIndex - 1].endByte, parentNodeId, "initializer", scope, VulkanStructInitNodeData{ typeName, variableName, {} });
                parseStructInitializerMembers(beginTokenIndex, endTokenIndex, structInitNodeId, scope, typeName);
                return structInitNodeId;
            }

            const uint32_t expressionNodeId = addNode(ASTNodeType::Expression, "initializer", tokens[beginTokenIndex].startByte, tokens[endTokenIndex - 1].endByte, parentNodeId, "initializer", scope, ExpressionNodeData{ tokenTextRange(beginTokenIndex, endTokenIndex), false });
            addEnumReferenceNodes(beginTokenIndex, endTokenIndex, expressionNodeId, scope);
            return expressionNodeId;
        }

        void parseStructInitializerMembers(size_t beginTokenIndex, size_t endTokenIndex, uint32_t structInitNodeId, const std::string& scope, const std::string& typeName) {
            const size_t closeBraceToken = std::min(matchingTokenForward(beginTokenIndex, endTokenIndex, "{", "}"), endTokenIndex);
            size_t memberBeginToken = beginTokenIndex + 1;

            while (memberBeginToken < closeBraceToken) {
                int nestingDepth = 0;
                size_t memberEndToken = memberBeginToken;
                for (; memberEndToken < closeBraceToken; ++memberEndToken) {
                    const std::string& tokenText = tokens[memberEndToken].rawToken.text;
                    if (tokenText == "{" || tokenText == "(" || tokenText == "[") ++nestingDepth;
                    else if (tokenText == "}" || tokenText == ")" || tokenText == "]") --nestingDepth;
                    else if (tokenText == "," && nestingDepth == 0) break;
                }

                if (memberBeginToken < memberEndToken) {
                    std::string memberName;
                    size_t valueBeginToken = memberBeginToken;
                    if (tokens[memberBeginToken].rawToken.text == "." && memberBeginToken + 1 < memberEndToken) {
                        memberName = tokens[memberBeginToken + 1].rawToken.text;
                        valueBeginToken = memberBeginToken + 2;
                        if (valueBeginToken < memberEndToken && tokens[valueBeginToken].rawToken.text == "=") ++valueBeginToken;
                    }

                    const uint32_t memberNodeId = addNode(ASTNodeType::Syntax, "vulkan_struct_member_init", tokens[memberBeginToken].startByte, tokens[memberEndToken - 1].endByte, structInitNodeId, memberName.empty() ? "member" : memberName, scope, SyntaxNodeData{ "vulkan_struct_member_init", memberName.empty() ? collapseToSingleLine(tokenTextRange(memberBeginToken, memberEndToken)) : typeName + "::" + memberName });
                    if (const VulkanStructSpec* structSpec = findStructSpec(typeName); structSpec && !memberName.empty() && !structSpec->findMember(memberName)) {
                        ASTNode& memberNode = tree.astnodes[treeIndexOf(memberNodeId)];
                        memberNode.status = NodeStatus::Warning;
                        memberNode.statusMsg = "Member is not present in vk.xml spec for " + typeName;
                        globalData.parserlogs.push_back(filepath + ":" + std::to_string(memberNode.line) + ": " + memberNode.statusMsg);
                    }
                    addEnumReferenceNodes(valueBeginToken, memberEndToken, memberNodeId, scope);
                }
                memberBeginToken = memberEndToken + 1;
            }
        }

        bool tryParseMemberAssignment(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            size_t equalsTokenIndex = endTokenIndex;
            for (size_t tokenIndex = beginTokenIndex; tokenIndex < endTokenIndex; ++tokenIndex) if (tokens[tokenIndex].rawToken.text == "=") { equalsTokenIndex = tokenIndex; break; }
            if (equalsTokenIndex == endTokenIndex || beginTokenIndex + 2 >= equalsTokenIndex) return false;

            size_t memberNameTokenIndex = endTokenIndex;
            for (size_t tokenIndex = beginTokenIndex; tokenIndex + 1 < equalsTokenIndex; ++tokenIndex) if (tokens[tokenIndex].rawToken.text == "." || tokens[tokenIndex].rawToken.text == "->") memberNameTokenIndex = tokenIndex + 1;
            if (memberNameTokenIndex == endTokenIndex || memberNameTokenIndex >= equalsTokenIndex) return false;

            const uint32_t assignmentNodeId = addNode(ASTNodeType::VulkanMemberAccess, "vulkan_member_assignment", tokens[beginTokenIndex].startByte, tokens[endTokenIndex - 1].endByte, parentNodeId, "", scope, ExpressionNodeData{ tokenTextRange(beginTokenIndex, endTokenIndex), false });
            addEnumReferenceNodes(equalsTokenIndex + 1, endTokenIndex, assignmentNodeId, scope);
            return true;
        }

        uint32_t parseCommandCall(size_t commandNameTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope, const std::string& role) {
            const size_t closeParenToken = matchingTokenForward(commandNameTokenIndex + 1, endTokenIndex, "(", ")");
            const uint32_t callNodeId = addNode(ASTNodeType::FunctionCall, "vulkan_command_call", tokens[commandNameTokenIndex].startByte, closeParenToken < endTokenIndex ? tokens[closeParenToken].endByte : tokens[commandNameTokenIndex].endByte, parentNodeId, role, scope, FunctionCallNodeData{ tokens[commandNameTokenIndex].rawToken.text, {} });
            if (!context || !context->commandspecs.count(tokens[commandNameTokenIndex].rawToken.text)) {
                ASTNode& callNode = tree.astnodes[treeIndexOf(callNodeId)];
                callNode.status = NodeStatus::Warning;
                callNode.statusMsg = "Vulkan-like command was not found in vk.xml data";
                globalData.parserlogs.push_back(filepath + ":" + std::to_string(callNode.line) + ": " + callNode.statusMsg + ": " + tokens[commandNameTokenIndex].rawToken.text);
            }

            size_t argumentBeginToken = commandNameTokenIndex + 2;
            size_t argumentIndex = 0;
            while (argumentBeginToken < closeParenToken) {
                int nestingDepth = 0;
                size_t argumentEndToken = argumentBeginToken;
                for (; argumentEndToken < closeParenToken; ++argumentEndToken) {
                    const std::string& tokenText = tokens[argumentEndToken].rawToken.text;
                    if (tokenText == "(" || tokenText == "{" || tokenText == "[") ++nestingDepth;
                    else if (tokenText == ")" || tokenText == "}" || tokenText == "]") --nestingDepth;
                    else if (tokenText == "," && nestingDepth == 0) break;
                }

                if (argumentBeginToken < argumentEndToken) {
                    const uint32_t argumentNodeId = addNode(ASTNodeType::Expression, "argument", tokens[argumentBeginToken].startByte, tokens[argumentEndToken - 1].endByte, callNodeId, "arg" + std::to_string(argumentIndex), scope, ExpressionNodeData{ tokenTextRange(argumentBeginToken, argumentEndToken), tokens[argumentBeginToken].rawToken.text == "&" });
                    if (auto* callData = std::get_if<FunctionCallNodeData>(&tree.astnodes[treeIndexOf(callNodeId)].data)) callData->arguments_indices.push_back(argumentNodeId);
                    addEnumReferenceNodes(argumentBeginToken, argumentEndToken, argumentNodeId, scope);
                }
                ++argumentIndex;
                argumentBeginToken = argumentEndToken + 1;
            }
            return callNodeId;
        }

        void addEnumReferenceNodes(size_t beginTokenIndex, size_t endTokenIndex, uint32_t parentNodeId, const std::string& scope) {
            for (size_t tokenIndex = beginTokenIndex; tokenIndex < endTokenIndex; ++tokenIndex) {
                if (!isEnumToken(tokens[tokenIndex])) continue;
                addNode(ASTNodeType::VulkanEnumRef, "vulkan_enum_ref", tokens[tokenIndex].startByte, tokens[tokenIndex].endByte, parentNodeId, "enum", scope, VulkanEnumRefNodeData{ tokens[tokenIndex].rawToken.text, enumOwnerName(tokens[tokenIndex].rawToken.text) });
            }
        }
    };
}

VKAParser::VKAParser(std::string source, std::string filepath, VKA::DATA::DataFromParser& globalData)
    : m_source(std::move(source)), m_filepath(std::move(filepath)), m_globalData(globalData) {}

VKAParser::VKAParser(std::string source, std::string filepath, VKA::DATA::DataFromParser& globalData, const VKA::DATA::GraphContext& context)
    : m_source(std::move(source)), m_filepath(std::move(filepath)), m_globalData(globalData), m_context(&context) {}

void VKAParser::parse(VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& context) {
    m_context = &context;
    parse(tree);
}

void VKAParser::parse(VKA::DATA::ASTTree& tree) {
    const size_t initialNodeCount = tree.astnodes.size();
    const uint32_t initialPinId = m_globalData.nextpinid;

    try {
        VulkanAstBuilder builder(m_source, m_filepath, m_globalData, tree, m_context);
        builder.build();
    }
    catch (const std::exception& error) {
        tree.astnodes.resize(initialNodeCount);
        m_globalData.nextpinid = initialPinId;

        ASTNode failureNode;
        failureNode.id = 1;
        for (const ASTNode& existingNode : tree.astnodes) failureNode.id = std::max(failureNode.id, existingNode.id + 1);
        failureNode.type = ASTNodeType::TranslationUnit;
        failureNode.syntax_kind = "translation_unit";
        failureNode.data = SyntaxNodeData{ "translation_unit", m_filepath };
        failureNode.filepath = m_filepath;
        failureNode.source_text = m_source;
        failureNode.start_byte = 0;
        failureNode.end_byte = static_cast<uint32_t>(m_source.size());
        failureNode.line = 1;
        failureNode.column = 1;
        failureNode.end_line = 1;
        failureNode.status = NodeStatus::Error;
        failureNode.statusMsg = error.what();
        failureNode.input_pin_id = m_globalData.nextpinid++;
        failureNode.output_pin_id = m_globalData.nextpinid++;
        tree.astnodes.push_back(std::move(failureNode));
        m_globalData.parserlogs.push_back(m_filepath + ": " + error.what());
    }
}

bool VKAParser::isRootNode(uint32_t nodeid, const VKA::DATA::ASTTree& tree) {
    for (const ASTNode& astNode : tree.astnodes) if (astNode.id == nodeid) return astNode.parent_id == noNode;
    return false;
}

void VKAParser::flatasttree(uint32_t nodeid, uint32_t parentoutpin, VKA::DATA::ASTTree& tree, VKA::DATA::GraphContext& ctx) {
    const auto indexByNodeId = buildNodeIndex(tree);
    std::unordered_set<uint64_t> existingEdges;
    for (const LinkArrow& link : ctx.links) existingEdges.insert((uint64_t(link.startnpinid) << 32) | link.endpinid);

    std::unordered_set<uint32_t> visitedNodes;
    std::vector<std::pair<uint32_t, uint32_t>> pendingNodes{ {nodeid, parentoutpin} };

    while (!pendingNodes.empty()) {
        auto [currentNodeId, parentPinId] = pendingNodes.back();
        pendingNodes.pop_back();

        const auto nodeIterator = indexByNodeId.find(currentNodeId);
        if (nodeIterator == indexByNodeId.end() || !visitedNodes.insert(currentNodeId).second) continue;

        const ASTNode& astNode = tree.astnodes[nodeIterator->second];
        if (parentPinId != noNode && astNode.input_pin_id != noNode && existingEdges.insert((uint64_t(parentPinId) << 32) | astNode.input_pin_id).second)
            ctx.createLink(parentPinId, astNode.input_pin_id);

        for (uint32_t childNodeId : astNode.children_indices) pendingNodes.emplace_back(childNodeId, astNode.output_pin_id);
    }
}

void VKAParser::layoutASTTree(uint32_t nodeid, float depth_y, float& current_x, VKA::DATA::ASTTree& tree) {
    const auto indexByNodeId = buildNodeIndex(tree);
    std::unordered_set<uint32_t> visitedNodes;
    std::vector<std::pair<uint32_t, float>> pendingNodes{ {nodeid, depth_y} };

    while (!pendingNodes.empty()) {
        auto [currentNodeId, currentDepth] = pendingNodes.back();
        pendingNodes.pop_back();

        const auto nodeIterator = indexByNodeId.find(currentNodeId);
        if (nodeIterator == indexByNodeId.end() || !visitedNodes.insert(currentNodeId).second) continue;

        ASTNode& astNode = tree.astnodes[nodeIterator->second];
        astNode.pos_x = currentDepth;
        astNode.pos_y = current_x;
        current_x += 150.0f;

        for (auto childIterator = astNode.children_indices.rbegin(); childIterator != astNode.children_indices.rend(); ++childIterator)
            pendingNodes.emplace_back(*childIterator, currentDepth + 520.0f);
    }
}

void VKAParser::buildGraphLayout(VKA::DATA::ASTTree& tree, VKA::DATA::GraphContext& ctx) {
    ctx.links.clear();
    ctx.pin_map.clear();
    ctx.nextlinkid = 1;

    const auto indexByNodeId = buildNodeIndex(tree);
    for (const ASTNode& astNode : tree.astnodes) {
        ctx.pin_map.emplace(astNode.input_pin_id, Pin{ astNode.input_pin_id, astNode.id, PinKind::Input, astNode.role });
        ctx.pin_map.emplace(astNode.output_pin_id, Pin{ astNode.output_pin_id, astNode.id, PinKind::Output, astNode.children_indices.empty() ? "" : "Children" });

        std::unordered_set<uint32_t> linkedChildNodes;
        for (uint32_t childNodeId : astNode.children_indices) {
            const auto childIterator = indexByNodeId.find(childNodeId);
            if (childIterator != indexByNodeId.end() && linkedChildNodes.insert(childNodeId).second)
                ctx.createLink(astNode.output_pin_id, tree.astnodes[childIterator->second].input_pin_id);
        }
    }

    float layoutPosition = 50.0f;
    for (const ASTNode& astNode : tree.astnodes) if (astNode.parent_id == noNode) layoutASTTree(astNode.id, 50.0f, layoutPosition, tree);
}
} // namespace VKA::PARSER::CUSTOM
