#pragma once
#include "../../common/VkAtlasData.h"
#include <string>
#include <string_view>
#include <vector>

namespace VKA::PARSER::CUSTOM {

    class VKAParser {
        std::string m_source;
        std::string m_filepath;
        VKA::DATA::DataFromParser& m_globalData;
        const VKA::DATA::GraphContext* m_context = nullptr;

        std::vector<VKA::DATA::Token> m_tokens;
        uint32_t m_nextNodeId = 1;

        // Yardýmcýlar
        std::string sourceSlice(uint32_t startByte, uint32_t endByte) const;
        std::string tokenTextRange(size_t beginIdx, size_t endIdx) const;
        size_t treeIndexOf(const VKA::DATA::ASTTree& tree, uint32_t nodeId) const;
        void setSourceLocation(VKA::DATA::ASTNode& node) const;

        uint32_t addNode(
            VKA::DATA::ASTTree& tree,
            VKA::DATA::ASTNodeType nodeType,
            std::string syntaxKind,
            uint32_t startByte,
            uint32_t endByte,
            uint32_t parentNodeId,
            std::string role,
            std::string scope,
            decltype(VKA::DATA::ASTNode::data) nodeData);

        // Kapsam ve Sýnýr Bulucular
        size_t matchingTokenForward(size_t openIdx, size_t endIdx, const std::string& left, const std::string& right) const;
        size_t statementEndToken(size_t beginIdx, size_t endIdx) const;

        // Parse Adýmlarý
        void parseTokenRange(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        size_t parseNamespace(VKA::DATA::ASTTree& tree, size_t nsIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        size_t parseExtern(VKA::DATA::ASTTree& tree, size_t extIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        size_t tryParseFunction(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        size_t parseControlStatement(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        void parseStatement(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        bool tryParseDeclaration(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        uint32_t parseInitializer(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope, const std::string& typeName, const std::string& varName);
        void parseStructInitializerMembers(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t structInitId, const std::string& scope, const std::string& typeName);
        bool tryParseMemberAssignment(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope);
        uint32_t parseCommandCall(VKA::DATA::ASTTree& tree, size_t cmdIdx, size_t endIdx, uint32_t parentId, const std::string& scope, const std::string& role);
        void addEnumReferenceNodes(VKA::DATA::ASTTree& tree, size_t beginIdx, size_t endIdx, uint32_t parentId, const std::string& scope);

    public:
        VKAParser(std::string source, std::string filepath, VKA::DATA::DataFromParser& globalData);
        VKAParser(std::string source, std::string filepath, VKA::DATA::DataFromParser& globalData, const VKA::DATA::GraphContext& context);

        void parse(VKA::DATA::ASTTree& tree);
        void parse(VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& context);
        void flatasttree(uint32_t nodeid, uint32_t parentoutpin, VKA::DATA::ASTTree& tree, VKA::DATA::GraphContext& ctx);
        void layoutASTTree(uint32_t nodeid, float depth_y, float& current_x, VKA::DATA::ASTTree& tree);
        bool isRootNode(uint32_t nodeid, const VKA::DATA::ASTTree& tree);
        void buildGraphLayout(VKA::DATA::ASTTree& tree, VKA::DATA::GraphContext& ctx);
    };
}