#include "VKAResource.hpp"

#include <charconv>

namespace VKA::PARSER::RESOURCE {

    using namespace VKA::DATA;
    using VKA::PARSER::SPECCACHE::VKASpecCache;

    void VKAResourceManager::collect(const ASTTree& tree, const GraphContext& ctx,
        const VKASpecCache& specCache, const ASTTree* contextTree) {
        idToIndex.clear();
        symbolTable.clear();
        symbols.clear();
        trackedExpressions.clear();
        arguments.clear();
        handleCopies.clear();
        wrapperSources.clear();
        wrappers.clear();
        structCount = 0;
        if (contextTree && !contextTree->astnodes.empty()) indexWrappers(*contextTree, ctx, specCache);

        idToIndex.reserve(tree.astnodes.size());
        for (size_t i = 0; i < tree.astnodes.size(); ++i) {
            idToIndex.emplace(tree.astnodes[i].id, i);
        }

        for (const ASTNode& node : tree.astnodes) {
            if (node.type == ASTNodeType::VariableDecl) {
                collectDeclaration(node, tree, ctx, specCache);
            }
            else if (node.type == ASTNodeType::VulkanMemberAccess || node.syntax_kind == "expression") {
                collectAssignment(node, tree, ctx, specCache);
            }
            else if (node.type == ASTNodeType::FunctionCall || node.type == ASTNodeType::VulkanCommandCall) {
                collectCall(node, tree, ctx);
            }
            else if (node.syntax_kind == "return_statement") {
                const auto name = trim(std::string_view(node.source_text).substr(6));
                const uint32_t index = findSymbol(tree, node.parent_id, name);
                if (index != UINT32_MAX && symbols[index].isOwnedHandle)
                    trackedExpressions.push_back({ node.id, index, 0, TrackedExprKind::HandleEscape });
                if (!handleCopies.empty()) {
                    const std::string prefix = makeSymbolKey(node.parent_id, name) + ".";
                    for (const auto& [field, handle] : handleCopies) {
                        if (field.starts_with(prefix))
                            trackedExpressions.push_back({ node.id, handle, 0, TrackedExprKind::HandleEscape });
                    }
                }
            }
        }
    }

    const ASTNode* VKAResourceManager::findNode(const ASTTree& tree, uint32_t nodeId) const {
        auto it = idToIndex.find(nodeId);
        return it == idToIndex.end() ? nullptr : &tree.astnodes[it->second];
    }

    std::string_view VKAResourceManager::trim(std::string_view text) {
        const size_t begin = text.find_first_not_of(" \r\n\t");
        const size_t end = text.find_last_not_of(" \r\n\t;");
        if (begin == std::string_view::npos || end == std::string_view::npos) return {};
        return text.substr(begin, end - begin + 1);
    }

    std::string VKAResourceManager::makeSymbolKey(uint32_t blockId, std::string_view name) {
        return std::to_string(blockId) + "::" + std::string(name);
    }

    uint32_t VKAResourceManager::findSymbol(const ASTTree& tree, uint32_t parentId, std::string_view name) const {
        if (name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != std::string_view::npos)
            return UINT32_MAX;
        while (const ASTNode* parent = findNode(tree, parentId)) {
            auto it = symbolTable.find(makeSymbolKey(parentId, name));
            if (it != symbolTable.end()) return it->second;
            parentId = parent->parent_id;
        }
        return UINT32_MAX;
    }

    // Only accept complete expressions. A partial mask or an unresolved name is unknown.
    TrackedValue VKAResourceManager::evaluateValue(std::string_view text, uint32_t parentId,
        const ASTTree& tree, const GraphContext& ctx) const {
        text = trim(text);
        if (text.empty()) return {};
        if (text == "nullptr" || text == "NULL" || text == "VK_NULL_HANDLE" ||
            text == "false" || text == "VK_FALSE" || text == "{}") return { 0, true };
        if (text == "true" || text == "VK_TRUE") return { 1, true };
        if (text.front() == '&') {
            const uint32_t index = findSymbol(tree, parentId, trim(text.substr(1)));
            if (index == UINT32_MAX) return {};
            return { static_cast<uint64_t>(index) + 1, true, true };
        }

        uint64_t mask = 0;
        while (!text.empty()) {
            const size_t sep = text.find('|');
            auto token = trim(text.substr(0, sep));
            if (token.empty()) return {};
            if (token.starts_with("VK_")) {
                const auto value = VKASpecCache::resolveEnumNumeric(std::string(token), ctx);
                if (!value) return {};
                mask |= *value;
            }
            else if (token.front() >= '0' && token.front() <= '9') {
                int base = 10;
                if (token.starts_with("0x") || token.starts_with("0X")) {
                    base = 16;
                    token.remove_prefix(2);
                }
                else if (token.starts_with("0b") || token.starts_with("0B")) {
                    base = 2;
                    token.remove_prefix(2);
                }
                else if (token.front() == '0') base = 8;

                uint64_t value = 0;
                const char* end = token.data() + token.size();
                const auto result = std::from_chars(token.data(), end, value, base);
                if (result.ec != std::errc{} || std::string_view(result.ptr, end).find_first_not_of("uUlL") != std::string_view::npos)
                    return {};
                mask |= value;
            }
            else {
                const uint32_t index = findSymbol(tree, parentId, token);
                if (index == UINT32_MAX) return {};
                const auto& value = symbols[index].resolvedValue;
                if (!value.known) return {};
                if (value.isAddress) return sep == std::string_view::npos && !mask ? value : TrackedValue{};
                mask |= value.value;
            }
            if (sep == std::string_view::npos) return { mask, true };
            text.remove_prefix(sep + 1);
        }
        return {};
    }

    // -- CONTEXT FILES

    void VKAResourceManager::indexWrappers(const ASTTree& tree, const GraphContext& ctx, const VKASpecCache& specCache) {
        VKAResourceManager side;
        side.collect(tree, ctx, specCache);
        std::vector<std::vector<TrackedExpression>> writes(side.structCount);
        for (const auto& expr : side.trackedExpressions) {
            if (expr.kind != TrackedExprKind::StructInit && expr.kind != TrackedExprKind::MemberAssign) continue;
            writes[side.symbols[expr.symbolIndex].stateIndex].push_back(expr);
        }

        for (const auto& node : tree.astnodes) {
            const auto* fn = std::get_if<FunctionDefinitionNodeData>(&node.data);
            if (!fn || !fn->noParameters || node.children_indices.empty()) continue;
            const std::string name = node.scope.empty() ? fn->function_name : node.scope + "::" + fn->function_name;
            auto [it, unique] = wrappers.try_emplace(name);
            auto& wrapper = it->second;
            if (!unique) {
                wrapper = {};
                continue;
            }

            auto rule = specCache.structRules.find(VKA::HASH::typeToBinaryID(fn->return_type));
            if (rule == specCache.structRules.end()) continue;
            const auto* body = side.findNode(tree, node.children_indices.front());
            if (!body || body->children_indices.empty()) continue;
            const auto* ret = side.findNode(tree, body->children_indices.back());
            if (!ret || ret->syntax_kind != "return_statement") continue;

            // One straight-line return. Branches and calls can change the returned object.
            bool simple = true;
            for (uint32_t id : body->children_indices) {
                const auto* child = side.findNode(tree, id);
                if (child != ret && child->type != ASTNodeType::VariableDecl && child->type != ASTNodeType::VulkanMemberAccess) {
                    simple = false;
                    break;
                }
            }
            if (!simple) continue;
            wrapper.type = fn->return_type;
            wrapper.source = ret->filepath + ":" + std::to_string(ret->line);
            if (!ret->children_indices.empty()) {
                const auto* init = side.findNode(tree, ret->children_indices.front());
                if (init && init->type == ASTNodeType::VulkanStructInit)
                    side.collectInitializer(*init, UINT32_MAX, tree, ctx, rule->second, wrapper.writes);
            }
            else {
                const auto var = trim(std::string_view(ret->source_text).substr(6));
                const uint32_t index = side.findSymbol(tree, body->id, var);
                if (index == UINT32_MAX) continue;
                const auto& sym = side.symbols[index];
                if (sym.blockId == body->id && sym.typeName == wrapper.type && sym.stateIndex != UINT32_MAX)
                    wrapper.writes = std::move(writes[sym.stateIndex]);
            }
        }
    }

    const VKAResourceManager::WrapperInfo* VKAResourceManager::findWrapper(std::string scope, std::string_view call) const {
        if (wrappers.empty() || !call.ends_with(")")) return nullptr;
        const auto open = call.find('(');
        if (open == std::string_view::npos || !trim(call.substr(open + 1, call.size() - open - 2)).empty()) return nullptr;
        auto name = trim(call.substr(0, open));
        if (name.starts_with("::")) {
            name.remove_prefix(2);
            scope.clear();
        }
        while (true) {
            const auto key = scope.empty() ? std::string(name) : scope + "::" + std::string(name);
            const auto it = wrappers.find(key);
            if (it != wrappers.end()) return it->second.writes.empty() ? nullptr : &it->second;
            if (scope.empty()) return nullptr;
            const auto pos = scope.rfind("::");
            if (pos == std::string::npos) scope.clear();
            else scope.resize(pos);
        }
    }

    // -- DECLARATIONS AND WRITES

    void VKAResourceManager::collectDeclaration(const ASTNode& node, const ASTTree& tree,
        const GraphContext& ctx, const VKASpecCache& specCache) {
        const auto* data = std::get_if<VariableDeclNodeData>(&node.data);
        if (!data) return;
        const auto* init = findNode(tree, data->init_expression);
        const uint32_t index = static_cast<uint32_t>(symbols.size());
        auto& sym = symbols.emplace_back();
        sym.declNodeId = node.id;
        sym.blockId = node.parent_id;
        const auto* wrapper = init ? findWrapper(node.scope, init->source_text) : nullptr;
        sym.typeName = wrapper && data->type == "auto" ? wrapper->type : data->type;
        sym.variableName = data->name;
        sym.typeID = VKA::HASH::typeToBinaryID(sym.typeName);
        sym.isOwnedHandle = specCache.ownedHandleIDs.count(sym.typeID) != 0;
        symbolTable[makeSymbolKey(node.parent_id, data->name)] = index;

        auto rule = specCache.structRules.find(sym.typeID);
        if (wrapper && wrapper->type == sym.typeName && rule != specCache.structRules.end()) {
            sym.stateIndex = structCount++;
            wrapperSources.emplace(init->id, wrapper->source);
            for (auto write : wrapper->writes) {
                write.nodeId = init->id;
                write.symbolIndex = index;
                if (write.value.isAddress) write.value = {};
                trackedExpressions.push_back(write);
            }
            return;
        }
        if (rule == specCache.structRules.end() || (init && init->type != ASTNodeType::VulkanStructInit)) {
            if (init) sym.resolvedValue = evaluateValue(init->source_text, node.parent_id, tree, ctx);
            if (rule == specCache.structRules.end() || sym.resolvedValue.isAddress) return;
        }

        sym.stateIndex = structCount++;
        if (init && init->type == ASTNodeType::VulkanStructInit)
            collectInitializer(*init, index, tree, ctx, rule->second, trackedExpressions);
        else trackedExpressions.push_back({ node.id, index, 0, TrackedExprKind::StructInit });
    }

    void VKAResourceManager::collectInitializer(const ASTNode& init, uint32_t index,
        const ASTTree& tree, const GraphContext& ctx, const VKA::PARSER::SPECCACHE::CompiledStructRule& rule,
        std::vector<TrackedExpression>& writes) const {
        writes.push_back({ init.id, index, 0, TrackedExprKind::StructInit, 0, { 0, true } });
        for (uint32_t id : init.children_indices) {
            const auto* member = findNode(tree, id);
            if (!member) continue;
            const int8_t idx = rule.findMemberIndex(VKA::HASH::typeToBinaryID(member->role));
            if (idx < 0) continue;
            std::string_view rhs = member->source_text;
            if (rhs.starts_with(".")) {
                const size_t eq = rhs.find('=');
                if (eq == std::string_view::npos) rhs = {};
                else rhs.remove_prefix(eq + 1);
            }
            const auto value = evaluateValue(rhs, init.parent_id, tree, ctx);
            writes.push_back({ id, index, 0, TrackedExprKind::MemberAssign, static_cast<uint8_t>(idx), value });
        }
    }

    void VKAResourceManager::collectAssignment(const ASTNode& node, const ASTTree& tree,
        const GraphContext& ctx, const VKASpecCache& specCache) {
        const std::string_view text = node.source_text;
        const size_t eq = text.find('=');
        if (eq == std::string_view::npos || text.substr(eq).starts_with("==")) return;
        auto lhs = trim(text.substr(0, eq));
        const bool compound = !lhs.empty() && std::string_view("|&^+-*/").find(lhs.back()) != std::string_view::npos;
        if (compound) lhs = trim(lhs.substr(0, lhs.size() - 1));

        const size_t op = lhs.find_first_of(".-");
        const auto rhs = trim(text.substr(eq + 1));
        if (op != std::string_view::npos && lhs[op] == '.') {
            const uint32_t handle = findSymbol(tree, node.parent_id, rhs);
            if (handle != UINT32_MAX && symbols[handle].isOwnedHandle)
                handleCopies[makeSymbolKey(node.parent_id, lhs)] = handle;
            else if (!handleCopies.empty()) handleCopies.erase(makeSymbolKey(node.parent_id, lhs));
        }
        uint32_t index = findSymbol(tree, node.parent_id, trim(lhs.substr(0, op)));
        if (index == UINT32_MAX) return;
        if (op != std::string_view::npos && lhs.substr(op).starts_with("->")) {
            const auto& addr = symbols[index].resolvedValue;
            if (!addr.isAddress) return;
            index = static_cast<uint32_t>(addr.value - 1);
        }

        auto& sym = symbols[index];
        const bool definite = !compound && node.parent_id == sym.blockId;
        const auto value = definite ? evaluateValue(rhs, node.parent_id, tree, ctx) : TrackedValue{};
        if (op == std::string_view::npos) {
            sym.resolvedValue = value;
            if (sym.stateIndex != UINT32_MAX) {
                trackedExpressions.push_back({ node.id, index, 0, TrackedExprKind::StructInit, 0, { 0, definite && rhs == "{}" } });
            }
            else if (sym.isOwnedHandle) trackedExpressions.push_back({ node.id, index, 0, TrackedExprKind::HandleReset });
            return;
        }

        const auto rule = specCache.structRules.find(sym.typeID);
        if (rule == specCache.structRules.end() || sym.stateIndex == UINT32_MAX) return;
        const auto member = trim(lhs.substr(op + (lhs.substr(op).starts_with("->") ? 2 : 1)));
        const int8_t idx = rule->second.findMemberIndex(VKA::HASH::typeToBinaryID(member));
        if (idx < 0) return;
        trackedExpressions.push_back({ node.id, index, 0, TrackedExprKind::MemberAssign, static_cast<uint8_t>(idx), value });
    }

    void VKAResourceManager::collectCall(const ASTNode& node, const ASTTree& tree, const GraphContext& ctx) {
        const auto* data = std::get_if<FunctionCallNodeData>(&node.data);
        if (!data) return;
        const uint32_t first = static_cast<uint32_t>(arguments.size());
        trackedExpressions.push_back({ node.id, UINT32_MAX, first, TrackedExprKind::VulkanCall });
        for (uint32_t id : data->arguments_indices) {
            auto& arg = arguments.emplace_back();
            const auto* source = findNode(tree, id);
            if (!source) continue;
            const auto text = trim(source->source_text);
            arg.value = evaluateValue(text, node.parent_id, tree, ctx);
            arg.symbolIndex = arg.value.isAddress ? static_cast<uint32_t>(arg.value.value - 1) : findSymbol(tree, node.parent_id, text);
        }
    }

} // VKA::PARSER::RESOURCE
