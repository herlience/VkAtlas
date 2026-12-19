#include "VKAParser.hpp"
#include "VKALexer.hpp"
#include "../../common/vkainfo.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

using namespace VKA::DATA;

namespace VKA::PARSER::CUSTOM {

    constexpr uint32_t kNoNode = UINT32_MAX;

    // -- HELPFUL FUNCTIONS

    static inline bool isWhitespace(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    static std::string trimText(std::string_view text) {
        size_t begin = 0;
        size_t end = text.size();
        while (begin < end && isWhitespace(text[begin])) ++begin;
        while (end > begin && isWhitespace(text[end - 1])) --end;
        return std::string(text.substr(begin, end - begin));
    }

    static std::string collapseToSingleLine(std::string_view text) {
        std::string result;
        result.reserve(text.size());
        bool pendingSpace = false;

        for (char c : text) {
            if (isWhitespace(c)) {
                pendingSpace = !result.empty();
                continue;
            }
            if (pendingSpace) {
                result.push_back(' ');
                pendingSpace = false;
            }
            result.push_back(c);
        }
        return result;
    }

    static std::string_view extractMacroDirective(std::string_view macroText) {
        size_t pos = 0;
        while (pos < macroText.size() && (macroText[pos] == '#' || macroText[pos] == ' ' || macroText[pos] == '\t')) {
            ++pos;
        }
        size_t end = pos;
        while (end < macroText.size() && !isWhitespace(macroText[end])) {
            ++end;
        }
        return macroText.substr(pos, end - pos);
    }

    static bool isControlKeyword(std::string_view text) {
        static const std::unordered_set<std::string_view> keywords = {
            "if", "else", "for", "while", "do", "switch", "case", "default", "return", "break", "continue"
        };
        return keywords.count(text) != 0;
    }

    // -- AST PARSER INITIALIZERS

    VKAParser::VKAParser(std::string source, std::string filepath, DataFromParser& globalData)
        : m_source(std::move(source)), m_filepath(std::move(filepath)), m_globalData(globalData) {
    }

    VKAParser::VKAParser(std::string source, std::string filepath, DataFromParser& globalData, const GraphContext& context)
        : m_source(std::move(source)), m_filepath(std::move(filepath)), m_globalData(globalData), m_context(&context) {
    }

    void VKAParser::parse(ASTTree& tree, const GraphContext& context) {
        m_context = &context;
        parse(tree);
    }

    void VKAParser::parse(ASTTree& tree) {
        const size_t initialNodeCount = tree.astnodes.size();
        const uint32_t initialPinId = m_globalData.nextpinid;

        m_nextNodeId = 1;
        for (const ASTNode& node : tree.astnodes) {
            m_nextNodeId = std::max(m_nextNodeId, node.id + 1);
        }

        try {
            VKA::PARSER::LEXER::VKALexer lexer;
            const GraphContext emptyContext{};
            m_tokens = lexer.tokenize(m_source, m_filepath, m_context ? *m_context : emptyContext);

            const uint32_t rootId = addNode(
                tree, ASTNodeType::TranslationUnit, "translation_unit",
                0, static_cast<uint32_t>(m_source.size()), kNoNode, "file", "",
                SyntaxNodeData{ "translation_unit", m_filepath.empty() ? "Vulkan source" : m_filepath }
            );

            parseTokenRange(tree, 0, m_tokens.size(), rootId, "");

            ++m_globalData.totalfilesparsed;
            m_globalData.totallinesparsed += static_cast<uint32_t>(std::count(m_source.begin(), m_source.end(), '\n')) + (m_source.empty() ? 0u : 1u);
        }
        catch (const std::exception& error) {
            VKA_ERROR(ErrorType::VKA_PARSER_ERROR, m_filepath << ": " << error.what());
            tree.astnodes.resize(initialNodeCount);
            m_globalData.nextpinid = initialPinId;

            ASTNode failureNode;
            failureNode.id = m_nextNodeId;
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

    // -- MANAGING NODES AND SOURCES

    std::string VKAParser::sourceSlice(uint32_t startByte, uint32_t endByte) const {
        if (startByte > endByte || endByte > m_source.size()) return {};
        return m_source.substr(startByte, endByte - startByte);
    }

    std::string VKAParser::tokenTextRange(size_t beginIdx, size_t endIdx) const {
        if (beginIdx >= endIdx || beginIdx >= m_tokens.size()) return {};
        return trimText(sourceSlice(m_tokens[beginIdx].startByte, m_tokens[endIdx - 1].endByte));
    }

    size_t VKAParser::treeIndexOf(const ASTTree& tree, uint32_t nodeId) const {
        for (size_t i = tree.astnodes.size(); i-- > 0;) {
            if (tree.astnodes[i].id == nodeId) return i;
        }
        throw std::runtime_error("internal AST parent not found");
    }

    void VKAParser::setSourceLocation(ASTNode& node) const {
        node.line = 1;
        node.column = 1;
        node.end_line = 1;
        uint32_t curLine = 1;
        uint32_t curCol = 1;

        for (uint32_t i = 0; i < node.end_byte && i < m_source.size(); ++i) {
            if (i == node.start_byte) {
                node.line = curLine;
                node.column = curCol;
            }
            if (m_source[i] == '\n') { ++curLine; curCol = 1; }
            else { ++curCol; }
        }

        if (node.start_byte == node.end_byte) {
            node.line = curLine;
            node.column = curCol;
        }
        node.end_line = curLine;
    }

    uint32_t VKAParser::addNode(
        ASTTree& tree, ASTNodeType nodeType, std::string syntaxKind,
        uint32_t startByte, uint32_t endByte, uint32_t parentNodeId,
        std::string role, std::string scope, decltype(ASTNode::data) nodeData)
    {
        ASTNode node;
        node.id = m_nextNodeId++;
        node.parent_id = parentNodeId;
        node.type = nodeType;
        node.syntax_kind = std::move(syntaxKind);
        node.role = std::move(role);
        node.scope = std::move(scope);
        node.filepath = m_filepath;
        node.start_byte = startByte;
        node.end_byte = endByte;
        node.source_text = sourceSlice(startByte, endByte);
        node.input_pin_id = m_globalData.nextpinid++;
        node.output_pin_id = m_globalData.nextpinid++;
        node.data = std::move(nodeData);
        setSourceLocation(node);

        const uint32_t createdId = node.id;
        tree.astnodes.push_back(std::move(node));

        if (parentNodeId != kNoNode) {
            ASTNode& parent = tree.astnodes[treeIndexOf(tree, parentNodeId)];
            parent.children_indices.push_back(createdId);
            if (auto* block = std::get_if<BlockNodeData>(&parent.data)) block->statements_indices.push_back(createdId);
            if (auto* structInit = std::get_if<VulkanStructInitNodeData>(&parent.data)) structInit->member_init_indices.push_back(createdId);
        }

        return createdId;
    }

    size_t VKAParser::matchingTokenForward(size_t openIdx, size_t endIdx, const std::string& left, const std::string& right) const {
        int depth = 0;
        uint32_t ppBraceStack[64] = {};
        uint32_t ppDepth = 0;

        for (size_t i = openIdx; i < endIdx; ++i) {
            if (left == "{" && m_tokens[i].type == Tokentype::Macro) {
                std::string_view dir = extractMacroDirective(m_tokens[i].text);
                if (dir == "if" || dir == "ifdef" || dir == "ifndef") {
                    if (ppDepth < 64) ppBraceStack[ppDepth++] = static_cast<uint32_t>(depth);
                }
                else if (dir == "else" || dir == "elif") {
                    if (ppDepth > 0) depth = static_cast<int>(ppBraceStack[ppDepth - 1]);
                }
                else if (dir == "endif") {
                    if (ppDepth > 0) --ppDepth;
                }
                continue;
            }

            const std::string& text = m_tokens[i].text;
            if (text == left) ++depth;
            else if (text == right && --depth == 0) return i;
        }
        return endIdx;
    }

    size_t VKAParser::statementEndToken(size_t beginIdx, size_t endIdx) const {
        int parenDepth = 0;
        int braceDepth = 0;
        int bracketDepth = 0;

        int ppBraceStack[64] = {};
        uint32_t ppDepth = 0;

        for (size_t i = beginIdx; i < endIdx; ++i) {
            if (m_tokens[i].type == Tokentype::Macro) {
                std::string_view dir = extractMacroDirective(m_tokens[i].text);
                if (dir == "if" || dir == "ifdef" || dir == "ifndef") {
                    if (ppDepth < 64) ppBraceStack[ppDepth++] = braceDepth;
                }
                else if (dir == "else" || dir == "elif") {
                    if (ppDepth > 0) braceDepth = ppBraceStack[ppDepth - 1];
                }
                else if (dir == "endif") {
                    if (ppDepth > 0) --ppDepth;
                }
                continue;
            }

            const std::string& text = m_tokens[i].text;
            if (text == "(") ++parenDepth;
            else if (text == ")") --parenDepth;
            else if (text == "{") ++braceDepth;
            else if (text == "}") {
                if (braceDepth == 0) return i;
                --braceDepth;
            }
            else if (text == "[") ++bracketDepth;
            else if (text == "]") --bracketDepth;
            else if (text == ";" && parenDepth == 0 && braceDepth == 0 && bracketDepth == 0) return i + 1;
        }

        return endIdx;
    }

    // -- PARSING RULES

    void VKAParser::parseTokenRange(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        size_t i = beginIdx;
        while (i < endIdx) {
            if (m_tokens[i].type == Tokentype::Macro) {
                addNode(
                    tree, ASTNodeType::Syntax, "preprocessor",
                    m_tokens[i].startByte, m_tokens[i].endByte,
                    parentId, "", scope,
                    SyntaxNodeData{ "preprocessor", collapseToSingleLine(m_tokens[i].text) }
                );
                ++i;
                continue;
            }

            if (m_tokens[i].text == "namespace" && i + 2 < endIdx) {
                i = parseNamespace(tree, i, endIdx, parentId, scope);
                continue;
            }

            if (m_tokens[i].text == "extern" && i + 1 < endIdx) {
                i = parseExtern(tree, i, endIdx, parentId, scope);
                continue;
            }

            if (m_tokens[i].text == "{" || m_tokens[i].text == "}") {
                ++i;
                continue;
            }

            const size_t fnEnd = tryParseFunction(tree, i, endIdx, parentId, scope);
            if (fnEnd != i) {
                i = fnEnd;
                continue;
            }

            if (isControlKeyword(m_tokens[i].text)) {
                i = parseControlStatement(tree, i, endIdx, parentId, scope);
                continue;
            }

            const size_t stmtEnd = statementEndToken(i, endIdx);
            parseStatement(tree, i, stmtEnd, parentId, scope);
            i = std::max(stmtEnd, i + 1);
        }
    }

    size_t VKAParser::parseNamespace(ASTTree& tree, size_t nsIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        size_t openBrace = nsIdx + 1;
        while (openBrace < endIdx && m_tokens[openBrace].text != "{") ++openBrace;
        if (openBrace == endIdx) return nsIdx + 1;

        const size_t closeBrace = matchingTokenForward(openBrace, endIdx, "{", "}");
        const std::string nsName = tokenTextRange(nsIdx + 1, openBrace);
        const uint32_t nsNodeId = addNode(
            tree, ASTNodeType::Declaration, "namespace",
            m_tokens[nsIdx].startByte, closeBrace < endIdx ? m_tokens[closeBrace].endByte : m_tokens[openBrace].endByte,
            parentId, "", scope, SyntaxNodeData{ "namespace", "namespace " + nsName }
        );

        const std::string childScope = scope.empty() ? nsName : scope + "::" + nsName;
        if (closeBrace <= endIdx) parseTokenRange(tree, openBrace + 1, closeBrace, nsNodeId, childScope);
        return closeBrace < endIdx ? closeBrace + 1 : endIdx;
    }

    size_t VKAParser::parseExtern(VKA::DATA::ASTTree& tree, size_t extIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        size_t cursor = extIdx + 1;

        if (cursor < endIdx && m_tokens[cursor].type == VKA::DATA::Tokentype::StringLiteral) {
            ++cursor;
        }

        if (cursor < endIdx && m_tokens[cursor].text == "{") {
            const size_t openBrace = cursor;
            const size_t closeBrace = matchingTokenForward(openBrace, endIdx, "{", "}");
            const uint32_t endByte = closeBrace < endIdx ? m_tokens[closeBrace].endByte : m_tokens[openBrace].endByte;
            const std::string label = collapseToSingleLine(tokenTextRange(extIdx, openBrace));

            const uint32_t externNodeId = addNode(
                tree, ASTNodeType::Declaration, "extern_linkage",
                m_tokens[extIdx].startByte, endByte,
                parentId, "linkage", scope,
                SyntaxNodeData{ "extern_linkage", label }
            );

            const uint32_t blockId = addNode(
                tree, ASTNodeType::Block, "block",
                m_tokens[openBrace].startByte, endByte,
                externNodeId, "body", scope, BlockNodeData{}
            );

            if (closeBrace <= endIdx) {
                parseTokenRange(tree, openBrace + 1, closeBrace, blockId, scope);
            }
            return closeBrace < endIdx ? closeBrace + 1 : endIdx;
        }

        const size_t stmtEnd = statementEndToken(extIdx, endIdx);
        addNode(
            tree, ASTNodeType::Declaration, "extern_declaration",
            m_tokens[extIdx].startByte, m_tokens[stmtEnd - 1].endByte,
            parentId, "", scope,
            SyntaxNodeData{ "extern_declaration", collapseToSingleLine(tokenTextRange(extIdx, stmtEnd)) }
        );
        return stmtEnd;
    }

    size_t VKAParser::tryParseFunction(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        for (size_t openParen = beginIdx; openParen < endIdx && openParen < beginIdx + 32; ++openParen) {
            if (m_tokens[openParen].text == ";" || m_tokens[openParen].text == "{" || m_tokens[openParen].text == "=") return beginIdx;
            if (m_tokens[openParen].text != "(") continue;
            if (openParen == beginIdx) return beginIdx;

            const size_t closeParen = matchingTokenForward(openParen, endIdx, "(", ")");
            if (closeParen == endIdx) continue;

            size_t afterParen = closeParen + 1;
            while (afterParen < endIdx) {
                const std::string& t = m_tokens[afterParen].text;
                if (t == "const" || t == "volatile" || t == "override" || t == "final" || t == "&" || t == "&&") {
                    ++afterParen;
                }
                else if (t == "noexcept") {
                    ++afterParen;
                    if (afterParen < endIdx && m_tokens[afterParen].text == "(") {
                        afterParen = matchingTokenForward(afterParen, endIdx, "(", ")") + 1;
                    }
                }
                else {
                    break;
                }
            }

            if (afterParen >= endIdx || m_tokens[afterParen].text != "{") continue;

            size_t nameIdx = openParen - 1;
            while (nameIdx >= beginIdx + 2 && m_tokens[nameIdx - 1].text == "::") nameIdx -= 2;
            const std::string fnName = tokenTextRange(nameIdx, openParen);
            const std::string returnType = nameIdx > beginIdx ? m_tokens[nameIdx - 1].text : "";
            const bool noParameters = closeParen == openParen + 1 ||
                (closeParen == openParen + 2 && m_tokens[openParen + 1].text == "void");
            if (fnName == "if" || fnName == "for" || fnName == "while" || fnName == "switch") return beginIdx;

            const size_t openBrace = afterParen;
            const size_t closeBrace = matchingTokenForward(openBrace, endIdx, "{", "}");
            const uint32_t endByte = closeBrace < endIdx ? m_tokens[closeBrace].endByte : m_tokens[openBrace].endByte;

            const uint32_t fnNodeId = addNode(
                tree, ASTNodeType::FunctionDefinition, "function_definition",
                m_tokens[beginIdx].startByte, endByte, parentId, "", scope,
                FunctionDefinitionNodeData{ fnName, returnType, noParameters }
            );

            const std::string childScope = scope.empty() ? fnName : scope + "::" + fnName;
            const uint32_t blockNodeId = addNode(
                tree, ASTNodeType::Block, "block",
                m_tokens[openBrace].startByte, endByte, fnNodeId, "body", childScope, BlockNodeData{}
            );

            if (closeBrace <= endIdx) parseTokenRange(tree, openBrace + 1, closeBrace, blockNodeId, childScope);
            return closeBrace < endIdx ? closeBrace + 1 : endIdx;
        }
        return beginIdx;
    }

    size_t VKAParser::parseControlStatement(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        size_t body = beginIdx + 1;
        const bool condition = body < endIdx && m_tokens[body].text == "(";
        if (condition) {
            const size_t close = matchingTokenForward(body, endIdx, "(", ")");
            if (close < endIdx) body = close + 1;
        }
        const bool block = body < endIdx && m_tokens[body].text == "{" && m_tokens[beginIdx].text != "return";
        const size_t ctrlEnd = block ? std::min(matchingTokenForward(body, endIdx, "{", "}") + 1, endIdx)
                                     : statementEndToken(beginIdx, endIdx);
        const std::string kind = m_tokens[beginIdx].text + "_statement";

        const uint32_t ctrlNodeId = addNode(
            tree, ASTNodeType::ControlStatement, kind,
            m_tokens[beginIdx].startByte, m_tokens[ctrlEnd - 1].endByte,
            parentId, "", scope, SyntaxNodeData{ kind, collapseToSingleLine(tokenTextRange(beginIdx, ctrlEnd)) }
        );

        if (kind == "return_statement" && body < ctrlEnd) {
            const auto fnId = tree.astnodes[treeIndexOf(tree, parentId)].parent_id;
            if (fnId != kNoNode) {
                const auto* fn = std::get_if<FunctionDefinitionNodeData>(&tree.astnodes[treeIndexOf(tree, fnId)].data);
                if (fn && m_context && m_context->structspecs.count(fn->return_type)) {
                    const std::string type = fn->return_type;
                    const size_t start = body + (m_tokens[body].text == type ? 1 : 0);
                    if (start < ctrlEnd && m_tokens[start].text == "{")
                        parseInitializer(tree, start, ctrlEnd - 1, ctrlNodeId, scope, type, "");
                }
            }
        }

        const size_t scanEnd = (condition || block || kind == "else_statement") ? body : ctrlEnd;
        for (size_t i = beginIdx + 1; i + 1 < scanEnd; ++i) {
            if (m_tokens[i].type == Tokentype::Vkcommand && m_tokens[i + 1].text == "(")
                parseCommandCall(tree, i, scanEnd, ctrlNodeId, scope, condition ? "condition" : "value");
        }
        if (block) {
            const uint32_t blockId = addNode(tree, ASTNodeType::Block, "block", m_tokens[body].startByte,
                m_tokens[ctrlEnd - 1].endByte, ctrlNodeId, "body", scope, BlockNodeData{});
            parseTokenRange(tree, body + 1, ctrlEnd - 1, blockId, scope);
        }
        else if ((condition || kind == "else_statement") && body < ctrlEnd) {
            if (isControlKeyword(m_tokens[body].text))
                return parseControlStatement(tree, body, endIdx, ctrlNodeId, scope);
            parseStatement(tree, body, ctrlEnd, ctrlNodeId, scope);
        }
        return ctrlEnd;
    }

    void VKAParser::parseStatement(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        if (beginIdx >= endIdx) return;
        if (tryParseDeclaration(tree, beginIdx, endIdx, parentId, scope)) return;
        if (tryParseMemberAssignment(tree, beginIdx, endIdx, parentId, scope)) return;

        for (size_t i = beginIdx; i + 1 < endIdx; ++i) {
            const auto& tok = m_tokens[i];
            const bool isCmd = tok.type == Tokentype::Vkcommand
                || (m_context && m_context->commandspecs.count(tok.text))
                || (tok.text.size() > 2 && tok.text[0] == 'v' && tok.text[1] == 'k' && std::isupper(static_cast<unsigned char>(tok.text[2])));

            if (isCmd && m_tokens[i + 1].text == "(") {
                parseCommandCall(tree, i, endIdx, parentId, scope, "");
                return;
            }
        }

        const uint32_t exprId = addNode(
            tree, ASTNodeType::Expression, "expression",
            m_tokens[beginIdx].startByte, m_tokens[endIdx - 1].endByte,
            parentId, "", scope, ExpressionNodeData{ tokenTextRange(beginIdx, endIdx), false }
        );
        addEnumReferenceNodes(tree, beginIdx, endIdx, exprId, scope);
    }

    bool VKAParser::tryParseDeclaration(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        size_t typeIdx = endIdx;
        for (size_t i = beginIdx; i < endIdx; ++i) {
            const auto& tok = m_tokens[i];
            const bool isVkType = tok.type == Tokentype::Vktype || (tok.text.size() > 2 && tok.text[0] == 'V' && tok.text[1] == 'k');
            if (isVkType || tok.text == "auto") {
                typeIdx = i;
                break;
            }
        }
        if (typeIdx == endIdx || typeIdx + 1 >= endIdx) return false;

        size_t nameIdx = typeIdx + 1;
        while (nameIdx < endIdx && (m_tokens[nameIdx].text == "*" || m_tokens[nameIdx].text == "&" || m_tokens[nameIdx].text == "const")) {
            ++nameIdx;
        }
        if (nameIdx >= endIdx || m_tokens[nameIdx].type != Tokentype::Identifier) return false;

        const std::string& typeName = m_tokens[typeIdx].text;
        const std::string& varName = m_tokens[nameIdx].text;

        VulkanTypeCategory category = VulkanTypeCategory::Unknown;
        if (m_context) {
            if (auto it = m_context->typecategories.find(typeName); it != m_context->typecategories.end()) category = it->second;
            else if (m_context->structspecs.count(typeName)) category = VulkanTypeCategory::Struct;
            else if (m_context->handlespecs.count(typeName)) category = VulkanTypeCategory::Handle;
            else if (m_context->enumtypespecs.count(typeName)) category = VulkanTypeCategory::Enum;
            else if (m_context->bitmaskspecs.count(typeName)) category = VulkanTypeCategory::Bitmask;
        }

        const uint32_t declId = addNode(
            tree, ASTNodeType::VariableDecl, "vulkan_variable_decl",
            m_tokens[beginIdx].startByte, m_tokens[endIdx - 1].endByte,
            parentId, "", scope, VariableDeclNodeData{ typeName, varName, kNoNode }
        );
        addNode(
            tree, ASTNodeType::VulkanTypeRef, "vulkan_type_ref",
            m_tokens[typeIdx].startByte, m_tokens[typeIdx].endByte,
            declId, "type", scope, VulkanTypeRefNodeData{ typeName, category }
        );

        for (size_t i = nameIdx + 1; i < endIdx; ++i) {
            if (m_tokens[i].text == "{" || m_tokens[i].text == "=") {
                const size_t initBegin = (m_tokens[i].text == "=" && i + 1 < endIdx) ? i + 1 : i;
                const size_t initEnd = (m_tokens[endIdx - 1].text == ";") ? endIdx - 1 : endIdx;
                const uint32_t initId = parseInitializer(tree, initBegin, initEnd, declId, scope, typeName, varName);
                if (auto* declData = std::get_if<VariableDeclNodeData>(&tree.astnodes[treeIndexOf(tree, declId)].data)) {
                    declData->init_expression = initId;
                }
                break;
            }
        }
        return true;
    }

    uint32_t VKAParser::parseInitializer(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope, const std::string& typeName, const std::string& varName) {
        if (beginIdx >= endIdx) return kNoNode;

        const bool hasStructSpec = m_context && m_context->structspecs.count(typeName) != 0;
        if (hasStructSpec && m_tokens[beginIdx].text == "{") {
            const uint32_t structInitId = addNode(
                tree, ASTNodeType::VulkanStructInit, "vulkan_struct_init",
                m_tokens[beginIdx].startByte, m_tokens[endIdx - 1].endByte,
                parentId, "initializer", scope, VulkanStructInitNodeData{ typeName, varName, {} }
            );
            parseStructInitializerMembers(tree, beginIdx, endIdx, structInitId, scope, typeName);
            return structInitId;
        }

        const uint32_t exprId = addNode(
            tree, ASTNodeType::Expression, "initializer",
            m_tokens[beginIdx].startByte, m_tokens[endIdx - 1].endByte,
            parentId, "initializer", scope, ExpressionNodeData{ tokenTextRange(beginIdx, endIdx), false }
        );
        addEnumReferenceNodes(tree, beginIdx, endIdx, exprId, scope);
        for (size_t i = beginIdx; i + 1 < endIdx; ++i) {
            if (m_tokens[i].type == Tokentype::Vkcommand && m_tokens[i + 1].text == "(")
                parseCommandCall(tree, i, endIdx, exprId, scope, "value");
        }
        return exprId;
    }

    void VKAParser::parseStructInitializerMembers(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t structInitId, const std::string& scope, const std::string& typeName) {
        const size_t closeBrace = std::min(matchingTokenForward(beginIdx, endIdx, "{", "}"), endIdx);
        const VulkanStructSpec* structSpec = nullptr;
        if (m_context) {
            if (auto it = m_context->structspecs.find(typeName); it != m_context->structspecs.end()) structSpec = &it->second;
        }

        size_t memberBegin = beginIdx + 1;
        size_t position = 0;
        while (memberBegin < closeBrace) {
            int depth = 0;
            size_t memberEnd = memberBegin;
            for (; memberEnd < closeBrace; ++memberEnd) {
                const std::string& t = m_tokens[memberEnd].text;
                if (t == "{" || t == "(" || t == "[") ++depth;
                else if (t == "}" || t == ")" || t == "]") --depth;
                else if (t == "," && depth == 0) break;
            }

            if (memberBegin < memberEnd) {
                std::string memberName;
                size_t valBegin = memberBegin;
                if (m_tokens[memberBegin].text == "." && memberBegin + 1 < memberEnd) {
                    memberName = m_tokens[memberBegin + 1].text;
                    valBegin = memberBegin + 2;
                    if (valBegin < memberEnd && m_tokens[valBegin].text == "=") ++valBegin;
                }
                else if (structSpec && position < structSpec->members.size()) {
                    memberName = structSpec->members[position].name;
                }
                ++position;

                const std::string label = memberName.empty() ? collapseToSingleLine(tokenTextRange(memberBegin, memberEnd)) : typeName + "::" + memberName;
                const uint32_t memberId = addNode(
                    tree, ASTNodeType::Syntax, "vulkan_struct_member_init",
                    m_tokens[memberBegin].startByte, m_tokens[memberEnd - 1].endByte,
                    structInitId, memberName.empty() ? "member" : memberName, scope,
                    SyntaxNodeData{ "vulkan_struct_member_init", label }
                );

                if (structSpec && !memberName.empty() && !structSpec->findMember(memberName)) {
                    ASTNode& memberNode = tree.astnodes[treeIndexOf(tree, memberId)];
                    memberNode.status = NodeStatus::Warning;
                    memberNode.statusMsg = "Member is not present in vk.xml spec for " + typeName;
                    m_globalData.parserlogs.push_back(m_filepath + ":" + std::to_string(memberNode.line) + ": " + memberNode.statusMsg);
                }
                addEnumReferenceNodes(tree, valBegin, memberEnd, memberId, scope);
            }
            memberBegin = memberEnd + 1;
        }
    }

    bool VKAParser::tryParseMemberAssignment(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        size_t eqIdx = endIdx;
        for (size_t i = beginIdx; i < endIdx; ++i) {
            if (m_tokens[i].text == "=") { eqIdx = i; break; }
        }
        if (eqIdx == endIdx || beginIdx + 2 >= eqIdx) return false;

        size_t memberIdx = endIdx;
        for (size_t i = beginIdx; i + 1 < eqIdx; ++i) {
            if (m_tokens[i].text == "." || m_tokens[i].text == "->") memberIdx = i + 1;
        }
        if (memberIdx == endIdx || memberIdx >= eqIdx) return false;

        const uint32_t assignId = addNode(
            tree, ASTNodeType::VulkanMemberAccess, "vulkan_member_assignment",
            m_tokens[beginIdx].startByte, m_tokens[endIdx - 1].endByte,
            parentId, "", scope, ExpressionNodeData{ tokenTextRange(beginIdx, endIdx), false }
        );
        addEnumReferenceNodes(tree, eqIdx + 1, endIdx, assignId, scope);
        return true;
    }

    uint32_t VKAParser::parseCommandCall(ASTTree& tree, size_t cmdIdx, size_t endIdx, uint32_t parentId, const std::string& scope, const std::string& role) {
        const size_t closeParen = matchingTokenForward(cmdIdx + 1, endIdx, "(", ")");
        const uint32_t endByte = closeParen < endIdx ? m_tokens[closeParen].endByte : m_tokens[cmdIdx].endByte;
        const std::string& cmdName = m_tokens[cmdIdx].text;

        const uint32_t callId = addNode(
            tree, ASTNodeType::FunctionCall, "vulkan_command_call",
            m_tokens[cmdIdx].startByte, endByte, parentId, role, scope,
            FunctionCallNodeData{ cmdName, {} }
        );

        if (!m_context || !m_context->commandspecs.count(cmdName)) {
            ASTNode& callNode = tree.astnodes[treeIndexOf(tree, callId)];
            callNode.status = NodeStatus::Warning;
            callNode.statusMsg = "Vulkan-like command was not found in vk.xml data";
            m_globalData.parserlogs.push_back(m_filepath + ":" + std::to_string(callNode.line) + ": " + callNode.statusMsg + ": " + cmdName);
        }

        size_t argBegin = cmdIdx + 2;
        size_t argIndex = 0;
        while (argBegin < closeParen) {
            int depth = 0;
            size_t argEnd = argBegin;
            for (; argEnd < closeParen; ++argEnd) {
                const std::string& t = m_tokens[argEnd].text;
                if (t == "(" || t == "{" || t == "[") ++depth;
                else if (t == ")" || t == "}" || t == "]") --depth;
                else if (t == "," && depth == 0) break;
            }

            if (argBegin < argEnd) {
                const uint32_t argId = addNode(
                    tree, ASTNodeType::Expression, "argument",
                    m_tokens[argBegin].startByte, m_tokens[argEnd - 1].endByte,
                    callId, "arg" + std::to_string(argIndex), scope,
                    ExpressionNodeData{ tokenTextRange(argBegin, argEnd), m_tokens[argBegin].text == "&" }
                );
                if (auto* callData = std::get_if<FunctionCallNodeData>(&tree.astnodes[treeIndexOf(tree, callId)].data)) {
                    callData->arguments_indices.push_back(argId);
                }
                addEnumReferenceNodes(tree, argBegin, argEnd, argId, scope);
            }
            ++argIndex;
            argBegin = argEnd + 1;
        }
        return callId;
    }

    void VKAParser::addEnumReferenceNodes(ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope) {
        for (size_t i = beginIdx; i < endIdx; ++i) {
            const auto& tok = m_tokens[i];
            if (tok.type != Tokentype::Vkenum && tok.text.rfind("VK_", 0) != 0) continue;

            std::string owner;
            if (m_context) {
                if (auto it = m_context->enumvalueowners.find(tok.text); it != m_context->enumvalueowners.end()) owner = it->second;
            }
            addNode(
                tree, ASTNodeType::VulkanEnumRef, "vulkan_enum_ref",
                tok.startByte, tok.endByte, parentId, "enum", scope,
                VulkanEnumRefNodeData{ tok.text, owner }
            );
        }
    }

    // -- MAKING GRAPHS

    static std::unordered_map<uint32_t, size_t> buildNodeIndex(const ASTTree& tree) {
        std::unordered_map<uint32_t, size_t> index;
        index.reserve(tree.astnodes.size());
        for (size_t i = 0; i < tree.astnodes.size(); ++i) index.emplace(tree.astnodes[i].id, i);
        return index;
    }

    bool VKAParser::isRootNode(uint32_t nodeid, const ASTTree& tree) {
        for (const ASTNode& node : tree.astnodes) if (node.id == nodeid) return node.parent_id == kNoNode;
        return false;
    }

    void VKAParser::flatasttree(uint32_t nodeid, uint32_t parentoutpin, ASTTree& tree, GraphContext& ctx) {
        const auto indexByNodeId = buildNodeIndex(tree);
        std::unordered_set<uint64_t> existingEdges;
        for (const LinkArrow& link : ctx.links) existingEdges.insert((uint64_t(link.startnpinid) << 32) | link.endpinid);

        std::unordered_set<uint32_t> visited;
        std::vector<std::pair<uint32_t, uint32_t>> pending{ {nodeid, parentoutpin} };

        while (!pending.empty()) {
            auto [curId, parentPin] = pending.back();
            pending.pop_back();

            const auto it = indexByNodeId.find(curId);
            if (it == indexByNodeId.end() || !visited.insert(curId).second) continue;

            const ASTNode& node = tree.astnodes[it->second];
            if (parentPin != kNoNode && node.input_pin_id != kNoNode && existingEdges.insert((uint64_t(parentPin) << 32) | node.input_pin_id).second) {
                ctx.createLink(parentPin, node.input_pin_id);
            }

            for (uint32_t childId : node.children_indices) pending.emplace_back(childId, node.output_pin_id);
        }
    }

    void VKAParser::layoutASTTree(uint32_t nodeid, float depth_y, float& current_x, ASTTree& tree) {
        const auto indexByNodeId = buildNodeIndex(tree);
        std::unordered_set<uint32_t> visited;
        std::vector<std::pair<uint32_t, float>> pending{ {nodeid, depth_y} };

        while (!pending.empty()) {
            auto [curId, curDepth] = pending.back();
            pending.pop_back();

            const auto it = indexByNodeId.find(curId);
            if (it == indexByNodeId.end() || !visited.insert(curId).second) continue;

            ASTNode& node = tree.astnodes[it->second];
            node.pos_x = curDepth;
            node.pos_y = current_x;
            current_x += 150.0f;

            for (auto rIt = node.children_indices.rbegin(); rIt != node.children_indices.rend(); ++rIt) {
                pending.emplace_back(*rIt, curDepth + 520.0f);
            }
        }
    }

    void VKAParser::buildGraphLayout(ASTTree& tree, GraphContext& ctx) {
        ctx.links.clear();
        ctx.pin_map.clear();
        ctx.nextlinkid = 1;

        const auto indexByNodeId = buildNodeIndex(tree);
        for (const ASTNode& node : tree.astnodes) {
            ctx.pin_map.emplace(node.input_pin_id, Pin{ node.input_pin_id, node.id, PinKind::Input, node.role });
            ctx.pin_map.emplace(node.output_pin_id, Pin{ node.output_pin_id, node.id, PinKind::Output, node.children_indices.empty() ? "" : "Children" });

            std::unordered_set<uint32_t> linkedChildren;
            for (uint32_t childId : node.children_indices) {
                const auto childIt = indexByNodeId.find(childId);
                if (childIt != indexByNodeId.end() && linkedChildren.insert(childId).second) {
                    ctx.createLink(node.output_pin_id, tree.astnodes[childIt->second].input_pin_id);
                }
            }
        }

        float layoutY = 50.0f;
        for (const ASTNode& node : tree.astnodes) {
            if (node.parent_id == kNoNode) layoutASTTree(node.id, 50.0f, layoutY, tree);
        }
    }

} // VKA::PARSER::CUSTOM
