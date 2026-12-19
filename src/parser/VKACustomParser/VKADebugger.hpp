#pragma once

#include "VKAResource.hpp"

namespace VKA::PARSER::DEBUGGER {

    class VKADebugger {
    public:
        std::vector<VKA::DATA::DiagnosticIssue> issues;
        std::optional<bool> rayQuery;

        void validate(VKA::DATA::ASTTree& tree,
            const VKA::PARSER::RESOURCE::VKAResourceManager& resourceMgr,
            const VKA::PARSER::SPECCACHE::VKASpecCache& specCache);

    private:
        struct StructState {
            uint64_t values[64] = {};
            uint32_t memberNodeIds[64] = {};
            uint64_t knownMask = 0;
            uint64_t addressMask = 0;
            uint32_t initNodeId = UINT32_MAX;
            bool visiting = false;

            bool known(uint8_t idx) const { return (knownMask & (1ULL << idx)) != 0; }
            uint32_t source(uint8_t idx) const { return memberNodeIds[idx] ? memberNodeIds[idx] : initNodeId; }
            void apply(const VKA::DATA::TrackedExpression& expr);
        };

        struct HandleState {
            uint32_t createNodeId = UINT32_MAX;
            uint32_t destroyNodeId = UINT32_MAX;
        };

        struct ValidationContext {
            VKA::DATA::ASTTree& tree;
            const VKA::PARSER::RESOURCE::VKAResourceManager& resources;
            const VKA::PARSER::SPECCACHE::VKASpecCache& cache;
            std::vector<StructState> states;
            std::vector<HandleState> handles;
        };

        void validateCommandCall(ValidationContext& ctx, const VKA::DATA::TrackedExpression& expr);
        void validateStruct(ValidationContext& ctx, uint32_t symbolIndex, uint64_t typeID, uint32_t callNodeId);
        void validateAccess(ValidationContext& ctx, const StructState& state,
            const VKA::PARSER::SPECCACHE::CompiledStructRule& rule, uint32_t callNodeId);

        void reportIssue(ValidationContext& ctx, uint32_t nodeId, uint32_t callNodeId,
            uint32_t vuidIndex, const char* ruleId, std::string message, std::string found,
            std::string expected, VKA::DATA::NodeStatus severity = VKA::DATA::NodeStatus::Error);

        static std::string describeValue(const ValidationContext& ctx, const StructState& state,
            const VKA::PARSER::SPECCACHE::CompiledStructRule& rule, uint8_t idx);
    };

} // VKA::PARSER::DEBUGGER
