#pragma once

#include <cstdint>
#include <cctype>
#include <vector>
#include <string>
#include <variant>
#include <unordered_set>
#include <unordered_map>

#include <imgui.h>
#define IMGUI_DEFINE_MATH_OPERATORS
#include <imgui_internal.h>
#include "imgui_node_editor.h"

#include "../common/VkAtlasData.h"

namespace ed = ax::NodeEditor;

namespace VKA::UI {

    enum class PinCategory : uint8_t {
        Exec,       // white execution arrow
        Boolean,
        Integer,
        Float,
        String,
        Enum,       // Vulkan enums / flags 
        Struct,
        Handle,     // Vulkan handles 
        Delegate,   // PFN_* function pointers
        Array,      // a list of children (function arguments)
        Wildcard    // unknown / untyped
    };

    class nodeEditor {
    public:
        nodeEditor() = default;
        inline ~nodeEditor();

        inline void draw(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx, const char* title = "AST Node Editor");
        inline void clearLayout();

    private:
        struct NodeVisual {
            VKA::DATA::Pin inPin;                    // from ASTNode::input_pin_id  (+ name from GraphContext::pin_map)
            VKA::DATA::Pin outPin;                   // from ASTNode::output_pin_id (+ name from GraphContext::pin_map)
            PinCategory    inCategory = PinCategory::Exec;
            PinCategory    outCategory = PinCategory::Exec;
            bool           inConnected = false;
            bool           outConnected = false;
            bool           inByRef = false;
            bool           compact = false;     // header-less "getter" style node (expressions)
            bool           literal = false;     // value drawn inside an inline literal box
            ImU32          headerColor = 0;
            std::string    title;
            std::string    subtitle;
            std::string    ownership;                // enclosing function/scope, also visible on compact nodes
            std::string    value;                    // compact nodes: displayed text (already fitted)
            std::string    paramInfo;                // matching Vulkan parameter (tooltip)

            // Pre-measured & layout cache (computed once in rebuildVisuals / calculateNodeLayout)
            ImVec2         cachedPos = ImVec2(0.0f, 0.0f);
            ImVec2         cachedSize = ImVec2(170.0f, 60.0f);
            float          inW = 0.0f;
            float          outW = 0.0f;
            float          valueW = 0.0f;
            float          headerH = 0.0f;
            float          bodyH = 0.0f;
            float          bannerH = 0.0f;
        };

        struct BakedLink {
            uint64_t id = 0;
            uint32_t startPin = UINT32_MAX;
            uint32_t endPin = UINT32_MAX;
            size_t   srcNodeIdx = SIZE_MAX;
            size_t   dstNodeIdx = SIZE_MAX;
            ImVec4   color = ImVec4(1, 1, 1, 1);
            float    thickness = 2.0f;
        };

        ax::NodeEditor::EditorContext* m_ctx = nullptr;
        bool m_needsLayout = true;
        size_t m_lastNodeCount = 0;

        bool m_visualsDirty = true;
        size_t m_visualLinkCount = 0;
        size_t m_visualPinMapCount = 0;
        uint32_t m_visualTreeId = 0;
        float m_cachedFontScale = -1.0f;
        std::vector<NodeVisual> m_visuals;                        // same order as ASTTree::astnodes
        std::vector<BakedLink> m_bakedLinks;                      // pre-resolved link colors & endpoints
        std::vector<uint8_t> m_visibleScratch;                    // reused frame visibility mask
        std::unordered_map<uint32_t, size_t> m_nodeIndex;         // ASTNode::id -> index in ASTTree::astnodes
        std::unordered_map<uint32_t, PinCategory> m_pinCategory;  // pin id -> category (wire colours)

        ed::NodeId m_tooltipNode;
        float m_tooltipTimer = 0.0f;
        ed::NodeId m_detailsNode;
        bool m_showDetails = true;
        bool m_wrapSource = false;

        inline void applyBlueprintStyle();
        inline void bakeNodeMetrics(const VKA::DATA::ASTNode& node, NodeVisual& visual) const;
        inline void rebuildVisuals(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx);
        inline void drawNode(const VKA::DATA::ASTNode& node, const NodeVisual& visual, ed::NodeId nodeId, ed::NodeId hoveredNode, ed::PinId hoveredPin, float zoom) const;
        inline void drawNodeTooltip(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx, ed::NodeId hoveredNode);

        inline void drawNodeDetails(const VKA::DATA::ASTNode& node, const NodeVisual& visual, const VKA::DATA::GraphContext& ctx) const;
        inline void drawDetailsPanel(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx, const ImVec2& size);
        inline void calculateNodeLayout(const VKA::DATA::ASTTree& tree);
    };

    namespace detail {
        inline uint64_t packNodeId(uint32_t treeId, uint32_t nodeId) {
            return (static_cast<uint64_t>(treeId) << 32) | static_cast<uint64_t>(nodeId);
        }

        inline const char* ToString(VKA::DATA::ASTNodeType t) {
            using T = VKA::DATA::ASTNodeType;
            switch (t) {
            case T::Block:              return "Block";
            case T::VariableDecl:       return "VariableDecl";
            case T::FunctionCall:       return "FunctionCall";
            case T::Expression:         return "Expression";
            case T::TranslationUnit:    return "Translation Unit";
            case T::FunctionDefinition: return "Function Definition";
            case T::ControlStatement:   return "Control Statement";
            case T::InitializerList:    return "Initializer List";
            case T::Declaration:        return "Declaration";
            case T::Syntax:             return "C++ Syntax";
            default:                    return "Unknown";
            }
        }

        namespace bp {
            constexpr ImU32 GraphBg = IM_COL32(38, 38, 38, 255);
            constexpr ImU32 GraphGrid = IM_COL32(0, 0, 0, 64);
            constexpr ImU32 BodyTop = IM_COL32(26, 26, 28, 240);
            constexpr ImU32 BodyBottom = IM_COL32(14, 14, 16, 240);
            constexpr ImU32 CompactTop = IM_COL32(54, 54, 58, 245);
            constexpr ImU32 CompactBottom = IM_COL32(30, 30, 33, 245);
            constexpr ImU32 NodeBorder = IM_COL32(0, 0, 0, 235);
            constexpr ImU32 Selection = IM_COL32(255, 166, 0, 255);
            constexpr ImU32 Hover = IM_COL32(255, 255, 255, 100);
            constexpr ImU32 Title = IM_COL32(255, 255, 255, 255);
            constexpr ImU32 Subtitle = IM_COL32(205, 205, 205, 175);
            constexpr ImU32 PinLabel = IM_COL32(220, 220, 220, 255);
            constexpr ImU32 ParamLabel = IM_COL32(165, 165, 165, 255);
            constexpr ImU32 ValueBoxBg = IM_COL32(8, 8, 10, 220);
            constexpr ImU32 ValueBoxBorder = IM_COL32(255, 255, 255, 34);
            constexpr ImU32 ValueText = IM_COL32(236, 236, 236, 255);
            constexpr ImU32 WarningBanner = IM_COL32(232, 170, 24, 255);
            constexpr ImU32 ErrorBanner = IM_COL32(196, 28, 28, 255);
        }

        inline ImU32 GetNodeHeaderColor(VKA::DATA::ASTNodeType t) {
            using T = VKA::DATA::ASTNodeType;
            switch (t) {
            case T::Block:              return IM_COL32(158, 24, 24, 255);
            case T::VariableDecl:       return IM_COL32(0, 112, 106, 255);
            case T::FunctionCall:       return IM_COL32(26, 88, 164, 255);
            case T::Expression:         return IM_COL32(64, 132, 50, 255);
            case T::TranslationUnit:    return IM_COL32(72, 82, 102, 255);
            case T::FunctionDefinition: return IM_COL32(116, 48, 164, 255);
            case T::ControlStatement:   return IM_COL32(184, 102, 24, 255);
            case T::InitializerList:    return IM_COL32(16, 128, 132, 255);
            case T::Declaration:        return IM_COL32(86, 98, 148, 255);
            case T::Syntax:             return IM_COL32(86, 94, 102, 255);
            default:                    return IM_COL32(100, 100, 100, 255);
            }
        }

        inline ImU32 GetPinColor(PinCategory c) {
            switch (c) {
            case PinCategory::Exec:     return IM_COL32(255, 255, 255, 255);
            case PinCategory::Boolean:  return IM_COL32(170, 20, 20, 255);
            case PinCategory::Integer:  return IM_COL32(31, 227, 175, 255);
            case PinCategory::Float:    return IM_COL32(160, 250, 68, 255);
            case PinCategory::String:   return IM_COL32(250, 0, 208, 255);
            case PinCategory::Enum:     return IM_COL32(0, 128, 114, 255);
            case PinCategory::Struct:   return IM_COL32(0, 96, 214, 255);
            case PinCategory::Handle:   return IM_COL32(0, 168, 242, 255);
            case PinCategory::Delegate: return IM_COL32(255, 56, 56, 255);
            case PinCategory::Array:    return IM_COL32(200, 200, 200, 255);
            default:                    return IM_COL32(140, 140, 140, 255);
            }
        }

        inline ImU32 ScaleColor(ImU32 c, float f) {
            const ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
            return ImGui::ColorConvertFloat4ToU32(ImVec4(v.x * f, v.y * f, v.z * f, v.w));
        }

        inline ImU32 MixColor(ImU32 a, ImU32 b, float t) {
            return ImGui::ColorConvertFloat4ToU32(ImLerp(ImGui::ColorConvertU32ToFloat4(a), ImGui::ColorConvertU32ToFloat4(b), t));
        }

        inline ImU32 WithAlpha(ImU32 c, int alpha) {
            return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(ImClamp(alpha, 0, 255)) << IM_COL32_A_SHIFT);
        }

        inline ed::PinKind ToEditorPinKind(VKA::DATA::PinKind kind) {
            return kind == VKA::DATA::PinKind::Output ? ed::PinKind::Output : ed::PinKind::Input;
        }

        inline bool EndsWith(const std::string& s, const char* suffix) {
            const size_t n = std::char_traits<char>::length(suffix);
            return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
        }

        inline std::string BaseTypeName(const std::string& type) {
            auto isIdent = [](char ch) {
                const unsigned char u = static_cast<unsigned char>(ch);
                return std::isalnum(u) || u == '_' || u == ':';
                };
            std::string last;
            size_t i = 0;
            while (i < type.size()) {
                if (!isIdent(type[i])) { ++i; continue; }
                size_t j = i;
                while (j < type.size() && isIdent(type[j])) ++j;
                std::string token = type.substr(i, j - i);
                if (token != "const" && token != "volatile" && token != "struct" && token != "enum" && token != "class" && token != "signed")
                    last = std::move(token);
                i = j;
            }
            return last;
        }

        inline std::string StripVendorSuffix(std::string s) {
            size_t end = s.size();
            size_t upper = 0;
            while (end > 0 && std::isupper(static_cast<unsigned char>(s[end - 1]))) { --end; ++upper; }
            if (upper < 2) end = s.size();
            while (end > 0 && std::isdigit(static_cast<unsigned char>(s[end - 1]))) --end;
            s.resize(end);
            return s;
        }

        inline bool IsVulkanHandle(const std::string& base) {
            static const std::unordered_set<std::string> handles = {
                "VkInstance", "VkPhysicalDevice", "VkDevice", "VkQueue", "VkSemaphore", "VkCommandBuffer", "VkFence",
                "VkDeviceMemory", "VkBuffer", "VkImage", "VkEvent", "VkQueryPool", "VkBufferView", "VkImageView",
                "VkShaderModule", "VkPipelineCache", "VkPipelineLayout", "VkRenderPass", "VkPipeline",
                "VkDescriptorSetLayout", "VkSampler", "VkDescriptorPool", "VkDescriptorSet", "VkFramebuffer",
                "VkCommandPool", "VkSamplerYcbcrConversion", "VkDescriptorUpdateTemplate", "VkPrivateDataSlot",
                "VkSurfaceKHR", "VkSwapchainKHR", "VkDisplayKHR", "VkDisplayModeKHR", "VkDebugReportCallbackEXT",
                "VkDebugUtilsMessengerEXT", "VkValidationCacheEXT", "VkAccelerationStructureKHR",
                "VkAccelerationStructureNV", "VkDeferredOperationKHR", "VkIndirectCommandsLayoutNV",
                "VkIndirectCommandsLayoutEXT", "VkIndirectExecutionSetEXT", "VkMicromapEXT", "VkShaderEXT",
                "VkVideoSessionKHR", "VkVideoSessionParametersKHR", "VkPipelineBinaryKHR", "VkOpticalFlowSessionNV",
                "VkCuModuleNVX", "VkCuFunctionNVX", "VkCudaModuleNV", "VkCudaFunctionNV",
                "VkPerformanceConfigurationINTEL", "VkBufferCollectionFUCHSIA"
            };
            return handles.count(base) > 0;
        }

        inline PinCategory ClassifyType(const std::string& type, bool isPtr, const VKA::DATA::GraphContext& ctx) {
            const std::string base = BaseTypeName(type);
            if (base.empty()) return PinCategory::Wildcard;
            isPtr = isPtr || type.find('*') != std::string::npos;

            static const std::unordered_set<std::string> boolTypes = { "bool", "VkBool32" };
            static const std::unordered_set<std::string> floatTypes = { "float", "double" };
            static const std::unordered_set<std::string> stringTypes = { "string", "std::string", "string_view", "std::string_view" };
            static const std::unordered_set<std::string> intTypes = {
                "int", "unsigned", "short", "long", "size_t", "int8_t", "int16_t", "int32_t", "int64_t",
                "uint8_t", "uint16_t", "uint32_t", "uint64_t", "VkDeviceSize", "VkDeviceAddress", "VkSampleMask"
            };

            if (boolTypes.count(base))      return PinCategory::Boolean;
            if (floatTypes.count(base))     return PinCategory::Float;
            if (base == "char")             return isPtr ? PinCategory::String : PinCategory::Integer;
            if (stringTypes.count(base))    return PinCategory::String;
            if (intTypes.count(base))       return PinCategory::Integer;
            if (base.rfind("PFN_", 0) == 0) return PinCategory::Delegate;
            if (IsVulkanHandle(base))       return PinCategory::Handle;
            if (ctx.enumspecs.count(base))  return PinCategory::Enum;

            const std::string core = StripVendorSuffix(base);
            if (EndsWith(core, "Flags") || EndsWith(core, "FlagBits")) return PinCategory::Enum;
            if (base == "void")             return PinCategory::Wildcard;
            if (ctx.typespecs.count(base))  return PinCategory::Struct;

            if (base.size() > 2 && base[0] == 'V' && base[1] == 'k') {
                static const char* enumSuffixes[] = { "Type", "Mode", "Op", "Topology", "Tiling", "Factor", "Filter", "Level", "Result" };
                if (base == "VkFormat") return PinCategory::Enum;
                for (const char* suffix : enumSuffixes)
                    if (EndsWith(core, suffix)) return PinCategory::Enum;
                return PinCategory::Struct;
            }
            return PinCategory::Wildcard;
        }

        inline bool IsNumberLiteral(const std::string& s, bool& isFloat) {
            isFloat = false;
            const size_t i = (!s.empty() && (s[0] == '-' || s[0] == '+')) ? 1 : 0;
            if (i >= s.size()) return false;
            const bool leadingDot = s[i] == '.' && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1]));
            if (!std::isdigit(static_cast<unsigned char>(s[i])) && !leadingDot) return false;
            const bool hex = s.size() > i + 1 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X');
            if (!hex)
                isFloat = s.find_first_of(".eE") != std::string::npos || EndsWith(s, "f") || EndsWith(s, "F");
            return true;
        }

        inline PinCategory ClassifyExpression(const VKA::DATA::ExpressionNodeData& e, const VKA::DATA::GraphContext& ctx, bool& isLiteral) {
            const std::string& t = e.text;
            bool isFloat = false;
            isLiteral = true;
            if (t.empty()) { isLiteral = false; return PinCategory::Wildcard; }
            if (t.front() == '"')                                                return PinCategory::String;
            if (t.front() == '\'')                                               return PinCategory::Integer;
            if (t == "true" || t == "false" || t == "VK_TRUE" || t == "VK_FALSE") return PinCategory::Boolean;
            if (t == "nullptr" || t == "NULL" || t == "VK_NULL_HANDLE")          return PinCategory::Handle;
            if (t == "UINT32_MAX" || t == "UINT64_MAX" || t == "SIZE_MAX")       return PinCategory::Integer;
            if (IsNumberLiteral(t, isFloat))                                     return isFloat ? PinCategory::Float : PinCategory::Integer;
            if (ctx.enumspecs.count(t) || t.rfind("VK_", 0) == 0)                return PinCategory::Enum;
            isLiteral = false;
            return PinCategory::Wildcard;
        }

        inline void ShadeVerts(ImDrawList* dl, int vtxStart, const ImVec2& p0, const ImVec2& p1, ImU32 c0, ImU32 c1) {
            const ImVec2 axis = p1 - p0;
            const float  lenSq = ImLengthSqr(axis);
            const float  invLenSq = lenSq > 0.0f ? 1.0f / lenSq : 0.0f;
            const ImVec4 a = ImGui::ColorConvertU32ToFloat4(c0);
            const ImVec4 b = ImGui::ColorConvertU32ToFloat4(c1);
            for (int i = vtxStart; i < dl->VtxBuffer.Size; ++i) {
                ImDrawVert& vert = dl->VtxBuffer[i];
                ImVec4 c = ImLerp(a, b, ImSaturate(ImDot(vert.pos - p0, axis) * invLenSq));
                c.w *= static_cast<float>((vert.col >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
                vert.col = ImGui::ColorConvertFloat4ToU32(c);
            }
        }

        inline void FillGradient(ImDrawList* dl, const ImVec2& a, const ImVec2& b, float rounding, ImDrawFlags flags, ImU32 c0, ImU32 c1, bool horizontal) {
            const int vtxStart = dl->VtxBuffer.Size;
            dl->AddRectFilled(a, b, IM_COL32_WHITE, rounding, flags);
            ShadeVerts(dl, vtxStart, a, horizontal ? ImVec2(b.x, a.y) : ImVec2(a.x, b.y), c0, c1);
        }

        inline void DrawShadow(ImDrawList* dl, const ImVec2& a, const ImVec2& b, float rounding) {
            const ImVec2 offset(0.0f, 3.0f);
            for (int i = 0; i < 3; ++i) {
                const float grow = 1.5f + 2.0f * static_cast<float>(i);
                dl->AddRectFilled(a - ImVec2(grow, grow) + offset, b + ImVec2(grow, grow) + offset,
                    IM_COL32(0, 0, 0, 34 - i * 10), rounding + grow);
            }
        }

        inline void AddTextShadowed(ImDrawList* dl, const ImVec2& pos, ImU32 col, const char* text) {
            dl->AddText(pos + ImVec2(1.0f, 1.0f), IM_COL32(0, 0, 0, 160), text);
            dl->AddText(pos, col, text);
        }

        inline std::string OneLine(const std::string& text, size_t maxBytes = 240) {
            std::string out;
            out.reserve(ImMin(text.size(), maxBytes));
            bool space = false;
            for (size_t i = 0; i < text.size(); ++i) {
                const unsigned char ch = static_cast<unsigned char>(text[i]);
                if (std::isspace(ch)) { space = !out.empty(); continue; }
                if (space) { out.push_back(' '); space = false; }
                if (out.size() >= maxBytes) {
                    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
                    if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
                    out += "...";
                    break;
                }
                out.push_back(static_cast<char>(ch));
            }
            return out;
        }

        inline std::string FitText(const std::string& text, float maxWidth) {
            std::string out = OneLine(text);
            if (ImGui::CalcTextSize(out.c_str()).x <= maxWidth) return out;
            const float dotsWidth = ImGui::CalcTextSize("...").x;
            while (!out.empty() && ImGui::CalcTextSize(out.c_str()).x + dotsWidth > maxWidth) {
                size_t last = out.size() - 1;
                while (last > 0 && (static_cast<unsigned char>(out[last]) & 0xC0) == 0x80) --last;
                out.resize(last);
            }
            return out + "...";
        }

        inline std::string RoleLabel(const std::string& role) {
            if (role == "consequence") return "then / consequence";
            if (role == "alternative") return "else / alternative";
            return role;
        }

        inline ImVec2 DrawPinIcon(ImDrawList* dl, const ImVec2& center, float size, PinCategory category, bool connected, bool hovered, bool byRef) {
            ImU32 col = GetPinColor(category);
            if (hovered) col = MixColor(col, IM_COL32_WHITE, 0.35f);
            const float thickness = ImMax(1.25f, size * 0.11f);

            if (category == PinCategory::Exec) {
                const float w = size * 0.62f, h = size * 0.72f;
                const float x0 = center.x - w * 0.5f, x1 = center.x + w * 0.5f;
                const float y0 = center.y - h * 0.5f, y1 = center.y + h * 0.5f;
                const ImVec2 pts[5] = { ImVec2(x0, y0), ImVec2(x0 + w * 0.5f, y0), ImVec2(x1, center.y), ImVec2(x0 + w * 0.5f, y1), ImVec2(x0, y1) };
                if (connected) dl->AddConvexPolyFilled(pts, 5, col);
                else           dl->AddPolyline(pts, 5, col, ImDrawFlags_Closed, thickness);
                return ImVec2(x0, x1);
            }

            if (category == PinCategory::Array) {
                const float cell = ImFloor(size * 0.2f);
                const float gap = ImMax(1.0f, ImFloor(size * 0.07f));
                const float total = cell * 3.0f + gap * 2.0f;
                const ImVec2 origin(ImFloor(center.x - total * 0.5f), ImFloor(center.y - total * 0.5f));
                const ImU32 cellCol = connected ? col : WithAlpha(col, 110);
                for (int y = 0; y < 3; ++y)
                    for (int x = 0; x < 3; ++x) {
                        const ImVec2 a = origin + ImVec2(x * (cell + gap), y * (cell + gap));
                        dl->AddRectFilled(a, a + ImVec2(cell, cell), cellCol);
                    }
                return ImVec2(origin.x, origin.x + total);
            }

            const float  r = ImFloor(size * 0.28f) + 0.5f;
            const ImVec2 c(center.x - size * 0.10f, center.y);
            float right = c.x + r;

            if (category == PinCategory::Delegate) {
                if (connected) dl->AddRectFilled(c - ImVec2(r, r), c + ImVec2(r, r), col);
                else           dl->AddRect(c - ImVec2(r, r), c + ImVec2(r, r), col, 0.0f, 0, thickness);
            }
            else if (byRef) {
                const float d = r + 1.0f;
                const ImVec2 pts[4] = { ImVec2(c.x - d, c.y), ImVec2(c.x, c.y - d), ImVec2(c.x + d, c.y), ImVec2(c.x, c.y + d) };
                if (connected) dl->AddConvexPolyFilled(pts, 4, col);
                else           dl->AddPolyline(pts, 4, col, ImDrawFlags_Closed, thickness);
                right = c.x + d;
            }
            else {
                if (connected) dl->AddCircleFilled(c, r, col);
                else           dl->AddCircle(c, r - thickness * 0.5f, col, 0, thickness);
            }

            const float ax = right + ImMax(1.5f, size * 0.10f);
            const float ah = ImMax(2.0f, size * 0.16f);
            dl->AddTriangleFilled(ImVec2(ax, c.y - ah), ImVec2(ax + ah, c.y), ImVec2(ax, c.y + ah), col);
            return ImVec2(c.x - r, ax + ah);
        }

        inline void DrawHeaderIcon(ImDrawList* dl, const ImVec2& c, float s, VKA::DATA::ASTNodeType type, ImU32 accent) {
            using T = VKA::DATA::ASTNodeType;
            const ImU32 white = IM_COL32(255, 255, 255, 235);
            const float t = ImMax(1.5f, s * 0.11f);
            switch (type) {
            case T::FunctionDefinition:
            case T::FunctionCall: {
                dl->AddBezierCubic(c + ImVec2(0.28f * s, -0.36f * s), c + ImVec2(0.16f * s, -0.50f * s),
                    c + ImVec2(-0.04f * s, -0.48f * s), c + ImVec2(-0.06f * s, -0.22f * s), white, t);
                dl->AddLine(c + ImVec2(-0.06f * s, -0.22f * s), c + ImVec2(-0.12f * s, 0.30f * s), white, t);
                dl->AddBezierCubic(c + ImVec2(-0.12f * s, 0.30f * s), c + ImVec2(-0.14f * s, 0.45f * s),
                    c + ImVec2(-0.26f * s, 0.48f * s), c + ImVec2(-0.36f * s, 0.38f * s), white, t);
                dl->AddLine(c + ImVec2(-0.30f * s, -0.06f * s), c + ImVec2(0.18f * s, -0.06f * s), white, t);
                break;
            }
            case T::ControlStatement:
            case T::Block: {
                const float r = s * 0.42f, r2 = r * 0.45f;
                const ImVec2 outer[4] = { ImVec2(c.x, c.y - r),  ImVec2(c.x + r, c.y),  ImVec2(c.x, c.y + r),  ImVec2(c.x - r, c.y) };
                const ImVec2 inner[4] = { ImVec2(c.x, c.y - r2), ImVec2(c.x + r2, c.y), ImVec2(c.x, c.y + r2), ImVec2(c.x - r2, c.y) };
                dl->AddPolyline(outer, 4, white, ImDrawFlags_Closed, t);
                dl->AddConvexPolyFilled(inner, 4, white);
                break;
            }
            case T::VariableDecl: {
                const ImVec2 a(c.x - s * 0.44f, c.y - s * 0.22f), b(c.x + s * 0.44f, c.y + s * 0.22f);
                dl->AddRectFilled(a, b, accent, s * 0.22f);
                dl->AddRect(a, b, IM_COL32(255, 255, 255, 200), s * 0.22f, 0, 1.0f);
                break;
            }
            default:
                dl->AddCircleFilled(c, s * 0.3f, accent);
                break;
            }
        }
    }

    inline nodeEditor::~nodeEditor() {
        if (m_ctx) { ed::DestroyEditor(m_ctx); m_ctx = nullptr; }
    }

    inline void nodeEditor::clearLayout() {
        if (m_ctx) {
            ed::DestroyEditor(m_ctx);
            m_ctx = nullptr;
        }
        m_detailsNode = ed::NodeId();
        m_tooltipNode = ed::NodeId();
        m_tooltipTimer = 0.0f;
        m_needsLayout = true;
        m_visualsDirty = true;
    }

    inline void nodeEditor::applyBlueprintStyle() {
        ed::Style& style = ed::GetStyle();

        style.NodePadding = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        style.NodeRounding = 6.0f;
        style.NodeBorderWidth = 0.0f;
        style.HoveredNodeBorderWidth = 0.0f;
        style.SelectedNodeBorderWidth = 0.0f;
        style.PinRounding = 0.0f;
        style.PinBorderWidth = 0.0f;
        style.PinRadius = 0.0f;
        style.PinArrowSize = 0.0f;
        style.PinArrowWidth = 0.0f;
        style.SnapLinkToPinDir = 0.0f;
        style.HighlightConnectedLinks = 0.0f;

        auto set = [&style](ed::StyleColor index, ImU32 color) { style.Colors[index] = ImGui::ColorConvertU32ToFloat4(color); };
        set(ed::StyleColor_Bg, detail::bp::GraphBg);
        set(ed::StyleColor_Grid, detail::bp::GraphGrid);
        set(ed::StyleColor_NodeBg, IM_COL32(0, 0, 0, 0));
        set(ed::StyleColor_NodeBorder, IM_COL32(0, 0, 0, 0));
        set(ed::StyleColor_HovNodeBorder, IM_COL32(0, 0, 0, 0));
        set(ed::StyleColor_SelNodeBorder, IM_COL32(0, 0, 0, 0));
        set(ed::StyleColor_NodeSelRect, IM_COL32(255, 255, 255, 16));
        set(ed::StyleColor_NodeSelRectBorder, IM_COL32(255, 255, 255, 120));
        set(ed::StyleColor_HovLinkBorder, IM_COL32(255, 255, 255, 110));
        set(ed::StyleColor_SelLinkBorder, detail::bp::Selection);
        set(ed::StyleColor_HighlightLinkBorder, detail::bp::Selection);
        set(ed::StyleColor_LinkSelRect, IM_COL32(255, 255, 255, 16));
        set(ed::StyleColor_LinkSelRectBorder, IM_COL32(255, 255, 255, 120));
        set(ed::StyleColor_PinRect, IM_COL32(0, 0, 0, 0));
        set(ed::StyleColor_PinRectBorder, IM_COL32(0, 0, 0, 0));
        set(ed::StyleColor_Flow, IM_COL32(255, 255, 255, 255));
        set(ed::StyleColor_FlowMarker, IM_COL32(255, 255, 255, 255));
        set(ed::StyleColor_GroupBg, IM_COL32(0, 0, 0, 110));
        set(ed::StyleColor_GroupBorder, IM_COL32(255, 255, 255, 40));
    }

    inline void nodeEditor::bakeNodeMetrics(const VKA::DATA::ASTNode& n, NodeVisual& v) const {
        const float lineH = ImGui::GetTextLineHeight();
        const float iconSz = ImFloor(lineH + 3.0f);
        const float rowH = ImFloor(ImMax(lineH, iconSz) + 6.0f);
        const float padX = v.compact ? 8.0f : 10.0f;
        const float padY = 6.0f;
        const bool hasIn = n.input_pin_id != UINT32_MAX;
        const bool hasOut = n.output_pin_id != UINT32_MAX;

        auto pinWidth = [&](const VKA::DATA::Pin& pin) {
            return iconSz + (pin.name.empty() ? 0.0f : 4.0f + ImGui::CalcTextSize(pin.name.c_str()).x);
            };

        v.inW = hasIn ? pinWidth(v.inPin) : 0.0f;
        v.outW = hasOut ? pinWidth(v.outPin) : 0.0f;
        v.valueW = ImGui::CalcTextSize(v.value.c_str()).x + (v.literal ? 12.0f : 0.0f);

        const float ownershipW = ImGui::CalcTextSize(v.ownership.c_str()).x;
        const float ownershipH = v.ownership.empty() ? 0.0f : lineH + 2.0f;

        v.headerH = v.compact ? 0.0f : ImFloor(padY * 2.0f + lineH
            + (v.subtitle.empty() ? 0.0f : lineH + 2.0f) + ownershipH);
        v.bodyH = ImFloor((v.compact ? 10.0f : padY * 2.0f) + rowH);
        v.bannerH = (n.status != VKA::DATA::NodeStatus::Success) ? ImFloor(lineH + 6.0f) : 0.0f;

        float width, height;
        if (v.compact) {
            width = padX * 2.0f + (hasIn ? v.inW + 8.0f : 0.0f) + v.valueW + (hasOut ? 8.0f + v.outW : 0.0f);
            width = ImMax(ImMax(width, ownershipW + padX * 2.0f), 60.0f);
            height = ImFloor(10.0f + rowH) + ownershipH;
        }
        else {
            const float headerTextW = ImMax(ImGui::CalcTextSize(v.title.c_str()).x,
                ImMax(ImGui::CalcTextSize(v.subtitle.c_str()).x, ownershipW));
            width = ImMax(padX * 2.0f + iconSz + 12.0f + headerTextW, padX * 2.0f + v.inW + 40.0f + v.outW);
            width = ImMax(width, 170.0f);
            height = v.headerH + v.bodyH;
        }

        if (v.bannerH > 0.0f) {
            height += v.bannerH;
            width = ImMax(width, ImGui::CalcTextSize("WARNING!").x + padX * 2.0f);
        }

        v.cachedSize = ImVec2(ImFloor(width), height);
    }

    inline void nodeEditor::rebuildVisuals(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx) {
        using namespace VKA::DATA;

        m_visuals.assign(tree.astnodes.size(), NodeVisual{});
        m_nodeIndex.clear();
        m_pinCategory.clear();
        m_nodeIndex.reserve(tree.astnodes.size());
        m_pinCategory.reserve(tree.astnodes.size() * 2);

        for (size_t i = 0; i < tree.astnodes.size(); ++i)
            m_nodeIndex.emplace(tree.astnodes[i].id, i);

        std::unordered_set<uint32_t> connectedPins;
        connectedPins.reserve(ctx.links.size() * 2);
        for (const LinkArrow& link : ctx.links) {
            connectedPins.insert(link.startnpinid);
            connectedPins.insert(link.endpinid);
        }

        struct ArgumentRef { size_t call; size_t slot; };
        std::unordered_map<uint32_t, ArgumentRef> arguments;
        std::unordered_map<uint32_t, size_t> initializerOwners;
        for (size_t i = 0; i < tree.astnodes.size(); ++i) {
            const ASTNode& p = tree.astnodes[i];
            if (const auto* f = std::get_if<FunctionCallNodeData>(&p.data)) {
                for (size_t slot = 0; slot < f->arguments_indices.size(); ++slot)
                    arguments.emplace(f->arguments_indices[slot], ArgumentRef{ i, slot });
            }
            if (const auto* vd = std::get_if<VariableDeclNodeData>(&p.data)) {
                if (vd->init_expression != UINT32_MAX)
                    initializerOwners.emplace(vd->init_expression, i);
            }
        }

        auto makePin = [&ctx](uint32_t pinId, uint32_t nodeId, PinKind kind) {
            Pin pin;
            pin.id = pinId;
            pin.node_id = nodeId;
            pin.kind = kind;
            if (pinId != UINT32_MAX) {
                const auto it = ctx.pin_map.find(pinId);
                if (it != ctx.pin_map.end()) pin.name = it->second.name;
            }
            return pin;
            };
        auto findSpec = [&ctx](const std::string& name) -> const VulkanCommandSpec* {
            const auto it = ctx.commandspecs.find(name);
            return it != ctx.commandspecs.end() ? &it->second : nullptr;
            };

        std::unordered_map<uint32_t, size_t> pinToNodeIdx;
        pinToNodeIdx.reserve(tree.astnodes.size() * 2);

        for (size_t i = 0; i < tree.astnodes.size(); ++i) {
            const ASTNode& n = tree.astnodes[i];
            NodeVisual& v = m_visuals[i];

            v.inPin = makePin(n.input_pin_id, n.id, PinKind::Input);
            v.outPin = makePin(n.output_pin_id, n.id, PinKind::Output);
            v.inConnected = n.input_pin_id != UINT32_MAX && connectedPins.count(n.input_pin_id) > 0;
            v.outConnected = n.output_pin_id != UINT32_MAX && connectedPins.count(n.output_pin_id) > 0;
            v.headerColor = detail::GetNodeHeaderColor(n.type);

            const ASTNode* parent = nullptr;
            if (const auto it = m_nodeIndex.find(n.parent_id); it != m_nodeIndex.end())
                parent = &tree.astnodes[it->second];
            const VulkanParamSpec* param = nullptr;
            if (const auto it = arguments.find(n.id); it != arguments.end()) {
                const auto& call = std::get<FunctionCallNodeData>(tree.astnodes[it->second.call].data);
                const VulkanCommandSpec* spec = findSpec(call.function_name);
                if (spec && it->second.slot < spec->parameters.size())
                    param = &spec->parameters[it->second.slot];
            }
            const VariableDeclNodeData* parentVar = nullptr;
            if (const auto it = initializerOwners.find(n.id); it != initializerOwners.end())
                parentVar = std::get_if<VariableDeclNodeData>(&tree.astnodes[it->second].data);
            const bool parentIsBlock = parent && parent->type == ASTNodeType::Block;
            const std::string lineInfo = "line " + std::to_string(n.line);

            if (const auto* b = std::get_if<BlockNodeData>(&n.data)) {
                (void)b;
                const size_t count = n.children_indices.size();
                v.title = "Block";
                v.subtitle = std::to_string(count) + (count == 1 ? " statement" : " statements") + "  |  " + lineInfo;
                v.inCategory = PinCategory::Exec;
                v.outCategory = PinCategory::Exec;
                if (v.outPin.name.empty()) v.outPin.name = "Then";
            }
            else if (const auto* vd = std::get_if<VariableDeclNodeData>(&n.data)) {
                const PinCategory typeCategory = detail::ClassifyType(vd->type, false, ctx);
                v.title = vd->name.empty() ? "<unnamed>" : vd->name;
                v.subtitle = (vd->type.empty() ? std::string("auto") : vd->type) + "  |  " + lineInfo;
                v.headerColor = detail::ScaleColor(detail::GetPinColor(typeCategory), 0.62f);
                v.inCategory = PinCategory::Exec;
                v.outCategory = typeCategory;
                if (v.outPin.name.empty()) v.outPin.name = "Init";
            }
            else if (const auto* f = std::get_if<FunctionCallNodeData>(&n.data)) {
                const VulkanCommandSpec* spec = findSpec(f->function_name);
                v.title = f->function_name.empty() ? "Function Call" : f->function_name;
                if (spec)
                    v.subtitle = (spec->returntype.empty() || spec->returntype == "void") ? std::string("Vulkan Command") : "Returns " + spec->returntype;
                else
                    v.subtitle = "Function Call";
                v.subtitle += "  |  " + lineInfo;

                if (param)          v.inCategory = detail::ClassifyType(param->type, param->isPtr, ctx);
                else if (parentVar) v.inCategory = detail::ClassifyType(parentVar->type, false, ctx);
                else                v.inCategory = PinCategory::Exec;
                v.outCategory = PinCategory::Array;
                if (v.outPin.name.empty()) v.outPin.name = "Args (" + std::to_string(f->arguments_indices.size()) + ")";
            }
            else if (const auto* e = std::get_if<ExpressionNodeData>(&n.data)) {
                bool literal = false;
                const PinCategory own = detail::ClassifyExpression(*e, ctx, literal);
                v.compact = n.children_indices.empty();
                v.literal = literal;
                v.inByRef = e->is_address_of;

                if (param)              v.inCategory = detail::ClassifyType(param->type, param->isPtr, ctx);
                else if (parentVar)     v.inCategory = detail::ClassifyType(parentVar->type, false, ctx);
                else if (parentIsBlock) v.inCategory = PinCategory::Exec;
                else                    v.inCategory = own;
                v.outCategory = v.inCategory == PinCategory::Exec ? own : v.inCategory;

                if (param) {
                    if (v.inPin.name.empty()) v.inPin.name = param->name;
                    v.paramInfo = std::string(param->isConst ? "const " : "") + param->type + (param->isPtr ? "* " : " ") + param->name;
                }
                const std::string& source = n.source_text.empty() ? e->text : n.source_text;
                v.value = detail::FitText(source, 280.0f);
                v.title = detail::FitText(source, 340.0f);
            }
            else if (const auto* fn = std::get_if<FunctionDefinitionNodeData>(&n.data)) {
                v.title = detail::FitText(fn->function_name, 340.0f);
                v.inCategory = PinCategory::Exec;
                v.outCategory = PinCategory::Array;
            }
            else if (const auto* syntax = std::get_if<SyntaxNodeData>(&n.data)) {
                v.title = detail::FitText(syntax->label.empty() ? n.source_text : syntax->label, 340.0f);
                if (v.title.empty()) v.title = detail::ToString(n.type);
                v.inCategory = PinCategory::Exec;
                v.outCategory = n.children_indices.empty() ? PinCategory::Wildcard : PinCategory::Array;
            }

            const std::string role = detail::RoleLabel(n.role);
            if (!role.empty()) v.inPin.name = role;
            if (param) {
                v.inCategory = detail::ClassifyType(param->type, param->isPtr, ctx);
                v.inByRef = param->isPtr || v.inByRef;
                v.paramInfo = std::string(param->isConst ? "const " : "") + param->type
                    + (param->isPtr ? "* " : " ") + param->name;
                v.inPin.name = (role.empty() ? "" : role + ": ") + param->name;
            }
            else if (parentVar) {
                v.inCategory = detail::ClassifyType(parentVar->type, false, ctx);
            }
            if (n.children_indices.empty()) v.outPin.name.clear();
            else v.outPin.name = "Children (" + std::to_string(n.children_indices.size()) + ")";

            const std::string grammar = n.syntax_kind.empty() ? detail::ToString(n.type) : n.syntax_kind;
            if (v.subtitle.empty()) v.subtitle = grammar + "  |  " + lineInfo;
            else v.subtitle = grammar + "  |  " + v.subtitle;
            v.ownership = "Scope: " + (n.scope.empty() ? std::string("<file / global>") : detail::OneLine(n.scope));
            v.title = detail::FitText(v.title, 340.0f);
            v.subtitle = detail::FitText(v.subtitle, 340.0f);
            v.ownership = detail::FitText(v.ownership, 340.0f);
            v.inPin.name = detail::FitText(v.inPin.name, 160.0f);
            v.outPin.name = detail::FitText(v.outPin.name, 120.0f);

            if (n.input_pin_id != UINT32_MAX) {
                m_pinCategory[n.input_pin_id] = v.inCategory;
                pinToNodeIdx[n.input_pin_id] = i;
            }
            if (n.output_pin_id != UINT32_MAX) {
                m_pinCategory[n.output_pin_id] = v.outCategory;
                pinToNodeIdx[n.output_pin_id] = i;
            }

            bakeNodeMetrics(n, v);
        }

        // Pre-bake link colors and endpoint node indices so draw() has zero hash-map lookups
        m_bakedLinks.clear();
        m_bakedLinks.reserve(ctx.links.size());
        for (const auto& link : ctx.links) {
            PinCategory category = PinCategory::Wildcard;
            if (const auto end = m_pinCategory.find(link.endpinid); end != m_pinCategory.end())
                category = end->second;
            else if (const auto start = m_pinCategory.find(link.startnpinid); start != m_pinCategory.end())
                category = start->second;

            BakedLink bl;
            bl.id = link.id;
            bl.startPin = link.startnpinid;
            bl.endPin = link.endpinid;
            if (const auto it = pinToNodeIdx.find(link.startnpinid); it != pinToNodeIdx.end()) bl.srcNodeIdx = it->second;
            if (const auto it = pinToNodeIdx.find(link.endpinid);    it != pinToNodeIdx.end()) bl.dstNodeIdx = it->second;
            bl.color = ImGui::ColorConvertU32ToFloat4(detail::GetPinColor(category));
            bl.thickness = category == PinCategory::Exec ? 3.0f : 2.0f;
            m_bakedLinks.push_back(bl);
        }

        m_visualLinkCount = ctx.links.size();
        m_visualPinMapCount = ctx.pin_map.size();
        m_visualTreeId = tree.treeid;
        m_cachedFontScale = ImGui::GetIO().FontGlobalScale;
        m_visualsDirty = false;
    }

    inline void nodeEditor::drawNode(const VKA::DATA::ASTNode& n, const NodeVisual& v, ed::NodeId nodeId, ed::NodeId hoveredNode, ed::PinId hoveredPin, float zoom) const {
        namespace bp = detail::bp;

        const float lineH = ImGui::GetTextLineHeight();
        const float iconSz = ImFloor(lineH + 3.0f);
        const float rowH = ImFloor(ImMax(lineH, iconSz) + 6.0f);
        const float padX = v.compact ? 8.0f : 10.0f;
        const float padY = 6.0f;
        const bool hasIn = n.input_pin_id != UINT32_MAX;
        const bool hasOut = n.output_pin_id != UINT32_MAX;

        const char* bannerText = nullptr;
        ImU32 bannerColor = 0, bannerTextColor = 0;
        if (n.status == VKA::DATA::NodeStatus::Warning) {
            bannerText = "WARNING!"; bannerColor = bp::WarningBanner; bannerTextColor = IM_COL32(24, 24, 24, 255);
        }
        else if (n.status == VKA::DATA::NodeStatus::Error) {
            bannerText = "ERROR!"; bannerColor = bp::ErrorBanner; bannerTextColor = IM_COL32(255, 255, 255, 255);
        }

        const float nodeW = v.cachedSize.x, nodeH = v.cachedSize.y;
        const float rounding = v.compact ? 8.0f : 6.0f;

        ed::BeginNode(nodeId);

        const ImVec2 nodeMin = ImGui::GetCursorScreenPos();
        const ImVec2 nodeMax = nodeMin + ImVec2(nodeW, nodeH);
        ImGui::Dummy(ImVec2(nodeW, nodeH));

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool  selected = ed::IsNodeSelected(nodeId);
        const bool  hovered = hoveredNode && hoveredNode == nodeId;
        const float rowTop = nodeMin.y + v.headerH + ImFloor((v.bodyH - rowH) * 0.5f);
        const float rowMidY = rowTop + ImFloor(rowH * 0.5f);

        // ---- LOD TIER 0 (Far zoom < 0.45): fast flat rects + title only, zero gradients/shadows/icons
        if (zoom < 0.45f) {
            dl->AddRectFilled(nodeMin, nodeMax, v.compact ? bp::CompactTop : bp::BodyTop, rounding);
            if (!v.compact) {
                const ImVec2 headerMax(nodeMax.x, nodeMin.y + v.headerH);
                dl->AddRectFilled(nodeMin, headerMax, v.headerColor, rounding, ImDrawFlags_RoundCornersTop);
                dl->AddText(ImVec2(nodeMin.x + padX, nodeMin.y + padY), bp::Title, v.title.c_str());
            }
            else {
                dl->AddText(ImVec2(nodeMin.x + padX, ImFloor(rowMidY - lineH * 0.5f)), bp::Title, v.value.c_str());
            }

            if (bannerText) {
                const ImVec2 bannerMin(nodeMin.x, nodeMax.y - v.bannerH);
                dl->AddRectFilled(bannerMin, nodeMax, bannerColor, rounding, ImDrawFlags_RoundCornersBottom);
            }

            dl->AddRect(nodeMin, nodeMax, bannerText ? bannerColor : bp::NodeBorder, rounding, 0, 1.0f);
            if (selected) {
                dl->AddRect(nodeMin - ImVec2(2.0f, 2.0f), nodeMax + ImVec2(2.0f, 2.0f), bp::Selection, rounding + 2.0f, 0, 2.5f);
            }

            if (hasIn) {
                ImGui::SetCursorScreenPos(ImVec2(nodeMin.x, rowTop));
                ed::BeginPin(ed::PinId(v.inPin.id), ed::PinKind::Input);
                ImGui::Dummy(ImVec2(4.0f, rowH));
                ed::PinPivotRect(ImVec2(nodeMin.x, rowMidY), ImVec2(nodeMin.x, rowMidY));
                ed::EndPin();
            }
            if (hasOut) {
                ImGui::SetCursorScreenPos(ImVec2(nodeMax.x - 4.0f, rowTop));
                ed::BeginPin(ed::PinId(v.outPin.id), ed::PinKind::Output);
                ImGui::Dummy(ImVec2(4.0f, rowH));
                ed::PinPivotRect(ImVec2(nodeMax.x, rowMidY), ImVec2(nodeMax.x, rowMidY));
                ed::EndPin();
            }

            ed::EndNode();
            return;
        }

        // ---- body (shadows only when zoomed close enough to see them)
        if (zoom >= 0.65f) detail::DrawShadow(dl, nodeMin, nodeMax, rounding);

        if (zoom >= 0.60f) {
            detail::FillGradient(dl, nodeMin, nodeMax, rounding, ImDrawFlags_RoundCornersAll,
                v.compact ? bp::CompactTop : bp::BodyTop, v.compact ? bp::CompactBottom : bp::BodyBottom, false);
        }
        else {
            dl->AddRectFilled(nodeMin, nodeMax, v.compact ? bp::CompactTop : bp::BodyTop, rounding);
        }

        // ---- header
        if (!v.compact) {
            const ImVec2 headerMax(nodeMax.x, nodeMin.y + v.headerH);
            if (zoom >= 0.60f) {
                detail::FillGradient(dl, nodeMin, headerMax, rounding, ImDrawFlags_RoundCornersTop,
                    v.headerColor, detail::WithAlpha(detail::ScaleColor(v.headerColor, 0.35f), 210), true);
                detail::FillGradient(dl, nodeMin, ImVec2(nodeMax.x, nodeMin.y + ImFloor(v.headerH * 0.5f)), rounding, ImDrawFlags_RoundCornersTop,
                    IM_COL32(255, 255, 255, 38), IM_COL32(255, 255, 255, 0), false);
            }
            else {
                dl->AddRectFilled(nodeMin, headerMax, v.headerColor, rounding, ImDrawFlags_RoundCornersTop);
            }
            dl->AddLine(ImVec2(nodeMin.x + 1.0f, headerMax.y - 0.5f), ImVec2(nodeMax.x - 1.0f, headerMax.y - 0.5f), IM_COL32(0, 0, 0, 160), 1.0f);

            const float textX = nodeMin.x + padX + iconSz + 6.0f;
            detail::DrawHeaderIcon(dl, ImVec2(nodeMin.x + padX + iconSz * 0.5f, nodeMin.y + padY + lineH * 0.5f), iconSz, n.type, detail::GetPinColor(v.outCategory));
            if (zoom >= 0.70f) detail::AddTextShadowed(dl, ImVec2(textX, nodeMin.y + padY), bp::Title, v.title.c_str());
            else               dl->AddText(ImVec2(textX, nodeMin.y + padY), bp::Title, v.title.c_str());

            if (zoom >= 0.65f) {
                if (!v.subtitle.empty())
                    dl->AddText(ImVec2(textX, nodeMin.y + padY + lineH + 2.0f), bp::Subtitle, v.subtitle.c_str());
                if (!v.ownership.empty())
                    dl->AddText(ImVec2(textX, nodeMin.y + v.headerH - padY - lineH), bp::Subtitle, v.ownership.c_str());
            }
        }
        else if (zoom >= 0.65f && !v.ownership.empty()) {
            dl->AddText(ImVec2(nodeMin.x + padX, nodeMin.y + v.bodyH), bp::Subtitle, v.ownership.c_str());
        }

        // ---- status strip
        if (bannerText) {
            const ImVec2 bannerMin(nodeMin.x, nodeMax.y - v.bannerH);
            const ImVec2 textSize = ImGui::CalcTextSize(bannerText);
            dl->AddRectFilled(bannerMin, nodeMax, bannerColor, rounding, ImDrawFlags_RoundCornersBottom);
            dl->AddText(ImVec2(ImFloor(nodeMin.x + (nodeW - textSize.x) * 0.5f), ImFloor(bannerMin.y + (v.bannerH - textSize.y) * 0.5f)), bannerTextColor, bannerText);
        }

        // ---- outline, hover and selection highlight
        dl->AddRect(nodeMin, nodeMax, bannerText ? detail::WithAlpha(bannerColor, 200) : bp::NodeBorder, rounding, 0, 1.0f);
        if (selected) {
            dl->AddRect(nodeMin - ImVec2(3.0f, 3.0f), nodeMax + ImVec2(3.0f, 3.0f), detail::WithAlpha(bp::Selection, 60), rounding + 3.0f, 0, 4.0f);
            dl->AddRect(nodeMin - ImVec2(1.5f, 1.5f), nodeMax + ImVec2(1.5f, 1.5f), bp::Selection, rounding + 1.5f, 0, 2.0f);
        }
        else if (hovered) {
            dl->AddRect(nodeMin - ImVec2(1.0f, 1.0f), nodeMax + ImVec2(1.0f, 1.0f), bp::Hover, rounding + 1.0f, 0, 1.5f);
        }

        // ---- pins
        auto submitPin = [&](const VKA::DATA::Pin& pin, PinCategory category, bool connected, bool byRef, float x, float width, ImU32 labelColor) {
            const bool  isInput = pin.kind == VKA::DATA::PinKind::Input;
            const float edgeX = isInput ? nodeMin.x : nodeMax.x;

            ImGui::SetCursorScreenPos(ImVec2(x, rowTop));
            ed::BeginPin(ed::PinId(pin.id), detail::ToEditorPinKind(pin.kind));
            ImGui::Dummy(ImVec2(width, rowH));
            ed::PinPivotRect(ImVec2(edgeX, rowMidY), ImVec2(edgeX, rowMidY));
            ed::EndPin();

            const bool   pinHovered = hoveredPin && hoveredPin == ed::PinId(pin.id);
            const ImVec2 iconCenter(isInput ? x + iconSz * 0.5f : x + width - iconSz * 0.5f, rowMidY);
            const ImVec2 glyph = detail::DrawPinIcon(dl, iconCenter, iconSz, category, connected, pinHovered, byRef);

            if (connected) {
                const float thickness = category == PinCategory::Exec ? 3.0f : 2.0f;
                if (isInput) dl->AddLine(ImVec2(edgeX, rowMidY), ImVec2(glyph.x, rowMidY), detail::GetPinColor(category), thickness);
                else         dl->AddLine(ImVec2(glyph.y, rowMidY), ImVec2(edgeX, rowMidY), detail::GetPinColor(category), thickness);
            }

            if (zoom >= 0.65f && !pin.name.empty()) {
                const float textW = width - iconSz - 4.0f;
                const float textX = isInput ? x + iconSz + 4.0f : x + width - iconSz - 4.0f - textW;
                dl->AddText(ImVec2(ImFloor(textX), ImFloor(rowMidY - lineH * 0.5f)), labelColor, pin.name.c_str());
            }
            };

        if (!v.compact) {
            if (hasIn)  submitPin(v.inPin, v.inCategory, v.inConnected, v.inByRef, nodeMin.x + padX, v.inW, bp::PinLabel);
            if (hasOut) submitPin(v.outPin, v.outCategory, v.outConnected, false, nodeMax.x - padX - v.outW, v.outW, bp::PinLabel);
        }
        else {
            float x = nodeMin.x + padX;
            if (hasIn) {
                submitPin(v.inPin, v.inCategory, v.inConnected, v.inByRef, x, v.inW, bp::ParamLabel);
                x += v.inW + 8.0f;
            }

            const float textY = ImFloor(rowMidY - lineH * 0.5f);
            if (v.literal) {
                const ImVec2 boxMin(x, textY - 3.0f), boxMax(x + v.valueW, textY + lineH + 3.0f);
                dl->AddRectFilled(boxMin, boxMax, bp::ValueBoxBg, 3.0f);
                dl->AddRect(boxMin, boxMax, bp::ValueBoxBorder, 3.0f);
                dl->AddText(ImVec2(x + 6.0f, textY), bp::ValueText, v.value.c_str());
            }
            else if (zoom >= 0.70f) {
                detail::AddTextShadowed(dl, ImVec2(x, textY), bp::Title, v.value.c_str());
            }
            else {
                dl->AddText(ImVec2(x, textY), bp::Title, v.value.c_str());
            }

            if (hasOut)
                submitPin(v.outPin, v.outCategory, v.outConnected, false, nodeMax.x - padX - v.outW, v.outW, bp::PinLabel);
        }

        ed::EndNode();
    }

    inline void nodeEditor::drawNodeDetails(const VKA::DATA::ASTNode& n, const NodeVisual& v, const VKA::DATA::GraphContext& ctx) const {
        using namespace VKA::DATA;
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ImColor(detail::MixColor(v.headerColor, IM_COL32_WHITE, 0.35f)), "%s  #%u", detail::ToString(n.type), n.id);
        ImGui::Text("Grammar: %s", n.syntax_kind.empty() ? "<unspecified>" : n.syntax_kind.c_str());
        ImGui::Text("Role: %s", n.role.empty() ? "<root / unnamed field>" : n.role.c_str());
        ImGui::Text("Scope: %s", n.scope.empty() ? "<file / global>" : n.scope.c_str());
        ImGui::Text("File: %s", n.filepath.empty() ? "<unknown>" : n.filepath.c_str());
        ImGui::Text("Range: line %u, column %u to line %u", n.line, n.column, n.end_line);
        ImGui::Text("Bytes: [%u, %u)  |  Children: %zu", n.start_byte, n.end_byte, n.children_indices.size());
        if (n.parent_id == UINT32_MAX) ImGui::TextUnformatted("Parent: <root>");
        else ImGui::Text("Parent: #%u", n.parent_id);
        if (const auto* vd = std::get_if<VariableDeclNodeData>(&n.data)) {
            ImGui::Text("Declaration: %s %s", vd->type.c_str(), vd->name.c_str());
            if (vd->init_expression != UINT32_MAX) ImGui::Text("Initializer: #%u", vd->init_expression);
        }
        else if (const auto* f = std::get_if<FunctionCallNodeData>(&n.data)) {
            ImGui::Text("Call: %s  |  Arguments: %zu", f->function_name.c_str(), f->arguments_indices.size());
            if (const auto spec = ctx.commandspecs.find(f->function_name); spec != ctx.commandspecs.end())
                ImGui::Text("Returns: %s", spec->second.returntype.c_str());
        }
        if (!v.paramInfo.empty()) ImGui::Text("Vulkan parameter: %s", v.paramInfo.c_str());
        if (n.status != NodeStatus::Success) {
            const bool error = n.status == NodeStatus::Error;
            ImGui::TextColored(error ? ImVec4(1.0f, 0.38f, 0.38f, 1.0f) : ImVec4(1.0f, 0.76f, 0.25f, 1.0f),
                "%s: %s", error ? "Error" : "Warning", n.statusMsg.c_str());
        }
        ImGui::PopTextWrapPos();
    }

    inline void nodeEditor::drawNodeTooltip(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx, ed::NodeId hoveredNode) {
        const bool overTooltip = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)
            && ImGui::GetCurrentContext()->HoveredWindow
            && (ImGui::GetCurrentContext()->HoveredWindow->Flags & ImGuiWindowFlags_Tooltip);
        if (!hoveredNode && overTooltip) hoveredNode = m_tooltipNode;
        if (!hoveredNode || hoveredNode != m_tooltipNode) {
            m_tooltipNode = hoveredNode;
            m_tooltipTimer = 0.0f;
            return;
        }
        m_tooltipTimer += ImGui::GetIO().DeltaTime;
        if (m_tooltipTimer < 0.45f || (!overTooltip && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))))
            return;
        const uint64_t packed = static_cast<uint64_t>(hoveredNode.Get());
        if (static_cast<uint32_t>(packed >> 32) != tree.treeid) return;
        const auto found = m_nodeIndex.find(static_cast<uint32_t>(packed));
        if (found == m_nodeIndex.end()) return;
        const auto& n = tree.astnodes[found->second];
        ed::Suspend();
        ImGui::SetNextWindowSize(ImVec2(ImMin(720.0f, ImGui::GetIO().DisplaySize.x * 0.75f),
            ImMin(540.0f, ImGui::GetIO().DisplaySize.y * 0.75f)));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoTitleBar
            | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings
            | ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("##ASTSourceTooltip", nullptr, flags)) {
            drawNodeDetails(n, m_visuals[found->second], ctx);
            ImGui::Separator();
            ImGui::TextDisabled("Exact source (select the node for persistent details)");
            ImGui::BeginChild("TooltipSource", ImVec2(0, ImMax(100.0f, ImGui::GetContentRegionAvail().y)),
                ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::TextUnformatted(n.source_text.data(), n.source_text.data() + n.source_text.size());
            ImGui::EndChild();
        }
        ImGui::End();
        ed::Resume();
    }

    inline void nodeEditor::drawDetailsPanel(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx, const ImVec2& size) {
        ImGui::BeginChild("ASTSelectedNodeDetails", size, ImGuiChildFlags_Borders);
        ImGui::TextUnformatted("Selected node details");
        const uint64_t packed = static_cast<uint64_t>(m_detailsNode.Get());
        const auto found = m_nodeIndex.find(static_cast<uint32_t>(packed));
        if (!m_detailsNode || static_cast<uint32_t>(packed >> 32) != tree.treeid || found == m_nodeIndex.end()) {
            ImGui::TextWrapped("Select any node to read its complete, exact C++ source and enclosing function. No source is removed by the short graph labels.");
            ImGui::EndChild();
            return;
        }
        const auto& n = tree.astnodes[found->second];
        const float metadataH = ImMin(260.0f, ImGui::GetContentRegionAvail().y * 0.45f);
        ImGui::BeginChild("NodeMetadata", ImVec2(0, ImMax(50.0f, metadataH)));
        drawNodeDetails(n, m_visuals[found->second], ctx);
        ImGui::EndChild();
        ImGui::Separator();
        if (ImGui::SmallButton("Copy exact source")) ImGui::SetClipboardText(n.source_text.c_str());
        ImGui::SameLine();
        ImGui::Checkbox("Wrap", &m_wrapSource);
        ImGui::TextDisabled("Exact source: %zu bytes", n.source_text.size());
        ImGui::BeginChild("SelectedSource", ImVec2(0, 0), ImGuiChildFlags_Borders,
            m_wrapSource ? ImGuiWindowFlags_None : ImGuiWindowFlags_HorizontalScrollbar);
        if (m_wrapSource) ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(n.source_text.data(), n.source_text.data() + n.source_text.size());
        if (m_wrapSource) ImGui::PopTextWrapPos();
        ImGui::EndChild();
        ImGui::EndChild();
    }

    inline void nodeEditor::calculateNodeLayout(const VKA::DATA::ASTTree& tree) {
        struct Placement { size_t index; size_t depth; float y; };
        std::vector<Placement> order;
        std::vector<Placement> stack;
        std::vector<bool> visited(tree.astnodes.size(), false);
        std::vector<float> widths;
        float y = 0.0f;
        auto visit = [&](size_t root) {
            stack.push_back({ root, 0, 0.0f });
            while (!stack.empty()) {
                Placement item = stack.back();
                stack.pop_back();
                if (visited[item.index]) continue;
                visited[item.index] = true;
                const auto& n = tree.astnodes[item.index];
                const ImVec2 size = m_visuals[item.index].cachedSize;
                if (widths.size() <= item.depth) widths.resize(item.depth + 1, 0.0f);
                widths[item.depth] = ImMax(widths[item.depth], size.x);
                item.y = y;
                order.push_back(item);
                y += size.y + 28.0f;
                for (auto it = n.children_indices.rbegin(); it != n.children_indices.rend(); ++it) {
                    if (const auto child = m_nodeIndex.find(*it); child != m_nodeIndex.end() && !visited[child->second])
                        stack.push_back({ child->second, item.depth + 1, 0.0f });
                }
            }
            y += 48.0f;
            };
        for (size_t i = 0; i < tree.astnodes.size(); ++i) {
            const auto& n = tree.astnodes[i];
            if (!visited[i] && (n.parent_id == UINT32_MAX || m_nodeIndex.find(n.parent_id) == m_nodeIndex.end())) visit(i);
        }
        for (size_t i = 0; i < tree.astnodes.size(); ++i)
            if (!visited[i]) visit(i);
        std::vector<float> x(widths.size(), 0.0f);
        for (size_t depth = 1; depth < x.size(); ++depth) x[depth] = x[depth - 1] + widths[depth - 1] + 80.0f;
        for (const Placement& item : order) {
            const auto& n = tree.astnodes[item.index];
            const ImVec2 pos(x[item.depth] + 32.0f, item.y + 32.0f);
            m_visuals[item.index].cachedPos = pos;
            ed::SetNodePosition(ed::NodeId(static_cast<uintptr_t>(detail::packNodeId(tree.treeid, n.id))), pos);
        }
    }

    inline void nodeEditor::draw(const VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& ctx, const char* title) {
        const bool treeChanged = m_visualTreeId != tree.treeid;
        ImGui::PushID(title);
        if (ImGui::Button("Arrange hierarchy") || treeChanged) clearLayout();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reset layout and return to the first node");

        if (!m_ctx) {
            ed::Config config;
            config.SettingsFile = nullptr;
            m_ctx = ed::CreateEditor(&config);
            ed::SetCurrentEditor(m_ctx);
            applyBlueprintStyle();
        }
        else ed::SetCurrentEditor(m_ctx);

        const bool scaleChanged = m_cachedFontScale != ImGui::GetIO().FontGlobalScale;
        if (m_visualsDirty || m_visuals.size() != tree.astnodes.size() || m_visualLinkCount != ctx.links.size()
            || m_visualPinMapCount != ctx.pin_map.size() || treeChanged || scaleChanged) {
            rebuildVisuals(tree, ctx);
            m_needsLayout = true;
        }
        ImGui::SameLine();
        const bool fitGraph = ImGui::Button("Fit graph");
        ImGui::SameLine();
        ImGui::Checkbox("Node details", &m_showDetails);
        ImGui::SameLine();
        ImGui::TextDisabled("%zu nodes  |  scope + branch roles  |  select for full source", tree.astnodes.size());

        const ImVec2 available = ImGui::GetContentRegionAvail();
        const bool sideDetails = m_showDetails && available.x >= 850.0f;
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float detailsW = sideDetails ? ImClamp(available.x * 0.36f, 330.0f, 600.0f) : available.x;
        const float detailsH = m_showDetails && !sideDetails ? ImMax(140.0f, available.y * 0.42f) : available.y;
        const ImVec2 graphSize(sideDetails ? ImMax(1.0f, available.x - detailsW - gap) : available.x,
            m_showDetails && !sideDetails ? ImMax(100.0f, available.y - detailsH - ImGui::GetStyle().ItemSpacing.y) : available.y);

        const ImVec2 editorScreenPos = ImGui::GetCursorScreenPos();
        ed::Begin("ASTNodeEditor", graphSize);
        if (m_needsLayout || m_lastNodeCount != tree.astnodes.size()) {
            calculateNodeLayout(tree);
            m_lastNodeCount = tree.astnodes.size();
            m_needsLayout = false;
        }

        const float zoom = ed::GetCurrentZoom();
        const ImVec2 canvasMin = ed::ScreenToCanvas(editorScreenPos) - ImVec2(250.0f, 250.0f);
        const ImVec2 canvasMax = ed::ScreenToCanvas(editorScreenPos + graphSize) + ImVec2(250.0f, 250.0f);

        const ed::NodeId hoveredNode = ed::GetHoveredNode();
        const ed::PinId  hoveredPin = ed::GetHoveredPin();

        m_visibleScratch.assign(tree.astnodes.size(), 0);

        for (size_t i = 0; i < tree.astnodes.size(); ++i) {
            const auto& n = tree.astnodes[i];
            NodeVisual& vis = m_visuals[i];
            const uint64_t packedId = detail::packNodeId(tree.treeid, n.id);
            const ed::NodeId nodeId(static_cast<uintptr_t>(packedId));

            const bool isSelected = ed::IsNodeSelected(nodeId);
            if (isSelected) {
                vis.cachedPos = ed::GetNodePosition(nodeId);
            }

            const ImVec2 nMin = vis.cachedPos;
            const ImVec2 nMax = nMin + vis.cachedSize;
            const bool inView = (nMax.x >= canvasMin.x && nMin.x <= canvasMax.x &&
                nMax.y >= canvasMin.y && nMin.y <= canvasMax.y);

            // NavigateToContent only measures nodes submitted in this frame.
            if (!fitGraph && !inView && !isSelected && hoveredNode != nodeId) {
                continue;
            }

            m_visibleScratch[i] = 1;
            ImGui::PushID(static_cast<int>(packedId));
            drawNode(n, vis, nodeId, hoveredNode, hoveredPin, zoom);
            ImGui::PopID();
        }

        for (const BakedLink& bl : m_bakedLinks) {
            if (bl.srcNodeIdx != SIZE_MAX && bl.dstNodeIdx != SIZE_MAX) {
                if (!m_visibleScratch[bl.srcNodeIdx] && !m_visibleScratch[bl.dstNodeIdx]) {
                    continue;
                }
            }
            ed::Link(ed::LinkId(bl.id), ed::PinId(bl.startPin), ed::PinId(bl.endPin), bl.color, bl.thickness);
        }

        drawNodeTooltip(tree, ctx, hoveredNode);
        if (fitGraph) ed::NavigateToContent();
        ed::End();

        ed::NodeId selected;
        if (ed::GetSelectedNodes(&selected, 1) > 0) m_detailsNode = selected;
        ed::SetCurrentEditor(nullptr);
        if (m_showDetails) {
            if (sideDetails) ImGui::SameLine();
            drawDetailsPanel(tree, ctx, ImVec2(detailsW, detailsH));
        }
        ImGui::PopID();
    }

} // VKA::UI
