#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <unordered_set>

#include "../../common/VKAHash.hpp"
#include "../../common/VkAtlasData.h"

namespace VKA::PARSER::SPECCACHE {

#pragma pack(push, 1)
    struct BinaryCacheHeader {
        uint32_t magic = 0x564B4143; // "VKAC"
        uint32_t version = 1;
        uint32_t structCount = 0;
        uint32_t cmdCount = 0;
        uint32_t handleCount = 0;
    };

    struct BinaryBitmaskRule {
        uint8_t  memberIdx = 0;
        uint64_t validMask = 0;
        uint8_t  isRequired = 0;
    };

    struct BinaryLenPairRule {
        uint8_t countMemberIdx = 0;
        uint8_t ptrMemberIdx = 0;
    };

    struct BinaryMemberHashEntry {
        uint64_t memberNameHash = 0;
        uint8_t  memberIdx = 0;
    };

    struct BinaryStructHeader {
        uint64_t typeID = 0;
        uint64_t expectedSType = 0;
        uint64_t nonNullPtrMask = 0;
        uint64_t structPtrMask = 0;
        uint8_t  hasSType = 0;
        uint8_t  memberCount = 0;
        uint8_t  bitmaskRuleCount = 0;
        uint8_t  lenPairCount = 0;
    };

    struct BinaryCommandRule {
        uint64_t cmdID = 0;
        uint64_t nonNullPtrMask = 0;
        uint64_t structPtrMask = 0;
        uint8_t  paramCount = 0;
        int8_t   destroyTargetIdx = -1;
        uint8_t  isCreationCmd = 0;
    };
#pragma pack(pop)

    struct CompiledStructRule {
        BinaryStructHeader header;
        std::unordered_map<uint64_t, uint8_t> memberHashToIdx; // memberNameHash -> 0..63
        std::vector<BinaryBitmaskRule> bitmaskRules;
        std::vector<BinaryLenPairRule> lenPairs;

        int8_t findMemberIndex(uint64_t memberHash) const noexcept {
            auto it = memberHashToIdx.find(memberHash);
            return (it != memberHashToIdx.end()) ? static_cast<int8_t>(it->second) : -1;
        }
    };

    class VKASpecCache {
    public:
        std::unordered_map<uint64_t, CompiledStructRule> structRules;
        std::unordered_map<uint64_t, BinaryCommandRule>  commandRules;
        std::unordered_set<uint64_t>                     ownedHandleIDs;

        // first it tries binary cache in disk, if it fails it bakes from XML data and writes in disk
        bool loadOrBake(const VKA::DATA::GraphContext& ctx, const char* cacheFilePath = "vka_spec.bin") {
            if (loadFromBinary(cacheFilePath)) {
                return true;
            }
            bake(ctx);
            saveToBinary(cacheFilePath);
            return true;
        }

        // compiles the ctx datas to 64-bit hash
        void bake(const VKA::DATA::GraphContext& ctx) {
            using ::VKA::HASH::operator""_tid;

            structRules.clear();
            commandRules.clear();
            ownedHandleIDs.clear();

            std::unordered_map<std::string, uint64_t> validMasks;
            validMasks.reserve(ctx.bitmaskspecs.size());

            for (const auto& [bmName, bmSpec] : ctx.bitmaskspecs) {
                if (bmSpec.flagbits.empty()) continue;
                uint64_t mask = 0;
                if (auto it = ctx.enumtypespecs.find(bmSpec.flagbits); it != ctx.enumtypespecs.end()) {
                    for (const auto& v : it->second.values) {
                        if (v.value > 0) mask |= static_cast<uint64_t>(v.value);
                    }
                }
                validMasks[bmName] = mask;
            }

            // collect the owned handle ids
            ownedHandleIDs.reserve(ctx.handlespecs.size());
            for (const auto& [hName, hSpec] : ctx.handlespecs) {
                (void)hSpec;
                uint64_t hid = VKA::HASH::typeToBinaryID(hName);
                // cant destroy hardware handles from user
                if (hid == "VkPhysicalDevice"_tid ||
                    hid == "VkQueue"_tid ||
                    hid == "VkDisplayKHR"_tid ||
                    hid == "VkDisplayModeKHR"_tid) {
                    continue;
                }
                ownedHandleIDs.insert(hid);
            }

            // make struct rules bitpacked
            structRules.reserve(ctx.structspecs.size());
            for (const auto& [sName, sSpec] : ctx.structspecs) {
                CompiledStructRule compiled;
                compiled.header.typeID = VKA::HASH::typeToBinaryID(sName);

                if (!sSpec.stype.empty()) {
                    compiled.header.hasSType = 1;
                    compiled.header.expectedSType = resolveEnumNumeric(sSpec.stype, ctx);
                }

                const size_t count = sSpec.members.size() < 64 ? sSpec.members.size() : 64;
                compiled.header.memberCount = static_cast<uint8_t>(count);

                std::unordered_map<std::string, uint8_t> tempNameToIdx;
                tempNameToIdx.reserve(count);

                for (size_t i = 0; i < count; ++i) {
                    const auto& m = sSpec.members[i];
                    uint8_t idx = static_cast<uint8_t>(i);
                    uint64_t mHash = VKA::HASH::typeToBinaryID(m.name);

                    compiled.memberHashToIdx[mHash] = idx;
                    tempNameToIdx[m.name] = idx;

                    if (m.isPtr && !m.isOptional && !m.noautovalidity) {
                        compiled.header.nonNullPtrMask |= (1ULL << idx);
                    }
                    if (m.isPtr && m.isStruct) {
                        compiled.header.structPtrMask |= (1ULL << idx);
                    }

                    if (auto vmIt = validMasks.find(m.type); vmIt != validMasks.end() && vmIt->second != 0) {
                        BinaryBitmaskRule bmRule;
                        bmRule.memberIdx = idx;
                        bmRule.validMask = vmIt->second;
                        bmRule.isRequired = m.isOptional ? 0 : 1;
                        compiled.bitmaskRules.push_back(bmRule);
                    }
                }

                // convert "len=countMember" pairs into numerical indices
                for (size_t i = 0; i < count; ++i) {
                    const auto& m = sSpec.members[i];
                    if (!m.isPtr || m.isOptional || m.noautovalidity) continue;

                    std::string_view lenName;
                    if (!m.lens.empty()) lenName = m.lens.front();
                    else if (!m.len.empty() && m.len != "null-terminated") lenName = m.len;

                    if (!lenName.empty()) {
                        if (auto cIt = tempNameToIdx.find(std::string(lenName)); cIt != tempNameToIdx.end()) {
                            compiled.lenPairs.push_back({ cIt->second, static_cast<uint8_t>(i) });
                        }
                    }
                }

                compiled.header.bitmaskRuleCount = static_cast<uint8_t>(compiled.bitmaskRules.size());
                compiled.header.lenPairCount = static_cast<uint8_t>(compiled.lenPairs.size());
                structRules[compiled.header.typeID] = std::move(compiled);
            }

            // make command rules bitpacked
            commandRules.reserve(ctx.commandspecs.size());
            for (const auto& [cName, cSpec] : ctx.commandspecs) {
                BinaryCommandRule rule;
                rule.cmdID = VKA::HASH::typeToBinaryID(cName);
                rule.paramCount = static_cast<uint8_t>(cSpec.parameters.size() < 64 ? cSpec.parameters.size() : 64);
                rule.isCreationCmd = (cName.rfind("vkCreate", 0) == 0 || cName.rfind("vkAllocate", 0) == 0) ? 1 : 0;
                const bool isDestroy = (cName.rfind("vkDestroy", 0) == 0 || cName.rfind("vkFree", 0) == 0);

                for (size_t i = 0; i < rule.paramCount; ++i) {
                    const auto& p = cSpec.parameters[i];
                    if (p.isPtr && !p.isOptional && !p.noautovalidity) {
                        rule.nonNullPtrMask |= (1ULL << i);
                    }
                    if (p.isPtr && p.isStruct) {
                        rule.structPtrMask |= (1ULL << i);
                    }
                    if (isDestroy && !p.externsync.empty() && ctx.handlespecs.count(p.type)) {
                        rule.destroyTargetIdx = static_cast<int8_t>(i);
                    }
                }

                commandRules[rule.cmdID] = rule;
            }
        }

        bool saveToBinary(const char* filePath) const {
            FILE* f = std::fopen(filePath, "wb");
            if (!f) return false;

            BinaryCacheHeader fileHdr;
            fileHdr.structCount = static_cast<uint32_t>(structRules.size());
            fileHdr.cmdCount = static_cast<uint32_t>(commandRules.size());
            fileHdr.handleCount = static_cast<uint32_t>(ownedHandleIDs.size());
            std::fwrite(&fileHdr, sizeof(fileHdr), 1, f);

            for (const auto& [tid, rule] : structRules) {
                (void)tid;
                std::fwrite(&rule.header, sizeof(BinaryStructHeader), 1, f);

                for (const auto& [mHash, mIdx] : rule.memberHashToIdx) {
                    BinaryMemberHashEntry entry{ mHash, mIdx };
                    std::fwrite(&entry, sizeof(entry), 1, f);
                }
                if (!rule.bitmaskRules.empty()) {
                    std::fwrite(rule.bitmaskRules.data(), sizeof(BinaryBitmaskRule), rule.bitmaskRules.size(), f);
                }
                if (!rule.lenPairs.empty()) {
                    std::fwrite(rule.lenPairs.data(), sizeof(BinaryLenPairRule), rule.lenPairs.size(), f);
                }
            }

            for (const auto& [cid, cmdRule] : commandRules) {
                (void)cid;
                std::fwrite(&cmdRule, sizeof(BinaryCommandRule), 1, f);
            }

            for (uint64_t hid : ownedHandleIDs) {
                std::fwrite(&hid, sizeof(uint64_t), 1, f);
            }

            std::fclose(f);
            return true;
        }

        bool loadFromBinary(const char* filePath) {
            FILE* f = std::fopen(filePath, "rb");
            if (!f) return false;

            BinaryCacheHeader fileHdr;
            if (std::fread(&fileHdr, sizeof(fileHdr), 1, f) != 1 || fileHdr.magic != 0x564B4143 || fileHdr.version != 1) {
                std::fclose(f);
                return false;
            }

            structRules.clear();
            commandRules.clear();
            ownedHandleIDs.clear();
            structRules.reserve(fileHdr.structCount);
            commandRules.reserve(fileHdr.cmdCount);
            ownedHandleIDs.reserve(fileHdr.handleCount);

            for (uint32_t i = 0; i < fileHdr.structCount; ++i) {
                CompiledStructRule rule;
                if (std::fread(&rule.header, sizeof(BinaryStructHeader), 1, f) != 1) { std::fclose(f); return false; }

                rule.memberHashToIdx.reserve(rule.header.memberCount);
                for (uint8_t m = 0; m < rule.header.memberCount; ++m) {
                    BinaryMemberHashEntry entry;
                    if (std::fread(&entry, sizeof(entry), 1, f) != 1) { std::fclose(f); return false; }
                    rule.memberHashToIdx[entry.memberNameHash] = entry.memberIdx;
                }

                if (rule.header.bitmaskRuleCount > 0) {
                    rule.bitmaskRules.resize(rule.header.bitmaskRuleCount);
                    if (std::fread(rule.bitmaskRules.data(), sizeof(BinaryBitmaskRule), rule.header.bitmaskRuleCount, f) != rule.header.bitmaskRuleCount) {
                        std::fclose(f); return false;
                    }
                }

                if (rule.header.lenPairCount > 0) {
                    rule.lenPairs.resize(rule.header.lenPairCount);
                    if (std::fread(rule.lenPairs.data(), sizeof(BinaryLenPairRule), rule.header.lenPairCount, f) != rule.header.lenPairCount) {
                        std::fclose(f); return false;
                    }
                }

                structRules[rule.header.typeID] = std::move(rule);
            }

            for (uint32_t i = 0; i < fileHdr.cmdCount; ++i) {
                BinaryCommandRule cmdRule;
                if (std::fread(&cmdRule, sizeof(BinaryCommandRule), 1, f) != 1) { std::fclose(f); return false; }
                commandRules[cmdRule.cmdID] = cmdRule;
            }

            for (uint32_t i = 0; i < fileHdr.handleCount; ++i) {
                uint64_t hid = 0;
                if (std::fread(&hid, sizeof(uint64_t), 1, f) != 1) { std::fclose(f); return false; }
                ownedHandleIDs.insert(hid);
            }

            std::fclose(f);
            return true;
        }

        // resolves the numerical value of an enum constant from XML tables
        static uint64_t resolveEnumNumeric(const std::string& enumConstName, const VKA::DATA::GraphContext& ctx) {
            if (auto ownerIt = ctx.enumvalueowners.find(enumConstName); ownerIt != ctx.enumvalueowners.end()) {
                if (auto enumIt = ctx.enumtypespecs.find(ownerIt->second); enumIt != ctx.enumtypespecs.end()) {
                    if (const auto* valSpec = enumIt->second.findValue(enumConstName)) {
                        return static_cast<uint64_t>(valSpec->value);
                    }
                }
            }
            for (const auto& [eName, eSpec] : ctx.enumtypespecs) {
                (void)eName;
                if (const auto* valSpec = eSpec.findValue(enumConstName)) {
                    return static_cast<uint64_t>(valSpec->value);
                }
            }
            return 0;
        }
    };

} // VKA::PARSER::SPECCACHE