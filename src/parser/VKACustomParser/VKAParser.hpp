#pragma once
#include "../../common/VkAtlasData.h"

namespace VKA::PARSER::CUSTOM {
    class VKAParser {
        std::string m_source;
        std::string m_filepath;
        VKA::DATA::DataFromParser& m_globalData;
        const VKA::DATA::GraphContext* m_context = nullptr;
    public:
        VKAParser(std::string source, std::string filepath, VKA::DATA::DataFromParser& globalData);
        VKAParser(std::string source, std::string filepath, VKA::DATA::DataFromParser& globalData, const VKA::DATA::GraphContext& context);
        void parse(VKA::DATA::ASTTree& tree);
        void parse(VKA::DATA::ASTTree& tree, const VKA::DATA::GraphContext& context);
        void flatasttree(uint32_t nodeid, uint32_t parentoutpin, VKA::DATA::ASTTree& tree, VKA::DATA::GraphContext& ctx);
        void layoutASTTree(uint32_t nodeid, float depth_y, float& current_x, VKA::DATA::ASTTree& tree);
        bool isRootNode(uint32_t nodeid, const VKA::DATA::ASTTree& tree);
        void buildGraphLayout(VKA::DATA::ASTTree& tree, VKA::DATA::GraphContext& ctx);
    };
}
