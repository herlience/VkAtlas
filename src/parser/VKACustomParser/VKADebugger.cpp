#include "VKADebugger.hpp"

#include <algorithm>
#include <format>

namespace VKA::PARSER::DEBUGGER {

    using namespace VKA::DATA;
    using namespace VKA::PARSER::SPECCACHE;

    // -- SOURCE ORDER

    void VKADebugger::StructState::apply(const TrackedExpression& expr) {
        if (expr.kind == TrackedExprKind::StructInit) {
            *this = {};
            initNodeId = expr.nodeId;
            if (expr.value.known) knownMask = UINT64_MAX;
            return;
        }

        const uint8_t idx = expr.memberIdx;
        const uint64_t bit = 1ULL << idx;
        values[idx] = expr.value.value;
        memberNodeIds[idx] = expr.nodeId;
        knownMask = expr.value.known ? knownMask | bit : knownMask & ~bit;
        addressMask = expr.value.isAddress ? addressMask | bit : addressMask & ~bit;
    }

    void VKADebugger::validate(ASTTree& tree, const VKA::PARSER::RESOURCE::VKAResourceManager& resourceMgr,
        const VKASpecCache& specCache) {
        issues.clear();
        for (auto& node : tree.astnodes) {
            if (!node.debuggerStatus) continue;
            node.status = NodeStatus::Success;
            node.statusMsg.clear();
            node.debuggerStatus = false;
        }

        ValidationContext ctx{ tree, resourceMgr, specCache };
        ctx.states.resize(resourceMgr.structCount);
        ctx.handles.resize(resourceMgr.symbols.size());
        for (const auto& expr : resourceMgr.trackedExpressions) {
            switch (expr.kind) {
            case TrackedExprKind::StructInit:
            case TrackedExprKind::MemberAssign:
                ctx.states[resourceMgr.symbols[expr.symbolIndex].stateIndex].apply(expr);
                break;
            case TrackedExprKind::VulkanCall:
                validateCommandCall(ctx, expr);
                break;
            case TrackedExprKind::HandleEscape:
            case TrackedExprKind::HandleReset:
                ctx.handles[expr.symbolIndex] = {};
                break;
            }
        }

        for (size_t i = 0; i < ctx.handles.size(); ++i) {
            const auto& handle = ctx.handles[i];
            if (handle.createNodeId == UINT32_MAX || handle.destroyNodeId != UINT32_MAX) continue;
            const auto& sym = resourceMgr.symbols[i];
            reportIssue(ctx, sym.declNodeId, handle.createNodeId, UINT32_MAX, "VKATLAS-HANDLE-LIFETIME",
                "No local release or return observed", sym.typeName + " " + sym.variableName,
                "Check ownership transfer or release on the successful creation path.", NodeStatus::Warning);
        }
    }

    void VKADebugger::validateCommandCall(ValidationContext& ctx, const TrackedExpression& expr) {
        const auto* node = ctx.resources.findNode(ctx.tree, expr.nodeId);
        if (!node) return;
        const auto* data = std::get_if<FunctionCallNodeData>(&node->data);
        if (!data) return;
        auto it = ctx.cache.commandRules.find(VKA::HASH::typeToBinaryID(data->function_name));
        if (it == ctx.cache.commandRules.end()) return;

        const auto& rule = it->second;
        const auto& h = rule.header;
        const size_t count = std::min<size_t>(data->arguments_indices.size(), h.paramCount);
        for (uint8_t i = 0; i < count; ++i) {
            const auto& arg = ctx.resources.arguments[expr.firstArg + i];
            const auto& param = rule.parameters[i];
            const uint64_t bit = 1ULL << i;
            if (param.countParamIdx >= 0) {
                const auto idx = static_cast<uint8_t>(param.countParamIdx);
                if (idx >= count) continue;
                const auto& length = ctx.resources.arguments[expr.firstArg + idx].value;
                if (!length.known || !length.value) continue;
            }

            if ((h.nonNullPtrMask & bit) && arg.value.known && !arg.value.value) {
                reportIssue(ctx, node->id, node->id, param.parameterVuid, "VKATLAS-NULL-ARGUMENT",
                    data->function_name + " requires a pointer", rule.paramNames[i] + " = null",
                    "A valid pointer for " + rule.paramNames[i]);
            }
            if (arg.symbolIndex == UINT32_MAX) continue;

            if ((h.structPtrMask & bit) && arg.value.isAddress)
                validateStruct(ctx, arg.symbolIndex, param.typeID, node->id);

            const auto& sym = ctx.resources.symbols[arg.symbolIndex];
            if (!sym.isOwnedHandle || sym.typeID != param.typeID) continue;
            auto& handle = ctx.handles[arg.symbolIndex];
            if ((h.outputHandleMask & bit) && arg.value.isAddress) {
                handle = { node->id, UINT32_MAX };
            }
            else if (h.destroyTargetIdx == i && (arg.value.isAddress == (param.countParamIdx >= 0))) {
                if (handle.createNodeId == UINT32_MAX && arg.value.known && !arg.value.value) continue;
                if (handle.destroyNodeId != UINT32_MAX && node->parent_id == sym.blockId) {
                    const auto* first = ctx.resources.findNode(ctx.tree, handle.destroyNodeId);
                    if (first && first->parent_id == sym.blockId) {
                        reportIssue(ctx, node->id, node->id, UINT32_MAX, "VKATLAS-REPEATED-DESTROY",
                            "Repeated destroy call", sym.variableName + " was passed to destroy at line " + std::to_string(first->line),
                            "Check for a null handle or a new creation between releases.", NodeStatus::Warning);
                    }
                }
                handle.destroyNodeId = node->id;
            }
        }
    }

    // -- STRUCT RULES

    void VKADebugger::validateStruct(ValidationContext& ctx, uint32_t symbolIndex, uint64_t typeID, uint32_t callNodeId) {
        const auto& sym = ctx.resources.symbols[symbolIndex];
        if (sym.stateIndex == UINT32_MAX) return;
        const auto it = ctx.cache.structRules.find(sym.typeID);
        if (it == ctx.cache.structRules.end() || it->second.header.canonicalTypeID != typeID) return;

        const auto& rule = it->second;
        const auto& h = rule.header;
        auto& state = ctx.states[sym.stateIndex];
        if (state.visiting) return;
        state.visiting = true;

        if (h.sTypeIdx >= 0) {
            const auto idx = static_cast<uint8_t>(h.sTypeIdx);
            if (state.known(idx) && state.values[idx] != h.expectedSType) {
                reportIssue(ctx, state.source(idx), callNodeId, h.sTypeVuid, "VKATLAS-STYPE",
                    sym.typeName + " has an incorrect sType", describeValue(ctx, state, rule, idx),
                    "sType = " + rule.expectedSTypeName);
            }
        }

        for (const auto& mask : rule.bitmaskRules) {
            const uint8_t idx = mask.memberIdx;
            if (!state.known(idx)) continue;
            const uint64_t invalid = state.values[idx] & ~mask.validMask;
            if (invalid) {
                reportIssue(ctx, state.source(idx), callNodeId, mask.parameterVuid, "VKATLAS-FLAG-BITS",
                    sym.typeName + " contains unsupported bits", describeValue(ctx, state, rule, idx),
                    std::format("Clear bits {:#x} in {}", invalid, rule.memberNames[idx]));
            }
            else if (mask.isRequired && !state.values[idx]) {
                reportIssue(ctx, state.source(idx), callNodeId, mask.requiredVuid, "VKATLAS-EMPTY-MASK",
                    sym.typeName + " requires a nonzero mask", describeValue(ctx, state, rule, idx),
                    "Set at least one valid bit in " + rule.memberNames[idx]);
            }
        }

        for (const auto& pair : rule.lenPairs) {
            const uint8_t idx = pair.ptrMemberIdx;
            if (!state.known(idx)) continue;
            if (pair.countMemberIdx >= 0) {
                const auto count = static_cast<uint8_t>(pair.countMemberIdx);
                if (!state.known(count) || !state.values[count]) continue;
            }
            if (!pair.isOptional && !state.values[idx]) {
                std::string found = rule.memberNames[idx] + " = null";
                if (pair.countMemberIdx >= 0)
                    found += ", " + describeValue(ctx, state, rule, static_cast<uint8_t>(pair.countMemberIdx));
                reportIssue(ctx, state.source(idx), callNodeId, pair.parameterVuid, "VKATLAS-NULL-MEMBER",
                    sym.typeName + " requires a pointer", std::move(found), "A valid pointer for " + rule.memberNames[idx]);
            }
            else if (pair.structTypeID && (state.addressMask & (1ULL << idx))) {
                const uint32_t target = static_cast<uint32_t>(state.values[idx] - 1);
                validateStruct(ctx, target, pair.structTypeID, callNodeId);
            }
        }
        if (!rule.accessRules.empty()) validateAccess(ctx, state, rule, callNodeId);
        state.visiting = false;
    }

    void VKADebugger::validateAccess(ValidationContext& ctx, const StructState& state,
        const CompiledStructRule& rule, uint32_t callNodeId) {
        for (const auto& access : rule.accessRules) {
            const uint8_t a = access.accessIdx;
            const uint8_t s = access.stageIdx;
            if (!state.known(a) || !state.known(s)) continue;
            if (!(state.values[a] & access.accessBit) || (state.values[s] & access.allowedStages)) continue;
            if (access.condition == FeatureCondition::RayQueryEnabled && rayQuery != true) continue;
            if (access.condition == FeatureCondition::RayQueryDisabled && rayQuery != false) continue;

            std::string found = describeValue(ctx, state, rule, a) + ", " + describeValue(ctx, state, rule, s);
            const bool color = access.condition == FeatureCondition::Always;
            if (!color) found += *rayQuery ? ", rayQuery enabled" : ", rayQuery disabled";
            reportIssue(ctx, state.source(a), callNodeId, access.vuidIndex,
                color ? "VKATLAS-COLOR-WRITE-STAGE" : "VKATLAS-AS-READ-STAGE",
                rule.memberNames[a] + " is incompatible with " + rule.memberNames[s], std::move(found),
                color ? "Include COLOR_ATTACHMENT_OUTPUT, ALL_GRAPHICS or ALL_COMMANDS"
                      : "Include a stage supporting acceleration structure reads for this rayQuery setting");
        }
    }

    // -- DIAGNOSTICS

    std::string VKADebugger::describeValue(const ValidationContext& ctx, const StructState& state,
        const CompiledStructRule& rule, uint8_t idx) {
        std::string result = rule.memberNames[idx] + " = ";
        if (!state.memberNodeIds[idx]) return result + "0 (zero-initialized)";
        if (ctx.resources.wrapperSources.count(state.memberNodeIds[idx]))
            return result + std::to_string(state.values[idx]) + " (wrapper return)";
        const auto* node = ctx.resources.findNode(ctx.tree, state.memberNodeIds[idx]);
        if (node) {
            std::string_view rhs = node->source_text;
            const auto eq = rhs.find('=');
            if (eq != std::string_view::npos) rhs.remove_prefix(eq + 1);
            const auto begin = rhs.find_first_not_of(" \t\r\n");
            const auto end = rhs.find_last_not_of(" \t\r\n;");
            if (begin != std::string_view::npos && end != std::string_view::npos)
                return result + std::string(rhs.substr(begin, end - begin + 1));
        }
        return result + std::to_string(state.values[idx]);
    }

    void VKADebugger::reportIssue(ValidationContext& ctx, uint32_t nodeId, uint32_t callNodeId,
        uint32_t vuidIndex, const char* ruleId, std::string message, std::string found,
        std::string expected, NodeStatus severity) {
        auto it = ctx.resources.idToIndex.find(nodeId);
        if (it == ctx.resources.idToIndex.end()) return;
        ASTNode& target = ctx.tree.astnodes[it->second];

        auto& issue = issues.emplace_back();
        issue.nodeId = nodeId;
        issue.callNodeId = callNodeId;
        issue.vuidIndex = vuidIndex;
        issue.severity = severity;
        issue.ruleId = ruleId;
        issue.message = std::move(message);
        issue.found = std::move(found);
        issue.expected = std::move(expected);
        issue.source = target.filepath + ":" + std::to_string(target.line);
        if (auto origin = ctx.resources.wrapperSources.find(nodeId); origin != ctx.resources.wrapperSources.end())
            issue.source = origin->second + " -> " + issue.source;
        if (const auto* call = ctx.resources.findNode(ctx.tree, callNodeId)) {
            if (const auto* data = std::get_if<FunctionCallNodeData>(&call->data))
                issue.source += " -> " + data->function_name + " at line " + std::to_string(call->line);
        }

        const auto& id = vuidIndex < ctx.cache.vuids.size() ? ctx.cache.vuids[vuidIndex].vuid : issue.ruleId;
        if (!target.statusMsg.empty()) target.statusMsg += "\n\n";
        target.statusMsg += issue.message + "\nFound  " + issue.found + "\nExpected  " + issue.expected +
            "\nSource  " + issue.source + "\n" + id;
        if (vuidIndex < ctx.cache.vuids.size()) target.statusMsg += "\n" + ctx.cache.vuids[vuidIndex].text;
        target.debuggerStatus = true;
        if (target.status < severity) target.status = severity;
    }

} // VKA::PARSER::DEBUGGER
