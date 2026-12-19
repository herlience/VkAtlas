#include "interface.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "../common/vkainfo.h"
#include "../parser/VKACustomParser/VKADebugger.hpp"
#include "../parser/VKACustomParser/VKAParser.hpp"
#include "../ui/nodeEditor.h"

namespace VKA::CORE::INTERFACE {
    namespace fs = std::filesystem;
    using VKA::DATA::ASTTree;
    using VKA::DATA::DataFromParser;
    using VKA::DATA::GraphContext;
    using VKA::PARSER::CUSTOM::VKAParser;

    static VKA::UI::nodeEditor s_astEditor;
    static ASTTree s_currentTree;
    static VKA::PARSER::RESOURCE::VKAResourceManager s_resourceManager;
    static VKA::PARSER::SPECCACHE::VKASpecCache s_specCache;
    static VKA::PARSER::DEBUGGER::VKADebugger s_debugger;

    static fs::path s_primaryFile;
    static std::vector<fs::path> s_contextFiles;
    static std::vector<std::string> s_parserDiagnostics;
    static size_t s_contextNodeCount = 0;
    static std::string s_fileError;
    static bool s_showNodeEditor = false;

    static std::string displayPath(const fs::path& path) {
        const auto utf8 = path.u8string();
        return { reinterpret_cast<const char*>(utf8.data()), utf8.size() };
    }

    static bool sameFile(const fs::path& first, const fs::path& second) {
        if (first == second) return true;
        if (first.empty() || second.empty()) return false;
        std::error_code error;
        return fs::equivalent(first, second, error);
    }

    static bool reportFileError(std::string message) {
        s_fileError = std::move(message);
        VKA_ERROR(ErrorType::VKA_FILE_ERROR, s_fileError);
        return false;
    }

    static bool selectFile(fs::path path, bool primary) {
        std::error_code error;
        if (!fs::is_regular_file(path, error)) {
            return reportFileError("Cannot open source file: " + displayPath(path) +
                (error ? " (" + error.message() + ")" : " (not a regular file)"));
        }

        if (sameFile(s_primaryFile, path)) return false;

        if (primary) {
            std::erase_if(s_contextFiles, [&path](const fs::path& file) { return sameFile(file, path); });
            s_primaryFile = std::move(path);
            return true;
        }

        if (std::any_of(s_contextFiles.begin(), s_contextFiles.end(),
            [&path](const fs::path& file) { return sameFile(file, path); })) {
            return false;
        }
        s_contextFiles.push_back(std::move(path));
        return true;
    }

    static void openFileDialog(bool primary) {
        std::vector<wchar_t> buffer(32768);
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = GetActiveWindow();
        dialog.lpstrFile = buffer.data();
        dialog.nMaxFile = static_cast<DWORD>(buffer.size());
        dialog.lpstrFilter = L"C and C++ sources\0*.c;*.cc;*.cpp;*.cxx;*.h;*.hh;*.hpp;*.hxx;*.inl\0All files\0*.*\0";
        dialog.lpstrTitle = primary ? L"Choose the primary file" : L"Add context files";
        dialog.nFilterIndex = 1;
        dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!primary) dialog.Flags |= OFN_ALLOWMULTISELECT;

        if (!GetOpenFileNameW(&dialog)) {
            if (const DWORD code = CommDlgExtendedError()) {
                reportFileError("The file picker could not open the selection. Win32 code " + std::to_string(code));
            }
            return;
        }

        s_fileError.clear();
        const std::wstring_view first(buffer.data());
        const wchar_t* next = buffer.data() + first.size() + 1;
        if (primary || *next == L'\0') {
            selectFile(fs::path(first), primary);
            return;
        }

        const fs::path directory(first);
        while (*next != L'\0') {
            const std::wstring_view name(next);
            selectFile(directory / name, false);
            next += name.size() + 1;
        }
    }

    static bool parseSource(const fs::path& path, ASTTree& tree, DataFromParser& data, const GraphContext& context) {
        errno = 0;
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) {
            if (errno) { VKA_SYS_ERROR(); }
            return reportFileError("Cannot open source file: " + displayPath(path));
        }
        const auto size = file.tellg();
        if (size < 0) {
            return reportFileError("Cannot determine source file size: " + displayPath(path));
        }

        std::string source(static_cast<size_t>(size), '\0');
        file.seekg(0);
        if (!file.read(source.data(), static_cast<std::streamsize>(size))) {
            return reportFileError("Cannot read source file: " + displayPath(path));
        }

        VKAParser parser{ std::move(source), displayPath(path), data, context };
        parser.parse(tree);
        return true;
    }

    static void convertSelection(GraphContext& context) {
        s_fileError.clear();
        ASTTree primaryTree;
        primaryTree.treeid = s_currentTree.treeid + 1;
        DataFromParser data;
        if (!parseSource(s_primaryFile, primaryTree, data, context)) return;

        ASTTree contextTree;
        for (const auto& path : s_contextFiles) {
            if (!parseSource(path, contextTree, data, context)) return;
        }

        s_resourceManager.collect(primaryTree, context, s_specCache, &contextTree);
        s_debugger.validate(primaryTree, s_resourceManager, s_specCache);

        VKAParser graphBuilder{ "", "", data };
        graphBuilder.buildGraphLayout(primaryTree, context);
        s_currentTree = std::move(primaryTree);
        s_contextNodeCount = contextTree.astnodes.size();
        s_parserDiagnostics = std::move(data.parserlogs);
        s_astEditor.clearLayout();
        s_showNodeEditor = true;
    }

    static void drawFileSelection(GraphContext& context) {
        int feature = s_debugger.rayQuery.has_value() ? (*s_debugger.rayQuery ? 1 : 2) : 0;
        ImGui::SetNextItemWidth(145);
        if (ImGui::Combo("Device feature / rayQuery", &feature, "Unknown\0Enabled\0Disabled\0")) {
            if (feature == 0) s_debugger.rayQuery.reset();
            else s_debugger.rayQuery = feature == 1;
        }
        if (s_specCache.vuids.empty()) ImGui::TextDisabled("SDK VUIDs unavailable. Using local checks.");
        ImGui::Separator();
        ImGui::TextUnformatted("Primary file");
        ImGui::TextDisabled("This file becomes the node graph.");
        if (ImGui::Button(s_primaryFile.empty() ? "Choose primary file" : "Change primary file")) {
            openFileDialog(true);
        }
        if (!s_primaryFile.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Remove primary")) {
                s_primaryFile.clear();
                s_fileError.clear();
            }
        }
        if (!s_primaryFile.empty()) ImGui::TextWrapped("%s", displayPath(s_primaryFile).c_str());

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Text("Context files (%zu)", s_contextFiles.size());
        ImGui::TextDisabled("Resolve simple no-argument wrappers outside the graph.");
        if (ImGui::Button("Add context files")) openFileDialog(false);

        if (ImGui::BeginChild("ContextFiles", ImVec2(0, -72), ImGuiChildFlags_Borders)) {
            if (s_contextFiles.empty()) {
                ImGui::TextDisabled("Drop files here. The first file becomes primary if none is selected.");
            }
            for (size_t i = 0; i < s_contextFiles.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                const bool promote = ImGui::SmallButton("Make primary");
                ImGui::SameLine();
                const bool remove = ImGui::SmallButton("Remove");
                ImGui::SameLine();
                ImGui::TextWrapped("%s", displayPath(s_contextFiles[i]).c_str());
                ImGui::PopID();

                if (promote) {
                    std::swap(s_primaryFile, s_contextFiles[i]);
                    s_fileError.clear();
                }
                if (remove || s_contextFiles[i].empty()) {
                    s_contextFiles.erase(s_contextFiles.begin() + i);
                    s_fileError.clear();
                    break;
                }
            }
        }
        ImGui::EndChild();

        if (!s_fileError.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f), "%s", s_fileError.c_str());
        }
        ImGui::BeginDisabled(s_primaryFile.empty());
        if (ImGui::Button("Convert", ImVec2(-1, 36))) convertSelection(context);
        ImGui::EndDisabled();
    }

    static void drawDebuggerDiagnostics() {
        if (s_debugger.issues.empty() || !ImGui::CollapsingHeader("Debugger diagnostics")) return;
        if (ImGui::BeginChild("DebuggerIssues", ImVec2(0, 180), ImGuiChildFlags_Borders)) {
            for (const auto& issue : s_debugger.issues) {
                const bool error = issue.severity == VKA::DATA::NodeStatus::Error;
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(error ? ImVec4(1.0f, 0.38f, 0.38f, 1.0f) : ImVec4(1.0f, 0.76f, 0.25f, 1.0f),
                    "%s  #%u  %s", error ? "Error" : "Warning", issue.nodeId, issue.message.c_str());
                ImGui::Text("Found     %s", issue.found.c_str());
                ImGui::Text("Expected  %s", issue.expected.c_str());
                ImGui::Text("Source    %s", issue.source.c_str());
                if (issue.vuidIndex < s_specCache.vuids.size()) {
                    const auto& entry = s_specCache.vuids[issue.vuidIndex];
                    ImGui::Text("Spec      %s", entry.vuid.c_str());
                    ImGui::TextUnformatted(entry.text.c_str());
                    ImGui::TextDisabled("%s", entry.page.c_str());
                }
                else ImGui::TextDisabled("Local     %s", issue.ruleId.c_str());
                ImGui::PopTextWrapPos();
                ImGui::Separator();
            }
        }
        ImGui::EndChild();
    }

    static void drawGraph(const GraphContext& context) {
        if (ImGui::Button("Back to Files", ImVec2(150, 30))) {
            s_showNodeEditor = false;
            return;
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(displayPath(s_primaryFile.filename()).c_str());
        ImGui::Separator();
        ImGui::TextDisabled("%zu graph nodes | %zu context files (%zu parsed nodes) | %zu parser diagnostics | %zu debugger issues",
            s_currentTree.astnodes.size(), s_contextFiles.size(), s_contextNodeCount, s_parserDiagnostics.size(), s_debugger.issues.size());
        drawDebuggerDiagnostics();
        if (!s_parserDiagnostics.empty() && ImGui::CollapsingHeader("Parser diagnostics")) {
            ImGui::BeginChild("Diagnostics", ImVec2(0, 100), ImGuiChildFlags_Borders);
            for (const auto& diagnostic : s_parserDiagnostics) ImGui::TextWrapped("%s", diagnostic.c_str());
            ImGui::EndChild();
        }
        s_astEditor.draw(s_currentTree, context);
    }

    void setSpecCache(VKA::PARSER::SPECCACHE::VKASpecCache&& cache) {
        s_specCache = std::move(cache);
    }

    void renderUI(GraphContext& context) {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;

        if (ImGui::Begin("VkAtlas Converter", nullptr, flags)) {
            if (s_showNodeEditor) drawGraph(context);
            else drawFileSelection(context);
        }
        ImGui::End();
    }

    void drop_callback(GLFWwindow*, int count, const char** paths) {
        s_fileError.clear();
        for (int i = 0; i < count; ++i) {
            const std::string_view utf8(paths[i]);
            if (selectFile(fs::path(std::u8string(utf8.begin(), utf8.end())), s_primaryFile.empty())) {
                s_showNodeEditor = false;
            }
        }
    }
}
