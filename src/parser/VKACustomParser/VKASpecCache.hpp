#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../common/VKAHash.hpp"
#include "../../common/VkAtlasData.h"
#include "VKAValidUsage.hpp"

namespace VKA::PARSER::SPECCACHE {

#pragma pack(push, 1)
    struct BinaryCacheHeader {
        uint32_t magic = 0x564B4143; // "VKAC"
        uint32_t version = 2;
        uint64_t sdkFingerprint = 0;
        uint32_t structCount = 0;
        uint32_t cmdCount = 0;
        uint32_t handleCount = 0;
        uint32_t vuidCount = 0;
    };

    struct BinaryBitmaskRule {
        uint64_t validMask = 0;
        uint32_t parameterVuid = UINT32_MAX;
        uint32_t requiredVuid = UINT32_MAX;
        uint8_t  memberIdx = 0;
        uint8_t  isRequired = 0;
    };

    struct BinaryLenPairRule {
        uint64_t structTypeID = 0;
        uint32_t parameterVuid = UINT32_MAX;
        int8_t   countMemberIdx = -1;
        uint8_t  ptrMemberIdx = 0;
        uint8_t  isOptional = 0;
    };

    enum class FeatureCondition : uint8_t {
        Always,
        RayQueryEnabled,
        RayQueryDisabled
    };

    struct BinaryAccessRule {
        uint64_t accessBit = 0;
        uint64_t allowedStages = 0;
        uint32_t vuidIndex = UINT32_MAX;
        uint8_t  accessIdx = 0;
        uint8_t  stageIdx = 0;
        FeatureCondition condition = FeatureCondition::Always;
    };

    struct BinaryStructHeader {
        uint64_t typeID = 0;
        uint64_t canonicalTypeID = 0;
        uint64_t expectedSType = 0;
        uint32_t sTypeVuid = UINT32_MAX;
        int8_t   sTypeIdx = -1;
        uint8_t  memberCount = 0;
    };

    struct BinaryParamRule {
        uint64_t typeID = 0;
        uint32_t parameterVuid = UINT32_MAX;
        int8_t   countParamIdx = -1;
    };

    struct BinaryCommandRule {
        uint64_t cmdID = 0;
        uint64_t nonNullPtrMask = 0;
        uint64_t structPtrMask = 0;
        uint64_t outputHandleMask = 0;
        uint8_t  paramCount = 0;
        int8_t   destroyTargetIdx = -1;
    };
#pragma pack(pop)

    struct CompiledStructRule {
        BinaryStructHeader header;
        std::string expectedSTypeName;
        std::unordered_map<uint64_t, uint8_t> memberHashToIdx;
        std::vector<std::string> memberNames;
        std::vector<BinaryBitmaskRule> bitmaskRules;
        std::vector<BinaryLenPairRule> lenPairs;
        std::vector<BinaryAccessRule> accessRules;

        int8_t findMemberIndex(uint64_t memberHash) const noexcept {
            auto it = memberHashToIdx.find(memberHash);
            return (it != memberHashToIdx.end()) ? static_cast<int8_t>(it->second) : -1;
        }
    };

    struct CompiledCommandRule {
        BinaryCommandRule header;
        std::vector<BinaryParamRule> parameters;
        std::vector<std::string> paramNames;
    };

    class VKASpecCache {
    public:
        std::unordered_map<uint64_t, CompiledStructRule> structRules;
        std::unordered_map<uint64_t, CompiledCommandRule> commandRules;
        std::unordered_set<uint64_t> ownedHandleIDs;
        std::vector<ValidUsageEntry> vuids;

        static std::string resolveDefaultCachePath();
        static uint64_t computeSDKFingerprint();
        static std::optional<uint64_t> resolveEnumNumeric(const std::string& name, const VKA::DATA::GraphContext& ctx);

        bool loadOrBake(const VKA::DATA::GraphContext& ctx, const std::string& cacheFilePath = {});
        void bake(const VKA::DATA::GraphContext& ctx);
        void bake(const VKA::DATA::GraphContext& ctx, const std::filesystem::path& validUsagePath);
        bool saveToBinary(const char* filePath, uint64_t sdkFingerprint) const;
        bool loadFromBinary(const char* filePath, uint64_t expectedFingerprint);

    private:
        static std::filesystem::path registryPath();
        void compileAccessRules(CompiledStructRule& rule, const std::string& owner,
            const VKA::DATA::GraphContext& ctx, VKAValidUsage& usage);
    };

} // VKA::PARSER::SPECCACHE
