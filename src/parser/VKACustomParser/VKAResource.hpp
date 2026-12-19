#pragma once

#include <string_view>
#include "VKASpecCache.hpp"

namespace VKA::PARSER::RESOURCE {

    class VKAResourceManager {
    public:
        std::unordered_map<uint32_t, size_t> idToIndex;
        std::vector<VKA::DATA::SymbolEntry> symbols;
        std::vector<VKA::DATA::TrackedExpression> trackedExpressions;
        std::vector<VKA::DATA::TrackedArgument> arguments;
        std::unordered_map<uint32_t, std::string> wrapperSources;
        uint32_t structCount = 0;

        void collect(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache, const VKA::DATA::ASTTree* contextTree = nullptr);

        const VKA::DATA::ASTNode* findNode(const VKA::DATA::ASTTree& tree, uint32_t nodeId) const;

    private:
        struct WrapperInfo {
            std::string type;
            std::string source;
            std::vector<VKA::DATA::TrackedExpression> writes;
        };

        std::unordered_map<std::string, uint32_t> symbolTable;
        std::unordered_map<std::string, uint32_t> handleCopies;
        std::unordered_map<std::string, WrapperInfo> wrappers;

        void indexWrappers(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);
        const WrapperInfo* findWrapper(std::string scope, std::string_view call) const;
        void collectInitializer(const VKA::DATA::ASTNode& init, uint32_t index,
            const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx,
            const VKA::PARSER::SPECCACHE::CompiledStructRule& rule,
            std::vector<VKA::DATA::TrackedExpression>& writes) const;

        static std::string makeSymbolKey(uint32_t blockId, std::string_view name);
        static std::string_view trim(std::string_view text);
        uint32_t findSymbol(const VKA::DATA::ASTTree& tree, uint32_t parentId, std::string_view name) const;
        VKA::DATA::TrackedValue evaluateValue(std::string_view text, uint32_t parentId,
            const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx) const;

        void collectDeclaration(const VKA::DATA::ASTNode& node, const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx, const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);
        void collectAssignment(const VKA::DATA::ASTNode& node, const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx, const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);
        void collectCall(const VKA::DATA::ASTNode& node, const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx);
    };

} // VKA::PARSER::RESOURCE
