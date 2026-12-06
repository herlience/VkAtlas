#pragma once

#include "../../common/VkAtlasData.h"
#include <vector>

namespace VKA::PARSER::DEBUGGER {
	class VKADebugger {
	public:
		void debugthecode(std::vector<VKA::DATA::ASTNode> astnodes);
	};
}