#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace VKA::PARSER::SPECCACHE {

    struct ValidUsageEntry {
        std::string vuid;
        std::string text;
        std::string page;
    };

    // Only used while baking the spec cache.
    class VKAValidUsage {
    public:
        bool load(const std::filesystem::path& path);
        uint32_t bind(const std::string& vuid, std::vector<ValidUsageEntry>& entries);

    private:
        struct Record {
            std::string text;
            std::string page;
            uint32_t index = UINT32_MAX;
        };

        std::unordered_map<std::string, Record> m_records;
        std::string_view m_input;

        bool consume(char token);
        bool readString(std::string& result);
        bool readHex(uint32_t& value);
        bool readObject(uint32_t depth, const std::string& owner);
        bool readGroup(const std::string& owner);
        static std::string plainText(std::string_view html);
        static void appendUTF8(std::string& result, uint32_t code);
    };

} // VKA::PARSER::SPECCACHE
