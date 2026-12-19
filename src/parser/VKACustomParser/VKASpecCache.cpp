#include "VKASpecCache.hpp"
#include "../../common/vkainfo.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <type_traits>

namespace VKA::PARSER::SPECCACHE {

    using ::VKA::HASH::operator""_tid;

    std::filesystem::path VKASpecCache::registryPath() {
        const char* sdk = std::getenv("VULKAN_SDK");
        if (!sdk) return {};
        return std::filesystem::path(sdk) / "share" / "vulkan" / "registry";
    }

    std::string VKASpecCache::resolveDefaultCachePath() {
        return "vka_spec.bin";
    }

    uint64_t VKASpecCache::computeSDKFingerprint() {
        const auto dir = registryPath();
        uint64_t fp = VKA::HASH::typeToBinaryID(dir.string());
        for (const char* name : { "vk.xml", "validusage.json" }) {
            std::error_code ec;
            const auto path = dir / name;
            const auto size = std::filesystem::file_size(path, ec);
            if (ec) continue;
            const auto time = std::filesystem::last_write_time(path, ec);
            if (ec) continue;
            fp ^= size + 0x9e3779b97f4a7c15ULL + (fp << 6) + (fp >> 2);
            fp ^= static_cast<uint64_t>(time.time_since_epoch().count()) + (fp << 6) + (fp >> 2);
        }
        return fp;
    }

    bool VKASpecCache::loadOrBake(const VKA::DATA::GraphContext& ctx, const std::string& cacheFilePath) {
        const std::string targetPath = cacheFilePath.empty() ? resolveDefaultCachePath() : cacheFilePath;
        const uint64_t fp = computeSDKFingerprint();
        if (loadFromBinary(targetPath.c_str(), fp)) {
            VKA_DEBUG_MSG("Spec cache loaded from bin, " << vuids.size() << " VUIDs");
            return true;
        }

        bake(ctx);
        if (!saveToBinary(targetPath.c_str(), fp)) return false;
        VKA_DEBUG_MSG("Spec cache baked, " << vuids.size() << " VUIDs");
        return true;
    }

    std::optional<uint64_t> VKASpecCache::resolveEnumNumeric(const std::string& name, const VKA::DATA::GraphContext& ctx) {
        auto owner = ctx.enumvalueowners.find(name);
        if (owner == ctx.enumvalueowners.end()) return std::nullopt;
        auto type = ctx.enumtypespecs.find(owner->second);
        if (type == ctx.enumtypespecs.end()) return std::nullopt;
        if (const auto* value = type->second.findValue(name)) return static_cast<uint64_t>(value->value);
        return std::nullopt;
    }

    void VKASpecCache::bake(const VKA::DATA::GraphContext& ctx) {
        bake(ctx, registryPath() / "validusage.json");
    }

    void VKASpecCache::bake(const VKA::DATA::GraphContext& ctx, const std::filesystem::path& validUsagePath) {
        structRules.clear();
        commandRules.clear();
        ownedHandleIDs.clear();
        vuids.clear();

        VKAValidUsage usage;
        const bool hasUsage = usage.load(validUsagePath);
        if (!hasUsage) {
            VKA_DEBUG_MSG("Using local diagnostics without SDK VUIDs");
        }

        std::unordered_map<std::string, uint64_t> validMasks;
        for (const auto& [name, spec] : ctx.bitmaskspecs) {
            auto it = ctx.enumtypespecs.find(spec.flagbits);
            if (it == ctx.enumtypespecs.end()) continue;
            uint64_t mask = 0;
            for (const auto& v : it->second.values) mask |= static_cast<uint64_t>(v.value);
            if (mask) validMasks[name] = mask;
        }

        for (const auto& [name, spec] : ctx.handlespecs) {
            const uint64_t id = VKA::HASH::typeToBinaryID(name);
            if (id == "VkPhysicalDevice"_tid || id == "VkQueue"_tid ||
                id == "VkDisplayKHR"_tid || id == "VkDisplayModeKHR"_tid) continue;
            ownedHandleIDs.insert(id);
        }

        auto canonicalType = [&](const std::string& name) {
            auto it = ctx.structspecs.find(name);
            return VKA::HASH::typeToBinaryID(it != ctx.structspecs.end() && it->second.isAlias() ? it->second.aliasof : name);
        };

        structRules.reserve(ctx.structspecs.size());
        uint32_t missingSType = 0;
        for (const auto& [name, spec] : ctx.structspecs) {
            const std::string& owner = spec.isAlias() ? spec.aliasof : name;
            CompiledStructRule rule;
            auto& header = rule.header;
            header.typeID = VKA::HASH::typeToBinaryID(name);
            header.canonicalTypeID = canonicalType(name);
            header.memberCount = static_cast<uint8_t>(std::min<size_t>(spec.members.size(), 64));
            for (uint8_t i = 0; i < header.memberCount; ++i) {
                const auto& member = spec.members[i];
                rule.memberHashToIdx.emplace(VKA::HASH::typeToBinaryID(member.name), i);
                rule.memberNames.push_back(member.name);
            }

            if (!spec.stype.empty()) {
                if (const auto value = resolveEnumNumeric(spec.stype, ctx)) {
                    header.sTypeIdx = rule.findMemberIndex("sType"_tid);
                    header.expectedSType = *value;
                    rule.expectedSTypeName = spec.stype;
                    header.sTypeVuid = usage.bind("VUID-" + owner + "-sType-sType", vuids);
                    if (header.sTypeVuid == UINT32_MAX) ++missingSType;
                }
            }

            for (uint8_t i = 0; i < header.memberCount; ++i) {
                const auto& m = spec.members[i];
                if (m.noautovalidity || m.isArray) continue;
                const std::string prefix = "VUID-" + owner + "-" + m.name + "-";
                if (m.isPtr) {
                    BinaryLenPairRule pair;
                    if (!m.len.empty() && m.len != "null-terminated") {
                        pair.countMemberIdx = rule.findMemberIndex(VKA::HASH::typeToBinaryID(m.len));
                        if (pair.countMemberIdx < 0) continue;
                    }
                    if (m.isStruct && m.isConst && m.pointerdepth == 1) pair.structTypeID = canonicalType(m.type);
                    if (m.isOptional && !pair.structTypeID) continue;
                    pair.isOptional = m.isOptional;
                    pair.ptrMemberIdx = i;
                    if (!m.isOptional) pair.parameterVuid = usage.bind(prefix + "parameter", vuids);
                    rule.lenPairs.push_back(pair);
                }
                else if (ctx.bitmaskspecs.count(m.type)) {
                    BinaryBitmaskRule mask;
                    mask.memberIdx = i;
                    if (auto it = validMasks.find(m.type); it != validMasks.end()) {
                        mask.validMask = it->second;
                        mask.parameterVuid = usage.bind(prefix + "parameter", vuids);
                        mask.requiredVuid = usage.bind(prefix + "requiredbitmask", vuids);
                        mask.isRequired = mask.requiredVuid != UINT32_MAX;
                    }
                    else {
                        mask.parameterVuid = usage.bind(prefix + "zerobitmask", vuids);
                        if (mask.parameterVuid == UINT32_MAX) continue;
                    }
                    rule.bitmaskRules.push_back(mask);
                }
            }
            if (hasUsage) compileAccessRules(rule, owner, ctx, usage);
            structRules[header.typeID] = std::move(rule);
        }
        if (hasUsage && missingSType) {
            VKA_DEBUG_MSG(missingSType << " sType rules without a matching SDK VUID");
        }

        commandRules.reserve(ctx.commandspecs.size());
        for (const auto& [name, spec] : ctx.commandspecs) {
            const std::string& owner = spec.isAlias() ? spec.aliasof : name;
            CompiledCommandRule rule;
            auto& header = rule.header;
            header.cmdID = VKA::HASH::typeToBinaryID(name);
            header.paramCount = static_cast<uint8_t>(std::min<size_t>(spec.parameters.size(), 64));
            const bool create = owner.starts_with("vkCreate") || owner.starts_with("vkAllocate");
            const bool destroy = owner.starts_with("vkDestroy") || owner.starts_with("vkFree");

            for (uint8_t i = 0; i < header.paramCount; ++i) {
                const auto& p = spec.parameters[i];
                const uint64_t bit = 1ULL << i;
                BinaryParamRule param;
                param.typeID = canonicalType(p.type);
                if (!p.len.empty() && p.len != "null-terminated") {
                    for (uint8_t j = 0; j < header.paramCount; ++j) {
                        if (spec.parameters[j].name == p.len && !spec.parameters[j].isPtr)
                            param.countParamIdx = static_cast<int8_t>(j);
                    }
                }
                const bool simple = p.len.empty() || p.len == "null-terminated" || param.countParamIdx >= 0;
                if (p.isPtr && !p.noautovalidity && simple) {
                    if (!p.isOptional) {
                        header.nonNullPtrMask |= bit;
                        param.parameterVuid = usage.bind("VUID-" + owner + "-" + p.name + "-parameter", vuids);
                    }
                    if (p.isConst && p.isStruct && p.pointerdepth == 1) header.structPtrMask |= bit;
                }
                if (ctx.handlespecs.count(p.type)) {
                    if (create && p.isPtr && !p.isConst) header.outputHandleMask |= bit;
                    // vkFree* also marks the pool as externally synchronized. The last
                    // synchronized handle parameter is the object (or array) released.
                    if (destroy && !p.externsync.empty()) header.destroyTargetIdx = static_cast<int8_t>(i);
                }
                rule.paramNames.push_back(p.name);
                rule.parameters.push_back(param);
            }
            commandRules[header.cmdID] = std::move(rule);
        }
    }

    // Explicit synchronization2 rules. The number is part of the exact SDK key.
    void VKASpecCache::compileAccessRules(CompiledStructRule& rule, const std::string& owner,
        const VKA::DATA::GraphContext& ctx, VKAValidUsage& usage) {
        if (owner != "VkImageMemoryBarrier2" && owner != "VkMemoryBarrier2" && owner != "VkBufferMemoryBarrier2") return;

        auto bit = [&](const char* name) { return resolveEnumNumeric(name, ctx).value_or(0); };
        const uint64_t all = bit("VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT");
        const uint64_t graphics = bit("VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT");
        const uint64_t color = bit("VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT");
        const uint64_t trace = bit("VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR");
        const uint64_t build = bit("VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR");
        const uint64_t copy = bit("VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_COPY_BIT_KHR");
        uint64_t shaders = graphics | bit("VK_PIPELINE_STAGE_2_PRE_RASTERIZATION_SHADERS_BIT");
        if (auto it = ctx.enumtypespecs.find("VkPipelineStageFlagBits2"); it != ctx.enumtypespecs.end()) {
            for (const auto& value : it->second.values) {
                if (value.name.find("_SHADER_BIT") != std::string::npos) shaders |= static_cast<uint64_t>(value.value);
            }
        }

        for (const std::string side : { "src", "dst" }) {
            const std::string access = side + "AccessMask";
            const int8_t a = rule.findMemberIndex(VKA::HASH::typeToBinaryID(access));
            const int8_t s = rule.findMemberIndex(VKA::HASH::typeToBinaryID(side + "StageMask"));
            if (a < 0 || s < 0) continue;

            auto addRule = [&](uint64_t accessBit, uint64_t stages, FeatureCondition condition, const char* number) {
                if (!accessBit || !stages) return;
                const std::string key = "VUID-" + owner + "-" + access + "-" + number;
                const uint32_t index = usage.bind(key, vuids);
                if (index == UINT32_MAX) {
                    VKA_DEBUG_MSG("No SDK entry for " << key << ". Skipping this explicit rule.");
                    return;
                }
                rule.accessRules.push_back({ accessBit, stages, index, static_cast<uint8_t>(a), static_cast<uint8_t>(s), condition });
            };

            if (all && graphics && color) {
                addRule(bit("VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT"), all | graphics | color, FeatureCondition::Always, "03911");
            }
            if (all && trace && build && copy) {
                const uint64_t read = bit("VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR");
                addRule(read, all | trace | build | copy, FeatureCondition::RayQueryDisabled, "06256");
                if (shaders & bit("VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT"))
                    addRule(read, all | trace | build | copy | shaders, FeatureCondition::RayQueryEnabled, "03927");
            }
        }
    }

    // -- BINARY CACHE

    bool VKASpecCache::saveToBinary(const char* filePath, uint64_t sdkFingerprint) const {
        errno = 0;
        std::ofstream file(filePath, std::ios::binary);
        if (!file) {
            if (errno) { VKA_SYS_ERROR(); }
            VKA_ERROR(ErrorType::VKA_SPECCACHE_ERROR, "Cannot open cache for writing: " << filePath);
            return false;
        }

        auto write = [&]<typename T>(const T& value) {
            static_assert(std::is_trivially_copyable_v<T>);
            file.write(reinterpret_cast<const char*>(&value), sizeof(T));
        };
        auto writeArray = [&](const auto& data) {
            using T = typename std::decay_t<decltype(data)>::value_type;
            static_assert(std::is_trivially_copyable_v<T>);
            write(static_cast<uint32_t>(data.size()));
            if (!data.empty()) file.write(reinterpret_cast<const char*>(data.data()), sizeof(T) * data.size());
        };

        BinaryCacheHeader header;
        header.sdkFingerprint = sdkFingerprint;
        header.structCount = static_cast<uint32_t>(structRules.size());
        header.cmdCount = static_cast<uint32_t>(commandRules.size());
        header.handleCount = static_cast<uint32_t>(ownedHandleIDs.size());
        header.vuidCount = static_cast<uint32_t>(vuids.size());
        write(header);

        for (const auto& [id, rule] : structRules) {
            write(rule.header);
            writeArray(rule.expectedSTypeName);
            for (const auto& name : rule.memberNames) writeArray(name);
            writeArray(rule.bitmaskRules);
            writeArray(rule.lenPairs);
            writeArray(rule.accessRules);
        }
        for (const auto& [id, rule] : commandRules) {
            write(rule.header);
            writeArray(rule.parameters);
            for (const auto& name : rule.paramNames) writeArray(name);
        }
        for (uint64_t id : ownedHandleIDs) write(id);
        for (const auto& entry : vuids) {
            writeArray(entry.vuid);
            writeArray(entry.text);
            writeArray(entry.page);
        }
        file.close();
        if (file.fail()) {
            VKA_ERROR(ErrorType::VKA_SPECCACHE_ERROR, "Could not finish writing cache: " << filePath);
            return false;
        }
        return true;
    }

    bool VKASpecCache::loadFromBinary(const char* filePath, uint64_t expectedFingerprint) {
        errno = 0;
        std::ifstream file(filePath, std::ios::binary);
        if (!file) {
            if (errno == ENOENT) return false;
            if (errno) { VKA_SYS_ERROR(); }
            VKA_ERROR(ErrorType::VKA_SPECCACHE_ERROR, "Cannot open cache for reading: " << filePath);
            return false;
        }
        auto invalidCache = [&](const char* section) {
            VKA_ERROR(ErrorType::VKA_SPECCACHE_ERROR, "Invalid or incomplete " << section << " in " << filePath);
            return false;
        };

        auto read = [&]<typename T>(T& value) {
            static_assert(std::is_trivially_copyable_v<T>);
            return static_cast<bool>(file.read(reinterpret_cast<char*>(&value), sizeof(T)));
        };
        auto readArray = [&](auto& data, uint32_t limit = 64) {
            using T = typename std::decay_t<decltype(data)>::value_type;
            static_assert(std::is_trivially_copyable_v<T>);
            uint32_t count = 0;
            if (!read(count) || count > limit) return false;
            data.resize(count);
            return !count || static_cast<bool>(file.read(reinterpret_cast<char*>(data.data()), sizeof(T) * count));
        };

        BinaryCacheHeader header;
        const BinaryCacheHeader format;
        if (!read(header) || header.magic != format.magic) return invalidCache("header");
        if (header.version != format.version || header.sdkFingerprint != expectedFingerprint) {
            VKA_DEBUG_MSG("Cache version or SDK fingerprint changed: " << filePath);
            return false;
        }
        if (header.structCount > 65536 || header.cmdCount > 65536 || header.handleCount > 65536 ||
            header.vuidCount > 1000000) return invalidCache("record counts");

        VKASpecCache cache;
        cache.structRules.reserve(header.structCount);
        cache.commandRules.reserve(header.cmdCount);
        auto validVuid = [&](uint32_t index) { return index == UINT32_MAX || index < header.vuidCount; };
        for (uint32_t i = 0; i < header.structCount; ++i) {
            CompiledStructRule rule;
            auto& h = rule.header;
            if (!read(h) || h.memberCount > 64 || h.sTypeIdx < -1 || h.sTypeIdx >= h.memberCount ||
                !validVuid(h.sTypeVuid) || !readArray(rule.expectedSTypeName, 1024)) return invalidCache("struct rule");

            rule.memberNames.resize(h.memberCount);
            for (uint8_t j = 0; j < h.memberCount; ++j) {
                if (!readArray(rule.memberNames[j], 1024)) return invalidCache("struct rule");
                rule.memberHashToIdx.emplace(VKA::HASH::typeToBinaryID(rule.memberNames[j]), j);
            }
            if (!readArray(rule.bitmaskRules) || !readArray(rule.lenPairs) || !readArray(rule.accessRules)) return invalidCache("struct rule");
            for (const auto& mask : rule.bitmaskRules) {
                if (mask.memberIdx >= h.memberCount || !validVuid(mask.parameterVuid) || !validVuid(mask.requiredVuid)) return invalidCache("bitmask rule");
            }
            for (const auto& pair : rule.lenPairs) {
                if (pair.ptrMemberIdx >= h.memberCount || pair.countMemberIdx < -1 ||
                    pair.countMemberIdx >= h.memberCount || !validVuid(pair.parameterVuid)) return invalidCache("pointer rule");
            }
            for (const auto& access : rule.accessRules) {
                if (access.stageIdx >= h.memberCount || access.accessIdx >= h.memberCount ||
                    access.vuidIndex >= header.vuidCount || access.condition > FeatureCondition::RayQueryDisabled) return invalidCache("struct rule");
            }
            cache.structRules[h.typeID] = std::move(rule);
        }

        for (uint32_t i = 0; i < header.cmdCount; ++i) {
            CompiledCommandRule rule;
            auto& h = rule.header;
            if (!read(h) || h.paramCount > 64 || !readArray(rule.parameters) || rule.parameters.size() != h.paramCount) return invalidCache("command rule");
            rule.paramNames.resize(h.paramCount);
            for (uint8_t j = 0; j < h.paramCount; ++j) {
                const auto& param = rule.parameters[j];
                if (!readArray(rule.paramNames[j], 1024) || param.countParamIdx < -1 ||
                    param.countParamIdx >= h.paramCount || !validVuid(param.parameterVuid)) return invalidCache("command rule");
            }
            cache.commandRules[h.cmdID] = std::move(rule);
        }
        for (uint32_t i = 0; i < header.handleCount; ++i) {
            uint64_t id = 0;
            if (!read(id)) return invalidCache("handle ID");
            cache.ownedHandleIDs.insert(id);
        }
        for (uint32_t i = 0; i < header.vuidCount; ++i) {
            ValidUsageEntry entry;
            if (!readArray(entry.vuid, 1024) || !readArray(entry.text, 1048576) ||
                !readArray(entry.page, 1024) || !entry.vuid.starts_with("VUID-") || entry.text.empty()) return invalidCache("VUID record");
            cache.vuids.push_back(std::move(entry));
        }
        *this = std::move(cache);
        return true;
    }

} // VKA::PARSER::SPECCACHE
