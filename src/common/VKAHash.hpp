#pragma once

#include <cstdint>
#include <cstddef>
#include <string_view>

namespace VKA::HASH {

    // 64-bit FNV-1a constants
    constexpr uint64_t FNV_OFFSET_BASIS = 14695981039346656037ULL;
    constexpr uint64_t FNV_PRIME = 1099511628211ULL;

    // it converts string to 64-bit binary ID at runtime or compile time
    constexpr uint64_t typeToBinaryID(std::string_view str) noexcept {
        uint64_t hash = FNV_OFFSET_BASIS;
        for (size_t i = 0; i < str.size(); ++i) {
            hash ^= static_cast<uint64_t>(static_cast<unsigned char>(str[i]));
            hash *= FNV_PRIME;
        }
        return hash;
    }

    // literal convert in compile time
    // usage: using namespace VKA::HASH; -> if (typeID == "VkBuffer"_tid)
    constexpr uint64_t operator""_tid(const char* str, size_t len) noexcept {
        return typeToBinaryID(std::string_view(str, len));
    }

    // constant for empty or invalid type check
    constexpr uint64_t INVALID_TYPE_ID = 0ULL;

} // VKA::HASH