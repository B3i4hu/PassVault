// app.cpp — ImGui main loop, state machine, and rendering of all dialogs.
//
// Pipeline: GLFW window + Direct3D 11 backend (works without GPU driver via WARP).

#include "app.h"
#include "theme.h"
#include "entry_editor.h"

#include "../core/vault.h"
#include "../util/string_util.h"
#include "../util/icon_loader.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_dx11.h>
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <d3d11.h>
#include <dxgi.h>

#define NOMINMAX
#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <sstream>

namespace passvault::ui {

namespace {

void glfw_error_cb(int code, const char* msg) {
    std::fprintf(stderr, "GLFW %d: %s\n", code, msg);
}

GLFWwindow* g_window = nullptr;
ID3D11Device*           g_pd3dDevice = nullptr;
ID3D11DeviceContext*    g_pd3dDeviceContext = nullptr;
IDXGISwapChain*         g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

HWND current_hwnd() {
    return g_window ? glfwGetWin32Window(g_window) : nullptr;
}

bool create_d3d11_device_and_swapchain(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    sd.Flags = 0;

    D3D_FEATURE_LEVEL feature_level;
    const D3D_FEATURE_LEVEL feature_levels[] = {
        D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3
    };
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
        feature_levels, ARRAYSIZE(feature_levels),
        D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice,
        &feature_level, &g_pd3dDeviceContext);

    // Fall back to WARP software renderer if hardware is unavailable.
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags & ~D3D11_CREATE_DEVICE_DEBUG,
            feature_levels, ARRAYSIZE(feature_levels),
            D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice,
            &feature_level, &g_pd3dDeviceContext);
    }
    return SUCCEEDED(hr);
}

void create_render_target() {
    ID3D11Texture2D* pBackBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    if (pBackBuffer) {
        g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
        pBackBuffer->Release();
    }
}

void cleanup_render_target() {
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

// Win32 clipboard helpers — we control the clipboard so we can clear it
// automatically 30 seconds after copying a password.
void win32_set_clipboard(const std::string& utf8) {
    HWND hwnd = current_hwnd();
    if (!hwnd) return;
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                   nullptr, 0);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (wlen + 1) * sizeof(wchar_t));
    if (!h) { CloseClipboard(); return; }
    auto* dst = static_cast<wchar_t*>(GlobalLock(h));
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                        dst, wlen);
    dst[wlen] = 0;
    GlobalUnlock(h);
    SetClipboardData(CF_UNICODETEXT, h);
    CloseClipboard();
}

void win32_clear_clipboard() {
    HWND hwnd = current_hwnd();
    if (!hwnd) return;
    if (OpenClipboard(hwnd)) {
        EmptyClipboard();
        CloseClipboard();
    }
}

std::string open_file_dialog(const wchar_t* filter, const wchar_t* title,
                            const wchar_t* initial_dir = nullptr) {
    OPENFILENAMEW ofn{};
    wchar_t buf[MAX_PATH] = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_window ? glfwGetWin32Window(g_window) : nullptr;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = filter;
    ofn.nFilterIndex = 1;
    ofn.lpstrTitle = title;
    ofn.lpstrInitialDir = initial_dir;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    ofn.FlagsEx = 0;
    if (GetOpenFileNameW(&ofn)) {
        int len = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
        std::string s(len, '\0');
        WideCharToMultiByte(CP_UTF8, 0, buf, -1, s.data(), len, nullptr, nullptr);
        if (!s.empty() && s.back() == '\0') s.pop_back();
        return s;
    }
    return {};
}

std::string save_file_dialog(const wchar_t* filter, const wchar_t* title) {
    OPENFILENAMEW ofn{};
    wchar_t buf[MAX_PATH] = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = current_hwnd();
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = filter;
    ofn.nFilterIndex = 1;
    ofn.lpstrTitle = title;
    ofn.lpstrDefExt = L"kpv2";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&ofn)) {
        int len = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
        std::string s(len, '\0');
        WideCharToMultiByte(CP_UTF8, 0, buf, -1, s.data(), len, nullptr, nullptr);
        if (!s.empty() && s.back() == '\0') s.pop_back();
        return s;
    }
    return {};
}

// Format a Unix timestamp as "YYYY-MM-DD HH:MM:SS" local time.
std::string fmt_local(std::int64_t ts) {
    if (ts <= 0) return "-";
    std::time_t t = static_cast<std::time_t>(ts);
    struct tm lt;
    localtime_s(&lt, &t);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &lt);
    return buf;
}

std::string exe_directory() {
    wchar_t buf[MAX_PATH];
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        wchar_t* sep = wcsrchr(buf, L'\\');
        if (sep) *sep = L'\0';
        return passvault::util::wide_to_utf8(buf);
    }
    return {};
}

} // namespace

App::App() {
    // Determine the default vault path: <exe_dir>/kp.kpv2
    wchar_t exe_path[MAX_PATH];
    DWORD len = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        // Strip the exe filename — keep the directory.
        wchar_t* sep = wcsrchr(exe_path, L'\\');
        if (sep) {
            *sep = L'\0';
            vault_path_ = std::wstring(exe_path) + L"\\kp.kpv2";
        }
    }
    if (vault_path_.empty()) {
        vault_path_ = L"kp.kpv2";  // fallback to CWD
    }

    // Check if the default vault exists → Unlock, otherwise → FirstRun.
    FILE* f = _wfopen(vault_path_.c_str(), L"rb");
    if (f) {
        fclose(f);
        state_ = AppState::Unlock;
    } else {
        state_ = AppState::FirstRun;
    }
}
App::~App() {}

int App::run() {
    glfwSetErrorCallback(glfw_error_cb);
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    GLFWwindow* window = glfwCreateWindow(960, 640, "PassVault", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 2;
    }
    g_window = window;

    // Set window icon from the embedded SVG.
    {
        auto img = passvault::util::load_embedded_svg(32, 32);
        if (img.width > 0) {
            GLFWimage gw = { img.width, img.height, img.pixels.data() };
            glfwSetWindowIcon(window, 1, &gw);
        }
    }

    HWND hwnd = glfwGetWin32Window(window);
    if (!create_d3d11_device_and_swapchain(hwnd)) {
        glfwDestroyWindow(window);
        glfwTerminate();
        return 3;
    }
    create_render_target();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    theme::load_default_font();
    theme::apply();

    ImGui_ImplGlfw_InitForOther(window, true);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    last_input_time_ = glfwGetTime();

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        double now = glfwGetTime();

        // Auto-lock
        if (state_ == AppState::Browse && vault_) {
            double idle = now - last_input_time_;
            if (idle > kAutoLockSeconds)
                lock();
        }

        // Clipboard auto-clear
        if (clipboard_clear_at_ > 0.0 && now >= clipboard_clear_at_) {
            win32_clear_clipboard();
            clipboard_content_.clear();
            clipboard_clear_at_ = 0.0;
        }

        // Handle window resize.
        int fb_w, fb_h;
        glfwGetFramebufferSize(window, &fb_w, &fb_h);
        static int prev_w = 0, prev_h = 0;
        if (fb_w > 0 && fb_h > 0 && (fb_w != prev_w || fb_h != prev_h)) {
            prev_w = fb_w; prev_h = fb_h;
            cleanup_render_target();
            g_pSwapChain->ResizeBuffers(0, fb_w, fb_h, DXGI_FORMAT_UNKNOWN, 0);
            create_render_target();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        render_frame();
        process_pending_action();
        handle_shortcuts();

        ImGui::Render();
        const float clear_color[4] = { 0.06f, 0.06f, 0.08f, 1.0f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        g_pSwapChain->Present(1, 0);
    }

    if (vault_) vault_->close();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    cleanup_render_target();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}

void App::lock() {
    if (vault_) {
        vault_->close();
        vault_.reset();
    }
    std::memset(password_buf_, 0, sizeof(password_buf_));
    std::memset(password_buf2_, 0, sizeof(password_buf2_));
    std::memset(search_buf_, 0, sizeof(search_buf_));
    selected_index_ = -1;
    checked_ids_.clear();
    visible_pw_id_.clear();
    state_ = AppState::Unlock;
}

void App::open_vault(const std::wstring& path, const passvault::core::SecureString& pw) {
    try {
        vault_ = std::make_unique<passvault::core::Vault>(
            passvault::core::Vault::open(path, pw));
        vault_path_ = path;
        state_ = AppState::Browse;
        password_wrong_ = false;
        unlock_attempts_ = 0;
        std::memset(password_buf_, 0, sizeof(password_buf_));

    } catch (const passvault::core::vault_error&) {
        ++unlock_attempts_;
        password_wrong_ = true;

        std::memset(password_buf_, 0, sizeof(password_buf_));
    }
}

void App::create_vault(const std::wstring& path, const passvault::core::SecureString& pw) {
    try {
        vault_ = std::make_unique<passvault::core::Vault>(
            passvault::core::Vault::create(path, pw));
        vault_path_ = path;
        state_ = AppState::Browse;
        std::memset(password_buf_, 0, sizeof(password_buf_));
        std::memset(password_buf2_, 0, sizeof(password_buf2_));

    } catch (const passvault::core::vault_error&) {

    }
}

void App::render_frame() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##main", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                 ImGuiWindowFlags_NoBringToFrontOnFocus |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    switch (state_) {
        case AppState::Unlock:    render_unlock(); break;
        case AppState::FirstRun:  render_first_run(); break;
        case AppState::Browse:    render_browse(); break;
        case AppState::EditEntry: render_browse(); render_edit_entry(); break;
        case AppState::ConfirmDelete:
            render_browse();
            render_confirm_delete();
            break;
    }


    ImGui::End();
}

void App::render_unlock() {
    // Helper: custom button that bypasses ImGui's ButtonBehavior quirk with
    // SetCursorPosX-centered layouts. Uses direct mouse-rect hit testing.
    auto btn = [](const char* label, float w) -> bool {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 sz(w, ImGui::GetFrameHeight());
        bool hv = ImGui::IsMouseHoveringRect(p, ImVec2(p.x + sz.x, p.y + sz.y));
        bool cl = hv && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        ImU32 bg = ImGui::GetColorU32(hv ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
        ImGui::GetWindowDrawList()->AddRectFilled(
            p, ImVec2(p.x + sz.x, p.y + sz.y), bg, ImGui::GetStyle().FrameRounding);
        float tw = ImGui::CalcTextSize(label).x;
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(p.x + (sz.x - tw) * 0.5f,
                   p.y + (sz.y - ImGui::GetTextLineHeight()) * 0.5f),
            ImGui::GetColorU32(ImGuiCol_Text), label);
        ImGui::Dummy(sz);
        return cl;
    };

    float fh = ImGui::GetFrameHeight();
    float th = ImGui::GetTextLineHeight();
    float sp = ImGui::GetStyle().ItemSpacing.y;

    // ── vault file info ──
    std::wstring fname = vault_path_;
    const wchar_t* sep = wcsrchr(vault_path_.c_str(), L'\\');
    if (sep) fname = sep + 1;

    // Centered column width for most elements.
    const float col_w = 320.0f;
    float cx = (ImGui::GetWindowWidth() - col_w) * 0.5f;

    // Calculate total content height for vertical centering.
    // Layout: file-row + sep + pwd + spacing + err + spacing + unlock
    float err_h = password_wrong_ ? (th + sp) : 0.0f;
    float content_h = fh + sp + fh + sp + fh + sp + err_h + sp + fh;
    float y0 = (ImGui::GetWindowHeight() - content_h) * 0.5f;
    if (y0 < 10.0f) y0 = 10.0f;
    ImGui::Dummy(ImVec2(0.0f, y0));

    // ── File row: filename + [Browse...] [New Vault] ──
    ImGui::SetCursorPosX(cx);
    std::string file_display = passvault::util::wide_to_utf8(fname);
    ImGui::TextDisabled("%s", file_display.c_str());

    ImGui::SameLine(cx + col_w - 190.0f);
    if (btn("Browse...", 90.0f))
        pending_action_ = PendingAction::OpenVault;

    ImGui::SameLine(cx + col_w - 92.0f);
    if (btn("New", 88.0f)) {
        std::wstring dir = vault_path_;
        const wchar_t* ls = wcsrchr(dir.c_str(), L'\\');
        if (ls) dir = dir.substr(0, ls - dir.c_str() + 1);
        vault_path_ = dir + L"NewVault.kpv2";
        std::memset(password_buf_,  0, sizeof(password_buf_));
        std::memset(password_buf2_, 0, sizeof(password_buf2_));
        password_wrong_ = false;
        unlock_attempts_ = 0;
        previous_state_ = state_;
        state_ = AppState::FirstRun;
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // ── Password ──
    ImGui::SetCursorPosX(cx);
    ImGui::TextDisabled("Master password");
    ImGui::SetCursorPosX(cx);
    ImGui::SetNextItemWidth(col_w);
    if (password_buf_[0] == '\0')
        ImGui::SetKeyboardFocusHere();
    if (ImGui::InputText("##password", password_buf_, sizeof(password_buf_),
        ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue))
        open_vault(vault_path_, passvault::core::SecureString(password_buf_));

    // ── Error message ──
    if (password_wrong_) {
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize("wrong password").x) * 0.5f);
        ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "wrong password");
    }

    ImGui::Spacing();

    // ── Unlock button ──
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 200.0f) * 0.5f);
    if (btn("Unlock", 200.0f))
        open_vault(vault_path_, passvault::core::SecureString(password_buf_));
}

void App::render_first_run() {
    ImGui::Dummy(ImVec2(0, 40));
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 300) * 0.5f);
    ImGui::Text("Create New Vault");
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 320) * 0.5f);
    ImGui::TextDisabled("Vault: %s", passvault::util::wide_to_utf8(vault_path_).c_str());
    ImGui::SameLine();
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 sz(70, ImGui::GetFrameHeight());
        bool hv = ImGui::IsMouseHoveringRect(p, ImVec2(p.x + sz.x, p.y + sz.y));
        if (hv && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            std::string path = save_file_dialog(
                L"PassVault Vault (*.kpv2)\0*.kpv2\0All Files (*.*)\0*.*\0",
                L"Create New Vault");
            if (!path.empty())
                vault_path_ = passvault::util::utf8_to_wide(path);
        }
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y),
            ImGui::GetColorU32(hv ? ImGuiCol_ButtonHovered : ImGuiCol_Button),
            ImGui::GetStyle().FrameRounding);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(p.x + (sz.x - ImGui::CalcTextSize("Browse").x) * 0.5f,
                   p.y + (sz.y - ImGui::GetTextLineHeight()) * 0.5f),
            ImGui::GetColorU32(ImGuiCol_Text), "Browse");
        ImGui::Dummy(sz);
    }

    ImGui::Dummy(ImVec2(0, 10));
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 320) * 0.5f);
    ImGui::TextDisabled("Master password");
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 320) * 0.5f);
    ImGui::SetNextItemWidth(320);
    if (password_buf_[0] == '\0')
        ImGui::SetKeyboardFocusHere();
    ImGui::InputText("##pw1", password_buf_, sizeof(password_buf_),
        ImGuiInputTextFlags_Password);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 320) * 0.5f);
    ImGui::TextDisabled("Confirm password");
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 320) * 0.5f);
    ImGui::SetNextItemWidth(320);
    ImGui::InputText("##pw2", password_buf2_, sizeof(password_buf2_),
        ImGuiInputTextFlags_Password);

    int score = password_gen::strength_score(password_buf_);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 320) * 0.5f);
    ImGui::Text("Strength: %d / 4", score);

    ImGui::Dummy(ImVec2(0, 10));
    bool pw_match = std::strcmp(password_buf_, password_buf2_) == 0
                    && password_buf_[0] != 0
                    && !vault_path_.empty();

    auto fbtn = [](const char* label, float w, bool disabled) -> bool {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 sz(w, ImGui::GetFrameHeight());
        bool hv = !disabled && ImGui::IsMouseHoveringRect(p, ImVec2(p.x + sz.x, p.y + sz.y));
        bool cl = hv && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        ImU32 col = disabled ? ImGui::GetColorU32(ImGuiCol_TextDisabled)
                   : ImGui::GetColorU32(hv ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
        ImGui::GetWindowDrawList()->AddRectFilled(
            p, ImVec2(p.x + sz.x, p.y + sz.y), col, ImGui::GetStyle().FrameRounding);
        float tw = ImGui::CalcTextSize(label).x;
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(p.x + (sz.x - tw) * 0.5f,
                   p.y + (sz.y - ImGui::GetTextLineHeight()) * 0.5f),
            disabled ? ImGui::GetColorU32(ImGuiCol_TextDisabled)
                     : ImGui::GetColorU32(ImGuiCol_Text),
            label);
        ImGui::Dummy(sz);
        return cl;
    };

    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 320) * 0.5f);
    if (fbtn("Create", 150.0f, !pw_match))
        create_vault(vault_path_, passvault::core::SecureString(password_buf_));

    ImGui::SameLine(0, 20);
    if (fbtn("Cancel", 150.0f, false)) {
        if (previous_state_ == AppState::Browse) {
            state_ = AppState::Browse;
        } else {
            lock();
        }
        std::memset(password_buf2_, 0, sizeof(password_buf2_));
    }
    if (password_buf_[0] && password_buf2_[0]
        && std::strcmp(password_buf_, password_buf2_) != 0) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "passwords don't match");
    }
}

void App::render_toolbar() {
    // ── Entry group ──
    if (ImGui::Button("+ New")) {
        edit_payload_ = {};
        edit_payload_.is_new = true;
        edit_name_[0] = edit_user_[0] = edit_url_[0] = edit_notes_[0] = edit_pw_[0] = '\0';
        state_ = AppState::EditEntry;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Ctrl+N");
    ImGui::SameLine();
    if (ImGui::Button("Lock"))
        pending_action_ = PendingAction::Lock;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Ctrl+L");
    ImGui::SameLine();
    if (ImGui::Button("Open..."))
        pending_action_ = PendingAction::OpenVault;

    ImGui::SameLine();
    ImGui::PushID("toolbar_new_vault");
    if (ImGui::Button("New Vault"))
        pending_action_ = PendingAction::NewVault;
    ImGui::PopID();

    ImGui::SameLine(); ImGui::Text("|"); ImGui::SameLine();

    // ── Batch selection group ──
    if (ImGui::Button("Sel All")) {
        auto& entries = vault_->entries();
        for (const auto& e : entries) checked_ids_.insert(e.id);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) checked_ids_.clear();
    ImGui::SameLine();
    int sc = static_cast<int>(checked_ids_.size());
    if (sc == 0) ImGui::BeginDisabled();
    if (ImGui::Button(("Delete (" + std::to_string(sc) + ")").c_str())) {
        state_ = AppState::ConfirmDelete;
    }
    if (sc == 0) ImGui::EndDisabled();

    ImGui::SameLine(); ImGui::Text("|"); ImGui::SameLine();

    // ── Status ──
    ImGui::TextDisabled("Entries: %d", static_cast<int>(vault_->entries().size()));
}

void App::render_browse() {
    render_toolbar();
    // Toolbar buttons (Lock, Open..., New Vault) may have changed state and
    // reset vault_ — bail out if we're no longer in Browse.
    if (state_ != AppState::Browse) return;
    ImGui::Separator();

    // Search bar — full width, at the top.
    if (focus_search_next_frame_) {
        ImGui::SetKeyboardFocusHere();
        focus_search_next_frame_ = false;
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", "Search by name, username or URL...",
        search_buf_, sizeof(search_buf_));

    std::string q = search_buf_;
    auto& entries = vault_->entries();
    int new_sel = selected_index_;

    bool row_hovered = false;

    // Build a list of matching indices.
    std::vector<int> matches;
    matches.reserve(entries.size());
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const auto& e = entries[i];
        if (!q.empty() &&
            e.name.find(q) == std::string::npos &&
            e.username.find(q) == std::string::npos &&
            e.url.find(q) == std::string::npos) continue;
        matches.push_back(i);
    }

    // Table fills remaining height in its own scrollable region.
    ImGui::BeginChild("table_scroll", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoMove);
    if (ImGui::BeginTable("entries", 8,
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
        ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_ScrollY))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##sel", ImGuiTableColumnFlags_WidthFixed, 30.0f);
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Username");
        ImGui::TableSetupColumn("URL");
        ImGui::TableSetupColumn("Password");
        ImGui::TableSetupColumn("Notes");
        ImGui::TableSetupColumn("Created");
        ImGui::TableSetupColumn("Modified");
        ImGui::TableHeadersRow();

        // Helper: copy cell text if mouse is over it and Ctrl+C is pressed.
        auto try_copy = [&](const std::string& text) {
            if (text.empty() || !ImGui::GetIO().KeyCtrl || !ImGui::IsKeyPressed(ImGuiKey_C)) return;
            ImVec2 rmin = ImGui::GetItemRectMin();
            ImVec2 rmax = ImGui::GetItemRectMax();
            ImVec2 mouse = ImGui::GetMousePos();
            if (mouse.x >= rmin.x && mouse.x < rmax.x && mouse.y >= rmin.y && mouse.y < rmax.y && (rmax.x - rmin.x) > 0.f) {
                win32_set_clipboard(text);
                clipboard_content_ = text;
                clipboard_clear_at_ = ImGui::GetTime() + 30.0;

            }
        };

        for (int idx : matches) {
            const auto& e = entries[idx];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();

            // Checkbox for batch selection.
            bool checked = checked_ids_.count(e.id) > 0;
            ImGui::PushID(e.id.c_str());
            if (ImGui::Checkbox("##ck", &checked)) {
                if (checked) checked_ids_.insert(e.id);
                else         checked_ids_.erase(e.id);
            }
            ImGui::PopID();

            ImGui::TableNextColumn();
            bool sel = (selected_index_ == idx);
            if (ImGui::Selectable(e.name.c_str(), sel,
                ImGuiSelectableFlags_SpanAllColumns))
            {
                new_sel = idx;
            }
            if (ImGui::IsItemHovered()) row_hovered = true;

            // Double-click on row → Edit Entry (unless password column handled it).
            bool edit_on_dblclick = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

            // Ctrl+C on Name column (estimate column bounds from row rect).
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C)) {
                ImVec2 sel_min = ImGui::GetItemRectMin();
                ImVec2 sel_max = ImGui::GetItemRectMax();
                float data_col_w = (sel_max.x - sel_min.x - 30.0f) / 7.0f;
                ImVec2 mouse = ImGui::GetMousePos();
                if (mouse.x >= sel_min.x + 30.0f && mouse.x < sel_min.x + 30.0f + data_col_w
                    && mouse.y >= sel_min.y && mouse.y < sel_max.y) {
                    win32_set_clipboard(e.name);
                    clipboard_content_ = e.name;
                    clipboard_clear_at_ = ImGui::GetTime() + 30.0;
    
                }
            }

            // Right-click context menu.
            if (ImGui::BeginPopupContextItem()) {
                selected_index_ = idx;
                new_sel = idx;
                if (ImGui::MenuItem("Edit Entry")) {
                    edit_payload_.is_new = false;
                    edit_payload_.entry = entries[idx];
                    std::snprintf(edit_name_, sizeof(edit_name_), "%s", entries[idx].name.c_str());
                    std::snprintf(edit_user_, sizeof(edit_user_), "%s", entries[idx].username.c_str());
                    std::snprintf(edit_url_, sizeof(edit_url_), "%s", entries[idx].url.c_str());
                    std::snprintf(edit_notes_, sizeof(edit_notes_), "%s", entries[idx].notes.c_str());
                    std::snprintf(edit_pw_, sizeof(edit_pw_), "%s", entries[idx].password.str().c_str());
                    state_ = AppState::EditEntry;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Copy Password")) {
                    win32_set_clipboard(entries[idx].password.str());
                    clipboard_content_ = entries[idx].password.str();
                    clipboard_clear_at_ = ImGui::GetTime() + 30.0;

                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::MenuItem("Copy Username")) {
                    win32_set_clipboard(entries[idx].username);
                    clipboard_content_ = entries[idx].username;
                    clipboard_clear_at_ = ImGui::GetTime() + 30.0;

                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::MenuItem("Copy URL")) {
                    win32_set_clipboard(entries[idx].url);
                    clipboard_content_ = entries[idx].url;
                    clipboard_clear_at_ = ImGui::GetTime() + 30.0;

                    ImGui::CloseCurrentPopup();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Delete Entry")) {
                    delete_index_ = idx;
                    state_ = AppState::ConfirmDelete;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("New Entry")) {
                    edit_payload_ = {};
                    edit_payload_.is_new = true;
                    edit_name_[0] = edit_user_[0] = edit_url_[0] = edit_notes_[0] = edit_pw_[0] = '\0';
                    state_ = AppState::EditEntry;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            ImGui::TableNextColumn();
            ImGui::TextUnformatted(e.username.c_str());
            try_copy(e.username);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(e.url.c_str());
            try_copy(e.url);
            ImGui::TableNextColumn();
            {
                bool pw_shown = (visible_pw_id_ == e.id);
                if (e.password.size() > 0) {
                    const char* pw_label = pw_shown ? e.password.str().c_str() : "********";
                    ImVec2 text_sz = ImGui::CalcTextSize(pw_label);
                    ImGui::TextUnformatted(pw_label);
                    // Ctrl+C copies plaintext regardless of visibility.
                    try_copy(e.password.str());
                    // Overlay invisible button to detect double-click.
                    ImGui::SameLine(0, 0);
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() - text_sz.x);
                    ImGui::PushID(idx);
                    ImGui::InvisibleButton("##click", text_sz);
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        visible_pw_id_ = pw_shown ? "" : e.id;
                        edit_on_dblclick = false;
                    }
                    ImGui::PopID();
                } else {
                    ImGui::TextUnformatted("");
                }
            }
            if (edit_on_dblclick) {
                edit_payload_.is_new = false;
                edit_payload_.entry = entries[idx];
                std::snprintf(edit_name_, sizeof(edit_name_), "%s", entries[idx].name.c_str());
                std::snprintf(edit_user_, sizeof(edit_user_), "%s", entries[idx].username.c_str());
                std::snprintf(edit_url_, sizeof(edit_url_), "%s", entries[idx].url.c_str());
                std::snprintf(edit_notes_, sizeof(edit_notes_), "%s", entries[idx].notes.c_str());
                std::snprintf(edit_pw_, sizeof(edit_pw_), "%s", entries[idx].password.str().c_str());
                selected_index_ = idx;
                state_ = AppState::EditEntry;
            }
            ImGui::TableNextColumn();
            {
                std::string_view notes_v(e.notes);
                size_t len = (std::min)(notes_v.length(), size_t(60));
                size_t nl = notes_v.find('\n');
                if (nl != std::string_view::npos && nl < len) len = nl;
                std::string notes_display(notes_v.substr(0, len));
                if (notes_v.length() > len) notes_display += "...";
                ImGui::TextUnformatted(notes_display.c_str());
                try_copy(e.notes);
            }
            ImGui::TableNextColumn();
            std::string created_str = fmt_local(e.created);
            ImGui::TextUnformatted(created_str.c_str());
            try_copy(created_str);
            ImGui::TableNextColumn();
            std::string modified_str = fmt_local(e.modified);
            ImGui::TextUnformatted(modified_str.c_str());
            try_copy(modified_str);
        }
        ImGui::EndTable();
    }

    // Empty-area right-click → New Entry (only when no row is hovered).
    if (!row_hovered && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        ImGui::OpenPopup("##empty_ctx");
    }
    if (ImGui::BeginPopup("##empty_ctx")) {
        if (ImGui::MenuItem("New Entry")) {
            edit_payload_ = {};
            edit_payload_.is_new = true;
            edit_name_[0] = edit_user_[0] = edit_url_[0] = edit_notes_[0] = edit_pw_[0] = '\0';
            state_ = AppState::EditEntry;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::EndChild();

    if (new_sel != selected_index_) {
        selected_index_ = new_sel;
    }
}

void App::render_edit_entry() {
    ImGui::OpenPopup("Edit Entry");
    ImGui::SetNextWindowSize(ImVec2(620, 460), ImGuiCond_FirstUseEver);
    if (ImGui::BeginPopupModal("Edit Entry", nullptr,
        ImGuiWindowFlags_NoResize)) {
        auto& e = edit_payload_.entry;

        constexpr float label_w = 60.0f;
        float line_w = ImGui::GetContentRegionAvail().x;
        float input_w = line_w - label_w - 8.0f;

        ImGui::Text("Name"); ImGui::SameLine(label_w);
        ImGui::SetNextItemWidth(input_w);
        ImGui::InputText("##name", edit_name_, sizeof(edit_name_));

        ImGui::Text("User"); ImGui::SameLine(label_w);
        ImGui::SetNextItemWidth(input_w);
        ImGui::InputText("##user", edit_user_, sizeof(edit_user_));

        ImGui::Text("URL");  ImGui::SameLine(label_w);
        ImGui::SetNextItemWidth(input_w);
        ImGui::InputText("##url", edit_url_, sizeof(edit_url_));

        // Password: use a narrower input so Hide/Show + Generate fit on the same line.
        ImGui::Text("Pass"); ImGui::SameLine(label_w);
        ImGui::SetNextItemWidth(180);
        ImGui::InputText("##pw", edit_pw_, sizeof(edit_pw_),
            show_new_password_ ? 0 : ImGuiInputTextFlags_Password);
        ImGui::SameLine();
        if (ImGui::Button(show_new_password_ ? "Hide" : "Show"))
            show_new_password_ = !show_new_password_;
        ImGui::SameLine();
        if (ImGui::Button("Generate")) {
            std::string g = password_gen::generate(20, true, true, true, true);
            std::snprintf(edit_pw_, sizeof(edit_pw_), "%s", g.c_str());
        }

        ImGui::Text("Notes"); ImGui::SameLine(label_w);
        ImGui::SetNextItemWidth(input_w);
        ImGui::InputTextMultiline("##notes", edit_notes_, sizeof(edit_notes_),
            ImVec2(-1, 100));

        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(120, 0))) {
            e.name = edit_name_;
            e.username = edit_user_;
            e.url = edit_url_;
            e.notes = edit_notes_;
            e.password = passvault::core::SecureString(edit_pw_);
            if (edit_payload_.is_new) {
                vault_->add(e);
            } else {
                vault_->update(e);
            }
            try {
                vault_->save();


            } catch (const passvault::core::vault_error&) {

            }
            state_ = AppState::Browse;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) {
            state_ = AppState::Browse;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else {
        // popup didn't open — fall back
        state_ = AppState::Browse;
    }
}

void App::render_confirm_delete() {
    bool batch = !checked_ids_.empty();
    ImGui::OpenPopup("Delete Entry?");
    if (ImGui::BeginPopupModal("Delete Entry?", nullptr, ImGuiWindowFlags_NoResize)) {
        if (batch) {
            ImGui::Text("Delete %zu selected entries?", checked_ids_.size());
            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f),
                "This cannot be undone.");
        } else if (delete_index_ >= 0
            && delete_index_ < static_cast<int>(vault_->entries().size())) {
            const auto& e = vault_->entries()[delete_index_];
            ImGui::Text("Delete entry \"%s\"?", e.name.c_str());
        } else {
            ImGui::Text("Delete entry?");
        }
        if (ImGui::Button("Delete", ImVec2(120, 0))) {
            if (batch) {
                for (const auto& id : checked_ids_) vault_->remove(id);
                checked_ids_.clear();
                selected_index_ = -1;

            } else if (delete_index_ >= 0
                && delete_index_ < static_cast<int>(vault_->entries().size())) {
                const auto& e = vault_->entries()[delete_index_];
                vault_->remove(e.id);
                selected_index_ = -1;

            }
            visible_pw_id_.clear();
            state_ = AppState::Browse;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) {
            state_ = AppState::Browse;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void App::process_pending_action() {
    if (pending_action_ == PendingAction::None) return;

    const bool from_browse = (state_ == AppState::Browse);

    if (pending_action_ == PendingAction::OpenVault) {
        std::wstring vault_dir = vault_path_;
        const wchar_t* s = wcsrchr(vault_dir.c_str(), L'\\');
        if (s) vault_dir = vault_dir.substr(0, s - vault_dir.c_str());
        std::string p = open_file_dialog(
            L"PassVault Vault (*.kpv2)\0*.kpv2\0All Files (*.*)\0*.*\0",
            L"Open PassVault Vault", vault_dir.c_str());
        if (!p.empty()) {
            if (from_browse) lock();
            vault_path_ = passvault::util::utf8_to_wide(p);
            password_wrong_ = false;
            unlock_attempts_ = 0;
            std::memset(password_buf_, 0, sizeof(password_buf_));
            state_ = AppState::Unlock;
        }
    } else if (pending_action_ == PendingAction::NewVault) {
        std::wstring dir = vault_path_;
        const wchar_t* ls = wcsrchr(dir.c_str(), L'\\');
        if (ls) dir = dir.substr(0, ls - dir.c_str() + 1);
        vault_path_ = dir + L"NewVault.kpv2";
        std::memset(password_buf_, 0, sizeof(password_buf_));
        std::memset(password_buf2_, 0, sizeof(password_buf2_));
        previous_state_ = state_;
        state_ = AppState::FirstRun;
    } else if (pending_action_ == PendingAction::Lock) {
        lock();
    }
    pending_action_ = PendingAction::None;
}

void App::handle_shortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    // Any mouse movement or button click counts as activity for auto-lock.
    static ImVec2 last_mouse = {};
    bool activity = false;
    if (io.MousePos.x != last_mouse.x || io.MousePos.y != last_mouse.y) {
        activity = true;
        last_mouse = io.MousePos;
    }
    for (int b = 0; b < 5; ++b) {
        if (ImGui::IsMouseClicked(b)) { activity = true; break; }
    }
    // Any keyboard input going to ImGui this frame counts as activity.
    if (io.WantCaptureKeyboard) activity = true;
    if (activity) last_input_time_ = ImGui::GetTime();

    if (state_ != AppState::Browse) return;
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N)) {
        edit_payload_ = {};
        edit_payload_.is_new = true;
        edit_name_[0] = edit_user_[0] = edit_url_[0] = edit_notes_[0] = edit_pw_[0] = '\0';
        state_ = AppState::EditEntry;
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_L)) {
        lock();
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O)) {
        std::wstring vault_dir = vault_path_;
        const wchar_t* s2 = wcsrchr(vault_dir.c_str(), L'\\');
        if (s2) vault_dir = vault_dir.substr(0, s2 - vault_dir.c_str());
        std::string p = open_file_dialog(
            L"PassVault Vault (*.kpv2)\0*.kpv2\0All Files (*.*)\0*.*\0",
            L"Open PassVault Vault", vault_dir.c_str());
        if (!p.empty()) {
            lock();
            vault_path_ = passvault::util::utf8_to_wide(p);
            state_ = AppState::Unlock;
        }
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A)) {
        auto& entries = vault_->entries();
        for (const auto& e : entries) checked_ids_.insert(e.id);
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D)) {
        if (!checked_ids_.empty())
            state_ = AppState::ConfirmDelete;
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) {
        focus_search_next_frame_ = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        std::memset(search_buf_, 0, sizeof(search_buf_));
    }
}

} // namespace passvault::ui
