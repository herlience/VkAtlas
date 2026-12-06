#include "VKAResource.hpp"

namespace VKA::PARSER::RESOURCE {

    void VKAResourceManager::collect(const VKA::DATA::ASTTree& tree,
        const VKA::DATA::GraphContext& ctx,
        const VKA::PARSER::SPECCACHE::VKASpecCache& specCache) {
        idToIndex.clear();
        symbolTable.clear();
        trackedExpressions.clear();

        idToIndex.reserve(tree.astnodes.size());
        for (size_t i = 0; i < tree.astnodes.size(); ++i) {
            idToIndex.emplace(tree.astnodes[i].id, i);
        }

        for (const VKA::DATA::ASTNode& node : tree.astnodes) {
            collectNode(node, tree, ctx, specCache);
        }
    }

    VKA::DATA::SymbolEntry* VKAResourceManager::findSymbol(const std::string& scope, const std::string& varName) {
        auto it = symbolTable.find(makeSymbolKey(scope, varName));
        if (it != symbolTable.end()) return &it->second;

        auto globalIt = symbolTable.find(varName);
        return (globalIt != symbolTable.end()) ? &globalIt->second : nullptr;
    }

    const VKA::DATA::SymbolEntry* VKAResourceManager::findSymbol(const std::string& scope, const std::string& varName) const {
        auto it = symbolTable.find(makeSymbolKey(scope, varName));
        if (it != symbolTable.end()) return &it->second;

        auto globalIt = symbolTable.find(varName);
        return (globalIt != symbolTable.end()) ? &globalIt->second : nullptr;
    }

    std::string VKAResourceManager::makeSymbolKey(const std::string& scope, const std::string& varName) {
        return scope.empty() ? varName : (scope + "::" + varName);
    }

    std::string VKAResourceManager::trim(std::string_view sv) {
        size_t b = sv.find_first_not_of(" \t\r\n");
        if (b == std::string_view::npos) return {};
        size_t e = sv.find_last_not_of(" \t\r\n;");
        return std::string(sv.substr(b, e - b + 1));
    }

    // "const VkBufferCreateInfo*" -> "VkBufferCreateInfo"
    std::string VKAResourceManager::extractBaseTypeName(std::string_view rawType) {
        auto isIdent = [](char ch) {
            const unsigned char u = static_cast<unsigned char>(ch);
            return std::isalnum(u) || u == '_' || u == ':';
            };
        std::string last;
        size_t i = 0;
        while (i < rawType.size()) {
            if (!isIdent(rawType[i])) { ++i; continue; }
            size_t j = i;
            while (j < rawType.size() && isIdent(rawType[j])) ++j;
            std::string_view token = rawType.substr(i, j - i);
            if (token != "const" && token != "volatile" && token != "struct" &&
                token != "enum" && token != "class" && token != "signed" && token != "static") {
                last = std::string(token);
            }
            i = j;
        }
        return last;
    }

    void VKAResourceManager::assignStructMember(VKA::DATA::SymbolEntry& sym,
        std::string_view memberName,
        uint64_t value,
        uint32_t sourceNodeId,
        const VKA::PARSER::SPECCACHE::VKASpecCache& specCache) {
        sym.lastModifiedNodeId = sourceNodeId;
        if (sym.typeID == 0) return;

        auto ruleIt = specCache.structRules.find(sym.typeID);
        if (ruleIt == specCache.structRules.end()) return;

        const uint64_t memberHash = VKA::HASH::typeToBinaryID(memberName);
        const int8_t memberIdx = ruleIt->second.findMemberIndex(memberHash);
        if (memberIdx < 0 || memberIdx >= 64) return;

        sym.values[memberIdx] = value;
        sym.assignedMask |= (1ULL << static_cast<uint8_t>(memberIdx));
        sym.memberNodeIds[memberIdx] = sourceNodeId;
    }

    void VKAResourceManager::collectNode(const VKA::DATA::ASTNode& node,
        const VKA::DATA::ASTTree& tree,
        const VKA::DATA::GraphContext& ctx,
        const VKA::PARSER::SPECCACHE::VKASpecCache& specCache) {
        if (node.type == VKA::DATA::ASTNodeType::VariableDecl) {
            const auto* varData = std::get_if<VKA::DATA::VariableDeclNodeData>(&node.data);
            if (!varData) return;

            const std::string cleanType = extractBaseTypeName(varData->type);
            const uint64_t    tid = VKA::HASH::typeToBinaryID(cleanType);

            VKA::DATA::SymbolEntry entry;
            entry.declNodeId = node.id;
            entry.lastModifiedNodeId = node.id;
            entry.typeName = cleanType;
            entry.variableName = varData->name;
            entry.scope = node.scope;
            entry.typeID = tid;
            entry.isOwnedHandle = (specCache.ownedHandleIDs.count(tid) > 0);

            const std::string key = makeSymbolKey(node.scope, entry.variableName);
            symbolTable[key] = std::move(entry);

            if (varData->init_expression != UINT32_MAX) {
                auto initIt = idToIndex.find(varData->init_expression);
                if (initIt != idToIndex.end()) {
                    const VKA::DATA::ASTNode& initNode = tree.astnodes[initIt->second];
                    if (initNode.type == VKA::DATA::ASTNodeType::VulkanStructInit) {
                        collectStructInit(initNode, key, tree, ctx, specCache);
                        trackedExpressions.push_back({ initNode.id, VKA::DATA::TrackedExprKind::StructInit, key });
                    }
                    else {
                        uint64_t val = evaluateNodeValue(initNode, tree, ctx);
                        symbolTable[key].resolvedValue = val;
                        symbolTable[key].lastModifiedNodeId = initNode.id;
                    }
                }
            }
            return;
        }

        if (node.type == VKA::DATA::ASTNodeType::VulkanMemberAccess) {
            collectMemberAssign(node, tree, ctx, specCache);
            return;
        }

        if (node.type == VKA::DATA::ASTNodeType::FunctionCall ||
            node.type == VKA::DATA::ASTNodeType::VulkanCommandCall) {
            trackedExpressions.push_back({ node.id, VKA::DATA::TrackedExprKind::VulkanCall, "" });
        }
    }

    void VKAResourceManager::collectStructInit(const VKA::DATA::ASTNode& initNode,
        const std::string& symbolKey,
        const VKA::DATA::ASTTree& tree,
        const VKA::DATA::GraphContext& ctx,
        const VKA::PARSER::SPECCACHE::VKASpecCache& specCache) {
        auto symIt = symbolTable.find(symbolKey);
        if (symIt == symbolTable.end()) return;

        for (uint32_t childId : initNode.children_indices) {
            auto cIt = idToIndex.find(childId);
            if (cIt == idToIndex.end()) continue;

            const VKA::DATA::ASTNode& memberNode = tree.astnodes[cIt->second];
            const std::string& memberName = memberNode.role;
            if (memberName.empty() || memberName == "member") continue;

            uint64_t val = evaluateNodeValue(memberNode, tree, ctx);
            assignStructMember(symIt->second, memberName, val, memberNode.id, specCache);
        }
    }

    void VKAResourceManager::collectMemberAssign(const VKA::DATA::ASTNode& assignNode,
        const VKA::DATA::ASTTree& tree,
        const VKA::DATA::GraphContext& ctx,
        const VKA::PARSER::SPECCACHE::VKASpecCache& specCache) {
        const std::string& text = assignNode.source_text;
        const size_t eqPos = text.find('=');
        if (eqPos == std::string::npos) return;

        const std::string lhs = text.substr(0, eqPos);
        size_t opPos = lhs.find('.');
        size_t opLen = 1;
        if (opPos == std::string::npos) {
            opPos = lhs.find("->");
            opLen = 2;
        }
        if (opPos == std::string::npos) return;

        const std::string varName = trim(lhs.substr(0, opPos));
        const std::string memberName = trim(lhs.substr(opPos + opLen));
        if (varName.empty() || memberName.empty()) return;

        VKA::DATA::SymbolEntry* sym = findSymbol(assignNode.scope, varName);
        if (!sym) return;

        uint64_t val = evaluateNodeValue(assignNode, tree, ctx);
        assignStructMember(*sym, memberName, val, assignNode.id, specCache);

        const std::string key = makeSymbolKey(sym->scope, sym->variableName);
        trackedExpressions.push_back({ assignNode.id, VKA::DATA::TrackedExprKind::MemberAssign, key });
    }

    uint64_t VKAResourceManager::evaluateNodeValue(const VKA::DATA::ASTNode& node,
        const VKA::DATA::ASTTree& tree,
        const VKA::DATA::GraphContext& ctx) const {
        uint64_t bitmask = 0;
        bool hasEnum = false;

        for (uint32_t childId : node.children_indices) {
            auto cIt = idToIndex.find(childId);
            if (cIt == idToIndex.end()) continue;

            const VKA::DATA::ASTNode& child = tree.astnodes[cIt->second];
            if (child.type == VKA::DATA::ASTNodeType::VulkanEnumRef) {
                if (const auto* enumData = std::get_if<VKA::DATA::VulkanEnumRefNodeData>(&child.data)) {
                    bitmask |= VKA::PARSER::SPECCACHE::VKASpecCache::resolveEnumNumeric(enumData->value_name, ctx);
                    hasEnum = true;
                }
            }
        }
        if (hasEnum) return bitmask;

        const size_t eqPos = node.source_text.find('=');
        const std::string rhs = (eqPos != std::string::npos)
            ? trim(node.source_text.substr(eqPos + 1))
            : trim(node.source_text);

        if (rhs.empty()) return 0;

        if (rhs == "nullptr" || rhs == "NULL" || rhs == "VK_NULL_HANDLE" || rhs == "false" || rhs == "VK_FALSE") {
            return 0;
        }
        if (rhs == "true" || rhs == "VK_TRUE") {
            return 1;
        }

        if (rhs.front() == '&' && rhs.size() > 1) {
            const std::string targetVar = trim(std::string_view(rhs).substr(1));
            if (const VKA::DATA::SymbolEntry* refSym = findSymbol(node.scope, targetVar)) {
                return static_cast<uint64_t>(refSym->declNodeId);
            }
            return 1;
        }

        if (rhs.rfind("VK_", 0) == 0) {
            return VKA::PARSER::SPECCACHE::VKASpecCache::resolveEnumNumeric(rhs, ctx);
        }

        if (std::isdigit(static_cast<unsigned char>(rhs[0]))) {
            try {
                return std::stoull(rhs, nullptr, 0);
            }
            catch (...) {
                return 0;
            }
        }

        if (const VKA::DATA::SymbolEntry* refSym = findSymbol(node.scope, rhs)) {
            return refSym->resolvedValue;
        }

        return 0;
    }

} // VKA::PARSER::RESOURCE