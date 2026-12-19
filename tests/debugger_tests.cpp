#include "../src/parser/XMLParsing.h"
#include "../src/parser/VKACustomParser/VKAParser.hpp"
#include "../src/parser/VKACustomParser/VKADebugger.hpp"

#include <filesystem>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace VKA::DATA;
using VKA::PARSER::SPECCACHE::VKASpecCache;

int main(int argc, char** argv) {
    GraphContext ctx;
    VKA::PARSER::XML::XMLParsing xml;
    VKASpecCache cache;
    VKA::PARSER::RESOURCE::VKAResourceManager resources;
    VKA::PARSER::DEBUGGER::VKADebugger debugger;
    ASTTree tree;
    ASTTree contextTree;

    auto check = [](bool success, const char* test) {
        if (!success) throw std::runtime_error(test);
        std::cout << "PASS " << test << '\n';
    };
    auto analyze = [&](std::string source, const std::string& file = "test.cpp") {
        tree = {};
        DataFromParser data;
        VKA::PARSER::CUSTOM::VKAParser parser(std::move(source), file, data, ctx);
        parser.parse(tree);
        resources.collect(tree, ctx, cache, &contextTree);
        debugger.validate(tree, resources, cache);
        for (const auto& issue : debugger.issues) {
            std::cout << issue.source << "  " << issue.message << "  " << issue.found << "  "
                << (issue.vuidIndex < cache.vuids.size() ? cache.vuids[issue.vuidIndex].vuid : issue.ruleId) << '\n';
        }
    };
    auto only = [&](const char* id) {
        if (debugger.issues.size() != 1) return false;
        const auto& issue = debugger.issues.front();
        const auto* node = resources.findNode(tree, issue.nodeId);
        return issue.vuidIndex < cache.vuids.size() && cache.vuids[issue.vuidIndex].vuid == id &&
            node && node->statusMsg.find(id) != std::string::npos && !issue.expected.empty();
    };

    try {
        check(xml.initAndParse(ctx), "SDK XML");
        cache.bake(ctx);
        std::cout << cache.vuids.size() << " cached VUIDs\n";
        check(!cache.vuids.empty(), "validusage.json");
        const auto fp = VKASpecCache::computeSDKFingerprint();
        const auto path = (std::filesystem::temp_directory_path() /
            ("vka-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".bin")).string();
        check(cache.saveToBinary(path.c_str(), fp), "save");
        const auto count = cache.vuids.size();
        cache = {};
        check(!cache.loadFromBinary(path.c_str(), fp + 1), "reject stale fingerprint");
        check(cache.loadFromBinary(path.c_str(), fp) && cache.vuids.size() == count, "binary round trip");
        std::filesystem::resize_file(path, 128);
        check(!cache.loadFromBinary(path.c_str(), fp) && cache.vuids.size() == count, "reject truncated cache");
        std::filesystem::remove(path);

        const std::string twoCalls = R"(void test() {
    VkFenceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    if (vkCreateFence(device, &info, nullptr, &fence) != VK_SUCCESS) { return; }
    info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    VkResult result = vkCreateFence(device, &info, nullptr, &fence);
})";
        analyze(twoCalls);
        check(only("VUID-VkFenceCreateInfo-sType-sType") &&
            resources.findNode(tree, debugger.issues[0].nodeId)->line == 3 &&
            resources.findNode(tree, debugger.issues[0].callNodeId)->line == 4, "sType at first call only");
        const auto& spec = cache.vuids[debugger.issues[0].vuidIndex];
        check(spec.text.find("<") == std::string::npos && spec.text.find("VK_STRUCTURE_TYPE_FENCE_CREATE_INFO") != std::string::npos
            && resources.findNode(tree, debugger.issues[0].nodeId)->statusMsg.find(spec.text) != std::string::npos
            && !spec.page.empty(), "SDK text and page");
        debugger.validate(tree, resources, cache);
        check(only("VUID-VkFenceCreateInfo-sType-sType"), "repeat validation");
        analyze(R"(void test() {
    VkFenceCreateInfo a{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFenceCreateInfo b{.sType = fillType(), .flags = VK_FENCE_CREATE_SIGNALED_BIT | unknown};
    vkCreateFence(d, &a, nullptr, &f);
    vkCreateFence(d, &b, nullptr, &f);
    a.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
})");
        check(debugger.issues.empty(), "positional init, unknown values and unused writes");
        analyze("void t(){ VkApplicationInfo app{}; VkInstanceCreateInfo c{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; c.pApplicationInfo = &app; vkCreateInstance(&c, nullptr, &i); }");
        check(debugger.issues.empty(), "valid zero sType and optional null pointer");
        analyze("void t(){ vkCreateFence(d, nullptr, nullptr, &f); }");
        check(only("VUID-vkCreateFence-pCreateInfo-parameter"), "command parameter");
        analyze("void t(){ VkFenceCreateInfo a{.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags=0x80u}; vkCreateFence(d, &a, nullptr, &f); }");
        check(only("VUID-VkFenceCreateInfo-flags-parameter"), "invalid flag bit");
        analyze("void t(){ VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; dep.imageMemoryBarrierCount=1; vkCmdPipelineBarrier2(cmd, &dep); }");
        check(only("VUID-VkDependencyInfo-pImageMemoryBarriers-parameter"), "count and null array");
        analyze("void t(){ VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; dep.imageMemoryBarrierCount=dynamic(); vkCmdPipelineBarrier2(cmd, &dep); }");
        check(debugger.issues.empty(), "unknown count");
        const std::string barrier = R"(void t(){
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcAccessMask = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    b.srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &dep);
})";
        analyze(barrier);
        check(debugger.issues.empty(), "rayQuery unknown");
        debugger.rayQuery = false;
        analyze(barrier);
        check(only("VUID-VkImageMemoryBarrier2-srcAccessMask-06256"), "rayQuery disabled");
        debugger.rayQuery = true;
        analyze(barrier);
        check(debugger.issues.empty(), "rayQuery enabled with shader stage");
        auto bad = barrier;
        bad.replace(bad.find("FRAGMENT_SHADER"), 15, "HOST");
        analyze(bad);
        check(only("VUID-VkImageMemoryBarrier2-srcAccessMask-03927"), "rayQuery enabled without shader stage");
        const std::string read = "ACCELERATION_STRUCTURE_READ_BIT_KHR";
        bad.replace(bad.find(read), read.size(), "COLOR_ATTACHMENT_WRITE_BIT");
        analyze(bad);
        check(only("VUID-VkImageMemoryBarrier2-srcAccessMask-03911"), "color write stage");
        auto dest = bad;
        for (auto offset = dest.find("src"); offset != std::string::npos; offset = dest.find("src"))
            dest.replace(offset, 3, "dst");
        analyze(dest);
        check(only("VUID-VkImageMemoryBarrier2-dstAccessMask-03911"), "destination stage");
        bad.replace(bad.find("HOST_BIT"), 8, "HOST_BIT | VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT");
        analyze(bad);
        check(debugger.issues.empty(), "aggregate stage and bitwise OR");
        analyze("void t(){ VkImageMemoryBarrier b{}; if (a) { b.srcAccessMask=0; } else { b.srcAccessMask=1; } vkCmdPipelineBarrier(cmd,x,y,0,0,nullptr,0,nullptr,1,&b); }");
        check(only("VUID-VkImageMemoryBarrier-sType-sType"), "legacy barrier after if/else");
        analyze("void t(){ VkFenceCreateInfo c{}; VkFenceCreateInfo* ptr=&c; ptr->sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; vkCreateFence(d,ptr,nullptr,&f); }");
        check(debugger.issues.empty(), "pointer alias to struct");
        analyze("void t(){ VkFenceCreateInfo c{}; if (x) { c.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; } vkCreateFence(d,&c,nullptr,&f); }");
        check(debugger.issues.empty(), "unknown conditional write");
        analyze("void t(){ VkFenceCreateInfo c{}; c.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; VkFence f; vkCreateFence(d,&c,nullptr,&f); return f; }");
        check(debugger.issues.empty(), "returned handle");
        analyze("void t(){ VkFence f; vkDestroyFence(d, f, nullptr); vkDestroyFence(d, f, nullptr); }");
        check(debugger.issues.size() == 1 && debugger.issues.front().ruleId == "VKATLAS-REPEATED-DESTROY", "local repeated destroy warning");
        analyze("void t(){ VkFence f; vkCreateFence(d,&c,nullptr,&f); vkDestroyFence(d,f,nullptr); vkCreateFence(d,&c,nullptr,&f); vkDestroyFence(d,f,nullptr); }");
        check(debugger.issues.empty(), "recreate resets handle lifetime");
        analyze("void t(){ VkFence f = VK_NULL_HANDLE; vkCreateFence(d,&c,nullptr,&f); vkDestroyFence(d,f,nullptr); }");
        check(debugger.issues.empty(), "creation replaces initial null handle");
        analyze("void t(){ VkCommandPool pool; VkCommandBuffer cmd; vkAllocateCommandBuffers(d,&info,&cmd); vkFreeCommandBuffers(d,pool,1,&cmd); }");
        check(debugger.issues.empty(), "free command buffer through pointer");
        analyze("void t(){ vkUnknownCommand(); }");
        check(debugger.issues.empty() && tree.astnodes.back().status == NodeStatus::Warning, "parser warning preserved");

        auto context = [&](const std::string& source) {
            DataFromParser data;
            VKA::PARSER::CUSTOM::VKAParser parser(source, "builders.cpp", data, ctx);
            parser.parse(contextTree);
        };
        const std::string mainFile = "void t(){ auto info = makeFenceInfo(); vkCreateFence(d,&info,nullptr,&f); }";
        context("VkFenceCreateInfo makeFenceInfo(){ return {}; }");
        analyze(mainFile);
        check(only("VUID-VkFenceCreateInfo-sType-sType") && debugger.issues[0].source.starts_with("builders.cpp:1 -> test.cpp:1"),
            "context return and primary call");
        analyze("void t(){ auto info = makeFenceInfo(); info.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; vkCreateFence(d,&info,nullptr,&f); }");
        check(debugger.issues.empty(), "overwrite wrapper result");
        context("VkFenceCreateInfo makeFenceInfo(){ return {}; }");
        analyze(mainFile);
        check(debugger.issues.empty(), "ambiguous wrapper");
        contextTree = {};
        context("namespace factory { VkFenceCreateInfo make(){ VkFenceCreateInfo a{}; a.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO; return a; } }");
        analyze("void t(){ auto a = factory::make(); vkCreateFence(d,&a,nullptr,&f); }");
        check(only("VUID-VkFenceCreateInfo-sType-sType"), "qualified wrapper with returned local");
        contextTree = {};
        context("VkFenceCreateInfo makeFenceInfo(){ return { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = 0x80 }; }");
        analyze(mainFile);
        check(only("VUID-VkFenceCreateInfo-flags-parameter"), "wrapper designated init");
        contextTree = {};
        analyze(mainFile);
        check(debugger.issues.empty(), "missing wrapper");
        analyze("void t(){ VkFence f; vkCreateFence(d,&c,nullptr,&f); result.fence = f; return result; }");
        check(debugger.issues.empty(), "handle returned in aggregate");
        analyze("void t(){ VkFence f; vkCreateFence(d,&c,nullptr,&f); }");
        check(debugger.issues.size() == 1 && debugger.issues[0].ruleId == "VKATLAS-HANDLE-LIFETIME", "unreleased local handle");
        analyze("void t(){ VkImageCreateInfo info{}; vkCreateImage(d, &info, nullptr, &i); }");
        check(debugger.issues.size() >= 2 && debugger.issues[0].nodeId == debugger.issues[1].nodeId &&
            resources.findNode(tree, debugger.issues[0].nodeId)->statusMsg.find("requiredbitmask") != std::string::npos,
            "multiple issues on one node");
        debugger.rayQuery.reset();

        if (argc > 1) {
            for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
                if (entry.path().extension() != ".cpp") continue;
                std::ifstream file(entry.path(), std::ios::binary);
                analyze(std::string(std::istreambuf_iterator<char>(file), {}), entry.path().string());
                std::cout << entry.path().filename().string() << " nodes " << tree.astnodes.size()
                    << " issues " << debugger.issues.size() << '\n';
            }
        }

        {
            std::ofstream fixture(path);
            fixture << R"({"version info":{"schema version":2},"validation":{"VkFenceCreateInfo":{"core":[)"
                << R"({"vuid":"VUID-VkFenceCreateInfo-sType-unique","text":"other rule"},)"
                << R"({"vuid":"VUID-VkFenceCreateInfo-flags-parameter","text":"<code>flags</code> &amp; \u0041","page":"test"})"
                << R"(]}}})";
        }
        cache.bake(ctx, path);
        check(cache.vuids.size() == 1 && cache.vuids.front().text == "flags & A", "HTML and escaped Unicode");
        analyze(twoCalls);
        check(debugger.issues.size() == 1 && debugger.issues[0].vuidIndex == UINT32_MAX,
            "same prefix cannot replace a missing VUID");
        {
            std::ofstream fixture(path);
            fixture << R"({"version info":{"schema version":2},"validation":{)";
        }
        cache.bake(ctx, path);
        check(cache.vuids.empty(), "malformed JSON");
        std::filesystem::remove(path);
        cache.bake(ctx, path);
        analyze(twoCalls);
        check(debugger.issues.size() == 1 && debugger.issues[0].ruleId == "VKATLAS-STYPE" &&
            debugger.issues[0].vuidIndex == UINT32_MAX && cache.vuids.empty(), "missing JSON -> local rule");
    }
    catch (const std::exception& e) {
        std::cerr << "FAILED " << e.what() << '\n';
        return 1;
    }
    return 0;
}
