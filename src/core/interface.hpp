#pragma once

#include <GLFW/glfw3.h>

namespace VKA::DATA {
	struct GraphContext;
}

namespace VKA::PARSER::SPECCACHE {
	class VKASpecCache;
}

namespace VKA::CORE::INTERFACE {
	void renderUI(VKA::DATA::GraphContext& context);
	void drop_callback(GLFWwindow*, int count, const char** paths);
	void setSpecCache(VKA::PARSER::SPECCACHE::VKASpecCache&& cache);
}
