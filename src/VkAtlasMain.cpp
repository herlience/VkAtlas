#include "ui/window.h"
#include <imgui.h>

#include "common/VkAtlasData.h"
#include "parser/XMLParsing.h"
#include "core/interface.hpp"
#include "parser/VKACustomParser/VKASpecCache.hpp"

#include <iostream>
#include <utility>

int main() {
	VKA::UI::WINDOW::Window window;
	VKA::DATA::GraphContext context;
	VKA::PARSER::XML::XMLParsing xmlparser;
	VKA::PARSER::SPECCACHE::VKASpecCache speccache;

	xmlparser.initAndParse(context);
	speccache.loadOrBake(context);
	VKA::CORE::INTERFACE::setSpecCache(std::move(speccache));

	while (!window.shoudlclose()) {
		window.beginframe();
		
		VKA::CORE::INTERFACE::renderUI(context);

		window.endframe();
	}

	return 0;
}
