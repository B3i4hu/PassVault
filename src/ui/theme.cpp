#include "theme.h"

#include <imgui.h>

#include <Windows.h>

#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace passvault::ui::theme {

void apply() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 6.0f;
    s.FrameRounding = 4.0f;
    s.GrabRounding = 4.0f;
    s.WindowBorderSize = 1.0f;
    s.FrameBorderSize = 0.0f;
    s.WindowPadding = {10, 10};
    s.FramePadding = {6, 4};
    s.ItemSpacing = {8, 6};

    ImVec4* c = ImGui::GetStyle().Colors;
    c[ImGuiCol_WindowBg]       = ImVec4(0.10f, 0.10f, 0.12f, 1.00f);
    c[ImGuiCol_ChildBg]        = ImVec4(0.12f, 0.12f, 0.14f, 1.00f);
    c[ImGuiCol_PopupBg]        = ImVec4(0.14f, 0.14f, 0.16f, 1.00f);
    c[ImGuiCol_Border]         = ImVec4(0.22f, 0.22f, 0.26f, 1.00f);
    c[ImGuiCol_Text]          = ImVec4(0.92f, 0.93f, 0.94f, 1.00f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.52f, 0.55f, 1.00f);
    c[ImGuiCol_FrameBg]       = ImVec4(0.18f, 0.18f, 0.22f, 1.00f);
    c[ImGuiCol_FrameBgHovered]= ImVec4(0.24f, 0.26f, 0.32f, 1.00f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.30f, 0.32f, 0.40f, 1.00f);
    c[ImGuiCol_TitleBg]       = ImVec4(0.14f, 0.14f, 0.18f, 1.00f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.18f, 0.20f, 0.26f, 1.00f);
    c[ImGuiCol_Button]        = ImVec4(0.22f, 0.26f, 0.34f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.30f, 0.36f, 0.46f, 1.00f);
    c[ImGuiCol_ButtonActive]  = ImVec4(0.38f, 0.44f, 0.56f, 1.00f);
    c[ImGuiCol_Header]        = ImVec4(0.20f, 0.24f, 0.30f, 1.00f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.28f, 0.34f, 0.44f, 1.00f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.34f, 0.40f, 0.52f, 1.00f);
    c[ImGuiCol_CheckMark]     = ImVec4(0.45f, 0.62f, 0.95f, 1.00f);
    c[ImGuiCol_SliderGrab]    = ImVec4(0.45f, 0.62f, 0.95f, 1.00f);
    c[ImGuiCol_Separator]     = ImVec4(0.22f, 0.22f, 0.26f, 1.00f);
    c[ImGuiCol_Tab]           = ImVec4(0.16f, 0.18f, 0.22f, 1.00f);
    c[ImGuiCol_TabHovered]    = ImVec4(0.30f, 0.36f, 0.46f, 1.00f);
    c[ImGuiCol_TabActive]     = ImVec4(0.24f, 0.28f, 0.36f, 1.00f);
}

bool load_default_font() {
    namespace fs = std::filesystem;
    const char* candidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",      // Microsoft YaHei
        "C:\\Windows\\Fonts\\msyh.ttf",
        "C:\\Windows\\Fonts\\simhei.ttf",    // SimHei
        "C:\\Windows\\Fonts\\simsun.ttc",    // SimSun
        "C:\\Windows\\Fonts\\Deng.ttf",      // DengXian
    };
    for (const char* path : candidates) {
        if (fs::exists(path)) {
            ImGuiIO& io = ImGui::GetIO();
            io.Fonts->AddFontFromFileTTF(path, 18.0f, nullptr,
                io.Fonts->GetGlyphRangesChineseFull());
            return true;
        }
    }
    return false;
}

} // namespace passvault::ui::theme
