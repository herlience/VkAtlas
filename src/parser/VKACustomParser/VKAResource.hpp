#pragma once

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "../../common/VKAHash.hpp"
#include "../../common/VkAtlasData.h"
#include "VKASpecCache.hpp"

namespace VKA::PARSER::RESOURCE {
    class VKAResourceManager {
    public:
        std::unordered_map<uint32_t, size_t> idToIndex;
        std::unordered_map<std::string, VKA::DATA::SymbolEntry> symbolTable;
        std::vector<VKA::DATA::TrackedExpression> trackedExpressions;

        void collect(const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);

        VKA::DATA::SymbolEntry* findSymbol(const std::string& scope, const std::string& varName);
        const VKA::DATA::SymbolEntry* findSymbol(const std::string& scope, const std::string& varName) const;

    private:
        static std::string makeSymbolKey(const std::string& scope, const std::string& varName);
        static std::string trim(std::string_view sv);
        static std::string extractBaseTypeName(std::string_view rawType);

        void assignStructMember(VKA::DATA::SymbolEntry& sym,
            std::string_view memberName,
            uint64_t value,
            uint32_t sourceNodeId,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);

        void collectNode(const VKA::DATA::ASTNode& node,
            const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);

        void collectStructInit(const VKA::DATA::ASTNode& initNode,
            const std::string& symbolKey,
            const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);

        void collectMemberAssign(const VKA::DATA::ASTNode& assignNode,
            const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);

        uint64_t evaluateNodeValue(const VKA::DATA::ASTNode& node,
            const VKA::DATA::ASTTree& tree,
            const VKA::DATA::GraphContext& ctx) const;
    };

} // namespace VKA::PARSER::RESOURCE

