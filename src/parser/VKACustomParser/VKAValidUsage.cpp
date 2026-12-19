#include "VKAValidUsage.hpp"
#include "../../common/vkainfo.h"

#include <charconv>
#include <fstream>

namespace VKA::PARSER::SPECCACHE {

    bool VKAValidUsage::load(const std::filesystem::path& path) {
        m_records.clear();
        errno = 0;
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) {
            if (errno) { VKA_SYS_ERROR(); }
            VKA_ERROR(ErrorType::VKA_VALIDUSAGE_ERROR, "Cannot open " << path);
            return false;
        }
        const auto size = file.tellg();
        if (size <= 0) {
            VKA_ERROR(ErrorType::VKA_VALIDUSAGE_ERROR, "Empty or unreadable file " << path);
            return false;
        }

        std::string data(static_cast<size_t>(size), '\0');
        file.seekg(0);
        if (!file.read(data.data(), static_cast<std::streamsize>(size))) {
            VKA_ERROR(ErrorType::VKA_VALIDUSAGE_ERROR, "Incomplete read of " << path << " after " << file.gcount() << " bytes");
            return false;
        }

        m_input = data;
        if (m_input.starts_with("\xEF\xBB\xBF")) m_input.remove_prefix(3);
        const bool valid = readObject(0, {}) && !m_records.empty() &&
            m_input.find_first_not_of(" \r\n\t") == std::string_view::npos;
        if (!valid) {
            VKA_ERROR(ErrorType::VKA_VALIDUSAGE_ERROR, "Invalid validusage.json or unsupported schema (expected 2) in "
                << path << " near byte " << (data.size() - m_input.size()));
            m_records.clear();
        }
        m_input = {};
        return valid;
    }

    uint32_t VKAValidUsage::bind(const std::string& vuid, std::vector<ValidUsageEntry>& entries) {
        auto it = m_records.find(vuid);
        if (it == m_records.end()) return UINT32_MAX;

        Record& record = it->second;
        if (record.index == UINT32_MAX) {
            record.index = static_cast<uint32_t>(entries.size());
            entries.push_back({ it->first, plainText(record.text), std::move(record.page) });
        }
        return record.index;
    }

    bool VKAValidUsage::consume(char token) {
        const size_t pos = m_input.find_first_not_of(" \r\n\t");
        if (pos == std::string_view::npos || m_input[pos] != token) return false;
        m_input.remove_prefix(pos + 1);
        return true;
    }

    // schema 2: validation -> owner -> group -> array of records
    bool VKAValidUsage::readObject(uint32_t depth, const std::string& owner) {
        if (!consume('{')) return false;
        bool schemaFound = false;
        std::string key, value;
        do {
            if (!readString(key) || !consume(':')) return false;
            if (depth == 0 && key == "version info") {
                if (!consume('{')) return false;
                std::string field;
                do {
                    if (!readString(field) || !consume(':')) return false;
                    if (field == "schema version") {
                        if (!consume('2')) return false;
                        schemaFound = true;
                    }
                    else if (!readString(value)) return false;
                } while (consume(','));
                if (!consume('}')) return false;
            }
            else if (depth == 0 && key == "validation") {
                if (!readObject(1, {})) return false;
            }
            else if (depth == 1) {
                if (!readObject(2, key)) return false;
            }
            else if (depth == 2) {
                if (!readGroup(owner)) return false;
            }
            else return false;
        } while (consume(','));
        return consume('}') && (depth != 0 || schemaFound);
    }

    bool VKAValidUsage::readGroup(const std::string& owner) {
        if (!consume('[')) return false;
        if (consume(']')) return true;
        const std::string prefix = "VUID-" + owner + "-";
        std::string key, vuid, ignored;
        do {
            if (!consume('{')) return false;
            Record record;
            vuid.clear();
            do {
                if (!readString(key) || !consume(':')) return false;
                if (key == "vuid") {
                    if (!readString(vuid)) return false;
                }
                else if (key == "text") {
                    if (!readString(record.text)) return false;
                }
                else if (key == "page") {
                    if (!readString(record.page)) return false;
                }
                else if (!readString(ignored)) return false;
            } while (consume(','));
            if (!consume('}')) return false;
            if (!vuid.starts_with(prefix) || record.text.empty()) continue;
            m_records.try_emplace(vuid, std::move(record));
        } while (consume(','));
        return consume(']');
    }

    bool VKAValidUsage::readHex(uint32_t& value) {
        if (m_input.size() < 4) return false;
        const char* end = m_input.data() + 4;
        if (std::from_chars(m_input.data(), end, value, 16).ptr != end) return false;
        m_input.remove_prefix(4);
        return true;
    }

    void VKAValidUsage::appendUTF8(std::string& result, uint32_t code) {
        if (code <= 0x7F) {
            result += static_cast<char>(code);
            return;
        }
        if (code <= 0x7FF) result += static_cast<char>(0xC0 | (code >> 6));
        else {
            if (code <= 0xFFFF) result += static_cast<char>(0xE0 | (code >> 12));
            else {
                result += static_cast<char>(0xF0 | (code >> 18));
                result += static_cast<char>(0x80 | ((code >> 12) & 63));
            }
            result += static_cast<char>(0x80 | ((code >> 6) & 63));
        }
        result += static_cast<char>(0x80 | (code & 63));
    }

    bool VKAValidUsage::readString(std::string& result) {
        if (!consume('"')) return false;
        result.clear();
        while (!m_input.empty()) {
            const size_t pos = m_input.find_first_of("\"\\");
            if (pos == std::string_view::npos) return false;
            result.append(m_input.substr(0, pos));
            const char token = m_input[pos];
            m_input.remove_prefix(pos + 1);
            if (token == '"') return true;
            if (m_input.empty()) return false;
            const char escape = m_input.front();
            m_input.remove_prefix(1);
            switch (escape) {
            case '"': case '\\': case '/': result += escape; break;
            case 'n': result += '\n'; break;
            case 'r': result += '\r'; break;
            case 'b': result += '\b'; break;
            case 't': result += '\t'; break;
            case 'f': result += '\f'; break;
            case 'u': {
                uint32_t code = 0;
                if (!readHex(code)) return false;
                if (code >= 0xD800 && code <= 0xDBFF) {
                    if (!m_input.starts_with("\\u")) return false;
                    m_input.remove_prefix(2);
                    uint32_t low = 0;
                    if (!readHex(low) || low < 0xDC00 || low > 0xDFFF) return false;
                    code = 0x10000 + ((code - 0xD800) << 10) + low - 0xDC00;
                }
                else if (code >= 0xDC00 && code <= 0xDFFF) return false;
                appendUTF8(result, code);
                break;
            }
            default: return false;
            }
        }
        return false;
    }

    std::string VKAValidUsage::plainText(std::string_view html) {
        std::string text;
        text.reserve(html.size());
        bool space = false;
        for (size_t i = 0; i < html.size(); ++i) {
            if (html[i] == '<') {
                size_t end = html.find('>', i + 1);
                if (end != std::string_view::npos) {
                    i = end;
                    continue;
                }
            }
            if (html[i] == ' ' || html[i] == '\t' || html[i] == '\r' || html[i] == '\n') {
                space = !text.empty();
                continue;
            }
            if (space) text += ' ';
            space = false;
            if (html[i] == '&') {
                const size_t end = html.find(';', i);
                if (end != std::string_view::npos) {
                    const auto entity = html.substr(i, end - i + 1);
                    if (entity == "&lt;") text += '<';
                    else if (entity == "&gt;") text += '>';
                    else if (entity == "&amp;") text += '&';
                    else if (entity == "&quot;") text += '"';
                    else if (entity == "&#39;" || entity == "&apos;") text += '\'';
                    else if (entity == "&nbsp;") text += ' ';
                    else { text += '&'; continue; }
                    i = end;
                    continue;
                }
            }
            text += html[i];
        }
        return text;
    }

} // VKA::PARSER::SPECCACHE
