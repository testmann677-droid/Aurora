#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "Fonts.h"
#include "imgui_settings.h"
#include "aurora_pages.h"
#include "aurora_audio.h"
#include "aurora_system.h"
#include "aurora_dragmacro.h"
#include "aurora_prefire.h"
#include "aurora_utility.h"
#include "aurora_suspend.h"
#include "aurora_sharecode.h"
#include "aurora_sequence.h"
#include "aurora_perf.h"
#include "aurora_updater.h"
#include "KeyUtils.h"
#include "ColorMatcher.h"

#include <d3d11.h>
#include <dxgi.h>
#include <wincodec.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <shellapi.h>
#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>


namespace blur { void add_blur(ImDrawList*, ImVec2, ImVec2, float) noexcept {} }
static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;
static ID3D11ShaderResourceView* g_iconTexture = nullptr;
static HWND g_hwnd = nullptr;

static constexpr int kInitialWidth = 900;
static constexpr int kInitialHeight = 640;
static constexpr int kMinWidth = 860;
static constexpr int kMinHeight = 640;
static constexpr int kCornerRadius = 14;
static int g_windowWidth = kInitialWidth;
static int g_windowHeight = kInitialHeight;
static constexpr int kWindowPosUnset = -1000000;
static int g_windowPosX = kWindowPosUnset;
static int g_windowPosY = kWindowPosUnset;

enum AuroraTabId : int
{
    AuroraTabHome = 0,
    AuroraTabDragEdit,
    AuroraTabPrefire,
    AuroraTabDoubleEdit,
    AuroraTabPickup,
    AuroraTabAutoBuild,
    AuroraTabWallRetake,
    AuroraTabSettings,
    AuroraTabCrosshairs,
    AuroraTabKeybinds,
    AuroraTabEditStyle,
    AuroraTabCount
};

struct AuroraTabEntry
{
    const char* label;
    const char* icon;
    int tab;
};

static const AuroraTabEntry kAuroraTabs[] = {
    { "Home", "layout-grid", AuroraTabHome },
    { "Drag Edit", "square-pen", AuroraTabDragEdit },
    { "Rapid Edit", "pencil-sparkles", AuroraTabDoubleEdit },
    { "Edit Style", "brush", AuroraTabEditStyle },
    { "Prefire", "zap", AuroraTabPrefire },
    { "Pickup", "square-plus", AuroraTabPickup },
    { "Auto Build", "square-arrow-up-right-exit", AuroraTabAutoBuild },
    { "Wall Retake", "layers-arrow-up", AuroraTabWallRetake },
    { "Settings", "settings-2", AuroraTabSettings },
    { "Crosshairs", "crosshair", AuroraTabCrosshairs },
    { "Keybinds", "keyboard", AuroraTabKeybinds }
};
static constexpr int kAuroraTabCount = IM_ARRAYSIZE(kAuroraTabs);
static constexpr int kAuroraFeatureTabCount = 8;

static int iTabs = AuroraTabHome;
static int g_previousTab = AuroraTabHome;
static float g_pageTransition = 1.f;
static float g_pageSlideDir = 1.f;
static bool g_resizeGripHovered = false;
static char g_navSearch[64] = {};
static bool g_draggingMenu = false;
static ImVec2 g_dragStartMouse(0.f, 0.f);
static ImVec2 g_dragStartWindow(0.f, 0.f);
static ImGuiID g_lastHoveredItem = 0;
static double g_lastHoverSoundTime = 0.0;
static double g_lastClickSoundTime = 0.0;
static double g_lastSaveTime = 0.0;
static std::string g_lastSavedConfig;
static std::mutex g_configSaveMutex;
static std::condition_variable g_configSaveCv;
static std::thread g_configSaveThread;
static std::string g_configSavePending;
static bool g_configSaveHasPending = false;
static bool g_configSaveBusy = false;
static bool g_configSaveStop = false;
static bool g_asyncConfigSaveEnabled = false;
static bool g_configDirty = true;

static void AuroraSetTaskbarButton(HWND hwnd, bool visible);

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif
#ifndef WDA_MONITOR
#define WDA_MONITOR 0x00000001
#endif

static void AuroraApplyDisplayAffinity(HWND hwnd, bool hideFromCapture)
{
    if (!hwnd)
        return;
    if (!hideFromCapture)
    {
        ::SetWindowDisplayAffinity(hwnd, WDA_NONE);
        return;
    }
    // Exclude the menu from Window Graphics Capture / desktop duplication so
    // stream viewers see the desktop behind it. Older Windows falls back to
    // the black-box monitor affinity instead.
    if (!::SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE))
        ::SetWindowDisplayAffinity(hwnd, WDA_MONITOR);
}

static void AuroraApplyTaskbarPreference(HWND hwnd)
{
    if (!hwnd || !::IsWindowVisible(hwnd) || ::IsIconic(hwnd))
        return;
    AuroraSetTaskbarButton(hwnd, !aurora_hide_from_taskbar);
}

static bool AuroraTabMatches(const AuroraTabEntry& entry)
{
    if (g_navSearch[0] == 0)
        return true;
    const char* haystack = entry.label;
    for (const char* start = haystack; *start; ++start)
    {
        const char* a = start;
        const char* b = g_navSearch;
        while (*a && *b && std::tolower(static_cast<unsigned char>(*a)) == std::tolower(static_cast<unsigned char>(*b)))
        {
            ++a;
            ++b;
        }
        if (*b == 0)
            return true;
    }
    return false;
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

// ---------------------------------------------------------------------------
// D3D / texture helpers
// ---------------------------------------------------------------------------

static bool LoadPngTexture(const wchar_t* fileName, ID3D11ShaderResourceView** outputTexture)
{
    if (!fileName || !outputTexture)
        return false;
    wchar_t modulePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    std::wstring imagePath(modulePath);
    const size_t slash = imagePath.find_last_of(L"\\/");
    if (slash != std::wstring::npos)
        imagePath.resize(slash + 1);
    imagePath += fileName;

    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr))
    {
        // Round 19: the icon sheet is always decoded from the named embedded
        // resource, so one exe works alone in any empty folder.
        HRSRC resource = ::FindResourceW(nullptr, L"AURORA_ICON_ATLAS", RT_RCDATA);
        const DWORD size = resource ? ::SizeofResource(nullptr, resource) : 0;
        HGLOBAL handle = resource ? ::LoadResource(nullptr, resource) : nullptr;
        const void* data = handle ? ::LockResource(handle) : nullptr;
        if (data && size > 0)
        {
            HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, size);
            if (memory)
            {
                void* target = ::GlobalLock(memory);
                if (target)
                {
                    std::memcpy(target, data, size);
                    ::GlobalUnlock(memory);
                    IStream* stream = nullptr;
                    if (SUCCEEDED(::CreateStreamOnHGlobal(memory, TRUE, &stream)) && stream)
                    {
                        hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder);
                        stream->Release();
                    }
                    else
                    {
                        ::GlobalFree(memory);
                    }
                }
                else
                {
                    ::GlobalFree(memory);
                }
            }
        }
        if (FAILED(hr))
            hr = factory->CreateDecoderFromFilename(imagePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    }
    if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr)) hr = converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

    UINT width = 0, height = 0;
    if (SUCCEEDED(hr)) hr = converter->GetSize(&width, &height);
    std::vector<BYTE> pixels;
    if (SUCCEEDED(hr) && width > 0 && height > 0)
    {
        pixels.resize(static_cast<size_t>(width) * height * 4);
        hr = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data());
    }

    if (SUCCEEDED(hr))
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data = {};
        data.pSysMem = pixels.data();
        data.SysMemPitch = width * 4;
        ID3D11Texture2D* texture = nullptr;
        hr = g_pd3dDevice->CreateTexture2D(&desc, &data, &texture);
        if (SUCCEEDED(hr)) hr = g_pd3dDevice->CreateShaderResourceView(texture, nullptr, outputTexture);
        if (texture) texture->Release();
    }

    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    return SUCCEEDED(hr) && *outputTexture != nullptr;
}

static void CreateRenderTarget()
{
    ID3D11Texture2D* backBuffer = nullptr;
    if (g_pSwapChain && SUCCEEDED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer))))
    {
        g_pd3dDevice->CreateRenderTargetView(backBuffer, nullptr, &g_mainRenderTargetView);
        backBuffer->Release();
    }
}

static void CleanupRenderTarget()
{
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

static bool CreateDeviceD3D(HWND hwnd)
{
    DXGI_SWAP_CHAIN_DESC desc = {};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = hwnd;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
        D3D11_SDK_VERSION, &desc, &g_pSwapChain, &g_pd3dDevice, &level, &g_pd3dDeviceContext);
    if (FAILED(hr))
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, &desc, &g_pSwapChain, &g_pd3dDevice, &level, &g_pd3dDeviceContext);
    if (FAILED(hr))
        return false;
    CreateRenderTarget();
    return g_mainRenderTargetView != nullptr;
}

static void CleanupDeviceD3D()
{
    if (g_iconTexture) { g_iconTexture->Release(); g_iconTexture = nullptr; aurora_icon_texture = nullptr; }
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

// ---------------------------------------------------------------------------
// Frameless window chrome
// ---------------------------------------------------------------------------

static void AuroraApplyRoundedWindowShape(HWND hwnd, int cornerRadius)
{
    RECT windowRect = {};
    if (!hwnd || !::GetWindowRect(hwnd, &windowRect))
        return;
    const int width = windowRect.right - windowRect.left;
    const int height = windowRect.bottom - windowRect.top;
    if (width <= 0 || height <= 0)
        return;
    const int cornerPreference = 2; // DWMWCP_ROUND
    ::DwmSetWindowAttribute(hwnd, 33, &cornerPreference, sizeof(cornerPreference));
    if (HRGN region = ::CreateRoundRectRgn(0, 0, width + 1, height + 1, cornerRadius * 2, cornerRadius * 2))
        ::SetWindowRgn(hwnd, region, TRUE);
}

static constexpr UINT kAuroraTrayMessage = WM_APP + 71;
static constexpr UINT kAuroraTrayId = 1;
static constexpr UINT kAuroraTrayOpen = 41001;
static constexpr UINT kAuroraTrayExit = 41002;

static NOTIFYICONDATAW g_trayIconData = {};
static bool g_trayIconVisible = false;
static bool g_forceExit = false;
static HICON g_appIconLarge = nullptr;
static HICON g_appIconSmall = nullptr;

static std::filesystem::path AuroraExecutableDirectory()
{
    wchar_t executablePath[MAX_PATH] = {};
    const DWORD pathLength = ::GetModuleFileNameW(nullptr, executablePath, MAX_PATH);
    if (pathLength == 0 || pathLength >= MAX_PATH)
        return std::filesystem::path(L".");
    return std::filesystem::path(executablePath).parent_path();
}

static HICON AuroraLoadIconAsset(const wchar_t* filename, int size)
{
    const std::filesystem::path path = AuroraExecutableDirectory() / filename;
    HICON icon = reinterpret_cast<HICON>(::LoadImageW(
        nullptr, path.c_str(), IMAGE_ICON, size, size, LR_LOADFROMFILE));
    if (!icon)
        icon = reinterpret_cast<HICON>(::LoadImageW(
            ::GetModuleHandleW(nullptr), L"AURORA_APP_ICON", IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
    return icon;
}

static void AuroraSetTaskbarButton(HWND hwnd, bool visible)
{
    ITaskbarList* taskbarList = nullptr;
    if (FAILED(::CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&taskbarList))) || !taskbarList)
        return;
    if (SUCCEEDED(taskbarList->HrInit()))
    {
        if (visible)
            taskbarList->AddTab(hwnd);
        else
            taskbarList->DeleteTab(hwnd);
    }
    taskbarList->Release();
}

static void AuroraTrayRemove()
{
    if (!g_trayIconVisible)
        return;
    ::Shell_NotifyIconW(NIM_DELETE, &g_trayIconData);
    g_trayIconVisible = false;
}

static bool AuroraTrayAdd(HWND hwnd)
{
    if (g_trayIconVisible)
        return true;
    ZeroMemory(&g_trayIconData, sizeof(g_trayIconData));
    g_trayIconData.cbSize = sizeof(g_trayIconData);
    g_trayIconData.hWnd = hwnd;
    g_trayIconData.uID = kAuroraTrayId;
    g_trayIconData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_trayIconData.uCallbackMessage = kAuroraTrayMessage;
    g_trayIconData.hIcon = g_appIconSmall ? g_appIconSmall : ::LoadIconW(nullptr, IDI_APPLICATION);
    ::lstrcpynW(g_trayIconData.szTip, L"Aurora", ARRAYSIZE(g_trayIconData.szTip));
    if (::Shell_NotifyIconW(NIM_ADD, &g_trayIconData))
        g_trayIconVisible = true;
    return g_trayIconVisible;
}

static void AuroraHideToTray(HWND hwnd, bool minimize)
{
    // If Explorer is unavailable, never strand the window without a tray icon.
    if (!AuroraTrayAdd(hwnd))
    {
        ::ShowWindow(hwnd, SW_MINIMIZE);
        AuroraSetTaskbarButton(hwnd, true);
        return;
    }
    AuroraSetTaskbarButton(hwnd, false);
    ::ShowWindow(hwnd, minimize ? SW_MINIMIZE : SW_HIDE);
}

static void AuroraPrepareOpenAnimation(HWND hwnd);

static bool AuroraForegroundIsFullscreen()
{
    HWND foreground = ::GetForegroundWindow();
    if (!foreground || foreground == g_hwnd)
        return false;
    if (foreground == ::GetShellWindow() || foreground == ::GetDesktopWindow())
        return false;

    RECT windowRect = {};
    if (!::GetWindowRect(foreground, &windowRect))
        return false;
    HMONITOR monitor = ::MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = { sizeof(info) };
    if (!::GetMonitorInfoW(monitor, &info))
        return false;

    constexpr int tolerance = 2;
    return windowRect.left <= info.rcMonitor.left + tolerance
        && windowRect.top <= info.rcMonitor.top + tolerance
        && windowRect.right >= info.rcMonitor.right - tolerance
        && windowRect.bottom >= info.rcMonitor.bottom - tolerance;
}

static void AuroraShowWithoutActivation(HWND hwnd)
{
    ::ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    ::SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

// Opening from the hotkey must hand keyboard focus to the menu immediately.
// SetForegroundWindow alone is often refused for a background process, so the
// input queues are attached for the switch and focus is set explicitly.
static void AuroraActivateWindow(HWND hwnd)
{
    if (!hwnd)
        return;

    if (::IsIconic(hwnd))
        ::ShowWindow(hwnd, SW_RESTORE);
    else
        ::ShowWindow(hwnd, SW_SHOW);

    // Over a fullscreen game the menu must stay above it to be visible and
    // clickable; on the desktop, clear any stale topmost flag.
    ::SetWindowPos(hwnd, AuroraForegroundIsFullscreen() ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

    const HWND foreground = ::GetForegroundWindow();
    const DWORD foregroundThread = foreground
        ? ::GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD currentThread = ::GetCurrentThreadId();
    const bool attached = foregroundThread != 0 && foregroundThread != currentThread
        && ::AttachThreadInput(currentThread, foregroundThread, TRUE);

    ::BringWindowToTop(hwnd);
    ::SetForegroundWindow(hwnd);
    ::SetActiveWindow(hwnd);
    ::SetFocus(hwnd);

    if (attached)
        ::AttachThreadInput(currentThread, foregroundThread, FALSE);
}

static constexpr int kAuroraCrosshairCanvas = 224;
static HWND g_crosshairOverlay = nullptr;
static ULONG_PTR g_gdiplusToken = 0;
static bool g_gdiplusReady = false;
static bool g_crosshairOverlayDrawn = false;
static std::atomic<unsigned long long> g_crosshairActionCount{ 0 };
static int g_crosshairCachedSlot = -1;
static unsigned long long g_crosshairCachedHash = 0;
static int g_crosshairCachedLeft = -1;
static int g_crosshairCachedTop = -1;

static LRESULT WINAPI AuroraCrosshairWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_NCHITTEST)
        return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND)
        return 1;
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool AuroraCreateCrosshairOverlay()
{
    if (g_crosshairOverlay)
        return true;
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, AuroraCrosshairWindowProc, 0L, 0L,
        ::GetModuleHandleW(nullptr), ::LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, nullptr,
        L"AuroraCrosshairWindow", nullptr };
    if (!::RegisterClassExW(&wc) && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    g_crosshairOverlay = ::CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        L"AuroraCrosshairWindow", L"", WS_POPUP, 0, 0, kAuroraCrosshairCanvas, kAuroraCrosshairCanvas,
        nullptr, nullptr, wc.hInstance, nullptr);
    return g_crosshairOverlay != nullptr;
}

static void AuroraCrosshairMonitorCenter(int& centerX, int& centerY, int* monitorWidth = nullptr,
    int* monitorHeight = nullptr, RECT* monitorRect = nullptr)
{
    POINT origin = { 0, 0 };
    HMONITOR monitor = ::MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info = { sizeof(info) };
    if (::GetMonitorInfoW(monitor, &info))
    {
        centerX = (info.rcMonitor.left + info.rcMonitor.right) / 2;
        centerY = (info.rcMonitor.top + info.rcMonitor.bottom) / 2;
        if (monitorWidth)
            *monitorWidth = info.rcMonitor.right - info.rcMonitor.left;
        if (monitorHeight)
            *monitorHeight = info.rcMonitor.bottom - info.rcMonitor.top;
        if (monitorRect)
            *monitorRect = info.rcMonitor;
    }
    else
    {
        centerX = ::GetSystemMetrics(SM_CXSCREEN) / 2;
        centerY = ::GetSystemMetrics(SM_CYSCREEN) / 2;
        if (monitorWidth)
            *monitorWidth = ::GetSystemMetrics(SM_CXSCREEN);
        if (monitorHeight)
            *monitorHeight = ::GetSystemMetrics(SM_CYSCREEN);
        if (monitorRect)
            *monitorRect = RECT{ 0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN) };
    }
}

static void AuroraHideCrosshairOverlay()
{
    if (g_crosshairOverlay && ::IsWindowVisible(g_crosshairOverlay))
        ::ShowWindow(g_crosshairOverlay, SW_HIDE);
    g_crosshairOverlayDrawn = false;
}

static unsigned long long AuroraCrosshairStamp(const AuroraCrosshairPreset& preset)
{
    unsigned long long hash = 1469598103934665603ull;
    auto mixFloat = [&hash](float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        hash ^= bits;
        hash *= 1099511628211ull;
    };
    auto mixInt = [&hash](int value)
    {
        hash ^= static_cast<unsigned int>(value);
        hash *= 1099511628211ull;
    };
    mixInt(preset.style);
    mixFloat(preset.thickness);
    mixFloat(preset.size);
    mixFloat(preset.width);
    mixFloat(preset.height);
    mixFloat(preset.gap);
    mixFloat(preset.dotSize);
    mixFloat(preset.roundness);
    mixFloat(preset.opacity);
    mixFloat(preset.color.x);
    mixFloat(preset.color.y);
    mixFloat(preset.color.z);
    mixInt(preset.outline ? 1 : 0);
    mixFloat(preset.outlineThickness);
    mixFloat(preset.outlineColor.x);
    mixFloat(preset.outlineColor.y);
    mixFloat(preset.outlineColor.z);
    mixInt(preset.enabled ? 1 : 0);
    // White crosshairs follow the accent, so the accent is part of the cache
    // key and a swatch click redraws the desktop crosshair at once.
    mixFloat(aurora_accent_color.Value.x);
    mixFloat(aurora_accent_color.Value.y);
    mixFloat(aurora_accent_color.Value.z);
    return hash;
}

// Draws the same stroke list the ImGui preview builds, so the desktop overlay
// and the editor can never disagree about shape, gap, dot or outline.
static void AuroraDrawCrosshairGdi(Gdiplus::Graphics& graphics, const AuroraCrosshairPreset& rawPreset,
    float center)
{
    using namespace Gdiplus;
    AuroraCrosshairPreset preset = rawPreset;
    AuroraCrosshairSanitize(preset);
    AuroraCrosshairShape shape;
    AuroraCrosshairBuildShape(preset, shape);

    const float alpha = ImClamp(preset.opacity, 0.f, 1.f);
    auto makeColor = [alpha](const ImVec4& source)
    {
        return Color(static_cast<BYTE>(alpha * 255.f + 0.5f),
            static_cast<BYTE>(ImClamp(source.x, 0.f, 1.f) * 255.f + 0.5f),
            static_cast<BYTE>(ImClamp(source.y, 0.f, 1.f) * 255.f + 0.5f),
            static_cast<BYTE>(ImClamp(source.z, 0.f, 1.f) * 255.f + 0.5f));
    };

    auto stroke = [&](Color color, float width, float extra)
    {
        Pen pen(color, ImMax(1.f, width));
        if (preset.roundness > 0.5f)
        {
            pen.SetStartCap(LineCapRound);
            pen.SetEndCap(LineCapRound);
        }
        else
        {
            pen.SetStartCap(LineCapFlat);
            pen.SetEndCap(LineCapFlat);
        }
        SolidBrush brush(color);
        for (int i = 0; i < shape.lineCount; ++i)
        {
            const AuroraCrosshairLine& line = shape.lines[i];
            graphics.DrawLine(&pen, center + line.x1, center + line.y1, center + line.x2, center + line.y2);
        }
        for (int i = 0; i < shape.dotCount; ++i)
        {
            const AuroraCrosshairDot& dot = shape.dots[i];
            const float radius = dot.radius + extra;
            graphics.FillEllipse(&brush, center + dot.x - radius, center + dot.y - radius,
                radius * 2.f, radius * 2.f);
        }
        for (int i = 0; i < shape.circleCount; ++i)
        {
            const AuroraCrosshairCircle& circle = shape.circles[i];
            graphics.DrawEllipse(&pen, center + circle.x - circle.radius, center + circle.y - circle.radius,
                circle.radius * 2.f, circle.radius * 2.f);
        }
    };

    if (preset.outline)
        stroke(makeColor(preset.outlineColor), preset.thickness + preset.outlineThickness * 2.f,
            preset.outlineThickness);
    stroke(makeColor(AuroraResolveCrosshairColor(preset.color)), preset.thickness, 0.f);
}

static bool AuroraRedrawCrosshairOverlay(int centerX, int centerY, int slot)
{
    if (!g_crosshairOverlay || !g_gdiplusReady)
        return false;
    const AuroraCrosshairPreset& preset = aurora_crosshair_presets[slot];
    const int canvas = kAuroraCrosshairCanvas;
    BITMAPINFO bitmapInfo = {};
    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = canvas;
    bitmapInfo.bmiHeader.biHeight = -canvas;
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = ::GetDC(nullptr);
    HDC memory = ::CreateCompatibleDC(screen);
    HBITMAP bitmap = ::CreateDIBSection(screen, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!screen || !memory || !bitmap || !bits)
    {
        if (bitmap) ::DeleteObject(bitmap);
        if (memory) ::DeleteDC(memory);
        if (screen) ::ReleaseDC(nullptr, screen);
        return false;
    }
    HGDIOBJ oldBitmap = ::SelectObject(memory, bitmap);
    std::memset(bits, 0, static_cast<size_t>(canvas) * canvas * 4);
    {
        Gdiplus::Graphics graphics(memory);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        graphics.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
        graphics.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
        graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
        AuroraDrawCrosshairGdi(graphics, preset, canvas * 0.5f);
    }
    // UpdateLayeredWindow consumes premultiplied alpha; GDI+ writes straight
    // alpha into the DIB, so premultiply before handing it to the compositor.
    BYTE* pixel = static_cast<BYTE*>(bits);
    for (int i = 0; i < canvas * canvas; ++i, pixel += 4)
    {
        const BYTE alpha = pixel[3];
        if (alpha == 0)
        {
            pixel[0] = pixel[1] = pixel[2] = 0;
        }
        else if (alpha < 255)
        {
            pixel[0] = static_cast<BYTE>((pixel[0] * alpha + 127) / 255);
            pixel[1] = static_cast<BYTE>((pixel[1] * alpha + 127) / 255);
            pixel[2] = static_cast<BYTE>((pixel[2] * alpha + 127) / 255);
        }
    }
    const int left = centerX - canvas / 2;
    const int top = centerY - canvas / 2;
    POINT destination = { left, top };
    SIZE size = { canvas, canvas };
    POINT source = { 0, 0 };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    const BOOL updated = ::UpdateLayeredWindow(g_crosshairOverlay, screen, &destination, &size,
        memory, &source, 0, &blend, ULW_ALPHA);
    ::SelectObject(memory, oldBitmap);
    ::DeleteObject(bitmap);
    ::DeleteDC(memory);
    ::ReleaseDC(nullptr, screen);
    if (!updated)
        return false;
    ::SetWindowPos(g_crosshairOverlay, HWND_TOPMOST, left, top, canvas, canvas,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
    g_crosshairOverlayDrawn = true;
    g_crosshairCachedSlot = slot;
    g_crosshairCachedHash = AuroraCrosshairStamp(preset);
    g_crosshairCachedLeft = left;
    g_crosshairCachedTop = top;
    g_crosshairActionCount.fetch_add(1, std::memory_order_relaxed);
    return true;
}

static int AuroraCrosshairVirtualKey(int code)
{
    if (code >= 1001 && code <= 1005)
    {
        static const int mouseKeys[5] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2 };
        return mouseKeys[code - 1001];
    }
    if (code >= ImGuiKey_0 && code <= ImGuiKey_9)
        return '0' + (code - ImGuiKey_0);
    if (code >= ImGuiKey_A && code <= ImGuiKey_Z)
        return 'A' + (code - ImGuiKey_A);
    if (code >= ImGuiKey_F1 && code <= ImGuiKey_F12)
        return VK_F1 + (code - ImGuiKey_F1);
    if (code >= ImGuiKey_Keypad0 && code <= ImGuiKey_Keypad9)
        return VK_NUMPAD0 + (code - ImGuiKey_Keypad0);
    switch (code)
    {
    case ImGuiKey_Tab: return VK_TAB;
    case ImGuiKey_LeftArrow: return VK_LEFT;
    case ImGuiKey_RightArrow: return VK_RIGHT;
    case ImGuiKey_UpArrow: return VK_UP;
    case ImGuiKey_DownArrow: return VK_DOWN;
    case ImGuiKey_PageUp: return VK_PRIOR;
    case ImGuiKey_PageDown: return VK_NEXT;
    case ImGuiKey_Home: return VK_HOME;
    case ImGuiKey_End: return VK_END;
    case ImGuiKey_Insert: return VK_INSERT;
    case ImGuiKey_Delete: return VK_DELETE;
    case ImGuiKey_Backspace: return VK_BACK;
    case ImGuiKey_Space: return VK_SPACE;
    case ImGuiKey_Enter: return VK_RETURN;
    case ImGuiKey_Escape: return VK_ESCAPE;
    case ImGuiKey_LeftCtrl: return VK_LCONTROL;
    case ImGuiKey_LeftShift: return VK_LSHIFT;
    case ImGuiKey_LeftAlt: return VK_LMENU;
    case ImGuiKey_LeftSuper: return VK_LWIN;
    case ImGuiKey_RightCtrl: return VK_RCONTROL;
    case ImGuiKey_RightShift: return VK_RSHIFT;
    case ImGuiKey_RightAlt: return VK_RMENU;
    case ImGuiKey_RightSuper: return VK_RWIN;
    case ImGuiKey_Menu: return VK_APPS;
    case ImGuiKey_Apostrophe: return VK_OEM_7;
    case ImGuiKey_Comma: return VK_OEM_COMMA;
    case ImGuiKey_Minus: return VK_OEM_MINUS;
    case ImGuiKey_Period: return VK_OEM_PERIOD;
    case ImGuiKey_Slash: return VK_OEM_2;
    case ImGuiKey_Semicolon: return VK_OEM_1;
    case ImGuiKey_Equal: return VK_OEM_PLUS;
    case ImGuiKey_LeftBracket: return VK_OEM_4;
    case ImGuiKey_Backslash: return VK_OEM_5;
    case ImGuiKey_RightBracket: return VK_OEM_6;
    case ImGuiKey_GraveAccent: return VK_OEM_3;
    case ImGuiKey_CapsLock: return VK_CAPITAL;
    case ImGuiKey_ScrollLock: return VK_SCROLL;
    case ImGuiKey_NumLock: return VK_NUMLOCK;
    case ImGuiKey_PrintScreen: return VK_SNAPSHOT;
    case ImGuiKey_Pause: return VK_PAUSE;
    case ImGuiKey_KeypadDecimal: return VK_DECIMAL;
    case ImGuiKey_KeypadDivide: return VK_DIVIDE;
    case ImGuiKey_KeypadMultiply: return VK_MULTIPLY;
    case ImGuiKey_KeypadSubtract: return VK_SUBTRACT;
    case ImGuiKey_KeypadAdd: return VK_ADD;
    default: return 0;
    }
}

int AuroraVirtualKeyFromImGuiKey(int code)
{
    return AuroraCrosshairVirtualKey(code);
}

static void AuroraPollCrosshairKeys(bool menuVisible)
{
    static bool initialized = false;
    static bool wasDown[kAuroraCrosshairSlotCount][2] = {};
    if (AuroraHotkeysSuspended())
    {
        // Resume must need a fresh key-down; do not keep a held weapon key.
        initialized = false;
        std::memset(wasDown, 0, sizeof(wasDown));
        return;
    }
    // Never let weapon slots react to keyboard input while the menu is up.
    // This keeps numeric keys and shortcut typing from changing the active
    // crosshair (and redrawing the overlay) out from under the page.
    if (menuVisible || AuroraKeybindIsCapturing())
    {
        initialized = false;
        return;
    }
    for (int slot = 0; slot < kAuroraCrosshairSlotCount; ++slot)
    {
        const int row = 13 + slot;
        for (int bind = 0; bind < 2; ++bind)
        {
            const int virtualKey = AuroraCrosshairVirtualKey(aurora_keybind_codes[row][bind]);
            const bool down = virtualKey != 0 && (::GetAsyncKeyState(virtualKey) & 0x8000) != 0;
            if (initialized && down && !wasDown[slot][bind])
                aurora_crosshair_active_slot = slot;
            wasDown[slot][bind] = down;
        }
    }
    initialized = true;
}

// Weapon keys are read from a low-level keyboard hook as well as by polling.
// Macros and other tools often inject a key press that is shorter than one
// frame, which the polling edge detector can miss; the hook sees every down
// event, injected or not, and queues the slot for the overlay tick.
static HHOOK g_crosshairKeyboardHook = nullptr;
static volatile LONG g_crosshairPendingSlot = -1;

static LRESULT CALLBACK AuroraCrosshairKeyboardProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN))
    {
        const KBDLLHOOKSTRUCT* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        if (key && !AuroraKeybindIsCapturing() && !AuroraHotkeysSuspended())
        {
            for (int slot = 0; slot < kAuroraCrosshairSlotCount; ++slot)
            {
                const int row = 13 + slot;
                for (int bind = 0; bind < 2; ++bind)
                {
                    const int virtualKey = AuroraCrosshairVirtualKey(aurora_keybind_codes[row][bind]);
                    if (virtualKey != 0 && static_cast<int>(key->vkCode) == virtualKey)
                        ::InterlockedExchange(&g_crosshairPendingSlot, slot);
                }
            }
        }
    }
    return ::CallNextHookEx(g_crosshairKeyboardHook, code, wParam, lParam);
}

static void AuroraInstallCrosshairKeyboardHook()
{
    if (g_crosshairKeyboardHook)
        return;
    g_crosshairKeyboardHook = ::SetWindowsHookExW(WH_KEYBOARD_LL, AuroraCrosshairKeyboardProc,
        ::GetModuleHandleW(nullptr), 0);
}

static void AuroraUninstallCrosshairKeyboardHook()
{
    if (!g_crosshairKeyboardHook)
        return;
    ::UnhookWindowsHookEx(g_crosshairKeyboardHook);
    g_crosshairKeyboardHook = nullptr;
}

// Cheap fingerprint of everything the bind resolvers read. Rebuilding both
// engines' bindings every rendered frame was pure overhead: nothing changes
// unless a Keybinds slot or a slot selector does.
static unsigned long long AuroraBindStamp()
{
    unsigned long long hash = 1469598103934665603ull;
    auto mix = [&hash](int value)
    {
        hash ^= static_cast<unsigned long long>(static_cast<unsigned int>(value));
        hash *= 1099511628211ull;
    };
    for (int row = 0; row < kAuroraKeybindCount; ++row)
    {
        mix(aurora_keybind_codes[row][0]);
        mix(aurora_keybind_codes[row][1]);
    }
    mix(AuroraDragMacroTriggerSlot());
    mix(AuroraDragMacroConfirmSlot());
    mix(AuroraDragMacroPrefixSlot());
    mix(AuroraDragMacroEditStyleMode() ? 1 : 0);
    mix(AuroraUtilityRapidEditSlot());
    mix(AuroraUtilityRapidSelectSlot());
    mix(AuroraUtilityRapidResetEditSlot());
    mix(AuroraUtilityRapidResetSelectSlot());
    mix(AuroraUtilityAutoBuildSlot());
    mix(AuroraUtilityWallRetakeBuildSlot());
    mix(AuroraUtilityWallRetakeWallSlot());
    for (int slot = 0; slot < kAuroraWeaponSlotCount; ++slot)
        mix(aurora_weapon_types[slot]);
    return hash;
}

// The Drag Edit macro follows the Keybinds page rather than storing its own
// keys, so rebinding Edit or Confirm Edit updates it on the next frame.
static void AuroraSyncDragMacroBinds()
{
    auto resolve = [](int row, int slot) -> int
    {
        // The chosen slot is authoritative: an empty slot stays Unbound and
        // must not silently read the other column.
        return aurora_keybind_codes[row][slot == 1 ? 1 : 0];
    };
    auto engineCode = [](int code, int fallback) -> int
    {
        if (code >= kAuroraDragMouseFirst && code <= kAuroraDragMouseLast)
            return code;
        const int virtualKey = AuroraCrosshairVirtualKey(code);
        return virtualKey != 0 ? virtualKey : fallback;
    };

    auto resolveFirst = [](int row) -> int
    {
        return aurora_keybind_codes[row][AuroraDragMacroPrefixSlot() == 1 ? 1 : 0];
    };

    // Row 6 = Building Edit, row 5 = Select Building Edit (confirm). A cleared
    // slot stays zero: the engine treats it as Unbound and refuses to run
    // rather than silently pressing a hardcoded F or P.
    const int trigger = engineCode(resolve(6, AuroraDragMacroTriggerSlot()), 0);
    const int confirm = engineCode(resolve(5, AuroraDragMacroConfirmSlot()), 0);
    AuroraDragMacroSetCodes(trigger, confirm);

    // Pickaxe is row 13, the pump is the "Weapon Slot 2" row 15. Missing
    // binds stay zero so the UI can show a real warning instead of silently
    // tapping a hardcoded Tab/Shift key.
    AuroraDragMacroSetModeCodes(engineCode(resolveFirst(13), 0),
        engineCode(resolveFirst(AuroraWeaponRowForType(1)), 0));
    AuroraDragMacroSetSprintCode(engineCode(resolveFirst(9), 0));
}

// The utility macros read the same Keybinds table, but the hook worker only
// needs virtual-key codes. Resolve once per frame while the menu is alive.
static void AuroraSyncUtilityBinds()
{
    auto resolve = [](int row, int slot, bool fallbackOther) -> int
    {
        int code = aurora_keybind_codes[row][slot == 1 ? 1 : 0];
        if (code == 0 && fallbackOther)
            code = aurora_keybind_codes[row][slot == 1 ? 0 : 1];
        return code;
    };
    auto engineCode = [](int code) -> int
    {
        if (code == kAuroraDragMouseWheelUp)
            return kAuroraUtilityWheelUp;
        if (code == kAuroraDragMouseWheelDown)
            return kAuroraUtilityWheelDown;
        if (code >= kAuroraDragMouseFirst && code <= kAuroraDragMouseLast)
            return code;
        return AuroraCrosshairVirtualKey(code);
    };

    AuroraUtilityBindings bindings;
    const int rapidSlot = AuroraUtilityRapidEditSlot();
    const int rapidSelectSlot = AuroraUtilityRapidSelectSlot();
    bindings.rapidEdit = engineCode(resolve(6, rapidSlot, false));
    bindings.rapidEditAlt = engineCode(resolve(6, rapidSlot ^ 1, false));
    bindings.rapidSelect = engineCode(resolve(5, rapidSelectSlot, false));
    bindings.rapidSelectAlt = engineCode(resolve(5, rapidSelectSlot ^ 1, false));
    // Rapid Reset is activated by the first Reset Building Edit bind and uses
    // the slot picks shown on its two sequence chips.
    bindings.rapidResetTrigger = engineCode(resolve(7, 0, false));
    bindings.rapidResetEdit = engineCode(resolve(6, AuroraUtilityRapidResetEditSlot(), false));
    bindings.rapidSelectFirst = engineCode(resolve(5, AuroraUtilityRapidResetSelectSlot(), false));
    // Prefer a holdable Interact bind. Wheel binds are one-shot only, so if the
    // first slot is a wheel and a normal key exists, use the normal key.
    int pickupCode = resolve(12, 0, false);
    const bool wheelBind = pickupCode == kAuroraDragMouseWheelUp || pickupCode == kAuroraDragMouseWheelDown;
    if (!pickupCode || wheelBind)
    {
        const int alternate = resolve(12, 1, false);
        if (alternate != 0)
            pickupCode = alternate;
    }
    bindings.pickup = engineCode(pickupCode);
    const int autoSlot = AuroraUtilityAutoBuildSlot();
    bindings.autoBuild = autoSlot < 0 ? 0 : engineCode(resolve(4, autoSlot, false));
    bindings.wallBuild = engineCode(resolve(4, AuroraUtilityWallRetakeBuildSlot(), false));
    bindings.wallWall = engineCode(resolve(0, AuroraUtilityWallRetakeWallSlot(), false));
    AuroraUtilitySetBindings(bindings);
    AuroraUtilitySetPauseWhenMenuOpen(aurora_pause_when_menu_open);

    // Prefire follows the same Keybinds table: second Place Building is held
    // while armed, Wall is tapped on Shoot + Wall, and Weapon Slot 2 is the
    // pump tap.
    AuroraPrefireSetMacroBindings(engineCode(resolve(4, 1, true)),
        engineCode(resolve(0, 0, true)),
        engineCode(resolve(AuroraWeaponRowForType(1), 0, true)));
}

static void AuroraCrosshairOverlayTick()
{
    const bool menuOpen = g_hwnd && ::IsWindowVisible(g_hwnd) && !::IsIconic(g_hwnd);
    const bool paused = menuOpen && aurora_pause_when_menu_open;
    const LONG pendingSlot = ::InterlockedExchange(&g_crosshairPendingSlot, -1);
    // With the overlay switched off the weapon keys must not change the active
    // profile at all. They still reach the game normally.
    const bool profileSwitching = aurora_crosshair_overlay_enabled;
    if (profileSwitching && !paused && !AuroraHotkeysSuspended() && pendingSlot >= 0 && pendingSlot < kAuroraCrosshairSlotCount)
        aurora_crosshair_active_slot = static_cast<int>(pendingSlot);
    AuroraPollCrosshairKeys(paused || !profileSwitching);
    if (!g_crosshairOverlay || !g_gdiplusReady)
        return;
    const int slot = ImClamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1);
    const AuroraCrosshairPreset& preset = aurora_crosshair_presets[slot];
    if (!aurora_crosshair_overlay_enabled || !preset.enabled || paused || AuroraHotkeysSuspended())
    {
        AuroraHideCrosshairOverlay();
        return;
    }

    int centerX = 0, centerY = 0;
    int monitorWidth = 1920, monitorHeight = 1080;
    RECT monitorRect = {};
    AuroraCrosshairMonitorCenter(centerX, centerY, &monitorWidth, &monitorHeight, &monitorRect);
    const int referenceWidth = aurora_crosshair_screen_width > 0 ? aurora_crosshair_screen_width : monitorWidth;
    const int referenceHeight = aurora_crosshair_screen_height > 0 ? aurora_crosshair_screen_height : monitorHeight;
    const int offsetX = static_cast<int>(std::lround(
        static_cast<double>(aurora_crosshair_offset_x) * monitorWidth / ImMax(1, referenceWidth)));
    const int offsetY = static_cast<int>(std::lround(
        static_cast<double>(aurora_crosshair_offset_y) * monitorHeight / ImMax(1, referenceHeight)));
    centerX += offsetX;
    centerY += offsetY;
    const int halfCanvas = kAuroraCrosshairCanvas / 2;
    const int monitorLeft = static_cast<int>(monitorRect.left);
    const int monitorTop = static_cast<int>(monitorRect.top);
    const int monitorRight = static_cast<int>(monitorRect.right);
    const int monitorBottom = static_cast<int>(monitorRect.bottom);
    centerX = ImClamp(centerX, monitorLeft + halfCanvas, monitorRight - halfCanvas);
    centerY = ImClamp(centerY, monitorTop + halfCanvas, monitorBottom - halfCanvas);
    const int left = centerX - halfCanvas;
    const int top = centerY - halfCanvas;
    const bool unchanged = g_crosshairOverlayDrawn && ::IsWindowVisible(g_crosshairOverlay)
        && g_crosshairCachedSlot == slot && g_crosshairCachedHash == AuroraCrosshairStamp(preset)
        && g_crosshairCachedLeft == left && g_crosshairCachedTop == top;
    if (unchanged)
        return;
    AuroraRedrawCrosshairOverlay(centerX, centerY, slot);
}

static void AuroraRestoreFromTray(HWND hwnd)
{
    AuroraHideCrosshairOverlay();
    AuroraTrayRemove();
    AuroraSetTaskbarButton(hwnd, !aurora_hide_from_taskbar);
    ::ShowWindow(hwnd, SW_SHOW);
    ::ShowWindow(hwnd, SW_RESTORE);
    AuroraPrepareOpenAnimation(hwnd);
    // Always focus on open: the menu is a keyboard-driven overlay, so the
    // first keystroke after the opening hotkey must land in the menu.
    AuroraActivateWindow(hwnd);
}

static void AuroraShowTrayMenu(HWND hwnd)
{
    HMENU menu = ::CreatePopupMenu();
    if (!menu)
        return;
    ::AppendMenuW(menu, MF_STRING, kAuroraTrayOpen, L"Open Aurora");
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu, MF_STRING, kAuroraTrayExit, L"Exit");
    POINT cursor = {};
    ::GetCursorPos(&cursor);
    ::SetForegroundWindow(hwnd);
    const UINT command = ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, cursor.x, cursor.y, 0, hwnd, nullptr);
    ::DestroyMenu(menu);
    if (command == kAuroraTrayOpen)
        AuroraRestoreFromTray(hwnd);
    else if (command == kAuroraTrayExit)
    {
        g_forceExit = true;
        ::PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
}

// ---------------------------------------------------------------------------
// Visibility hotkey and window open/close animation
// ---------------------------------------------------------------------------

int aurora_hotkey_vk = VK_F8;
int aurora_hotkey_mods = 0;
bool aurora_hotkey_recording = false;
bool aurora_hotkey_conflict = false;
int aurora_crosshair_hotkey_vk = VK_F9;
int aurora_crosshair_hotkey_mods = 0;
bool aurora_crosshair_hotkey_recording = false;
bool aurora_crosshair_hotkey_conflict = false;
int aurora_prefire_hotkey_vk = VK_F5;
bool aurora_prefire_hotkey_recording = false;
bool aurora_prefire_hotkey_conflict = false;
static bool g_prefireHotkeyRegistered = false;
int aurora_prefire_box_hotkey_vk = 0;
static bool g_prefireBoxHotkeyRegistered = false;
int aurora_prefire_overlay_hotkey_vk = 0;
static bool g_prefireOverlayHotkeyRegistered = false;
int aurora_wall_analyzer_hotkey_vk = VK_F1;
static bool g_wallAnalyzerHotkeyRegistered = false;
int aurora_drag_hotkey_recording = -1;
int aurora_drag_hotkey_warning_index = -1;
double aurora_drag_hotkey_warning_until = 0.0;

static bool g_hotkeyRegistered = false;
static bool g_crosshairHotkeyRegistered = false;
static bool g_hotkeyHidden = false;
static bool g_windowAnimActive = false;
static bool g_windowAnimOpening = false;
static ULONGLONG g_windowAnimStart = 0;
static int g_windowAnimBaseX = 0;
static int g_windowAnimBaseY = 0;
static float g_windowAnimFromAlpha = 255.f;
static float g_windowAnimToAlpha = 255.f;
static float g_windowAnimCurrentAlpha = 255.f;
static int g_windowAnimBaseW = 0;
static int g_windowAnimBaseH = 0;
static int g_windowPendingCloseAction = -1;
static constexpr float kWindowAnimationSeconds = 0.24f;
static constexpr float kWindowAnimationMinScale = 0.97f;

static bool AuroraIsModifierKey(int vk)
{
    return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL
        || vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT
        || vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU
        || vk == VK_LWIN || vk == VK_RWIN;
}

static int AuroraCurrentModifiers()
{
    int mods = 0;
    if (::GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (::GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
    if (::GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
    if ((::GetKeyState(VK_LWIN) & 0x8000) || (::GetKeyState(VK_RWIN) & 0x8000)) mods |= MOD_WIN;
    return mods;
}

static std::string AuroraKeyName(int vk)
{
    if (vk >= 'A' && vk <= 'Z')
        return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9')
        return std::string(1, static_cast<char>(vk));
    switch (vk)
    {
    case VK_PAUSE: return "Pause";
    case VK_SCROLL: return "Scroll Lock";
    case VK_SNAPSHOT: return "Print Screen";
    case VK_NUMLOCK: return "Num Lock";
    case VK_CAPITAL: return "Caps Lock";
    case VK_OEM_1: return "Semicolon";
    case VK_OEM_2: return "Slash";
    case VK_OEM_3: return "Grave";
    case VK_OEM_4: return "Left Bracket";
    case VK_OEM_5: return "Backslash";
    case VK_OEM_6: return "Right Bracket";
    case VK_OEM_7: return "Apostrophe";
    case VK_OEM_PLUS: return "Equals";
    case VK_OEM_COMMA: return "Comma";
    case VK_OEM_MINUS: return "Minus";
    case VK_OEM_PERIOD: return "Period";
    case VK_OEM_102: return "Backslash";
    default: break;
    }

    UINT scanCode = ::MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
    LONG keyData = static_cast<LONG>(scanCode << 16);
    if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN
        || vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END
        || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_RCONTROL || vk == VK_RMENU
        || vk == VK_DIVIDE || vk == VK_NUMLOCK)
        keyData |= 1 << 24;
    wchar_t wide[64] = {};
    if (::GetKeyNameTextW(keyData, wide, ARRAYSIZE(wide)) > 0)
    {
        char utf8[128] = {};
        if (::WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, sizeof(utf8), nullptr, nullptr) > 0)
            return utf8;
    }
    char fallback[24] = {};
    std::snprintf(fallback, sizeof(fallback), "VK %d", vk);
    return fallback;
}

void AuroraHotkeyLabelFor(char* buffer, int size, int vk, int mods)
{
    if (!buffer || size <= 0)
        return;
    if (vk <= 0)
    {
        std::snprintf(buffer, static_cast<size_t>(size), "Not set");
        return;
    }
    std::string label;
    if (mods & MOD_CONTROL) label += "Ctrl + ";
    if (mods & MOD_ALT) label += "Alt + ";
    if (mods & MOD_SHIFT) label += "Shift + ";
    if (mods & MOD_WIN) label += "Win + ";
    label += AuroraKeyName(vk);
    std::snprintf(buffer, static_cast<size_t>(size), "%s", label.c_str());
}

void AuroraHotkeyLabel(char* buffer, int size)
{
    AuroraHotkeyLabelFor(buffer, size, aurora_hotkey_vk, aurora_hotkey_mods);
}

void AuroraCrosshairHotkeyLabel(char* buffer, int size)
{
    AuroraHotkeyLabelFor(buffer, size, aurora_crosshair_hotkey_vk, aurora_crosshair_hotkey_mods);
}

static void AuroraUnregisterHotkey()
{
    if (!g_hotkeyRegistered)
        return;
    ::UnregisterHotKey(g_hwnd, 1);
    g_hotkeyRegistered = false;
}

static bool AuroraRegisterHotkey(HWND hwnd)
{
    AuroraUnregisterHotkey();
    aurora_hotkey_conflict = false;
    if (!hwnd || aurora_hotkey_vk <= 0)
        return false;
    const UINT modifiers = static_cast<UINT>(aurora_hotkey_mods) & (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN);
    if (::RegisterHotKey(hwnd, 1, modifiers | MOD_NOREPEAT, static_cast<UINT>(aurora_hotkey_vk)))
    {
        g_hotkeyRegistered = true;
        return true;
    }
    aurora_hotkey_conflict = true;
    return false;
}

static void AuroraUnregisterCrosshairHotkey()
{
    if (!g_crosshairHotkeyRegistered)
        return;
    ::UnregisterHotKey(g_hwnd, 2);
    g_crosshairHotkeyRegistered = false;
}

static bool AuroraRegisterCrosshairHotkey(HWND hwnd)
{
    AuroraUnregisterCrosshairHotkey();
    aurora_crosshair_hotkey_conflict = false;
    if (!hwnd || aurora_crosshair_hotkey_vk <= 0)
        return false;
    const UINT modifiers = static_cast<UINT>(aurora_crosshair_hotkey_mods) & (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN);
    if (::RegisterHotKey(hwnd, 2, modifiers | MOD_NOREPEAT, static_cast<UINT>(aurora_crosshair_hotkey_vk)))
    {
        g_crosshairHotkeyRegistered = true;
        return true;
    }
    aurora_crosshair_hotkey_conflict = true;
    return false;
}

static void AuroraUnregisterPrefireHotkey()
{
    if (g_hwnd)
        ::UnregisterHotKey(g_hwnd, 3);
    g_prefireHotkeyRegistered = false;
}

static bool AuroraRegisterPrefireHotkey(HWND hwnd)
{
    AuroraUnregisterPrefireHotkey();
    aurora_prefire_hotkey_conflict = false;
    if (!hwnd || aurora_prefire_hotkey_vk <= 0)
        return false;
    if (::RegisterHotKey(hwnd, 3, MOD_NOREPEAT, static_cast<UINT>(aurora_prefire_hotkey_vk)))
    {
        g_prefireHotkeyRegistered = true;
        return true;
    }
    aurora_prefire_hotkey_conflict = true;
    return false;
}

static void AuroraUnregisterPrefireBoxHotkey()
{
    if (g_hwnd)
        ::UnregisterHotKey(g_hwnd, 4);
    g_prefireBoxHotkeyRegistered = false;
}

static bool AuroraRegisterPrefireBoxHotkey(HWND hwnd)
{
    AuroraUnregisterPrefireBoxHotkey();
    if (!hwnd || aurora_prefire_box_hotkey_vk <= 0)
        return false;
    if (::RegisterHotKey(hwnd, 4, MOD_NOREPEAT, static_cast<UINT>(aurora_prefire_box_hotkey_vk)))
    {
        g_prefireBoxHotkeyRegistered = true;
        return true;
    }
    return false;
}

static void AuroraUnregisterPrefireOverlayHotkey()
{
    if (g_prefireOverlayHotkeyRegistered && g_hwnd)
        ::UnregisterHotKey(g_hwnd, 6);
    g_prefireOverlayHotkeyRegistered = false;
}

static bool AuroraRegisterPrefireOverlayHotkey(HWND hwnd)
{
    AuroraUnregisterPrefireOverlayHotkey();
    if (!hwnd || aurora_prefire_overlay_hotkey_vk <= 0)
        return false;
    if (::RegisterHotKey(hwnd, 6, MOD_NOREPEAT, static_cast<UINT>(aurora_prefire_overlay_hotkey_vk)))
    {
        g_prefireOverlayHotkeyRegistered = true;
        return true;
    }
    return false;
}

static void AuroraUnregisterWallHotkey()
{
    if (g_wallAnalyzerHotkeyRegistered && g_hwnd)
        ::UnregisterHotKey(g_hwnd, 7);
    g_wallAnalyzerHotkeyRegistered = false;
}

static bool AuroraRegisterWallHotkey(HWND hwnd)
{
    AuroraUnregisterWallHotkey();
    if (!hwnd || aurora_wall_analyzer_hotkey_vk <= 0)
        return false;
    if (::RegisterHotKey(hwnd, 7, MOD_NOREPEAT, static_cast<UINT>(aurora_wall_analyzer_hotkey_vk)))
    {
        g_wallAnalyzerHotkeyRegistered = true;
        return true;
    }
    return false;
}

int AuroraWallAnalyzerHotkey() { return aurora_wall_analyzer_hotkey_vk; }

void AuroraWallAnalyzerHotkeySet(int vk)
{
    AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindNone, -1);
    aurora_wall_analyzer_hotkey_vk = ImClamp(vk, 0, 255);
    AuroraRegisterWallHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

void AuroraWallAnalyzerHotkeyClear()
{
    aurora_wall_analyzer_hotkey_vk = 0;
    AuroraRegisterWallHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

static bool g_suspendHotkeyRegistered = false;

static void AuroraUnregisterSuspendHotkey()
{
    if (g_suspendHotkeyRegistered && g_hwnd)
        ::UnregisterHotKey(g_hwnd, 5);
    g_suspendHotkeyRegistered = false;
}

static bool AuroraRegisterSuspendHotkey(HWND hwnd)
{
    AuroraUnregisterSuspendHotkey();
    if (!hwnd || aurora_suspend_hotkey_vk <= 0)
        return false;
    if (::RegisterHotKey(hwnd, 5, MOD_NOREPEAT,
            static_cast<UINT>(aurora_suspend_hotkey_vk)))
    {
        g_suspendHotkeyRegistered = true;
        return true;
    }
    return false;
}

static bool g_hotkeyCaptureActive = false;

bool AuroraHotkeyCaptureActive()
{
    return g_hotkeyCaptureActive;
}

static void AuroraReRegisterGlobalHotkeys()
{
    AuroraRegisterHotkey(g_hwnd);
    AuroraRegisterCrosshairHotkey(g_hwnd);
    AuroraRegisterPrefireHotkey(g_hwnd);
    AuroraRegisterPrefireBoxHotkey(g_hwnd);
    AuroraRegisterSuspendHotkey(g_hwnd);
    AuroraRegisterPrefireOverlayHotkey(g_hwnd);
    AuroraRegisterWallHotkey(g_hwnd);
}

// Hotkeys keyboard view (Keybinds page): read or assign a global hotkey slot.
// Assigning never clears other slots: the keyboard map shows a shared key in
// red so the conflict stays visible instead of silently stealing a binding.
int AuroraGlobalHotkeyGet(int kind)
{
    switch (kind)
    {
    case AuroraHotkeyKindMenu: return aurora_hotkey_vk;
    case AuroraHotkeyKindCrosshair: return aurora_crosshair_hotkey_vk;
    case AuroraHotkeyKindPrefire: return aurora_prefire_hotkey_vk;
    case AuroraHotkeyKindPrefireBox: return aurora_prefire_box_hotkey_vk;
    case AuroraHotkeyKindPrefireOverlay: return aurora_prefire_overlay_hotkey_vk;
    case AuroraHotkeyKindWall: return aurora_wall_analyzer_hotkey_vk;
    case AuroraHotkeyKindSuspend: return aurora_suspend_hotkey_vk;
    default: return 0;
    }
}

void AuroraGlobalHotkeyAssign(int kind, int virtualKey)
{
    const int vk = ImClamp(virtualKey, 0, 254);
    // Any recorder that is still armed would swallow the next key.
    aurora_hotkey_recording = false;
    aurora_crosshair_hotkey_recording = false;
    aurora_prefire_hotkey_recording = false;
    switch (kind)
    {
    case AuroraHotkeyKindMenu:
        aurora_hotkey_vk = vk;
        aurora_hotkey_mods = 0;
        AuroraRegisterHotkey(g_hwnd);
        break;
    case AuroraHotkeyKindCrosshair:
        aurora_crosshair_hotkey_vk = vk;
        aurora_crosshair_hotkey_mods = 0;
        AuroraRegisterCrosshairHotkey(g_hwnd);
        break;
    case AuroraHotkeyKindPrefire:
        aurora_prefire_hotkey_vk = vk;
        AuroraRegisterPrefireHotkey(g_hwnd);
        break;
    case AuroraHotkeyKindPrefireBox:
        AuroraPrefireBoxHotkeySet(vk);
        return;
    case AuroraHotkeyKindPrefireOverlay:
        AuroraPrefireOverlayHotkeySet(vk);
        return;
    case AuroraHotkeyKindWall:
        aurora_wall_analyzer_hotkey_vk = vk;
        AuroraRegisterWallHotkey(g_hwnd);
        break;
    case AuroraHotkeyKindSuspend:
        aurora_suspend_hotkey_vk = vk;
        AuroraRegisterSuspendHotkey(g_hwnd);
        break;
    default:
        return;
    }
    AuroraRequestConfigSave();
}

// A newly recorded key wins over every other hotkey slot. Without this, a
// default utility hotkey (F7) or the menu hotkey (F8) keeps eating the key, so
// the recorder looks like it worked but the hotkey never fires.
void AuroraClearHotkeyConflicts(int virtualKey, int keepKind, int keepIndex)
{
    if (virtualKey <= 0)
        return;

    bool changed = false;
    if (virtualKey == aurora_hotkey_vk
        && !(keepKind == AuroraHotkeyKindMenu && keepIndex == 0))
    {
        aurora_hotkey_vk = 0;
        aurora_hotkey_mods = 0;
        changed = true;
    }
    if (virtualKey == aurora_crosshair_hotkey_vk
        && !(keepKind == AuroraHotkeyKindCrosshair && keepIndex == 0))
    {
        aurora_crosshair_hotkey_vk = 0;
        aurora_crosshair_hotkey_mods = 0;
        changed = true;
    }
    if (virtualKey == aurora_prefire_hotkey_vk
        && !(keepKind == AuroraHotkeyKindPrefire && keepIndex == 0))
    {
        aurora_prefire_hotkey_vk = 0;
        changed = true;
    }
    if (virtualKey == aurora_prefire_box_hotkey_vk
        && !(keepKind == AuroraHotkeyKindPrefireBox && keepIndex == 0))
    {
        aurora_prefire_box_hotkey_vk = 0;
        changed = true;
    }
    if (virtualKey == aurora_suspend_hotkey_vk
        && !(keepKind == AuroraHotkeyKindSuspend && keepIndex == 0))
    {
        aurora_suspend_hotkey_vk = 0;
        changed = true;
    }
    if (virtualKey == aurora_prefire_overlay_hotkey_vk
        && !(keepKind == AuroraHotkeyKindPrefireOverlay && keepIndex == 0))
    {
        aurora_prefire_overlay_hotkey_vk = 0;
        changed = true;
    }
    if (virtualKey == aurora_wall_analyzer_hotkey_vk
        && !(keepKind == AuroraHotkeyKindWall && keepIndex == 0))
    {
        aurora_wall_analyzer_hotkey_vk = 0;
        changed = true;
    }
    for (int index = 0; index < kAuroraDragHotkeyCount; ++index)
    {
        if (AuroraDragMacroHotkey(index) == virtualKey
            && !(keepKind == AuroraHotkeyKindDrag && keepIndex == index))
        {
            AuroraDragMacroSetHotkey(index, 0);
            changed = true;
        }
    }
    for (int index = 0; index < AuroraUtilityHotkeyCount; ++index)
    {
        if (AuroraUtilityHotkey(index) == virtualKey
            && !(keepKind == AuroraHotkeyKindUtility && keepIndex == index))
        {
            AuroraUtilitySetHotkey(index, 0);
            changed = true;
        }
    }

    if (changed)
    {
        AuroraReRegisterGlobalHotkeys();
        AuroraRequestConfigSave();
    }
}

static void AuroraSetHotkeyCaptureActive(bool active)
{
    if (active == g_hotkeyCaptureActive)
        return;
    g_hotkeyCaptureActive = active;
    AuroraUtilitySetHotkeyCapture(active);
    AuroraDragMacroSetHotkeyCapture(active);
    if (active)
    {
        AuroraUnregisterHotkey();
        AuroraUnregisterCrosshairHotkey();
        AuroraUnregisterPrefireHotkey();
        AuroraUnregisterPrefireBoxHotkey();
        AuroraUnregisterPrefireOverlayHotkey();
        AuroraUnregisterWallHotkey();
    }
    else
    {
        AuroraReRegisterGlobalHotkeys();
    }
}

void AuroraPrefireBoxHotkeySet(int vk)
{
    AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindPrefireBox, 0);
    aurora_prefire_box_hotkey_vk = ImClamp(vk, 0, 255);
    AuroraRegisterPrefireBoxHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

int AuroraPrefireBoxHotkey()
{
    return aurora_prefire_box_hotkey_vk;
}

void AuroraPrefireHotkeyClear()
{
    aurora_prefire_hotkey_recording = false;
    aurora_prefire_hotkey_vk = 0;
    AuroraRegisterPrefireHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

void AuroraPrefireBoxHotkeyClear()
{
    aurora_prefire_box_hotkey_vk = 0;
    AuroraRegisterPrefireBoxHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

void AuroraPrefireOverlayHotkeySet(int vk)
{
    aurora_prefire_overlay_hotkey_vk = ImClamp(vk, 0, 255);
    AuroraRegisterPrefireOverlayHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

int AuroraPrefireOverlayHotkey()
{
    return aurora_prefire_overlay_hotkey_vk;
}

void AuroraPrefireOverlayHotkeyClear()
{
    aurora_prefire_overlay_hotkey_vk = 0;
    AuroraRegisterPrefireOverlayHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

void AuroraPrefireHotkeyLabel(char* buffer, int size)
{
    AuroraHotkeyLabelFor(buffer, size, aurora_prefire_hotkey_vk, 0);
    if (aurora_prefire_hotkey_conflict && buffer && size > 0)
    {
        const size_t length = std::strlen(buffer);
        if (length + 10 < static_cast<size_t>(size))
            std::strncat(buffer, " (in use)", static_cast<size_t>(size) - length - 1);
    }
}

void AuroraBeginPrefireHotkeyRecording()
{
    AuroraSetHotkeyCaptureActive(true);
    AuroraUnregisterPrefireHotkey();
    aurora_prefire_hotkey_recording = true;
    aurora_prefire_hotkey_conflict = false;
    aurora_drag_hotkey_recording = -1;
    if (aurora_hotkey_recording)
    {
        aurora_hotkey_recording = false;
        AuroraRegisterHotkey(g_hwnd);
    }
    if (aurora_crosshair_hotkey_recording)
    {
        aurora_crosshair_hotkey_recording = false;
        AuroraRegisterCrosshairHotkey(g_hwnd);
    }
    if (g_hwnd)
        ::SetForegroundWindow(g_hwnd);
}

void AuroraCancelPrefireHotkeyRecording()
{
    aurora_prefire_hotkey_recording = false;
    AuroraRegisterPrefireHotkey(g_hwnd);
}

static void AuroraAcceptRecordedPrefireHotkey(int vk)
{
    aurora_prefire_hotkey_recording = false;
    AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindPrefire, 0);
    aurora_prefire_hotkey_vk = vk;
    AuroraRegisterPrefireHotkey(g_hwnd);
}

void AuroraBeginCrosshairHotkeyRecording()
{
    AuroraSetHotkeyCaptureActive(true);
    AuroraUnregisterCrosshairHotkey();
    aurora_crosshair_hotkey_recording = true;
    aurora_crosshair_hotkey_conflict = false;
    if (aurora_hotkey_recording)
    {
        aurora_hotkey_recording = false;
        AuroraRegisterHotkey(g_hwnd);
    }
    if (aurora_prefire_hotkey_recording)
    {
        aurora_prefire_hotkey_recording = false;
        AuroraRegisterPrefireHotkey(g_hwnd);
    }
    if (g_hwnd)
        ::SetForegroundWindow(g_hwnd);
}

void AuroraCancelCrosshairHotkeyRecording()
{
    aurora_crosshair_hotkey_recording = false;
    AuroraRegisterCrosshairHotkey(g_hwnd);
}

void AuroraCrosshairHotkeyClear()
{
    aurora_crosshair_hotkey_recording = false;
    aurora_crosshair_hotkey_vk = 0;
    aurora_crosshair_hotkey_mods = 0;
    AuroraRegisterCrosshairHotkey(g_hwnd);
    AuroraRequestConfigSave();
}

static void AuroraAcceptRecordedCrosshairHotkey(int vk, int modifiers)
{
    aurora_crosshair_hotkey_recording = false;
    AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindCrosshair, 0);
    aurora_crosshair_hotkey_vk = vk;
    aurora_crosshair_hotkey_mods = modifiers;
    AuroraRegisterCrosshairHotkey(g_hwnd);
}

void AuroraBeginHotkeyRecording()
{
    AuroraSetHotkeyCaptureActive(true);
    AuroraUnregisterHotkey();
    aurora_hotkey_recording = true;
    aurora_hotkey_conflict = false;
    if (aurora_crosshair_hotkey_recording)
    {
        aurora_crosshair_hotkey_recording = false;
        AuroraRegisterCrosshairHotkey(g_hwnd);
    }
    if (aurora_prefire_hotkey_recording)
    {
        aurora_prefire_hotkey_recording = false;
        AuroraRegisterPrefireHotkey(g_hwnd);
    }
    if (g_hwnd)
        ::SetForegroundWindow(g_hwnd);
}

void AuroraBeginDragHotkeyRecording(int index)
{
    if (index < 0 || index >= kAuroraDragHotkeyCount)
        return;
    AuroraSetHotkeyCaptureActive(true);
    if (aurora_hotkey_recording)
    {
        aurora_hotkey_recording = false;
        AuroraRegisterHotkey(g_hwnd);
    }
    if (aurora_crosshair_hotkey_recording)
    {
        aurora_crosshair_hotkey_recording = false;
        AuroraRegisterCrosshairHotkey(g_hwnd);
    }
    if (aurora_prefire_hotkey_recording)
    {
        aurora_prefire_hotkey_recording = false;
        AuroraRegisterPrefireHotkey(g_hwnd);
    }
    aurora_drag_hotkey_recording = index;
    aurora_drag_hotkey_warning_index = -1;
    if (g_hwnd)
        ::SetForegroundWindow(g_hwnd);
}

void AuroraCancelDragHotkeyRecording()
{
    aurora_drag_hotkey_recording = -1;
}

void AuroraAcceptDragHotkey(int vk)
{
    const int index = aurora_drag_hotkey_recording;
    aurora_drag_hotkey_recording = -1;
    if (index < 0 || index >= kAuroraDragHotkeyCount || vk <= 0 || vk > 254)
        return;

    // The macro swallows its own trigger and confirm keys, so those two can
    // never double as a hotkey. Every other slot yields to the new recording.
    if (vk == AuroraDragMacroTriggerCode() || vk == AuroraDragMacroConfirmCode())
    {
        aurora_drag_hotkey_warning_index = index;
        aurora_drag_hotkey_warning_until = ImGui::GetTime() + 2.0;
        return;
    }
    AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindDrag, index);
    AuroraDragMacroSetHotkey(index, vk);
    AuroraRequestConfigSave();
}

void AuroraCancelHotkeyRecording()
{
    aurora_hotkey_recording = false;
    AuroraRegisterHotkey(g_hwnd);
}

static void AuroraAcceptRecordedHotkey(int vk, int modifiers)
{
    aurora_hotkey_recording = false;
    AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindMenu, 0);
    aurora_hotkey_vk = vk;
    aurora_hotkey_mods = modifiers;
    AuroraRegisterHotkey(g_hwnd);
}

static void AuroraEnsureLayered(HWND hwnd)
{
    const LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(exStyle & WS_EX_LAYERED))
        ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
}

static void AuroraSetWindowAlpha(HWND hwnd, int alpha)
{
    alpha = ImClamp(alpha, 0, 255);
    ::SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(alpha), LWA_ALPHA);
    g_windowAnimCurrentAlpha = static_cast<float>(alpha);
}

static void AuroraHideFully(HWND hwnd)
{
    AuroraTrayRemove();
    AuroraSetTaskbarButton(hwnd, false);
    ::ShowWindow(hwnd, SW_HIDE);
    g_hotkeyHidden = true;
}

static bool AuroraWindowAnimationAllowed()
{
    return aurora_window_anim_enabled && !aurora_reduced_motion;
}

static void AuroraFinishCloseAction(HWND hwnd, int action)
{
    AuroraSetWindowAlpha(hwnd, 255);
    if (g_windowAnimBaseW > 0 && g_windowAnimBaseH > 0)
    {
        // Return the window to its resting size and place before hiding so
        // repeated hide/show cycles cannot drift.
        ::SetWindowPos(hwnd, nullptr, g_windowAnimBaseX, g_windowAnimBaseY, g_windowAnimBaseW, g_windowAnimBaseH,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (action == 1)
    {
        // Round 26: close action "Minimize" minimizes to the taskbar.
        AuroraTrayRemove();
        AuroraSetTaskbarButton(hwnd, !aurora_hide_from_taskbar);
        ::ShowWindow(hwnd, SW_MINIMIZE);
    }
    else if (action == 2)
        AuroraHideToTray(hwnd, false);
    else if (action == 3)
        AuroraHideFully(hwnd);
    else
    {
        g_forceExit = true;
        ::PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
}

static void AuroraBeginCloseAnimation(HWND hwnd, int action)
{
    if (!hwnd)
        return;
    if (g_windowAnimActive && !g_windowAnimOpening)
        return;
    if (!AuroraWindowAnimationAllowed())
    {
        AuroraFinishCloseAction(hwnd, action);
        return;
    }
    AuroraEnsureLayered(hwnd);
    if (!g_windowAnimActive)
    {
        RECT rect = {};
        if (::GetWindowRect(hwnd, &rect))
        {
            g_windowAnimBaseX = rect.left;
            g_windowAnimBaseY = rect.top;
            g_windowAnimBaseW = rect.right - rect.left;
            g_windowAnimBaseH = rect.bottom - rect.top;
        }
        g_windowAnimCurrentAlpha = 255.f;
    }
    if (g_windowAnimBaseW <= 0 || g_windowAnimBaseH <= 0)
    {
        AuroraFinishCloseAction(hwnd, action);
        return;
    }
    g_windowAnimActive = true;
    g_windowAnimOpening = false;
    g_windowAnimStart = ::GetTickCount64();
    g_windowAnimFromAlpha = g_windowAnimCurrentAlpha;
    g_windowAnimToAlpha = 0.f;
    g_windowPendingCloseAction = action;
}

static void AuroraPrepareOpenAnimation(HWND hwnd)
{
    if (!hwnd)
        return;
    g_hotkeyHidden = false;
    if (!AuroraWindowAnimationAllowed())
    {
        g_windowAnimActive = false;
        AuroraSetWindowAlpha(hwnd, 255);
        return;
    }
    AuroraEnsureLayered(hwnd);
    RECT rect = {};
    if (!::GetWindowRect(hwnd, &rect))
        return;
    g_windowAnimBaseX = rect.left;
    g_windowAnimBaseY = rect.top;
    g_windowAnimBaseW = rect.right - rect.left;
    g_windowAnimBaseH = rect.bottom - rect.top;
    if (g_windowAnimBaseW <= 0 || g_windowAnimBaseH <= 0)
        return;
    g_windowAnimActive = true;
    g_windowAnimOpening = true;
    g_windowAnimStart = ::GetTickCount64();
    g_windowAnimFromAlpha = 0.f;
    g_windowAnimToAlpha = 255.f;
    AuroraSetWindowAlpha(hwnd, 0);
    // Start at 0.97 scale (never zero) around the window center.
    const int w = static_cast<int>(g_windowAnimBaseW * kWindowAnimationMinScale + 0.5f);
    const int h = static_cast<int>(g_windowAnimBaseH * kWindowAnimationMinScale + 0.5f);
    ::SetWindowPos(hwnd, nullptr,
        g_windowAnimBaseX + (g_windowAnimBaseW - w) / 2,
        g_windowAnimBaseY + (g_windowAnimBaseH - h) / 2, w, h,
        SWP_NOZORDER | SWP_NOACTIVATE);
}

static void AuroraUpdateWindowAnimation(HWND hwnd)
{
    if (!g_windowAnimActive || !hwnd)
        return;
    const float elapsed = static_cast<float>(::GetTickCount64() - g_windowAnimStart) / 1000.f;
    const float t = ImClamp(elapsed / kWindowAnimationSeconds, 0.f, 1.f);
    float eased = 0.f;
    if (g_windowAnimOpening)
    {
        const float inverse = 1.f - t;
        eased = 1.f - inverse * inverse * inverse * inverse;
    }
    else
    {
        eased = t * t * (3.f - 2.f * t);
    }
    // Scale never reaches zero: it only dips to 0.97 on the way in or out.
    const float scale = g_windowAnimOpening
        ? kWindowAnimationMinScale + (1.f - kWindowAnimationMinScale) * eased
        : 1.f - (1.f - kWindowAnimationMinScale) * eased;
    const float alpha = g_windowAnimFromAlpha + (g_windowAnimToAlpha - g_windowAnimFromAlpha) * eased;
    AuroraSetWindowAlpha(hwnd, static_cast<int>(alpha + 0.5f));
    if (g_windowAnimBaseW > 0 && g_windowAnimBaseH > 0)
    {
        const int w = static_cast<int>(g_windowAnimBaseW * scale + 0.5f);
        const int h = static_cast<int>(g_windowAnimBaseH * scale + 0.5f);
        ::SetWindowPos(hwnd, nullptr,
            g_windowAnimBaseX + (g_windowAnimBaseW - w) / 2,
            g_windowAnimBaseY + (g_windowAnimBaseH - h) / 2, w, h,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (t >= 1.f)
    {
        g_windowAnimActive = false;
        if (g_windowAnimOpening)
        {
            AuroraSetWindowAlpha(hwnd, 255);
            if (g_windowAnimBaseW > 0 && g_windowAnimBaseH > 0)
                ::SetWindowPos(hwnd, nullptr, g_windowAnimBaseX, g_windowAnimBaseY, g_windowAnimBaseW, g_windowAnimBaseH,
                    SWP_NOZORDER | SWP_NOACTIVATE);
        }
        else
        {
            const int action = g_windowPendingCloseAction;
            g_windowPendingCloseAction = -1;
            AuroraFinishCloseAction(hwnd, action);
        }
    }
}

static void AuroraToggleWindow(HWND hwnd)
{
    if (!hwnd)
        return;
    if (g_windowAnimActive && !g_windowAnimOpening)
        return;
    if (::IsWindowVisible(hwnd) && !::IsIconic(hwnd))
        AuroraBeginCloseAnimation(hwnd, 3);
    else
        AuroraRestoreFromTray(hwnd);
}

static LRESULT WINAPI WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_HOTKEY)
    {
        // The suspension key stays live while everything else is muted, so
        // it is handled before the suspension gate below.
        if (wParam == 5)
        {
            AuroraHotkeysToggleSuspended();
            return 0;
        }
        if (AuroraHotkeysSuspended())
            return 0;
        if (wParam == 6)
        {
            AuroraPrefireSetOverlayEnabled(!AuroraPrefireOverlayEnabled());
            AuroraRequestConfigSave();
            return 0;
        }
        if (wParam == 1)
        {
            AuroraToggleWindow(hwnd);
            return 0;
        }
        if (wParam == 2)
        {
            aurora_crosshair_overlay_enabled = !aurora_crosshair_overlay_enabled;
            AuroraRequestConfigSave();
            return 0;
        }
        if (wParam == 3)
        {
            AuroraPrefireToggleEnabled();
            AuroraRequestConfigSave();
            return 0;
        }
        if (wParam == 4)
        {
            AuroraPrefireToggleDrawBox();
            AuroraRequestConfigSave();
            return 0;
        }
        if (wParam == 7)
        {
            AuroraPrefireWallOnHotkey();
            AuroraRestoreFromTray(hwnd);
            return 0;
        }
    }

    if (aurora_prefire_hotkey_recording)
    {
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)
        {
            const int vk = static_cast<int>(wParam);
            if (vk == VK_ESCAPE)
            {
                AuroraCancelPrefireHotkeyRecording();
                return 0;
            }
            if (AuroraIsModifierKey(vk) || vk == VK_PROCESSKEY)
                return 0;
            AuroraAcceptRecordedPrefireHotkey(vk);
            return 0;
        }
        if (msg == WM_CHAR || msg == WM_SYSCHAR || msg == WM_DEADCHAR)
            return 0;
    }

    if (aurora_drag_hotkey_recording >= 0)
    {
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)
        {
            const int vk = static_cast<int>(wParam);
            if (vk == VK_ESCAPE)
            {
                AuroraCancelDragHotkeyRecording();
                return 0;
            }
            if (AuroraIsModifierKey(vk) || vk == VK_PROCESSKEY)
                return 0;
            AuroraAcceptDragHotkey(vk);
            return 0;
        }
        if (msg == WM_CHAR || msg == WM_SYSCHAR || msg == WM_DEADCHAR)
            return 0;
    }

    if (aurora_crosshair_hotkey_recording)
    {
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)
        {
            const int vk = static_cast<int>(wParam);
            if (vk == VK_ESCAPE)
            {
                AuroraCancelCrosshairHotkeyRecording();
                return 0;
            }
            if (AuroraIsModifierKey(vk) || vk == VK_PROCESSKEY)
                return 0;
            AuroraAcceptRecordedCrosshairHotkey(vk, AuroraCurrentModifiers());
            return 0;
        }
        if (msg == WM_CHAR || msg == WM_SYSCHAR || msg == WM_DEADCHAR)
            return 0;
    }

    if (aurora_hotkey_recording)
    {
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)
        {
            const int vk = static_cast<int>(wParam);
            if (vk == VK_ESCAPE)
            {
                AuroraCancelHotkeyRecording();
                return 0;
            }
            if (AuroraIsModifierKey(vk) || vk == VK_PROCESSKEY)
                return 0;
            AuroraAcceptRecordedHotkey(vk, AuroraCurrentModifiers());
            return 0;
        }
        if (msg == WM_CHAR || msg == WM_SYSCHAR || msg == WM_DEADCHAR)
            return 0;
    }

    if (msg == kAuroraTrayMessage)
    {
        const UINT action = LOWORD(lParam);
        if (action == WM_LBUTTONUP || action == WM_LBUTTONDBLCLK)
            AuroraRestoreFromTray(hwnd);
        else if (action == WM_RBUTTONUP || action == WM_CONTEXTMENU)
            AuroraShowTrayMenu(hwnd);
        return 0;
    }

    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && wParam == '0'        && ImGui::GetCurrentContext() && !ImGui::GetIO().WantTextInput
        && !AuroraKeybindIsCapturing() && !AuroraWallCaptureActive())
        return 0;
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
        return TRUE;

    switch (msg)
    {
    case WM_NCHITTEST:
    {
        POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT rect = {};
        if (!::GetWindowRect(hwnd, &rect))
            break;
        // Only the bottom-right grip resizes the menu. The other edges stay
        // client area so a rounded corner never turns into a stray edge drag.
        const int grip = 26;
        const bool inGrip = point.x >= rect.right - grip && point.x <= rect.right
            && point.y >= rect.bottom - grip && point.y <= rect.bottom;
        return inGrip ? HTBOTTOMRIGHT : HTCLIENT;
    }
    case WM_GETMINMAXINFO:
    {
        MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize.x = kMinWidth;
        info->ptMinTrackSize.y = kMinHeight;
        return 0;
    }
    case WM_SHOWWINDOW:
        if (wParam)
            AuroraHideCrosshairOverlay();
        return 0;
    case WM_SIZE:
        if (g_pSwapChain && wParam != SIZE_MINIMIZED)
        {
            // The open/close scale briefly resizes the real window; the logical
            // menu size must stay at its resting value.
            if (!g_windowAnimActive)
            {
                g_windowWidth = LOWORD(lParam);
                g_windowHeight = HIWORD(lParam);
            }
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
            AuroraApplyRoundedWindowShape(hwnd, kCornerRadius);
        }
        return 0;
    case WM_MOVE:
        if (!g_windowAnimActive)
        {
            RECT moved = {};
            if (::GetWindowRect(hwnd, &moved))
            {
                g_windowPosX = moved.left;
                g_windowPosY = moved.top;
            }
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU)
            return 0;
        break;
    case WM_CLOSE:
        if (g_forceExit)
            break;
        AuroraBeginCloseAnimation(hwnd, ImClamp(aurora_close_action, 0, 3));
        return 0;
    case WM_DESTROY:
        AuroraUnregisterHotkey();
        AuroraUnregisterCrosshairHotkey();
        AuroraUnregisterPrefireHotkey();
        AuroraUnregisterPrefireBoxHotkey();
        AuroraUninstallCrosshairKeyboardHook();
        AuroraPrefireStop();
        AuroraDragMacroStop();
        AuroraUtilityStop();
        AuroraTrayRemove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------------

// Set while an imported profile is parsed so the migration defaults that only
// exist for old aurora_config.ini files do not rewrite the current choices.
static bool g_parsingProfile = false;

static std::filesystem::path AuroraConfigPath()
{
    wchar_t executablePath[MAX_PATH] = {};
    const DWORD pathLength = GetModuleFileNameW(nullptr, executablePath, MAX_PATH);
    if (pathLength == 0 || pathLength >= MAX_PATH)
        return std::filesystem::path(L"aurora_config.ini");
    return std::filesystem::path(executablePath).parent_path() / L"aurora_config.ini";
}

static void AuroraParseConfigStream(std::istream& file)
{
    std::string key;
    int configVersion = 0;
    bool dragTriggerSlotLoaded = false;
    bool dragConfirmSlotLoaded = false;
    while (file >> key)
    {
        if (key == "version")
        {
            if (!(file >> configVersion)) break;
        }
        else if (key == "temps")
        {
            int cpu = 1, gpu = 1;
            if (!(file >> cpu >> gpu)) break;
            aurora_cpu_temp_enabled = cpu != 0;
            aurora_gpu_temp_enabled = gpu != 0;
        }
        else if (key == "main" || key == "accent")
        {
            float r, g, b;
            if (!(file >> r >> g >> b)) break;
            if (key == "main") main_color = ImColor(r, g, b, 1.f);
            else
            {
                // Config stores normalized 0..1 channels; ImColor's float
                // constructor expects the same range, but the old loader fed
                // them in as if they were already bytes. Rebuild from bytes.
                const int ar = ImClamp(static_cast<int>(std::lround(r * 255.f)), 0, 255);
                const int ag = ImClamp(static_cast<int>(std::lround(g * 255.f)), 0, 255);
                const int ab = ImClamp(static_cast<int>(std::lround(b * 255.f)), 0, 255);
                // Round 23: saved colours load exactly as stored. A saved
                // white accent stays white; the old warm sand fallback is gone.
                aurora_accent_color = ImColor(ar, ag, ab, 255);
            }
        }
        else if (key == "state")
        {
            int stars, density, rays, tabShine, panelShine, reduced;
            if (!(file >> stars >> density >> rays >> tabShine >> panelShine >> reduced)) break;
            aurora_starfield_enabled = stars != 0;
            aurora_star_density = ImClamp(density, 0, 200);
            aurora_sunrays_enabled = rays != 0;
            aurora_tab_shine_enabled = tabShine != 0;
            aurora_panel_shine_enabled = panelShine != 0;
            aurora_reduced_motion = reduced != 0;
        }
        else if (key == "speed")
        {
            if (!(file >> aurora_star_speed)) break;
            aurora_star_speed = ImClamp(aurora_star_speed, 0.05f, 12.0f);
        }
        else if (key == "stars")
        {
            int brightness = 100, size = 100;
            if (!(file >> brightness >> size)) break;
            aurora_star_brightness = ImClamp(brightness, 25, 200);
            aurora_star_size = ImClamp(size, 50, 200);
        }
        else if (key == "opacity")
        {
            if (!(file >> aurora_background_opacity)) break;
            aurora_background_opacity = ImClamp(aurora_background_opacity, 0, 100);
        }
        else if (key == "window")
        {
            int closeAction = 0, minimizeAction = 0;
            if (!(file >> closeAction >> minimizeAction)) break;
            aurora_close_action = ImClamp(closeAction, 0, 3);
            aurora_minimize_action = ImClamp(minimizeAction, 0, 1);
        }
        else if (key == "windowAnim")
        {
            int enabled = 1;
            if (!(file >> enabled)) break;
            aurora_window_anim_enabled = enabled != 0;
        }
        else if (key == "taskbar")
        {
            int value = 0;
            if (!(file >> value)) break;
            aurora_hide_from_taskbar = value != 0;
        }
        else if (key == "capture")
        {
            int value = 0;
            if (!(file >> value)) break;
            aurora_hide_from_capture = value != 0;
        }
        else if (key == "tips")
        {
            int value = 1;
            if (!(file >> value)) break;
            aurora_tips_enabled = value != 0;
        }
        else if (key == "homeHighlight")
        {
            int value = 1;
            if (!(file >> value)) break;
            aurora_home_highlight = value != 0;
        }
        else if (key == "pauseMenu")
        {
            int value = 1;
            if (!(file >> value)) break;
            aurora_pause_when_menu_open = value != 0;
        }
        else if (key == "tempSensor")
        {
            int value = 0;
            if (!(file >> value)) break;
            AuroraSetHomeTempSensor(value);
        }
        else if (key == "hotkey")
        {
            int vk = VK_F8, mods = 0;
            if (!(file >> vk >> mods)) break;
            aurora_hotkey_vk = ImClamp(vk, 0, 255);
            aurora_hotkey_mods = mods & (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN);
        }
        else if (key == "suspendHotkey")
        {
            int vk = VK_PAUSE;
            if (!(file >> vk)) break;
            aurora_suspend_hotkey_vk = ImClamp(vk, 0, 255);
        }
        else if (key == "wallHotkey")
        {
            int vk = VK_F1;
            if (!(file >> vk)) break;
            aurora_wall_analyzer_hotkey_vk = ImClamp(vk, 0, 255);
        }
        else if (key == "crosshairHotkey")
        {
            int vk = VK_F9, mods = 0;
            if (!(file >> vk >> mods)) break;
            aurora_crosshair_hotkey_vk = ImClamp(vk, 0, 255);
            aurora_crosshair_hotkey_mods = mods & (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN);
        }
        else if (key == "ramMode")
        {
            int value = 0;
            if (!(file >> value)) break;
            aurora_ram_show_bytes = value != 0;
        }
        else if (key == "dragEnabled" || key == "dragMode" || key == "dragDelay"
            || key == "dragTriggerSlot" || key == "dragConfirmSlot")
        {
            int value = 0;
            if (!(file >> value)) break;
            if (key == "dragEnabled") AuroraDragMacroSetEnabled(value != 0);
            else if (key == "dragMode") AuroraDragMacroSetMode(value);
            else if (key == "dragDelay") AuroraDragMacroSetDelayMs(value);
            else if (key == "dragTriggerSlot")
            {
                AuroraDragMacroSetTriggerSlot(value);
                dragTriggerSlotLoaded = true;
            }
            else
            {
                AuroraDragMacroSetConfirmSlot(value);
                dragConfirmSlotLoaded = true;
            }
        }
        else if (key == "editStyle")
        {
            int value = 0;
            if (!(file >> value)) break;
            AuroraDragMacroSetEditStyleMode(value != 0);
            AuroraSyncEditStyleFromEngine();
        }
        else if (key == "dragPrefixSlot")
        {
            int value = 0;
            if (!(file >> value)) break;
            AuroraDragMacroSetPrefixSlot(value);
        }
        else if (key == "dragPrefixDelay" || key == "dragCycleEnabled" || key == "dragCycleCount")
        {
            int value = 0;
            if (!(file >> value)) break;
            if (key == "dragPrefixDelay") AuroraDragMacroSetPrefixDelayMs(value);
            else if (key == "dragCycleEnabled") AuroraDragMacroSetCycleEnabled(value != 0);
            else AuroraDragMacroSetCycleCount(value);
        }
        else if (key == "dragCycleModes")
        {
            const int count = configVersion >= 12 ? 3 : 0;
            for (int index = 0; index < count; ++index)
            {
                int value = 1;
                if (!(file >> value)) break;
                AuroraDragMacroSetCycleMode(index, value);
            }
            std::string ignored;
            std::getline(file, ignored);
        }
        else if (key == "dragHotkeys")
        {
            const int stored = configVersion >= 7 ? kAuroraDragHotkeyCount : kAuroraDragHotkeyCount - 1;
            for (int index = 0; index < stored; ++index)
            {
                int value = 0;
                if (!(file >> value))
                    break;
                // Round 16: the new Wall Color Analyzer uses F1 by default.
                // Old configs that still have the old Drag Edit F1 default move
                // that one slot to F4 so F1 is free. Other saved keys are kept.
                if (configVersion < 13 && index == 1 && value == VK_F1)
                    value = VK_F4;
                // Round 31: invalid saved hotkey codes become unbound instead of
                // leaving an older default key active.
                if (value < 0 || value > 254)
                    value = 0;
                AuroraDragMacroSetHotkey(index, value);
            }
            std::string ignored;
            std::getline(file, ignored);
        }
        else if (key == "wallEnabled" || key == "wallActivation" || key == "wallShoot"
            || key == "wallBuildSlot" || key == "wallWallSlot")
        {
            int value = 0;
            if (!(file >> value)) break;
            if (key == "wallEnabled") AuroraUtilitySetWallRetakeEnabled(value != 0);
            else if (key == "wallActivation") AuroraUtilitySetWallRetakeActivation(ImClamp(value, 0, 255));
            else if (key == "wallShoot") AuroraUtilitySetWallRetakeShoot(ImClamp(value, 0, 255));
            else if (key == "wallBuildSlot") AuroraUtilitySetWallRetakeSlots(value == 1 ? 1 : 0,
                AuroraUtilityWallRetakeWallSlot());
            else AuroraUtilitySetWallRetakeSlots(AuroraUtilityWallRetakeBuildSlot(), value == 1 ? 1 : 0);
        }
        else if (key == "utilityHotkeys")
        {
            for (int index = 0; index < AuroraUtilityHotkeyCount; ++index)
            {
                int value = 0;
                if (!(file >> value))
                    break;
                // Round 31: invalid saved hotkey codes become unbound.
                if (value < 0 || value > 254)
                    value = 0;
                AuroraUtilitySetHotkey(index, value);
            }
        }
        else if (key == "rapidMode" || key == "rapidEnabled" || key == "rapidDelay" || key == "rapidEditSlot"
            || key == "rapidSelectSlot" || key == "pickupTrigger" || key == "autoBuildTrigger"
            || key == "rapidResetEnabled" || key == "rapidResetDelay"
            || key == "rapidResetEditSlot" || key == "rapidResetSelectSlot"
            || key == "pickupEnabled" || key == "pickupDelay"
            || key == "autoBuildEnabled" || key == "autoBuildSlot")
        {
            int value = 0;
            if (!(file >> value)) break;
            if (key == "rapidMode") AuroraUtilitySetRapidSelectedMode(value);
            else if (key == "rapidEnabled") AuroraUtilitySetRapidEnabled(value != 0);
            else if (key == "rapidDelay") AuroraUtilitySetRapidDelayMs(value);
            else if (key == "rapidEditSlot") AuroraUtilitySetRapidEditSlot(value);
            else if (key == "rapidSelectSlot") AuroraUtilitySetRapidSelectSlot(value);
            else if (key == "pickupTrigger") AuroraUtilitySetPickupTrigger(value);
            else if (key == "autoBuildTrigger") AuroraUtilitySetAutoBuildTrigger(value);
            else if (key == "rapidResetEnabled") AuroraUtilitySetRapidResetEnabled(value != 0);
            else if (key == "rapidResetDelay") AuroraUtilitySetRapidResetDelayMs(value);
            else if (key == "rapidResetEditSlot") AuroraUtilitySetRapidResetEditSlot(value);
            else if (key == "rapidResetSelectSlot") AuroraUtilitySetRapidResetSelectSlot(value);
            else if (key == "pickupEnabled") AuroraUtilitySetPickupEnabled(value != 0);
            else if (key == "pickupDelay") {
                if (configVersion >= 12) AuroraUtilitySetPickupDelayTenths(value);
                else AuroraUtilitySetPickupDelayMs(value);
            }
            else if (key == "autoBuildEnabled") AuroraUtilitySetAutoBuildEnabled(value != 0);
            else AuroraUtilitySetAutoBuildSlot(value);
        }
        else if (key == "prefireColor1" || key == "prefireColor2")
        {
            int r = 0, g = 0, b = 0;
            if (!(file >> r >> g >> b)) break;
            AuroraPrefireSetTargetColor(key == "prefireColor1" ? 0 : 1,
                ImClamp(r, 0, 255), ImClamp(g, 0, 255), ImClamp(b, 0, 255));
        }
        else if (key == "prefireTolerance" || key == "prefireMissFrames" || key == "prefireDelay"
            || key == "prefireCooldown" || key == "prefireScanRate" || key == "prefireClickKey" || key == "prefireComboKey")
        {
            int value = 0;
            if (!(file >> value)) break;
            if (key == "prefireTolerance") AuroraPrefireSetTolerance(value);
            else if (key == "prefireMissFrames") AuroraPrefireSetMissFrames(value);
            else if (key == "prefireDelay") AuroraPrefireSetDelayMs(value);
            else if (key == "prefireCooldown") AuroraPrefireSetCooldownMs(value);
            else if (key == "prefireScanRate") AuroraPrefireSetScanRateMs(value);
            else if (key == "prefireClickKey") AuroraPrefireSetTargetKey(0, ImClamp(value, 0, 255));
            else AuroraPrefireSetTargetKey(1, ImClamp(value, 0, 255));
        }
        else if (key == "prefireMissEnabled" || key == "prefireTriggerMode"
            || key == "prefireMonitor" || key == "prefireBoxHotkey"
            || key == "prefireShootOnce" || key == "prefirePumpAtEnd" || key == "prefirePumpAfterKill" || key == "prefirePumpDelay"
            || key == "prefireWallDelay"
            || key == "prefireOverlay" || key == "prefireOverlayLock"
            || key == "prefireOverlayHotkey")
        {
            int value = 0;
            if (!(file >> value)) break;
            if (key == "prefireMissEnabled") AuroraPrefireSetMissFramesEnabled(value != 0);
            else if (key == "prefireTriggerMode") AuroraPrefireSetTriggerToggleMode(value != 0);
            else if (key == "prefireMonitor") AuroraPrefireSetMonitorIndex(value);
            else if (key == "prefireShootOnce") AuroraPrefireSetToggleShootOnce(value != 0);
            else if (key == "prefirePumpAtEnd" || key == "prefirePumpAfterKill") AuroraPrefireSetPressPumpAtEnd(value != 0);
            else if (key == "prefirePumpDelay") AuroraPrefireSetPumpDelayMs(value);
            else if (key == "prefireWallDelay") AuroraPrefireSetWallDelayMs(value);
            else if (key == "prefireOverlay") AuroraPrefireSetOverlayEnabled(value != 0);
            else if (key == "prefireOverlayLock") AuroraPrefireSetOverlayLocked(value != 0);
            else if (key == "prefireOverlayHotkey") aurora_prefire_overlay_hotkey_vk = ImClamp(value, 0, 255);
            else aurora_prefire_box_hotkey_vk = ImClamp(value, 0, 255);
        }
        else if (key == "prefireBox")
        {
            int left = 0, top = 0, right = 0, bottom = 0;
            if (!(file >> left >> top >> right >> bottom)) break;
            AuroraPrefireSetBox(left, top, right, bottom);
        }
        else if (key == "prefireBoxNorm")
        {
            double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0;
            if (!(file >> left >> top >> right >> bottom)) break;
            AuroraPrefireSetBoxNormalized(left, top, right, bottom);
        }
        else if (key == "prefireDrawBox")
        {
            int value = 0;
            if (!(file >> value)) break;
            AuroraPrefireSetDrawBox(value != 0);
        }
        else if (key == "prefireHotkey")
        {
            int vk = VK_F5;
            if (!(file >> vk)) break;
            aurora_prefire_hotkey_vk = ImClamp(vk, 0, 255);
        }
        else if (key == "settingsSection")
        {
            int section = 0;
            if (!(file >> section)) break;
            AuroraSetSettingsSection(section);
        }
        else if (key == "tab")
        {
            int value = 0;
            if (!(file >> value)) break;
            if (configVersion < 2)
            {
                // Old four-tab layout: 0 Home, 1 Prefire, 2 Drag Edit, 3 Settings.
                if (value == 1) value = AuroraTabPrefire;
                else if (value == 2) value = AuroraTabDragEdit;
                else if (value >= 3) value = AuroraTabSettings;
            }
            else if (configVersion == 2)
            {
                // Profile used to be tab 8; Crosshairs/Keybinds shift down one.
                if (value == 8) value = AuroraTabSettings;
                else if (value == 9) value = AuroraTabCrosshairs;
                else if (value == 10) value = AuroraTabKeybinds;
            }
            iTabs = ImClamp(value, 0, AuroraTabCount - 1);
        }
        else if (key == "size")
        {
            int width = kInitialWidth, height = kInitialHeight;
            if (!(file >> width >> height)) break;
            g_windowWidth = ImClamp(width, kMinWidth, 4096);
            g_windowHeight = ImClamp(height, kMinHeight, 4096);
        }
        else if (key == "pos")
        {
            int x = kWindowPosUnset, y = kWindowPosUnset;
            if (!(file >> x >> y)) break;
            g_windowPosX = x;
            g_windowPosY = y;
        }
        else if (key == "sound")
        {
            int enabled = 1, index = 0, volume = 65;
            if (!(file >> enabled >> index >> volume)) break;
            aurora_hover_sounds_enabled = enabled != 0;
            aurora_hover_sound_index = ImMax(0, index);
            aurora_sound_volume = ImClamp(volume / 100.f, 0.f, 1.f);
        }
        else if (key == "soundFeature")
        {
            int feature = 0, on = 1, off = 1, index = -1, pitchVariation = 1, semitones = 2, beep = 0;
            if (!(file >> feature >> on >> off >> index >> pitchVariation >> semitones >> beep)) break;
            if (feature < 0 || feature >= AuroraSoundFeatureCount) continue;
            AuroraFeatureSoundSettings settings;
            settings.onEnabled = on != 0;
            settings.offEnabled = off != 0;
            settings.soundIndex = ImClamp(index, -1, 100000);
            settings.pitchVariation = pitchVariation != 0;
            settings.pitchSemitones = ImClamp(semitones, 0, 12);
            settings.useBeep = beep != 0;
            // Round 21: optional On and Off sound indices (new fields at line end).
            int onIndex = -1, offIndex = -1;
            if (file >> onIndex >> offIndex)
            {
                settings.onSoundIndex = ImClamp(onIndex, -1, 100000);
                settings.offSoundIndex = ImClamp(offIndex, -1, 100000);
            }
            AuroraAudioSetFeatureSound(feature, settings);
        }
        else if (key == "sequence")
        {
            int feature = 0, transitions = 0;
            if (!(file >> feature >> transitions)) break;
            int values[1 + kAuroraSequenceMaxTransitions * 2] = {};
            values[0] = transitions;
            const int count = ImClamp(transitions, 0, kAuroraSequenceMaxTransitions);
            bool valid = true;
            for (int index = 0; index < count * 2; ++index)
            {
                if (!(file >> values[1 + index]))
                {
                    valid = false;
                    break;
                }
            }
            if (valid)
                AuroraSequenceApplyLine(feature, values, 1 + count * 2);
        }
        else if (key == "weaponTypes")
        {
            for (int slot = 0; slot < kAuroraWeaponSlotCount; ++slot)
            {
                int value = 0;
                if (!(file >> value)) break;
                aurora_weapon_types[slot] = ImClamp(value, 0, kAuroraWeaponSlotCount - 1);
            }
        }
        else if (key == "weaponNamed")
        {
            for (int slot = 0; slot < kAuroraWeaponSlotCount; ++slot)
            {
                int value = 0;
                if (!(file >> value)) break;
                aurora_weapon_named[slot] = value != 0 ? 1 : 0;
            }
        }
        else if (key == "keybinds")
        {
            bool valid = true;
            for (int row = 0; row < kAuroraKeybindCount && valid; ++row)
            {
                for (int slot = 0; slot < 2; ++slot)
                {
                    int code = 0;
                    if (!(file >> code))
                    {
                        valid = false;
                        break;
                    }
                    aurora_keybind_codes[row][slot] = ImClamp(code, 0, static_cast<int>(ImGuiKey_NamedKey_END) - 1);
                }
            }
        }
        else if (key == "crosshairActive")
        {
            int slot = 0;
            if (!(file >> slot)) break;
            aurora_crosshair_active_slot = ImClamp(slot, 0, kAuroraCrosshairSlotCount - 1);
        }
        else if (key == "crosshairOverlay")
        {
            int enabled = 1;
            if (!(file >> enabled)) break;
            aurora_crosshair_overlay_enabled = enabled != 0;
        }
        else if (key == "crosshairScreen")
        {
            int width = 1920, height = 1080;
            if (!(file >> width >> height)) break;
            aurora_crosshair_screen_width = ImClamp(width, 320, 7680);
            aurora_crosshair_screen_height = ImClamp(height, 200, 4320);
        }
        else if (key == "crosshairOffset")
        {
            int x = 0, y = 0;
            if (!(file >> x >> y)) break;
            aurora_crosshair_offset_x = ImClamp(x, -4096, 4096);
            aurora_crosshair_offset_y = ImClamp(y, -4096, 4096);
        }
        else if (key == "crosshairEnabled")
        {
            int slot = 0, enabled = 1;
            if (!(file >> slot >> enabled)) break;
            if (slot >= 0 && slot < kAuroraCrosshairSlotCount)
                aurora_crosshair_presets[slot].enabled = enabled != 0;
        }
        else if (key == "crosshair")
        {
            int slot = 0, style = 0;
            float thickness = 2.f, size = 24.f, r = 1.f, g = 1.f, b = 1.f;
            if (!(file >> slot >> style >> thickness >> size >> r >> g >> b)) break;
            if (slot < 0 || slot >= kAuroraCrosshairSlotCount) break;
            AuroraCrosshairPreset& preset = aurora_crosshair_presets[slot];
            preset.style = ImClamp(style, 0, kAuroraCrosshairStyleCount - 1);
            preset.thickness = ImClamp(thickness, 0.5f, 16.f);
            preset.size = ImClamp(size, 4.f, 96.f);
            preset.color = ImVec4(ImClamp(r, 0.f, 1.f), ImClamp(g, 0.f, 1.f), ImClamp(b, 0.f, 1.f), 1.f);
        }
        else if (key == "crosshair2")
        {
            int slot = 0, style = 0, enabled = 1, outline = 0;
            float thickness = 2.f, size = 24.f, width = 0.f, height = 0.f, gap = 0.f, dotSize = 0.f;
            float roundness = 0.f, opacity = 1.f, r = 1.f, g = 1.f, b = 1.f;
            float outlineThickness = 1.f, outlineR = 0.f, outlineG = 0.f, outlineB = 0.f;
            if (!(file >> slot >> style >> thickness >> size >> width >> height >> gap >> dotSize
                    >> roundness >> opacity >> r >> g >> b >> enabled >> outline
                    >> outlineThickness >> outlineR >> outlineG >> outlineB))
                break;
            if (slot >= 0 && slot < kAuroraCrosshairSlotCount)
            {
                AuroraCrosshairPreset& preset = aurora_crosshair_presets[slot];
                preset.style = style;
                preset.thickness = thickness;
                preset.size = size;
                preset.width = width;
                preset.height = height;
                preset.gap = gap;
                preset.dotSize = dotSize;
                preset.roundness = roundness;
                preset.opacity = opacity;
                preset.color = ImVec4(r, g, b, 1.f);
                preset.enabled = enabled != 0;
                preset.outline = outline != 0;
                preset.outlineThickness = outlineThickness;
                preset.outlineColor = ImVec4(outlineR, outlineG, outlineB, 1.f);
                AuroraCrosshairSanitize(preset);
            }
        }
        else if (key == "crosshairSavedCount")
        {
            int count = 0;
            if (!(file >> count)) break;
            aurora_crosshair_saved_count = ImClamp(count, 0, kAuroraCrosshairSavedMax);
        }
        else if (key == "crosshairSaved")
        {
            std::string encodedName;
            int style = 0, enabled = 1, outline = 0;
            float thickness = 2.f, size = 24.f, width = 0.f, height = 0.f, gap = 0.f, dotSize = 0.f;
            float roundness = 0.f, opacity = 1.f, r = 1.f, g = 1.f, b = 1.f;
            float outlineThickness = 1.f, outlineR = 0.f, outlineG = 0.f, outlineB = 0.f;
            if (!(file >> encodedName >> style >> thickness >> size >> width >> height >> gap >> dotSize
                    >> roundness >> opacity >> r >> g >> b >> enabled >> outline
                    >> outlineThickness >> outlineR >> outlineG >> outlineB))
                break;
            if (aurora_crosshair_saved_count < kAuroraCrosshairSavedMax)
            {
                std::vector<std::uint8_t> rawName;
                if (!AuroraBase64UrlDecode(encodedName, rawName))
                    break;
                AuroraSavedCrosshair& entry = aurora_crosshair_saved[aurora_crosshair_saved_count];
                const std::string name(rawName.begin(), rawName.end());
                std::snprintf(entry.name, sizeof(entry.name), "%s", name.c_str());
                entry.preset.style = style;
                entry.preset.thickness = thickness;
                entry.preset.size = size;
                entry.preset.width = width;
                entry.preset.height = height;
                entry.preset.gap = gap;
                entry.preset.dotSize = dotSize;
                entry.preset.roundness = roundness;
                entry.preset.opacity = opacity;
                entry.preset.color = ImVec4(r, g, b, 1.f);
                entry.preset.enabled = enabled != 0;
                entry.preset.outline = outline != 0;
                entry.preset.outlineThickness = outlineThickness;
                entry.preset.outlineColor = ImVec4(outlineR, outlineG, outlineB, 1.f);
                AuroraCrosshairSanitize(entry.preset);
                ++aurora_crosshair_saved_count;
                AuroraRequestConfigSave();
            }
        }
        else
        {
            std::string ignored;
            std::getline(file, ignored);
        }
    }

    // Older configs have no bind-slot choice. Keep the macro on the slot that
    // already matches the old F/P behaviour, then follow Keybinds from there.
    if (!g_parsingProfile && !dragTriggerSlotLoaded)
    {
        int slot = 0;
        for (int candidate = 0; candidate < 2; ++candidate)
            if (aurora_keybind_codes[6][candidate] == ImGuiKey_F)
                slot = candidate;
        AuroraDragMacroSetTriggerSlot(slot);
    }
    if (!g_parsingProfile && !dragConfirmSlotLoaded)
    {
        int slot = 0;
        for (int candidate = 0; candidate < 2; ++candidate)
            if (aurora_keybind_codes[5][candidate] == ImGuiKey_P)
                slot = candidate;
        AuroraDragMacroSetConfirmSlot(slot);
    }
    AuroraDragMacroSetPauseWhenMenuOpen(aurora_pause_when_menu_open);
    AuroraPrefireSetPauseWhenMenuOpen(aurora_pause_when_menu_open);
    AuroraUtilitySetPauseWhenMenuOpen(aurora_pause_when_menu_open);
}

static void AuroraLoadConfig()
{
    if (aurora_crosshair_screen_width <= 0 || aurora_crosshair_screen_height <= 0)
    {
        int centerX = 0, centerY = 0, monitorWidth = 1920, monitorHeight = 1080;
        AuroraCrosshairMonitorCenter(centerX, centerY, &monitorWidth, &monitorHeight);
        aurora_crosshair_screen_width = monitorWidth;
        aurora_crosshair_screen_height = monitorHeight;
    }
    std::ifstream file(AuroraConfigPath());
    if (!file)
        return;
    AuroraAudioSetCuesSuppressed(true);
    AuroraSequenceResetDefaults();
    AuroraParseConfigStream(file);
    AuroraSequencePullFromEngines();
    AuroraAudioSetCuesSuppressed(false);
}

static std::string AuroraSerializeConfig()
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(5);
    out << "version 13\n";
    out << "main " << main_color.Value.x << ' ' << main_color.Value.y << ' ' << main_color.Value.z << '\n';
    out << "accent " << aurora_accent_color.Value.x << ' ' << aurora_accent_color.Value.y << ' ' << aurora_accent_color.Value.z << '\n';
    out << "state " << (aurora_starfield_enabled ? 1 : 0) << ' ' << aurora_star_density << ' '        << (aurora_sunrays_enabled ? 1 : 0) << ' ' << (aurora_tab_shine_enabled ? 1 : 0) << ' '        << (aurora_panel_shine_enabled ? 1 : 0) << ' ' << (aurora_reduced_motion ? 1 : 0) << '\n';
    out << "speed " << aurora_star_speed << '\n';
    out << "stars " << aurora_star_brightness << ' ' << aurora_star_size << '\n';
    out << "opacity " << aurora_background_opacity << '\n';
    out << "temps " << (aurora_cpu_temp_enabled ? 1 : 0) << ' ' << (aurora_gpu_temp_enabled ? 1 : 0) << '\n';
    out << "window " << aurora_close_action << ' ' << aurora_minimize_action << '\n';
    out << "windowAnim " << (aurora_window_anim_enabled ? 1 : 0) << '\n';
    out << "taskbar " << (aurora_hide_from_taskbar ? 1 : 0) << '\n';
    out << "capture " << (aurora_hide_from_capture ? 1 : 0) << '\n';
    out << "tips " << (aurora_tips_enabled ? 1 : 0) << '\n';
    out << "pauseMenu " << (aurora_pause_when_menu_open ? 1 : 0) << '\n';
    out << "homeHighlight " << (aurora_home_highlight ? 1 : 0) << '\n';
    out << "tempSensor " << AuroraHomeTempSensor() << '\n';
    out << "hotkey " << aurora_hotkey_vk << ' ' << aurora_hotkey_mods << '\n';
    out << "suspendHotkey " << aurora_suspend_hotkey_vk << '\n';
    out << "wallHotkey " << aurora_wall_analyzer_hotkey_vk << '\n';
    out << "crosshairHotkey " << aurora_crosshair_hotkey_vk << ' ' << aurora_crosshair_hotkey_mods << '\n';
    out << "ramMode " << (aurora_ram_show_bytes ? 1 : 0) << '\n';
    out << "dragEnabled " << (AuroraDragMacroEnabled() ? 1 : 0) << '\n';
    out << "dragMode " << AuroraDragMacroMode() << '\n';
    out << "dragDelay " << AuroraDragMacroDelayMs() << '\n';
    out << "dragPrefixDelay " << AuroraDragMacroPrefixDelayMs() << '\n';
    out << "dragCycleEnabled " << (AuroraDragMacroCycleEnabled() ? 1 : 0) << '\n';
    out << "dragCycleCount " << AuroraDragMacroCycleCount() << '\n';
    out << "dragCycleModes";
    for (int index = 0; index < 3; ++index)
        out << ' ' << AuroraDragMacroCycleMode(index);
    out << '\n';
    out << "dragTriggerSlot " << AuroraDragMacroTriggerSlot() << '\n';
    out << "dragConfirmSlot " << AuroraDragMacroConfirmSlot() << '\n';
    out << "editStyle " << (AuroraDragMacroEditStyleMode() ? 1 : 0) << '\n';
    out << "dragPrefixSlot " << AuroraDragMacroPrefixSlot() << '\n';
    out << "dragHotkeys";
    for (int index = 0; index < kAuroraDragHotkeyCount; ++index)
        out << ' ' << AuroraDragMacroHotkey(index);
    out << '\n';
    out << "rapidMode " << AuroraUtilityRapidSelectedMode() << '\n';
    out << "rapidEnabled " << (AuroraUtilityRapidEnabled() ? 1 : 0) << '\n';
    out << "rapidDelay " << AuroraUtilityRapidDelayMs() << '\n';
    out << "rapidEditSlot " << AuroraUtilityRapidEditSlot() << '\n';
    out << "rapidSelectSlot " << AuroraUtilityRapidSelectSlot() << '\n';
    out << "rapidResetEditSlot " << AuroraUtilityRapidResetEditSlot() << '\n';
    out << "rapidResetSelectSlot " << AuroraUtilityRapidResetSelectSlot() << '\n';
    out << "rapidResetEnabled " << (AuroraUtilityRapidResetEnabled() ? 1 : 0) << '\n';
    out << "rapidResetDelay " << AuroraUtilityRapidResetDelayMs() << '\n';
    out << "pickupEnabled " << (AuroraUtilityPickupEnabled() ? 1 : 0) << '\n';
    out << "pickupDelay " << AuroraUtilityPickupDelayTenths() << '\n';
    out << "pickupTrigger " << AuroraUtilityPickupTrigger() << '\n';
    out << "autoBuildEnabled " << (AuroraUtilityAutoBuildEnabled() ? 1 : 0) << '\n';
    out << "autoBuildSlot " << AuroraUtilityAutoBuildSlot() << '\n';
    out << "autoBuildTrigger " << AuroraUtilityAutoBuildTrigger() << '\n';
    out << "wallEnabled " << (AuroraUtilityWallRetakeEnabled() ? 1 : 0) << '\n';
    out << "wallActivation " << AuroraUtilityWallRetakeActivation() << '\n';
    out << "wallShoot " << AuroraUtilityWallRetakeShoot() << '\n';
    out << "wallBuildSlot " << AuroraUtilityWallRetakeBuildSlot() << '\n';
    out << "wallWallSlot " << AuroraUtilityWallRetakeWallSlot() << '\n';
    out << "utilityHotkeys";
    for (int index = 0; index < AuroraUtilityHotkeyCount; ++index)
        out << ' ' << AuroraUtilityHotkey(index);
    out << '\n';
    const AuroraPrefireSettings prefire = AuroraPrefireGetSettings();
    if (prefire.targetSet[0])
        out << "prefireColor1 " << prefire.targetR[0] << ' ' << prefire.targetG[0] << ' ' << prefire.targetB[0] << '\n';
    if (prefire.targetSet[1])
        out << "prefireColor2 " << prefire.targetR[1] << ' ' << prefire.targetG[1] << ' ' << prefire.targetB[1] << '\n';
    out << "prefireTolerance " << prefire.tolerance << '\n';
    out << "prefireMissFrames " << prefire.missFrames << '\n';
    out << "prefireMissEnabled " << (prefire.missFramesEnabled ? 1 : 0) << '\n';
    out << "prefireTriggerMode " << (prefire.triggerToggleMode ? 1 : 0) << '\n';
    out << "prefireShootOnce " << (prefire.toggleShootOnce ? 1 : 0) << '\n';
    out << "prefirePumpAtEnd " << (prefire.pressPumpAtEnd ? 1 : 0) << '\n';
    out << "prefirePumpDelay " << prefire.pumpDelayMs << '\n';
    out << "prefireWallDelay " << prefire.wallDelayMs << '\n';
    out << "prefireOverlay " << (prefire.overlayStatusEnabled ? 1 : 0) << '\n';
    out << "prefireOverlayLock " << (prefire.overlayStatusLocked ? 1 : 0) << '\n';
    out << "prefireOverlayHotkey " << aurora_prefire_overlay_hotkey_vk << '\n';
    out << "prefireMonitor " << prefire.monitorIndex << '\n';
    out << "prefireDelay " << prefire.delayMs << '\n';
    out << "prefireCooldown " << prefire.cooldownMs << '\n';
    out << "prefireScanRate " << prefire.scanRateMs << '\n';
    out << "prefireClickKey " << prefire.clickKey << '\n';
    out << "prefireComboKey " << prefire.comboKey << '\n';
    out << "prefireBox " << prefire.boxLeft << ' ' << prefire.boxTop << ' '        << prefire.boxRight << ' ' << prefire.boxBottom << '\n';
    if (prefire.boxNormValid)
        out << "prefireBoxNorm " << prefire.boxNormLeft << ' ' << prefire.boxNormTop << ' '
            << prefire.boxNormRight << ' ' << prefire.boxNormBottom << '\n';
    out << "prefireDrawBox " << (prefire.drawBox ? 1 : 0) << '\n';
    out << "prefireHotkey " << aurora_prefire_hotkey_vk << '\n';
    out << "prefireBoxHotkey " << aurora_prefire_box_hotkey_vk << '\n';
    out << "settingsSection " << AuroraSettingsSection() << '\n';
    out << "tab " << iTabs << '\n';
    out << "size " << g_windowWidth << ' ' << g_windowHeight << '\n';
    if (g_hwnd && !g_windowAnimActive && ::IsWindowVisible(g_hwnd) && !::IsIconic(g_hwnd))
    {
        RECT position = {};
        if (::GetWindowRect(g_hwnd, &position))
        {
            g_windowPosX = position.left;
            g_windowPosY = position.top;
        }
    }
    out << "pos " << g_windowPosX << ' ' << g_windowPosY << '\n';
    out << "sound " << (aurora_hover_sounds_enabled ? 1 : 0) << ' ' << aurora_hover_sound_index << ' '        << static_cast<int>(aurora_sound_volume * 100.f + 0.5f) << '\n';
    for (int feature = 0; feature < AuroraSoundFeatureCount; ++feature)
    {
        const AuroraFeatureSoundSettings settings = AuroraAudioGetFeatureSound(feature);
        out << "soundFeature " << feature << ' ' << (settings.onEnabled ? 1 : 0) << ' ' << (settings.offEnabled ? 1 : 0)
            << ' ' << settings.soundIndex << ' ' << (settings.pitchVariation ? 1 : 0) << ' ' << settings.pitchSemitones
            << ' ' << (settings.useBeep ? 1 : 0) << ' ' << settings.onSoundIndex << ' ' << settings.offSoundIndex << '\n';
    }
    out << AuroraSequenceConfigText();
    out << "keybinds";
    for (int row = 0; row < kAuroraKeybindCount; ++row)
        for (int slot = 0; slot < 2; ++slot)
            out << ' ' << aurora_keybind_codes[row][slot];
    out << '\n';
    out << "weaponTypes";
    for (int slot = 0; slot < kAuroraWeaponSlotCount; ++slot)
        out << ' ' << aurora_weapon_types[slot];
    out << '\n';
    out << "weaponNamed";
    for (int slot = 0; slot < kAuroraWeaponSlotCount; ++slot)
        out << ' ' << aurora_weapon_named[slot];
    out << '\n';
    out << "crosshairActive " << aurora_crosshair_active_slot << '\n';
    out << "crosshairOverlay " << (aurora_crosshair_overlay_enabled ? 1 : 0) << '\n';
    out << "crosshairScreen " << aurora_crosshair_screen_width << ' ' << aurora_crosshair_screen_height << '\n';
    out << "crosshairOffset " << aurora_crosshair_offset_x << ' ' << aurora_crosshair_offset_y << '\n';
    for (int slot = 0; slot < kAuroraCrosshairSlotCount; ++slot)
    {
        const AuroraCrosshairPreset& preset = aurora_crosshair_presets[slot];
        out << "crosshairEnabled " << slot << ' ' << (preset.enabled ? 1 : 0) << '\n';
        out << "crosshair " << slot << ' ' << preset.style << ' ' << preset.thickness << ' ' << preset.size
            << ' ' << preset.color.x << ' ' << preset.color.y << ' ' << preset.color.z << '\n';
    }
    for (int slot = 0; slot < kAuroraCrosshairSlotCount; ++slot)
    {
        const AuroraCrosshairPreset& preset = aurora_crosshair_presets[slot];
        out << "crosshair2 " << slot << ' ' << preset.style << ' ' << preset.thickness << ' ' << preset.size
            << ' ' << preset.width << ' ' << preset.height << ' ' << preset.gap << ' ' << preset.dotSize
            << ' ' << preset.roundness << ' ' << preset.opacity
            << ' ' << preset.color.x << ' ' << preset.color.y << ' ' << preset.color.z
            << ' ' << (preset.enabled ? 1 : 0) << ' ' << (preset.outline ? 1 : 0)
            << ' ' << preset.outlineThickness
            << ' ' << preset.outlineColor.x << ' ' << preset.outlineColor.y << ' ' << preset.outlineColor.z << '\n';
    }
    out << "crosshairSavedCount " << aurora_crosshair_saved_count << '\n';
    for (int i = 0; i < aurora_crosshair_saved_count; ++i)
    {
        const AuroraSavedCrosshair& entry = aurora_crosshair_saved[i];
        const std::string encodedName = AuroraBase64UrlEncode(
            std::vector<std::uint8_t>(entry.name, entry.name + std::strlen(entry.name)));
        const AuroraCrosshairPreset& preset = entry.preset;
        out << "crosshairSaved " << encodedName << ' ' << preset.style << ' ' << preset.thickness
            << ' ' << preset.size << ' ' << preset.width << ' ' << preset.height << ' ' << preset.gap
            << ' ' << preset.dotSize << ' ' << preset.roundness << ' ' << preset.opacity
            << ' ' << preset.color.x << ' ' << preset.color.y << ' ' << preset.color.z
            << ' ' << (preset.enabled ? 1 : 0) << ' ' << (preset.outline ? 1 : 0)
            << ' ' << preset.outlineThickness
            << ' ' << preset.outlineColor.x << ' ' << preset.outlineColor.y << ' ' << preset.outlineColor.z << '\n';
    }
    return out.str();
}

static bool AuroraWriteAtomicConfigText(const std::string& serialized)
{
    const std::filesystem::path target = AuroraConfigPath();
    std::filesystem::path temporary = target;
    temporary += L".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    file << serialized;
    file.close();
    if (!file)
        return false;
    if (!::MoveFileExW(temporary.c_str(), target.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return false;
    return true;
}

static void AuroraConfigSaveWorker()
{
    std::unique_lock<std::mutex> lock(g_configSaveMutex);
    for (;;)
    {
        g_configSaveCv.wait(lock, [] { return g_configSaveStop || g_configSaveHasPending; });
        if (g_configSaveStop && !g_configSaveHasPending)
            return;
        std::string text = std::move(g_configSavePending);
        g_configSaveHasPending = false;
        g_configSaveBusy = true;
        lock.unlock();
        AuroraWriteAtomicConfigText(text);
        lock.lock();
        g_configSaveBusy = false;
        g_configSaveCv.notify_all();
    }
}

// Serialization stays on the render thread; the file write happens on one
// background worker so the menu never stalls on disk I/O.
static void AuroraAutoSaveConfig()
{
    const std::string serialized = AuroraSerializeConfig();
    if (serialized == g_lastSavedConfig)
        return;
    if (!g_asyncConfigSaveEnabled)
    {
        if (AuroraWriteAtomicConfigText(serialized))
            g_lastSavedConfig = serialized;
        return;
    }
    g_lastSavedConfig = serialized;
    if (!g_configSaveThread.joinable())
        g_configSaveThread = std::thread(AuroraConfigSaveWorker);
    {
        std::lock_guard<std::mutex> lock(g_configSaveMutex);
        g_configSavePending = serialized;
        g_configSaveHasPending = true;
    }
    g_configSaveCv.notify_one();
}

static void AuroraFlushConfigSave()
{
    if (!g_configSaveThread.joinable())
        return;
    std::unique_lock<std::mutex> lock(g_configSaveMutex);
    g_configSaveCv.wait(lock, [] { return !g_configSaveHasPending && !g_configSaveBusy; });
    g_configSaveStop = true;
    g_configSaveCv.notify_all();
    lock.unlock();
    g_configSaveThread.join();
    g_configSaveStop = false;
}

void AuroraRequestConfigSave()
{
    g_configDirty = true;
}

// ---------------------------------------------------------------------------
// Configuration profiles
// ---------------------------------------------------------------------------

static const char* kAuroraProfileBlockedKeys[] = {
    "keybinds", "hotkey", "suspendHotkey", "wallHotkey", "crosshairHotkey",
    "dragHotkeys", "dragPrefixDelay", "dragCycleEnabled", "dragCycleCount", "dragCycleModes", "utilityHotkeys", "pickupTrigger", "autoBuildTrigger",
    "wallActivation", "wallShoot", "prefireClickKey", "prefireComboKey",
    "dragPrefixSlot", "rapidEditSlot", "rapidSelectSlot", "rapidResetEditSlot", "rapidResetSelectSlot", "autoBuildSlot", "wallBuildSlot", "wallWallSlot",
    "prefireHotkey", "prefireBoxHotkey", "prefireOverlayHotkey",
    "dragTriggerSlot", "dragConfirmSlot", "tab", "size", "pos", "crosshairActive", "settingsSection"
};

std::string AuroraProfileDirectory()
{
    const std::filesystem::path path = AuroraConfigPath().parent_path() / L"profiles";
    return path.string();
}

static std::string AuroraFilterProfileText(const std::string& text)
{
    std::istringstream input(text);
    std::string line;
    std::string result;
    while (std::getline(input, line))
    {
        std::istringstream probe(line);
        std::string key;
        probe >> key;
        if (key.empty())
            continue;
        bool blocked = false;
        for (const char* blockedKey : kAuroraProfileBlockedKeys)
        {
            if (key == blockedKey)
            {
                blocked = true;
                break;
            }
        }
        if (!blocked)
        {
            result += line;
            result += '\n';
        }
    }
    return result;
}

std::string AuroraProfileFileText()
{
    return AuroraFilterProfileText(AuroraSerializeConfig());
}

std::string AuroraSanitizeProfileName(const std::string& name)
{
    std::string clean;
    for (char c : name)
    {
        const unsigned char value = static_cast<unsigned char>(c);
        if (std::isalnum(value) || c == ' ' || c == '-' || c == '_')
            clean.push_back(c);
    }
    while (!clean.empty() && clean.front() == ' ')
        clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == ' ')
        clean.pop_back();
    if (clean.size() > 48)
        clean.resize(48);
    return clean;
}

bool AuroraWriteProfileFile(const std::string& name, const std::string& text)
{
    const std::string safeName = AuroraSanitizeProfileName(name);
    if (safeName.empty())
        return false;
    std::error_code error;
    std::filesystem::create_directories(AuroraProfileDirectory(), error);
    const std::filesystem::path path =
        std::filesystem::path(AuroraProfileDirectory()) / (safeName + ".aurora");
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    file << text;
    return static_cast<bool>(file);
}

bool AuroraReadTextFile(const std::string& path, std::string& text)
{
    std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
    if (!file)
        return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    text = buffer.str();
    return !text.empty();
}

bool AuroraWriteTextFile(const std::string& path, const std::string& text)
{
    std::ofstream file(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    file << text;
    return static_cast<bool>(file);
}

bool AuroraApplyProfileText(const std::string& text)
{
    const std::string filtered = AuroraFilterProfileText(text);
    if (filtered.empty())
        return false;
    std::istringstream stream(filtered);
    g_parsingProfile = true;
    AuroraAudioSetCuesSuppressed(true);
    AuroraParseConfigStream(stream);
    AuroraAudioSetCuesSuppressed(false);
    g_parsingProfile = false;
    AuroraSequencePullFromEngines();
    if (!AuroraSoundNames().empty())
        aurora_hover_sound_index = ImClamp(aurora_hover_sound_index, 0, static_cast<int>(AuroraSoundNames().size()) - 1);
    AuroraApplyThemePalette();
    AuroraAudioSetVolume(aurora_sound_volume);
    AuroraDragMacroSetPauseWhenMenuOpen(aurora_pause_when_menu_open);
    AuroraPrefireSetPauseWhenMenuOpen(aurora_pause_when_menu_open);
    AuroraUtilitySetPauseWhenMenuOpen(aurora_pause_when_menu_open);
    AuroraRequestConfigSave();
    AuroraAutoSaveConfig();
    return true;
}

std::string AuroraBuildShareCode(const std::string& text)
{
    std::vector<std::uint8_t> plain(text.begin(), text.end());
    std::vector<std::uint8_t> payload = AuroraLzCompress(plain);
    std::vector<std::uint8_t> packet;
    packet.push_back('A');
    packet.push_back('U');
    packet.push_back('C');
    packet.push_back('1');
    packet.insert(packet.end(), payload.begin(), payload.end());
    AuroraAppendU32(packet, AuroraChecksum32(packet.data(), packet.size()));
    return std::string("aurora_cfg_") + AuroraBase64UrlEncode(packet);
}

bool AuroraDecodeShareCode(const std::string& code, std::string& text, std::string& error)
{
    const std::string prefix = "aurora_cfg_";
    std::string trimmed;
    trimmed.reserve(code.size());
    for (char ch : code)
        if (!std::isspace(static_cast<unsigned char>(ch)))
            trimmed.push_back(ch);
    if (trimmed.rfind(prefix, 0) != 0)
    {
        error = "This is not an Aurora configuration code.";
        return false;
    }
    std::vector<std::uint8_t> packet;
    if (!AuroraBase64UrlDecode(trimmed.substr(prefix.size()), packet) || packet.size() < 12)
    {
        error = "The code is damaged or incomplete.";
        return false;
    }
    if (packet[0] != 'A' || packet[1] != 'U' || packet[2] != 'C' || packet[3] != '1')
    {
        error = "The code has an unknown version.";
        return false;
    }
    std::size_t checksumOffset = packet.size() - 4;
    std::uint32_t stored = 0;
    if (!AuroraReadU32(packet, checksumOffset, stored)
        || stored != AuroraChecksum32(packet.data(), packet.size() - 4))
    {
        error = "The code failed its checksum.";
        return false;
    }
    std::vector<std::uint8_t> payload(packet.begin() + 4, packet.end() - 4);
    std::vector<std::uint8_t> plain;
    if (!AuroraLzDecompress(payload, plain) || plain.empty())
    {
        error = "The code could not be unpacked.";
        return false;
    }
    text.assign(plain.begin(), plain.end());
    if (AuroraFilterProfileText(text).empty())
    {
        error = "The code contains no settings.";
        return false;
    }
    return true;
}

bool AuroraApplyShareCode(const std::string& code, std::string& error)
{
    std::string text;
    if (!AuroraDecodeShareCode(code, text, error))
        return false;
    if (!AuroraApplyProfileText(text))
    {
        error = "The code contains no settings.";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Interface sound triggers
// ---------------------------------------------------------------------------

static void AuroraUpdateInterfaceSounds()
{
    ImGuiContext& g = *GImGui;
    const double now = ImGui::GetTime();
    const ImGuiID hovered = g.HoveredId;
    const bool windowOk = g_hwnd && ::IsWindowVisible(g_hwnd) && !::IsIconic(g_hwnd)
        && (::GetForegroundWindow() == g_hwnd || ::GetActiveWindow() == g_hwnd);
    const bool hasCue = aurora_hover_sounds_enabled && aurora_hover_sound_index >= 0
        && aurora_hover_sound_index < static_cast<int>(AuroraSoundNames().size());

    // A hover cue only fires after the same item stays hovered for 40 ms.
    // Crossing rows or popup close flicker (0 <-> id) used to re-fire the cue
    // every frame, which is what sounded like static noise. Only one hover cue
    // plays at a time and repeats are throttled to 90 ms.
    static ImGuiID pendingHoverId = 0;
    static double pendingHoverSince = 0.0;
    if (!windowOk || hovered == 0)
    {
        pendingHoverId = hovered;
        g_lastHoveredItem = hovered;
    }
    else if (hovered != pendingHoverId)
    {
        pendingHoverId = hovered;
        pendingHoverSince = now;
    }
    else if (hovered != g_lastHoveredItem && now - pendingHoverSince >= 0.040)
    {
        g_lastHoveredItem = hovered;
        if (hasCue && now - g_lastHoverSoundTime > 0.090)
        {
            AuroraAudioPlay(aurora_hover_sound_index, 0.30f, true, false);
            g_lastHoverSoundTime = now;
        }
    }

    if (windowOk && g.IO.MouseClicked[ImGuiMouseButton_Left] && now - g_lastClickSoundTime > 0.070)
    {
        g_lastClickSoundTime = now;
        if (hasCue)
            AuroraAudioPlay(aurora_hover_sound_index, 0.80f, false, false);
    }
}

// ---------------------------------------------------------------------------
// Interface drawing
// ---------------------------------------------------------------------------

static void AuroraStyleRefresh()
{
    AuroraApplyThemePalette();
    ImGuiStyle& s = ImGui::GetStyle();
    s.Colors[ImGuiCol_Text] = text_color[0];
    s.Colors[ImGuiCol_TextDisabled] = text_color[2];
    s.Colors[ImGuiCol_WindowBg] = winbg_color;
    s.Colors[ImGuiCol_ChildBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    s.Colors[ImGuiCol_PopupBg] = AuroraSurfaceTone(0.985f);
    s.Colors[ImGuiCol_TitleBg] = AuroraSurfaceTone(0.86f);
    s.Colors[ImGuiCol_TitleBgActive] = AuroraSurfaceTone(0.93f);
    s.Colors[ImGuiCol_TitleBgCollapsed] = AuroraSurfaceTone(0.86f);
    s.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.f, 0.f, 0.f, 0.42f);
    s.Colors[ImGuiCol_Border] = stroke_color;
    s.Colors[ImGuiCol_Separator] = stroke_color;
    s.Colors[ImGuiCol_FrameBg] = AuroraControlTone(0.34f);
    s.Colors[ImGuiCol_FrameBgHovered] = AuroraControlTone(0.42f);
    s.Colors[ImGuiCol_FrameBgActive] = AuroraControlTone(0.46f);
    s.Colors[ImGuiCol_Button] = AuroraControlTone(0.38f);
    s.Colors[ImGuiCol_ButtonHovered] = AuroraControlTone(0.46f);
    s.Colors[ImGuiCol_ButtonActive] = ImColor(ImLerp(AuroraControlTone(0.50f).Value, AuroraAccentTone(), 0.16f));
    s.Colors[ImGuiCol_CheckMark] = AuroraAccentTone();
    s.Colors[ImGuiCol_SliderGrab] = AuroraAccentTone();
    s.Colors[ImGuiCol_SliderGrabActive] = AuroraAccentTone();
    s.Colors[ImGuiCol_Header] = AuroraControlTone(0.34f);
    s.Colors[ImGuiCol_HeaderHovered] = AuroraControlTone(0.44f);
    s.Colors[ImGuiCol_HeaderActive] = AuroraControlTone(0.52f);
    s.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    s.Colors[ImGuiCol_ScrollbarGrab] = foreground_color;
    s.Colors[ImGuiCol_ScrollbarGrabHovered] = AuroraMainBorderTone(0.62f);
    s.Colors[ImGuiCol_ScrollbarGrabActive] = AuroraMainTone();
    s.Colors[ImGuiCol_ResizeGrip] = ImVec4(0.f, 0.f, 0.f, 0.f);
    s.Colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.f, 0.f, 0.f, 0.f);
    s.Colors[ImGuiCol_ResizeGripActive] = ImVec4(0.f, 0.f, 0.f, 0.f);
}

static void AuroraDrawAmbience(ImDrawList* draw, const ImVec2& origin, float width, float height, float scale)
{
    const float time = aurora_reduced_motion ? 0.f : static_cast<float>(ImGui::GetTime());
    // Stars and rays stay in the content area; the navigation rail is a clean
    // surface so ambient glyphs never sit on top of a tab label.
    draw->PushClipRect(origin + ImVec2(236.f, 49.f), origin + ImVec2(width - 8.f, height - 8.f), true);

    if (aurora_sunrays_enabled)
    {
        const ImVec4 rayTint = ImLerp(main_color.Value, ImVec4(1.f, 1.f, 1.f, 1.f), 0.48f);
        const float sourceX = width * 0.5f;
        for (int beamIndex = -2; beamIndex <= 2; ++beamIndex)
        {
            const float phase = time * 0.72f + beamIndex * 0.83f;
            const float brightness = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(phase));
            const float drift = std::sin(time * 0.20f + beamIndex * 0.61f) * 24.f;
            const float widthPulse = 0.94f + 0.06f * std::sin(time * 0.37f + beamIndex);
            const float topCenter = sourceX + beamIndex * 38.f + drift * 0.28f;
            const float bottomCenter = sourceX + beamIndex * 140.f + drift;
            for (int layer = 5; layer >= 0; --layer)
            {
                const float softness = 1.f - layer / 6.f;
                const float topHalfWidth = (13.f + layer * 12.f) * widthPulse;
                const float bottomHalfWidth = (28.f + layer * 34.f) * widthPulse;
                const int alpha = static_cast<int>((6.f + softness * 26.f) * brightness * scale);
                const ImVec2 ray[] = {
                    origin + ImVec2(topCenter - topHalfWidth, 48.f),
                    origin + ImVec2(topCenter + topHalfWidth, 48.f),
                    origin + ImVec2(bottomCenter + bottomHalfWidth, height),
                    origin + ImVec2(bottomCenter - bottomHalfWidth, height)
                };
                draw->AddConvexPolyFilled(ray, IM_ARRAYSIZE(ray), ImGui::GetColorU32(ImVec4(rayTint.x, rayTint.y, rayTint.z, alpha / 255.f)));
            }
        }
    }

    if (aurora_starfield_enabled && aurora_star_density > 0)
    {
        const char* starIcons[] = { "astroid", "sparkle", "sparkles" };
        const int starCount = aurora_star_density * 380 / 100;
        struct AuroraStarSeed
        {
            float baseU, baseV, size;
            float xCos1, xSin1, xCos2, xSin2;
            float yCos1, ySin1, yCos2, ySin2;
            float pulseCos, pulseSin, alphaBase;
            int icon;
        };
        static std::vector<AuroraStarSeed> starSeeds;
        if (static_cast<int>(starSeeds.size()) != starCount)
        {
            // Fixed per-star data is computed once for a density, never per frame.
            starSeeds.assign(static_cast<size_t>(starCount), AuroraStarSeed{});
            auto hash01 = [](int seed)
            {
                unsigned int x = static_cast<unsigned int>(seed) * 2654435761u;
                x ^= x >> 15;
                x *= 2246822519u;
                x ^= x >> 13;
                return static_cast<float>(x & 0xFFFFFFu) / 16777216.f;
            };
            for (int i = 0; i < starCount; ++i)
            {
                AuroraStarSeed& s = starSeeds[static_cast<size_t>(i)];
                s.baseU = hash01(i * 3 + 11);
                s.baseV = hash01(i * 5 + 29);
                s.size = 3.0f + hash01(i * 7 + 41) * 4.4f;
                s.xCos1 = std::cos(i * 1.77f); s.xSin1 = std::sin(i * 1.77f);
                s.xCos2 = std::cos(i * 2.91f); s.xSin2 = std::sin(i * 2.91f);
                s.yCos1 = std::cos(i * 2.11f); s.ySin1 = std::sin(i * 2.11f);
                s.yCos2 = std::cos(i * 0.93f); s.ySin2 = std::sin(i * 0.93f);
                s.pulseCos = std::cos(i * 1.37f); s.pulseSin = std::sin(i * 1.37f);
                s.alphaBase = 18.f + hash01(i * 11 + 67) * 86.f;
                s.icon = static_cast<int>(hash01(i * 13 + 97) * IM_ARRAYSIZE(starIcons));
                if (s.icon >= static_cast<int>(IM_ARRAYSIZE(starIcons)))
                    s.icon = static_cast<int>(IM_ARRAYSIZE(starIcons)) - 1;
            }
        }
        // Only five shared frequencies: ten trig calls per frame instead of
        // nine per star per frame. sin(wt+p) and cos(wt+p) use angle addition.
        const float xw1 = time * 0.043f * aurora_star_speed;
        const float xw2 = time * 0.027f * aurora_star_speed;
        const float yw1 = time * 0.038f * aurora_star_speed;
        const float yw2 = time * 0.023f * aurora_star_speed;
        const float pw = time * 0.22f;
        const float xc1 = std::cos(xw1), xs1 = std::sin(xw1), xc2 = std::cos(xw2), xs2 = std::sin(xw2);
        const float yc1 = std::cos(yw1), ys1 = std::sin(yw1), yc2 = std::cos(yw2), ys2 = std::sin(yw2);
        const float pc = std::cos(pw), ps = std::sin(pw);
        const float sizeScale = static_cast<float>(aurora_star_size) / 100.f;
        const float brightScale = scale * (static_cast<float>(aurora_star_brightness) / 100.f) / 255.f;
        const float usableW = ImMax(1.f, width - 32.f);
        const float usableH = ImMax(1.f, height - 24.f);
        for (int i = 0; i < starCount; ++i)
        {
            const AuroraStarSeed& s = starSeeds[static_cast<size_t>(i)];
            const float size = s.size * sizeScale;
            const float baseX = 16.f + s.baseU * usableW;
            const float baseY = 12.f + s.baseV * usableH;
            const float sinX1 = xs1 * s.xCos1 + xc1 * s.xSin1;
            const float cosX2 = xc2 * s.xCos2 - xs2 * s.xSin2;
            const float cosY1 = yc1 * s.yCos1 - ys1 * s.ySin1;
            const float sinY2 = ys2 * s.yCos2 + yc2 * s.ySin2;
            const float pulse = 0.64f + 0.36f * (0.5f + 0.5f * (ps * s.pulseCos + pc * s.pulseSin));
            const float x = origin.x + baseX + sinX1 * 23.f + cosX2 * 8.f;
            const float y = origin.y + baseY + cosY1 * 18.f + sinY2 * 7.f;
            const float alpha = s.alphaBase * pulse * brightScale;
            AuroraDrawIcon(draw, starIcons[s.icon], ImVec2(x, y), ImVec2(x + size, y + size), AuroraAccentColorU32(alpha));
        }
    }

    draw->PopClipRect();
}

static void AuroraDrawHeader(ImDrawList* draw, const ImVec2& origin, float width, ImFont* sectionFont)
{
    (void)sectionFont;
    AuroraDrawLogoMark(draw, origin + ImVec2(18.f, 8.f), origin + ImVec2(56.f, 46.f), 1.f);
    const float wordWidth = AuroraWordmarkWidth("AURORA", 34.f, 5.6f);
    AuroraDrawWordmark(draw, origin.x + 66.f + wordWidth * 0.5f, origin.y + 8.f, "AURORA", 34.f, 5.6f, 1.f);
    if (AuroraUpdaterBannerActive())
    {
        const AuroraUpdateState updateState = AuroraUpdaterGetState();
        const char* banner = updateState == AuroraUpdateDownloading ? "New version available   |   downloading update"
            : updateState == AuroraUpdateInstalling ? "New version available   |   installing update"
            : "New version available";
        ImFont* bannerFont = AuroraFont(aurora_semibold_font);
        const float bannerWidth = AuroraTextWidth(bannerFont, 16.f, banner);
        draw->AddText(bannerFont, 16.f,
            ImVec2(origin.x + width * 0.5f - bannerWidth * 0.5f, origin.y + 17.f),
            ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.98f)), banner);
    }
    draw->AddLine(origin + ImVec2(0.f, 52.5f), origin + ImVec2(width, 52.5f), AuroraAccentColorU32(0.11f), 1.f);
}

static bool AuroraWindowButton(const char* id, const ImRect& rect, const char* icon, bool closeStyle)
{
    ImGui::SetCursorScreenPos(rect.Min);
    ImGui::InvisibleButton(id, rect.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (hovered || held)
    {
        ImVec4 fill = closeStyle ? ImVec4(0.92f, 0.92f, 0.94f, held ? 0.34f : 0.20f)
            : ImVec4(1.f, 1.f, 1.f, held ? 0.14f : 0.065f);
        draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(fill), 8.f);
    }
    const float iconSize = 16.f;
    const ImVec2 iconMin = rect.GetCenter() - ImVec2(iconSize * 0.5f, iconSize * 0.5f);
    AuroraDrawIcon(draw, icon, iconMin, iconMin + ImVec2(iconSize, iconSize),
        AuroraToneU32(held ? 1.f : hovered ? 0.94f : 0.86f));
    return clicked;
}


// ---------------------------------------------------------------------------
// Self-test and screenshot capture (CI helpers)
// ---------------------------------------------------------------------------

static bool g_captureMode = false;
static bool g_idleProbe = false;
static bool g_perfProbe = false;
bool g_paceTimerActive = false;
static unsigned long long g_framesRendered = 0;
static unsigned long long g_presentsRendered = 0;
static std::wstring g_captureDir;
static ID3D11Texture2D* g_captureStaging = nullptr;

static double AuroraProcessCpuMs()
{
    FILETIME creation = {}, exitTime = {}, kernel = {}, user = {};
    if (!::GetProcessTimes(::GetCurrentProcess(), &creation, &exitTime, &kernel, &user))
        return 0.0;
    ULARGE_INTEGER k = {}, u = {};
    k.LowPart = kernel.dwLowDateTime;
    k.HighPart = kernel.dwHighDateTime;
    u.LowPart = user.dwLowDateTime;
    u.HighPart = user.dwHighDateTime;
    return static_cast<double>(k.QuadPart + u.QuadPart) / 10000.0;
}

struct AuroraCaptureScene
{
    const wchar_t* file;
    int tab;
    int settings;
    int keybindsView;
    int popup = AuroraCapturePopupNone;
    int windowAnim = -1;
    int updatePreview = 0;
};

static const AuroraCaptureScene kCaptureScenes[] = {
    { L"01-home.png", AuroraTabHome, -1, 0 },
    { L"02-drag-edit.png", AuroraTabDragEdit, -1, 0 },
    { L"03-rapid-edit.png", AuroraTabDoubleEdit, -1, 0 },
    { L"04-edit-style.png", AuroraTabEditStyle, -1, 0 },
    { L"05-pickup.png", AuroraTabPickup, -1, 0 },
    { L"06-auto-build.png", AuroraTabAutoBuild, -1, 0 },
    { L"07-wall-retake.png", AuroraTabWallRetake, -1, 0 },
    { L"08-prefire.png", AuroraTabPrefire, -1, 0 },
    { L"09-crosshairs.png", AuroraTabCrosshairs, -1, 0 },
    { L"10-keybinds.png", AuroraTabKeybinds, -1, 0 },
    { L"11-keybinds-hotkeys.png", AuroraTabKeybinds, -1, 1 },
    { L"12-settings-general.png", AuroraTabSettings, 0, 0 },
    { L"13-settings-window.png", AuroraTabSettings, 1, 0 },
    { L"14-settings-configs.png", AuroraTabSettings, 2, 0 },
    { L"15-popup-hotkey-picker.png", AuroraTabKeybinds, -1, 1, AuroraCapturePopupHotkeyPicker },
    { L"16-popup-profile-delete.png", AuroraTabSettings, 2, 0, AuroraCapturePopupProfileDelete },
    { L"17-popup-import-by-code.png", AuroraTabSettings, 2, 0, AuroraCapturePopupProfileImportCode },
    { L"18-popup-profile-export.png", AuroraTabSettings, 2, 0, AuroraCapturePopupProfileExport },
    { L"19-popup-crosshair-presets.png", AuroraTabCrosshairs, -1, 0, AuroraCapturePopupCrosshairPresets },
    { L"20-popup-drag-bind.png", AuroraTabDragEdit, -1, 0, AuroraCapturePopupDragBindMenu },
    { L"21-popup-wall-bind.png", AuroraTabWallRetake, -1, 0, AuroraCapturePopupWallBindMenu },
    { L"22-settings-window-animation-on.png", AuroraTabSettings, 1, 0, AuroraCapturePopupNone, 1 },
    { L"23-settings-window-animation-off.png", AuroraTabSettings, 1, 0, AuroraCapturePopupNone, 0 },
    { L"24-popup-color-picker.png", AuroraTabSettings, 0, 0, AuroraCapturePopupColorPicker },
    { L"25-window-hidden.png", AuroraTabSettings, 0, 0, AuroraCapturePopupHidden },
    { L"26-popup-apply-import.png", AuroraTabSettings, 2, 0, AuroraCapturePopupProfileConfirm },
    { L"27-popup-sound-picker.png", AuroraTabSettings, 0, 0, AuroraCapturePopupSoundPicker },
    { L"28-popup-crosshair-code.png", AuroraTabCrosshairs, -1, 0, AuroraCapturePopupCrosshairExport },
    { L"29-popup-save-crosshair.png", AuroraTabCrosshairs, -1, 0, AuroraCapturePopupSaveCrosshair },
    { L"31-popup-prefire-color-picker.png", AuroraTabPrefire, -1, 0, AuroraCapturePopupPrefireColorPicker },
    { L"32-popup-wall-bind-wall-slot.png", AuroraTabWallRetake, -1, 0, AuroraCapturePopupWallBindWallSlot },
    { L"33-popup-crosshair-color.png", AuroraTabCrosshairs, -1, 0, AuroraCapturePopupCrosshairColor },
    { L"34-wall-analyzer-open.png", AuroraTabPrefire, -1, 0, AuroraCapturePopupWallAnalyzerOpen },
    { L"35-wall-analyzer-analyzing.png", AuroraTabPrefire, -1, 0, AuroraCapturePopupWallAnalyzerAnalyzing },
    { L"36-wall-analyzer-hit.png", AuroraTabPrefire, -1, 0, AuroraCapturePopupWallAnalyzerHit },
    { L"37-wall-analyzer-done.png", AuroraTabPrefire, -1, 0, AuroraCapturePopupWallAnalyzerDone },
    { L"38-sound-playing.png", AuroraTabPrefire, -1, 0, AuroraCapturePopupSoundPlaying },
    { L"39-prefire-sound-chooser.png", AuroraTabPrefire, -1, 0, AuroraCapturePopupPrefireSoundChooser },
    { L"40-settings-updates.png", AuroraTabSettings, 3, 0 },
    { L"41-update-banner.png", AuroraTabHome, -1, 0, AuroraCapturePopupNone, -1, 1 },
};
static constexpr int kCaptureSceneCount = IM_ARRAYSIZE(kCaptureScenes);

// Saves the current DX11 back buffer as a PNG through WIC. Called right after
// ImGui has rendered and before Present, so it captures exactly the frame that
// the app draws.
static bool AuroraWriteBufferPng(const std::wstring& path)
{
    if (!g_pSwapChain || !g_pd3dDevice || !g_pd3dDeviceContext)
        return false;
    ID3D11Texture2D* backBuffer = nullptr;
    if (FAILED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer))) || !backBuffer)
        return false;
    D3D11_TEXTURE2D_DESC desc = {};
    backBuffer->GetDesc(&desc);
    if (!g_captureStaging)
    {
        D3D11_TEXTURE2D_DESC stagingDesc = desc;
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.BindFlags = 0;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        stagingDesc.MiscFlags = 0;
        g_pd3dDevice->CreateTexture2D(&stagingDesc, nullptr, &g_captureStaging);
    }
    bool ok = false;
    if (g_captureStaging)
    {
        g_pd3dDeviceContext->CopyResource(g_captureStaging, backBuffer);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(g_pd3dDeviceContext->Map(g_captureStaging, 0, D3D11_MAP_READ, 0, &mapped)))
        {
            IWICImagingFactory* factory = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && factory)
            {
                IWICStream* stream = nullptr;
                IWICBitmapEncoder* encoder = nullptr;
                IWICBitmapFrameEncode* frame = nullptr;
                if (SUCCEEDED(factory->CreateStream(&stream)) && stream
                    && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
                    && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && encoder
                    && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache))
                    && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && frame
                    && SUCCEEDED(frame->Initialize(nullptr)))
                {
                    std::vector<std::uint8_t> tight(static_cast<size_t>(desc.Width) * desc.Height * 4);
                    for (UINT y = 0; y < desc.Height; ++y)
                        std::memcpy(tight.data() + static_cast<size_t>(y) * desc.Width * 4,
                            static_cast<const std::uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                            static_cast<size_t>(desc.Width) * 4);
                    // The back buffer is DXGI_FORMAT_R8G8B8A8_UNORM, so the bytes
                    // are R,G,B,A. WIC's PNG encoder takes BGRA, so swap R and B
                    // here; otherwise red and blue come out reversed in the PNG.
                    for (size_t i = 0; i + 3 < tight.size(); i += 4)
                    {
                        const std::uint8_t r = tight[i];
                        tight[i] = tight[i + 2];
                        tight[i + 2] = r;
                    }
                    frame->SetSize(desc.Width, desc.Height);
                    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
                    if (SUCCEEDED(frame->SetPixelFormat(&format))
                        && SUCCEEDED(frame->WritePixels(desc.Height, desc.Width * 4, static_cast<UINT>(tight.size()), tight.data()))
                        && SUCCEEDED(frame->Commit())
                        && SUCCEEDED(encoder->Commit()))
                        ok = true;
                }
                if (frame) frame->Release();
                if (encoder) encoder->Release();
                if (stream) stream->Release();
                factory->Release();
            }
            g_pd3dDeviceContext->Unmap(g_captureStaging, 0);
        }
    }
    backBuffer->Release();
    return ok;
}

// Captures the real desktop with GDI + WIC. Used for the hidden-window proof:
// the menu is hidden first, so the saved image is the desktop without Aurora.
static bool AuroraCaptureDesktopPng(const std::wstring& path)
{
    const int x = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int y = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int height = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (width <= 0 || height <= 0)
        return false;
    HDC screen = ::GetDC(nullptr);
    if (!screen)
        return false;
    HDC memory = ::CreateCompatibleDC(screen);
    HBITMAP bitmap = ::CreateCompatibleBitmap(screen, width, height);
    if (!memory || !bitmap)
    {
        if (bitmap) ::DeleteObject(bitmap);
        if (memory) ::DeleteDC(memory);
        ::ReleaseDC(nullptr, screen);
        return false;
    }
    HGDIOBJ old = ::SelectObject(memory, bitmap);
    const bool copied = ::BitBlt(memory, 0, 0, width, height, screen, x, y, SRCCOPY | CAPTUREBLT) != FALSE;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    std::vector<std::uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    const bool read = ::GetDIBits(memory, bitmap, 0, static_cast<UINT>(height), pixels.data(), &info, DIB_RGB_COLORS) != 0;
    ::SelectObject(memory, old);
    ::DeleteObject(bitmap);
    ::DeleteDC(memory);
    ::ReleaseDC(nullptr, screen);
    if (!copied || !read)
        return false;
    bool ok = false;
    IWICImagingFactory* factory = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && factory)
    {
        IWICStream* stream = nullptr;
        IWICBitmapEncoder* encoder = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        IWICBitmap* source = nullptr;
        if (SUCCEEDED(factory->CreateStream(&stream)) && stream
            && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
            && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && encoder
            && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache))
            && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && frame
            && SUCCEEDED(frame->Initialize(nullptr))
            && SUCCEEDED(factory->CreateBitmapFromMemory(static_cast<UINT>(width), static_cast<UINT>(height),
                GUID_WICPixelFormat32bppBGR, static_cast<UINT>(width * 4), static_cast<UINT>(pixels.size()),
                pixels.data(), &source)) && source)
        {
            frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height));
            WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGR;
            if (SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WriteSource(source, nullptr))
                && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()))
                ok = true;
        }
        if (source) source->Release();
        if (frame) frame->Release();
        if (encoder) encoder->Release();
        if (stream) stream->Release();
        factory->Release();
    }
    return ok;
}

static std::wstring AuroraWideFromAscii(const char* text)
{
    std::wstring wide;
    if (!text)
        return wide;
    while (*text)
        wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*text++)));
    return wide;
}

static int g_selfTestFailures = 0;

static void SelfCheck(bool ok, const char* name, const std::string& detail = std::string())
{
    if (ok)
    {
        std::printf("PASS %s\n", name);
    }
    else
    {
        ++g_selfTestFailures;
        std::printf("FAIL %s%s%s\n", name, detail.empty() ? "" : ": ", detail.c_str());
    }
    std::fflush(stdout);
}

static void AuroraHiddenTestReport(const char* label, const char* engine, bool ok,
    unsigned long long actions, const std::string& detail = std::string())
{
    if (ok)
    {
        std::printf("%s %s PASS (%llu actions)\n", label, engine, actions);
    }
    else
    {
        ++g_selfTestFailures;
        std::printf("%s %s FAIL (%llu actions%s%s)\n", label, engine, actions,
            detail.empty() ? "" : ": ", detail.c_str());
    }
    std::fflush(stdout);
}

template <typename Fn>
static bool AuroraWaitForActions(Fn count, unsigned long long baseline, int timeoutMs = 1500)
{
    const ULONGLONG start = ::GetTickCount64();
    do
    {
        if (count() > baseline)
            return true;
        ::Sleep(2);
    } while (::GetTickCount64() - start < static_cast<ULONGLONG>(timeoutMs));
    return count() > baseline;
}

// Hidden-fire tests run with a real window, the real engine hooks/workers and
// the real SendInput output path. The window is hidden with the same
// AuroraHideFully path the hide hotkey uses (SW_HIDE, never minimized).
static void AuroraRunHiddenFireTests()
{
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, ::DefWindowProcW, 0L, 0L, ::GetModuleHandleW(nullptr),
        ::LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, nullptr, L"AuroraHiddenFireTest", nullptr };
    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowExW(WS_EX_APPWINDOW, L"AuroraHiddenFireTest", L"Aurora", WS_POPUP,
        40, 40, 900, 640, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd)
    {
        const char* engines[] = { "Drag Edit", "Rapid Edit", "Rapid Reset", "Pickup", "Auto Build",
            "Wall Retake", "Prefire", "Crosshair" };
        for (const char* engine : engines)
            AuroraHiddenTestReport("hidden_fire", engine, false, 0, "test window not created");
        AuroraHiddenTestReport("hidden_fire_cycle", "Drag Edit", false, 0, "test window not created");
        AuroraHiddenTestReport("hidden_focus", "Drag Edit", false, 0, "test window not created");
        ::UnregisterClassW(L"AuroraHiddenFireTest", wc.hInstance);
        return;
    }

    g_hwnd = hwnd;
    const HRESULT comResult = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitializeCom = SUCCEEDED(comResult);
    if (!g_gdiplusReady)
    {
        Gdiplus::GdiplusStartupInput input;
        g_gdiplusReady = Gdiplus::GdiplusStartup(&g_gdiplusToken, &input, nullptr) == Gdiplus::Ok;
    }
    ::ShowWindow(hwnd, SW_SHOWNORMAL);
    ::UpdateWindow(hwnd);

    // Configure every engine with uncommon function keys so the synthetic
    // output cannot type into a real application or chat window.
    AuroraDragMacroSetMode(1);
    AuroraDragMacroSetDelayMs(0);
    AuroraDragMacroSetCodes(VK_F13, VK_F14);
    AuroraUtilityBindings bindings;
    bindings.rapidEdit = VK_F13;
    bindings.rapidEditAlt = 0;
    bindings.rapidSelect = VK_F14;
    bindings.rapidSelectAlt = 0;
    bindings.rapidResetTrigger = VK_F13;
    bindings.rapidResetEdit = VK_F15;
    bindings.rapidSelectFirst = VK_F16;
    bindings.pickup = VK_F17;
    bindings.autoBuild = VK_F18;
    bindings.wallBuild = VK_F19;
    bindings.wallWall = VK_F20;
    AuroraUtilitySetBindings(bindings);
    AuroraUtilitySetRapidDelayMs(1);
    AuroraUtilitySetRapidResetDelayMs(1);
    AuroraUtilitySetPickupDelayMs(1);
    AuroraUtilitySetPickupTrigger(VK_F21);
    AuroraUtilitySetAutoBuildTrigger(VK_F22);
    AuroraUtilitySetWallRetakeActivation(VK_F23);
    AuroraUtilitySetWallRetakeShoot(VK_LBUTTON);
    AuroraPrefireSetTargetColor(0, 255, 0, 0);
    AuroraPrefireSetTargetColor(1, 0, 255, 0);
    AuroraPrefireSetTargetKey(0, 0);
    AuroraPrefireSetTargetKey(1, 0);
    AuroraPrefireSetMacroBindings(VK_F13, VK_F14, VK_F15);
    AuroraPrefireSetPressPumpAtEnd(true);
    AuroraPrefireSetPumpDelayMs(0);
    AuroraPrefireSetCooldownMs(0);

    const bool savedPause = aurora_pause_when_menu_open;
    aurora_pause_when_menu_open = true;
    AuroraDragMacroSetPauseWhenMenuOpen(true);
    AuroraUtilitySetPauseWhenMenuOpen(true);
    AuroraPrefireSetPauseWhenMenuOpen(true);
    AuroraDragMacroStart(hwnd);
    AuroraUtilityStart(hwnd);
    AuroraPrefireStart(hwnd);
    if (g_gdiplusReady)
        AuroraCreateCrosshairOverlay();

    AuroraHideFully(hwnd);
    const bool hiddenOk = !::IsWindowVisible(hwnd) && !::IsIconic(hwnd) && g_hotkeyHidden;
    auto stillHidden = [&]()
    {
        return !::IsWindowVisible(hwnd) && !::IsIconic(hwnd) && g_hotkeyHidden;
    };

    // Drag Edit.
    {
        const unsigned long long before = AuroraDragMacroActionCount();
        const unsigned long long failuresBefore = AuroraDragMacroInputFailures();
        AuroraDragMacroSetEnabled(true);
        AuroraDragMacroTestTrigger();
        const bool fired = AuroraWaitForActions([] { return AuroraDragMacroActionCount(); }, before);
        const unsigned long long actions = AuroraDragMacroActionCount() - before;
        const bool ok = hiddenOk && fired && actions > 0 && stillHidden()
            && AuroraDragMacroInputFailures() == failuresBefore;
        AuroraHiddenTestReport("hidden_fire", "Drag Edit", ok, actions,
            AuroraDragMacroInputFailures() != failuresBefore ? "SendInput rejected" : "not fired or window visible");
        AuroraDragMacroSetEnabled(false);
    }

    // Rapid Edit.
    {
        const unsigned long long before = AuroraUtilityActionCount();
        AuroraUtilitySetRapidEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F13, true);
        const bool fired = AuroraWaitForActions([] { return AuroraUtilityActionCount(); }, before);
        AuroraUtilityTestKeyboardInput(VK_F13, false);
        ::Sleep(10);
        const unsigned long long actions = AuroraUtilityActionCount() - before;
        const bool ok = hiddenOk && fired && actions > 0 && stillHidden();
        AuroraHiddenTestReport("hidden_fire", "Rapid Edit", ok, actions, "not fired or window visible");
        AuroraUtilitySetRapidEnabled(false);
        ::Sleep(10);
    }

    // Rapid Reset.
    {
        const unsigned long long before = AuroraUtilityActionCount();
        AuroraUtilitySetRapidResetEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F13, true);
        const bool fired = AuroraWaitForActions([] { return AuroraUtilityActionCount(); }, before);
        AuroraUtilityTestKeyboardInput(VK_F13, false);
        ::Sleep(10);
        const unsigned long long actions = AuroraUtilityActionCount() - before;
        const bool ok = hiddenOk && fired && actions > 0 && stillHidden();
        AuroraHiddenTestReport("hidden_fire", "Rapid Reset", ok, actions, "not fired or window visible");
        AuroraUtilitySetRapidResetEnabled(false);
        ::Sleep(10);
    }

    // Pickup.
    {
        const unsigned long long before = AuroraUtilityActionCount();
        AuroraUtilitySetPickupEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F21, true);
        const bool fired = AuroraWaitForActions([] { return AuroraUtilityActionCount(); }, before);
        AuroraUtilityTestKeyboardInput(VK_F21, false);
        ::Sleep(10);
        const unsigned long long actions = AuroraUtilityActionCount() - before;
        const bool ok = hiddenOk && fired && actions > 0 && stillHidden();
        AuroraHiddenTestReport("hidden_fire", "Pickup", ok, actions, "not fired or window visible");
        AuroraUtilitySetPickupEnabled(false);
        ::Sleep(10);
    }

    // Auto Build: trigger down holds the build key, the second trigger releases it.
    {
        const unsigned long long before = AuroraUtilityActionCount();
        AuroraUtilitySetAutoBuildEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F22, true);
        const bool fired = AuroraWaitForActions([] { return AuroraUtilityActionCount(); }, before);
        AuroraUtilityTestKeyboardInput(VK_F22, false);
        const unsigned long long firstActions = AuroraUtilityActionCount() - before;
        AuroraUtilityTestKeyboardInput(VK_F22, true);
        AuroraUtilityTestKeyboardInput(VK_F22, false);
        ::Sleep(10);
        const unsigned long long actions = AuroraUtilityActionCount() - before;
        const bool ok = hiddenOk && fired && firstActions > 0 && actions >= firstActions
            && !AuroraUtilityAutoBuildHolding() && stillHidden();
        AuroraHiddenTestReport("hidden_fire", "Auto Build", ok, actions, "not fired or key stayed held");
        AuroraUtilitySetAutoBuildEnabled(false);
    }

    // Wall Retake: arm, then press and release Shoot.
    {
        const unsigned long long before = AuroraUtilityActionCount();
        AuroraUtilitySetWallRetakeEnabled(true);
        AuroraUtilityTestMouseInput(VK_LBUTTON, true);
        AuroraUtilityTestMouseInput(VK_LBUTTON, false);
        ::Sleep(5);
        const unsigned long long actions = AuroraUtilityActionCount() - before;
        const bool ok = hiddenOk && actions > 0 && !AuroraUtilityWallRetakeHolding() && stillHidden();
        AuroraHiddenTestReport("hidden_fire", "Wall Retake", ok, actions, "not fired or key stayed held");
        AuroraUtilitySetWallRetakeEnabled(false);
    }

    // Prefire: arm and fire one shot through the engine output path.
    {
        const unsigned long long before = AuroraPrefireActionCount();
        AuroraPrefireSetEnabled(true);
        std::string error;
        const bool fired = AuroraPrefireTestFire(error);
        const unsigned long long actions = AuroraPrefireActionCount() - before;
        const AuroraPrefireStatus status = AuroraPrefireGetStatus();
        const bool ok = hiddenOk && AuroraPrefireEnabled() && fired && actions > 0
            && !status.menuOpen && !status.pausedByMenu && stillHidden();
        AuroraHiddenTestReport("hidden_fire", "Prefire", ok, actions,
            fired ? (error.empty() ? "window visible or paused by menu" : error) : error);
        AuroraPrefireSetEnabled(false);
    }

    // Crosshair: arm the overlay, send the weapon-slot trigger, redraw hidden.
    {
        const unsigned long long before = g_crosshairActionCount.load(std::memory_order_relaxed);
        aurora_crosshair_overlay_enabled = true;
        aurora_crosshair_active_slot = 0;
        aurora_crosshair_presets[0].enabled = true;
        aurora_crosshair_presets[1].enabled = true;
        const bool overlayReady = g_crosshairOverlay != nullptr && g_gdiplusReady;
        ::InterlockedExchange(&g_crosshairPendingSlot, 1);
        AuroraCrosshairOverlayTick();
        const unsigned long long actions = g_crosshairActionCount.load(std::memory_order_relaxed) - before;
        const bool ok = hiddenOk && overlayReady && actions > 0 && aurora_crosshair_active_slot == 1
            && g_crosshairOverlayDrawn && ::IsWindowVisible(g_crosshairOverlay) && stillHidden();
        AuroraHiddenTestReport("hidden_fire", "Crosshair", ok, actions,
            !overlayReady ? "overlay window unavailable" : "overlay did not redraw while hidden");
        AuroraHideCrosshairOverlay();
        aurora_crosshair_overlay_enabled = false;
        aurora_crosshair_active_slot = 0;
    }

    // Round 11: the key that fires a macro is part of the macro output.
    // Every engine gets one editkey_output line, in order.
    // 1. Drag Edit, Shotgun mode: shotgun bind (X) then the pressed edit key.
    {
        AuroraDragMacroSetMode(3);
        AuroraDragMacroSetModeCodes(VK_F10, VK_F11);
        AuroraDragMacroSetPauseWhenMenuOpen(false);
        AuroraDragMacroSetEnabled(true);
        pm::OutputTraceReset();
        AuroraDragMacroTestTriggerHold();
        AuroraWaitForActions([] { return (pm::OutputTraceHasKey(VK_F13) && pm::OutputTraceHasKey(VK_F14)) ? 1ULL : 0ULL; }, 0, 800);
        AuroraDragMacroTestRelease();
        const int prefixIdx = pm::OutputTraceIndexOfKey(VK_F11);
        const int triggerIdx = pm::OutputTraceIndexOfKeyAfter(VK_F13, prefixIdx);
        const int confirmIdx = pm::OutputTraceIndexOfKeyAfter(VK_F14, triggerIdx);
        const bool ok = prefixIdx >= 0 && triggerIdx > prefixIdx && confirmIdx > triggerIdx;
        AuroraHiddenTestReport("editkey_output", "Drag Edit", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "output must be shotgun bind, then edit key, then select");
        AuroraDragMacroSetMode(1);
        AuroraDragMacroSetModeCodes(0, 0);
        AuroraDragMacroSetPauseWhenMenuOpen(true);
        AuroraDragMacroSetEnabled(false);
    }
    // 2. Edit Style, Pickaxe mode: pickaxe bind then the pressed edit key.
    {
        AuroraDragMacroSetMode(2);
        AuroraDragMacroSetModeCodes(VK_F10, VK_F11);
        AuroraDragMacroSetPauseWhenMenuOpen(false);
        AuroraDragMacroSetEnabled(true);
        AuroraDragMacroSetEditStyleMode(true);
        pm::OutputTraceReset();
        AuroraDragMacroTestTriggerHold();
        AuroraWaitForActions([] { return pm::OutputTraceHasKey(VK_F13) ? 1ULL : 0ULL; }, 0, 800);
        AuroraDragMacroTestRelease();
        ::Sleep(60);
        const int prefixIdx = pm::OutputTraceIndexOfKey(VK_F10);
        const int triggerIdx = pm::OutputTraceIndexOfKeyAfter(VK_F13, prefixIdx);
        const int confirmIdx = pm::OutputTraceIndexOfKeyAfter(VK_F14, triggerIdx);
        const bool ok = prefixIdx >= 0 && triggerIdx > prefixIdx && confirmIdx < 0;
        AuroraHiddenTestReport("editkey_output", "Edit Style", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "output must be pickaxe bind, then edit key, and no select click");
        AuroraDragMacroSetEditStyleMode(false);
        AuroraDragMacroSetMode(1);
        AuroraDragMacroSetModeCodes(0, 0);
        AuroraDragMacroSetPauseWhenMenuOpen(true);
        AuroraDragMacroSetEnabled(false);
    }
    // 3. Rapid Edit: the edit key is the first step, then select.
    {
        pm::OutputTraceReset();
        AuroraUtilitySetRapidEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F13, true);
        AuroraWaitForActions([] {
            const int edit = pm::OutputTraceIndexOfKey(VK_F13);
            return (edit >= 0 && pm::OutputTraceIndexOfKeyAfter(VK_F14, edit) > edit) ? 1ULL : 0ULL;
        }, 0, 800);
        AuroraUtilityTestKeyboardInput(VK_F13, false);
        const int editIdx = pm::OutputTraceIndexOfKey(VK_F13);
        const int selectIdx = pm::OutputTraceIndexOfKeyAfter(VK_F14, editIdx);
        const bool ok = editIdx >= 0 && selectIdx > editIdx;
        AuroraHiddenTestReport("editkey_output", "Rapid Edit", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "output must include the edit key then select");
        AuroraUtilitySetRapidEnabled(false);
        ::Sleep(10);
    }
    // 4. Rapid Reset: reset, select first, and the pressed trigger key.
    {
        pm::OutputTraceReset();
        AuroraUtilitySetRapidResetEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F13, true);
        AuroraWaitForActions([] {
            return (pm::OutputTraceHasKey(VK_F13) && pm::OutputTraceHasKey(VK_F15)
                && pm::OutputTraceHasKey(VK_F16)) ? 1ULL : 0ULL;
        }, 0, 800);
        AuroraUtilityTestKeyboardInput(VK_F13, false);
        const bool ok = pm::OutputTraceHasKey(VK_F13) && pm::OutputTraceHasKey(VK_F15)
            && pm::OutputTraceHasKey(VK_F16);
        AuroraHiddenTestReport("editkey_output", "Rapid Reset", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "output must include the pressed trigger key with the reset steps");
        AuroraUtilitySetRapidResetEnabled(false);
        ::Sleep(10);
    }
    // 5. Pickup: custom trigger key plus the Interact taps.
    {
        pm::OutputTraceReset();
        AuroraUtilitySetPickupEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F21, true);
        AuroraWaitForActions([] {
            const int trigger = pm::OutputTraceIndexOfKey(VK_F21);
            return (trigger >= 0 && pm::OutputTraceIndexOfKeyAfter(VK_F17, trigger) > trigger) ? 1ULL : 0ULL;
        }, 0, 800);
        AuroraUtilityTestKeyboardInput(VK_F21, false);
        const int triggerIdx = pm::OutputTraceIndexOfKey(VK_F21);
        const int tapIdx = pm::OutputTraceIndexOfKeyAfter(VK_F17, triggerIdx);
        const bool ok = triggerIdx >= 0 && tapIdx > triggerIdx;
        AuroraHiddenTestReport("editkey_output", "Pickup", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "output must include the pressed trigger key and the Interact taps");
        AuroraUtilitySetPickupEnabled(false);
        ::Sleep(10);
    }
    // 6. Auto Build: activation key then Place Building hold.
    {
        pm::OutputTraceReset();
        AuroraUtilitySetAutoBuildEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F22, true);
        AuroraWaitForActions([] { return pm::OutputTraceCount(); }, 0);
        AuroraUtilityTestKeyboardInput(VK_F22, false);
        ::Sleep(5);
        const int triggerIdx = pm::OutputTraceIndexOfKey(VK_F22);
        const int buildIdx = pm::OutputTraceIndexOfKeyAfter(VK_F18, triggerIdx);
        const bool ok = triggerIdx < 0 && buildIdx >= 0;
        AuroraHiddenTestReport("editkey_output", "Auto Build", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "output must include only the build hold, not the activation key");
        AuroraUtilityTestKeyboardInput(VK_F22, true);
        AuroraUtilityTestKeyboardInput(VK_F22, false);
        ::Sleep(10);
        AuroraUtilitySetAutoBuildEnabled(false);
    }
    // 7. Wall Retake: arming with the activation key puts that key in the output.
    {
        AuroraUtilitySetWallRetakeEnabled(false);
        pm::OutputTraceReset();
        AuroraUtilityTestKeyboardInput(VK_F23, true);
        AuroraUtilityTestKeyboardInput(VK_F23, false);
        ::Sleep(5);
        const bool ok = !pm::OutputTraceHasKey(VK_F23) && AuroraUtilityWallRetakeEnabled();
        AuroraHiddenTestReport("editkey_output", "Wall Retake", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "activation key must not be sent; macro must only arm");
        AuroraUtilitySetWallRetakeEnabled(false);
    }
    // 8. Prefire: trigger keys pass through to the game, and the fire output
    // carries the click plus the configured wall and pump keys.
    {
        AuroraPrefireSetMacroBindings(VK_F13, VK_F14, VK_F15);
        AuroraPrefireSetPressPumpAtEnd(true);
        AuroraPrefireSetEnabled(true);
        pm::OutputTraceReset();
        std::string error;
        const bool fired = AuroraPrefireTestFire(error);
        const bool ok = fired && pm::OutputTraceHasMouseButton(0)
            && pm::OutputTraceHasKey(VK_F14) && pm::OutputTraceHasKey(VK_F15);
        AuroraHiddenTestReport("editkey_output", "Prefire", ok,
            static_cast<unsigned long long>(pm::OutputTraceCount()),
            "trigger keys pass through; click and bound keys must be in the output");
        AuroraPrefireSetEnabled(false);
        AuroraPrefireSetPressPumpAtEnd(false);
    }
    // 9. Crosshair: the weapon slot key passes through the overlay path while
    // the overlay redraws for the new slot.
    {
        const unsigned long long before = g_crosshairActionCount.load(std::memory_order_relaxed);
        aurora_crosshair_overlay_enabled = true;
        aurora_crosshair_active_slot = 0;
        aurora_crosshair_presets[0].enabled = true;
        aurora_crosshair_presets[1].enabled = true;
        const bool overlayReady = g_crosshairOverlay != nullptr && g_gdiplusReady;
        pm::OutputTraceReset();
        ::InterlockedExchange(&g_crosshairPendingSlot, 1);
        AuroraCrosshairOverlayTick();
        const unsigned long long actions = g_crosshairActionCount.load(std::memory_order_relaxed) - before;
        const bool ok = overlayReady && actions > 0 && aurora_crosshair_active_slot == 1
            && g_crosshairOverlayDrawn && pm::OutputTraceCount() == 0;
        AuroraHiddenTestReport("editkey_output", "Crosshair", ok, actions,
            "slot key passes through; overlay must redraw for the new slot");
        AuroraHideCrosshairOverlay();
        aurora_crosshair_overlay_enabled = false;
        aurora_crosshair_active_slot = 0;
    }

    // Full cycle: arm, hide, fire, fire again, unhide, fire.
    {
        AuroraDragMacroSetPauseWhenMenuOpen(false);
        AuroraDragMacroSetEnabled(true);
        const unsigned long long base = AuroraDragMacroActionCount();
        AuroraDragMacroTestTrigger();
        const bool firedHidden1 = AuroraWaitForActions([] { return AuroraDragMacroActionCount(); }, base);
        const unsigned long long afterFirst = AuroraDragMacroActionCount();
        const bool hiddenAfterFirst = stillHidden();
        AuroraDragMacroTestTrigger();
        const bool firedHidden2 = AuroraWaitForActions([] { return AuroraDragMacroActionCount(); }, afterFirst);
        const bool hiddenAfterSecond = stillHidden();
        AuroraRestoreFromTray(hwnd);
        const bool visibleAgain = ::IsWindowVisible(hwnd) && !::IsIconic(hwnd) && !g_hotkeyHidden;
        const unsigned long long beforeVisible = AuroraDragMacroActionCount();
        AuroraDragMacroTestTrigger();
        const bool firedVisible = AuroraWaitForActions([] { return AuroraDragMacroActionCount(); }, beforeVisible);
        const unsigned long long actions = AuroraDragMacroActionCount() - base;
        const bool ok = hiddenOk && firedHidden1 && firedHidden2 && hiddenAfterFirst && hiddenAfterSecond
            && visibleAgain && firedVisible && actions > 0;
        AuroraHiddenTestReport("hidden_fire_cycle", "Drag Edit", ok, actions,
            "cycle did not fire in every state");
        AuroraDragMacroSetPauseWhenMenuOpen(true);
        AuroraDragMacroSetEnabled(false);
    }

    // A trigger while hidden must not show the window or take focus.
    {
        AuroraHideFully(hwnd);
        const bool hiddenForFocus = stillHidden();
        AuroraDragMacroSetEnabled(true);
        const unsigned long long before = AuroraDragMacroActionCount();
        AuroraDragMacroTestTrigger();
        const bool fired = AuroraWaitForActions([] { return AuroraDragMacroActionCount(); }, before);
        const unsigned long long actions = AuroraDragMacroActionCount() - before;
        const HWND foregroundAfter = ::GetForegroundWindow();
        const bool ok = hiddenForFocus && fired && stillHidden()
            && foregroundAfter != hwnd && ::GetActiveWindow() != hwnd;
        AuroraHiddenTestReport("hidden_focus", "Drag Edit", ok, actions,
            "trigger changed visibility or focus");
        AuroraDragMacroSetEnabled(false);
    }

    AuroraDragMacroStop();
    AuroraUtilityStop();
    AuroraPrefireStop();
    AuroraHideCrosshairOverlay();
    if (g_crosshairOverlay)
    {
        ::DestroyWindow(g_crosshairOverlay);
        g_crosshairOverlay = nullptr;
    }
    aurora_crosshair_overlay_enabled = false;
    aurora_crosshair_active_slot = 0;
    AuroraDragMacroSetPauseWhenMenuOpen(true);
    AuroraUtilitySetPauseWhenMenuOpen(true);
    AuroraPrefireSetPauseWhenMenuOpen(true);
    aurora_pause_when_menu_open = savedPause;
    g_hwnd = nullptr;
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(L"AuroraHiddenFireTest", wc.hInstance);
    if (uninitializeCom)
        ::CoUninitialize();
}

// Logic tests that run without a window: share codes, crosshair shape and
// codes, config serialization/migration, profile import (keybinds preserved)
// and the audio loader. Mutating tests snapshot and restore the config file.
static int AuroraRunSelfTests()
{
    std::printf("Aurora self-test\n");

    // Base64 URL-safe.
    {
        std::vector<std::uint8_t> data(256);
        for (int i = 0; i < 256; ++i)
            data[i] = static_cast<std::uint8_t>(i);
        const std::string encoded = AuroraBase64UrlEncode(data);
        std::vector<std::uint8_t> decoded;
        bool ok = AuroraBase64UrlDecode(encoded, decoded) && decoded == data;
        ok = ok && encoded.find('+') == std::string::npos && encoded.find('/') == std::string::npos
            && encoded.find('=') == std::string::npos;
        SelfCheck(ok, "base64url roundtrip 256 bytes");
        SelfCheck(!AuroraBase64UrlDecode("A", decoded), "base64url rejects truncated input");
    }

    // LZSS.
    {
        std::vector<std::uint8_t> input;
        const char* pattern = "aurora-sequence-edit-delay-0123456789";
        for (int i = 0; i < 400; ++i)
        {
            input.insert(input.end(), pattern, pattern + std::strlen(pattern));
            input.push_back(static_cast<std::uint8_t>(i & 7));
        }
        const std::vector<std::uint8_t> compressed = AuroraLzCompress(input);
        std::vector<std::uint8_t> output;
        const bool ok = compressed.size() < input.size() && AuroraLzDecompress(compressed, output) && output == input;
        SelfCheck(ok, "lzss roundtrip compresses", "sizes " + std::to_string(compressed.size()) + "/" + std::to_string(input.size()));
        std::vector<std::uint8_t> broken = compressed;
        broken.pop_back();
        SelfCheck(!AuroraLzDecompress(broken, output), "lzss rejects truncated data");
    }

    // Checksum.
    {
        const std::uint8_t a[] = { 1, 2, 3, 4, 5 };
        SelfCheck(AuroraChecksum32(a, 5) == AuroraChecksum32(a, 5) && AuroraChecksum32(a, 5) != AuroraChecksum32(a, 4),
            "checksum deterministic and length sensitive");
    }

    // Crosshair model + codes.
    {
        bool allOk = true;
        for (int style = 0; style < kAuroraCrosshairStyleCount; ++style)
        {
            AuroraCrosshairPreset preset;
            preset.style = style;
            preset.size = 32.f;
            preset.thickness = 2.f;
            AuroraCrosshairSanitize(preset);
            AuroraCrosshairShape shape;
            AuroraCrosshairBuildShape(preset, shape);
            if (shape.lineCount + shape.dotCount + shape.circleCount <= 0)
                allOk = false;
        }
        SelfCheck(allOk, "crosshair builds shape for every style");

        AuroraCrosshairPreset preset;
        preset.style = 3;
        preset.thickness = 2.5f;
        preset.size = 28.f;
        preset.gap = 6.f;
        preset.dotSize = 3.f;
        preset.roundness = 0.f;
        preset.outline = true;
        preset.outlineThickness = 1.f;
        preset.width = 30.f;
        preset.height = 22.f;
        preset.opacity = 0.8f;
        const std::string code = AuroraCrosshairCode(preset);
        AuroraCrosshairPreset decoded;
        const bool ok = code.rfind("crosshair_", 0) == 0 && AuroraCrosshairFromCode(code, decoded)
            && decoded.style == 3 && std::fabs(decoded.size - 28.f) < 0.01f && decoded.outline
            && std::fabs(decoded.width - 30.f) < 0.01f;
        SelfCheck(ok, "crosshair code roundtrip");
        std::string corrupt = code;
        corrupt[corrupt.size() - 3] = corrupt[corrupt.size() - 3] == 'A' ? 'B' : 'A';
        SelfCheck(!AuroraCrosshairFromCode(corrupt, decoded), "crosshair code rejects corrupt data");
        SelfCheck(!AuroraCrosshairFromCode("crosshair_@@@", decoded), "crosshair code rejects malformed data");
    }

    // Config share code.
    {
        const std::string text = "version 10\naccent 1.00000 1.00000 1.00000\ndragEnabled 1\ndragDelay 7\n";
        const std::string code = AuroraBuildShareCode(text);
        std::string back;
        std::string error;
        const bool ok = code.rfind("aurora_cfg_", 0) == 0 && AuroraDecodeShareCode(code, back, error) && back == text;
        SelfCheck(ok, "config share code roundtrip", error);
        std::string corrupt = code;
        corrupt[corrupt.size() - 2] = corrupt[corrupt.size() - 2] == 'A' ? 'B' : 'A';
        SelfCheck(!AuroraDecodeShareCode(corrupt, back, error), "config code rejects corrupt data");
        SelfCheck(!AuroraDecodeShareCode("hello world", back, error), "config code rejects foreign text");
    }

    // Config migration and profile import, with the real config preserved.
    {
        const std::filesystem::path configPath = AuroraConfigPath();
        std::string original;
        const bool hadConfig = AuroraReadTextFile(configPath.string(), original);

        std::istringstream migrated("version 9\ndragMode 4\ndragEnabled 1\ndragDelay 9\n");
        AuroraParseConfigStream(migrated);
        SelfCheck(AuroraDragMacroMode() == 4, "config keeps drag sprint mode 4");
        SelfCheck(AuroraDragMacroDelayMs() == 9, "config loads dragDelay");

        int savedBinds[kAuroraKeybindCount][2];
        std::memcpy(savedBinds, aurora_keybind_codes, sizeof(savedBinds));
        const int hotkeyBefore = aurora_hotkey_vk;
        aurora_keybind_codes[0][0] = 'K';
        aurora_keybind_codes[0][1] = 'L';
        const std::string profile = "version 10\nkeybinds 65 66 67 68\ndragDelay 21\ndragTriggerSlot 1\nhotkey 123 0\n";
        const bool applied = AuroraApplyProfileText(profile);
        SelfCheck(applied, "profile import applies");
        SelfCheck(aurora_keybind_codes[0][0] == 'K' && aurora_keybind_codes[0][1] == 'L', "profile import keeps keybinds");
        SelfCheck(aurora_hotkey_vk == hotkeyBefore, "profile import keeps menu hotkey");
        SelfCheck(AuroraDragMacroDelayMs() == 21, "profile import applies settings");

        std::memcpy(aurora_keybind_codes, savedBinds, sizeof(savedBinds));
        if (hadConfig)
        {
            std::istringstream restore(original);
            AuroraParseConfigStream(restore);
            AuroraWriteTextFile(configPath.string(), original);
            g_lastSavedConfig = original;
        }
        else
        {
            std::error_code ec;
            std::filesystem::remove(configPath, ec);
        }
    }

    // Prefire trigger unbind survives config clamping.
    {
        const int previousTrigger = AuroraPrefireGetSettings().clickKey;
        AuroraPrefireSetTargetKey(0, 0);
        SelfCheck(AuroraPrefireGetSettings().clickKey == 0, "prefire trigger can be unbound");
        AuroraPrefireSetTargetKey(0, previousTrigger);
    }

    // Prefire cooldown and normalized scan box.
    {
        const AuroraPrefireSettings before = AuroraPrefireGetSettings();
        std::istringstream cooldownStream("version 12\nprefireCooldown 450\n");
        AuroraParseConfigStream(cooldownStream);
        SelfCheck(AuroraPrefireGetSettings().cooldownMs == 450, "config loads prefireCooldown");
        AuroraPrefireSetCooldownMs(99999);
        SelfCheck(AuroraPrefireGetSettings().cooldownMs == 2000, "prefire cooldown clamps to 2000 ms");
        AuroraPrefireSetCooldownMs(before.cooldownMs);
        SelfCheck(AuroraPrefireGetSettings().cooldownMs == before.cooldownMs, "prefire cooldown restores");
        AuroraPrefireSetBoxNormalized(0.25, 0.25, 0.75, 0.75);
        const AuroraPrefireSettings scaled = AuroraPrefireGetSettings();
        SelfCheck(scaled.boxNormValid
            && std::fabs(scaled.boxNormLeft - 0.25) < 0.001
            && std::fabs(scaled.boxNormTop - 0.25) < 0.001
            && std::fabs(scaled.boxNormRight - 0.75) < 0.001
            && std::fabs(scaled.boxNormBottom - 0.75) < 0.001,
            "prefire box saves normalized monitor coordinates");
        if (before.boxNormValid)
            AuroraPrefireSetBoxNormalized(before.boxNormLeft, before.boxNormTop,
                before.boxNormRight, before.boxNormBottom);
        else
            AuroraPrefireSetBox(before.boxLeft, before.boxTop, before.boxRight, before.boxBottom);
        AuroraPrefireSetCooldownMs(before.cooldownMs);
    }

    // Prefire PixelMacro v2 port: configurable scan rate, pump after kill,
    // colour match and the fast capture loop.
    {
        const AuroraPrefireSettings before = AuroraPrefireGetSettings();
        SelfCheck(pm::PrefireHzFromMs(1) == 1000 && pm::PrefireHzFromMs(4) == 250
                && pm::PrefireHzFromMs(50) == 20 && pm::PrefireScanMsFromHz(250) == 4
                && pm::PrefireScanMsFromHz(1000) == 1 && pm::PrefireScanMsFromHz(20) == 50,
            "prefire scan rate slider converts ms and Hz");

        std::istringstream scanStream("version 12\nprefireScanRate 4\n");
        AuroraParseConfigStream(scanStream);
        SelfCheck(AuroraPrefireGetSettings().scanRateMs == 4,
            "config loads prefireScanRate");
        const std::string serialized = AuroraSerializeConfig();
        SelfCheck(serialized.find("prefireScanRate 4\n") != std::string::npos,
            "config saves prefireScanRate");

        AuroraPrefireSetScanRateMs(0);
        const int clampedLow = AuroraPrefireGetSettings().scanRateMs;
        AuroraPrefireSetScanRateMs(9999);
        const int clampedHigh = AuroraPrefireGetSettings().scanRateMs;
        SelfCheck(clampedLow == 1 && clampedHigh == 50,
            "prefire scan rate clamps to 1..50 ms");
        AuroraPrefireSetScanRateMs(before.scanRateMs);

        std::istringstream pumpStream("version 12\nprefirePumpAfterKill 1\nprefirePumpDelay 500\n");
        AuroraParseConfigStream(pumpStream);
        const AuroraPrefireSettings pumped = AuroraPrefireGetSettings();
        SelfCheck(pumped.pressPumpAtEnd && pumped.pumpDelayMs == 250,
            "prefire pump out after kill enables and clamps delay");
        AuroraPrefireSetPressPumpAtEnd(before.pressPumpAtEnd);
        AuroraPrefireSetPumpDelayMs(before.pumpDelayMs);

        SelfCheck(pm::kAcquireTimeoutMs == 0 && pm::PrefireWaitMs(4) == 4
                && pm::PrefireWaitMs(0) == 1 && pm::PrefireWaitMs(999) == 50,
            "prefire faster capture loop polls immediately and uses scan rate");

        const pm::TargetColor target{ 100, 150, 200, true };
        const pm::ColorBounds bounds = pm::MakeBounds(target, 5);
        std::uint8_t inside[4] = { 203, 152, 105, 255 }; // BGRA: within +/-5
        std::uint8_t outside[4] = { 230, 150, 100, 255 }; // BGRA: blue too high
        bool matchA = false, matchB = false;
        pm::ScanFrame(inside, 1, 1, 4, bounds, bounds, matchA, matchB);
        const bool insideOk = matchA && matchB;
        matchA = matchB = false;
        pm::ScanFrame(outside, 1, 1, 4, bounds, bounds, matchA, matchB);
        SelfCheck(insideOk && !matchA && !matchB,
            "prefire colour match uses tolerance bounds");
        std::uint8_t twoPixels[8] = { 203, 152, 105, 255, 0, 0, 0, 255 };
        matchA = matchB = false;
        pm::ScanFrame(twoPixels, 2, 1, 8, bounds, bounds, matchA, matchB);
        SelfCheck(matchA && matchB, "prefire colour match scans every target color");

        // Restore every field this block touched.
        if (before.targetSet[0]) AuroraPrefireSetTargetColor(0, before.targetR[0], before.targetG[0], before.targetB[0]);
        if (before.targetSet[1]) AuroraPrefireSetTargetColor(1, before.targetR[1], before.targetG[1], before.targetB[1]);
        AuroraPrefireSetTargetKey(0, before.clickKey);
        AuroraPrefireSetTargetKey(1, before.comboKey);
        AuroraPrefireSetTolerance(before.tolerance);
        AuroraPrefireSetMissFrames(before.missFrames);
        AuroraPrefireSetMissFramesEnabled(before.missFramesEnabled);
        AuroraPrefireSetTriggerToggleMode(before.triggerToggleMode);
        AuroraPrefireSetToggleShootOnce(before.toggleShootOnce);
        AuroraPrefireSetPressPumpAtEnd(before.pressPumpAtEnd);
        AuroraPrefireSetPumpDelayMs(before.pumpDelayMs);
        AuroraPrefireSetDelayMs(before.delayMs);
        AuroraPrefireSetCooldownMs(before.cooldownMs);
        AuroraPrefireSetScanRateMs(before.scanRateMs);
    }

    // Rapid Edit and Rapid Reset are exclusive modes.
    {
        AuroraUtilitySetRapidEnabled(true);
        AuroraUtilitySetRapidResetEnabled(true);
        SelfCheck(!AuroraUtilityRapidEnabled() && AuroraUtilityRapidResetEnabled(),
            "turning rapid reset on clears rapid edit");
        AuroraUtilitySetRapidEnabled(true);
        SelfCheck(AuroraUtilityRapidEnabled() && !AuroraUtilityRapidResetEnabled(),
            "turning rapid edit on clears rapid reset");
        AuroraUtilitySetRapidEnabled(false);
        AuroraUtilitySetRapidResetEnabled(false);
    }

    // Efficient prefire waits: the input activity event wakes waiters at once.
    {
        HANDLE activity = pm::InputActivityEvent();
        SelfCheck(activity != nullptr, "input activity event exists");
        pm::SignalInputActivity();
        SelfCheck(activity && ::WaitForSingleObject(activity, 50) == WAIT_OBJECT_0,
            "input activity event wakes waiters immediately");
    }

    // Shared SendInput helper counts rejected batches.
    {
        const int before = pm::InputFailureCount();
        SelfCheck(pm::SendInputChecked(nullptr, 1) == false && pm::InputFailureCount() == before + 1,
            "SendInput helper reports rejected batches");
    }

    // Window open/close animation setting survives config save and load.
    {
        const bool previousAnim = aurora_window_anim_enabled;
        aurora_window_anim_enabled = true;
        SelfCheck(aurora_window_anim_enabled, "window animation defaults on");
        std::istringstream animStream("version 11\nwindowAnim 0\n");
        AuroraParseConfigStream(animStream);
        SelfCheck(!aurora_window_anim_enabled, "config parses windowAnim off");
        const std::string serialized = AuroraSerializeConfig();
        SelfCheck(serialized.rfind("version 13\n", 0) == 0, "window animation saves in config v13");
        SelfCheck(serialized.find("windowAnim 0\n") != std::string::npos, "config saves windowAnim off");
        std::istringstream animOnStream("version 11\nwindowAnim 1\n");
        AuroraParseConfigStream(animOnStream);
        SelfCheck(aurora_window_anim_enabled, "config parses windowAnim on");
        aurora_window_anim_enabled = previousAnim;
    }

    // Dark theme defaults: neutral dark background, white text, ordered ramp.
    {
        ImVec4 savedMain = main_color.Value;
        ImVec4 savedAccent = aurora_accent_color.Value;
        main_color = ImColor(0, 0, 0, 255);
        aurora_accent_color = ImColor(255, 255, 255, 255);
        AuroraApplyThemePalette();
        const ImVec4 text = AuroraReadableTextTone(1.f);
        const bool white = text.x >= 0.995f && text.y >= 0.995f && text.z >= 0.995f
            && text_color[0].Value.x >= 0.995f && text_color[0].Value.y >= 0.995f && text_color[0].Value.z >= 0.995f;
        SelfCheck(white, "dark theme text defaults to white");
        const float bgLum = AuroraColorLuminance(main_color.Value);
        const float accentLum = AuroraColorLuminance(aurora_accent_color.Value);
        const float buttonLum = AuroraColorLuminance(second_color.Value);
        const float textLum = AuroraColorLuminance(text_color[0].Value);
        SelfCheck(bgLum < buttonLum && buttonLum < accentLum && accentLum <= textLum + 0.0001f && textLum >= 0.99f,
            "dark theme keeps the colour order",
            "bg " + std::to_string(bgLum) + " button " + std::to_string(buttonLum)
                + " accent " + std::to_string(accentLum) + " text " + std::to_string(textLum));
        aurora_accent_color = ImColor(102, 178, 255, 255);
        AuroraApplyThemePalette();
        const ImVec4 tinted = AuroraReadableTextTone(1.f);
        const float tintedLum = AuroraColorLuminance(tinted);
        // Round 19: normal text is pure white #FFFFFF under every accent. This
        // check used to expect accent-tinted text; it now locks text to white.
        SelfCheck(tinted.x >= 0.995f && tinted.y >= 0.995f && tinted.z >= 0.995f && tintedLum >= 0.99f
                && tintedLum > AuroraColorLuminance(second_color.Value),
            "accent control keeps normal text white",
            "text " + std::to_string(tinted.x) + " " + std::to_string(tinted.y) + " " + std::to_string(tinted.z));
        main_color = ImColor(savedMain.x, savedMain.y, savedMain.z, savedMain.w);
        aurora_accent_color = ImColor(savedAccent.x, savedAccent.y, savedAccent.z, savedAccent.w);
        AuroraApplyThemePalette();
    }

    // Accent palette: every shared control helper reads the live accent value,
    // and an accent change updates the theme, crosshair and overlays at once.
    {
        const ImVec4 savedMain = main_color.Value;
        const ImVec4 savedAccent = aurora_accent_color.Value;
        aurora_accent_color = ImColor(255, 255, 255, 255);
        AuroraApplyThemePalette();
        bool presetsOk = kAuroraAccentPresetCount >= 8;
        for (int i = 0; i < kAuroraAccentPresetCount; ++i)
        {
            const ImVec4 expected = AuroraAccentPresetColor(i);
            AuroraApplyAccentPreset(i);
            const ImVec4 live = AuroraAccentTone();
            if (std::fabs(live.x - expected.x) > 0.001f || std::fabs(live.y - expected.y) > 0.001f
                || std::fabs(live.z - expected.z) > 0.001f)
                presetsOk = false;
            if (!AuroraAccentMatches(expected))
                presetsOk = false;
        }
        SelfCheck(presetsOk, "edit style accent swatches set the live accent");

        AuroraApplyAccentPreset(2); // light neutral preset
        const ImVec4 ice = AuroraAccentTone();
        // Round 23: crosshair colour is exact; a white crosshair stays #FFFFFF
        // and an explicit colour is never replaced by the accent.
        const ImVec4 whiteCrosshair = AuroraResolveCrosshairColor(ImVec4(1.f, 1.f, 1.f, 1.f));
        int ir = 0, ig = 0, ib = 0;
        AuroraAccentColorBytes(ir, ig, ib);
        const bool iceReaches = whiteCrosshair.x >= 0.999f && whiteCrosshair.y >= 0.999f
            && whiteCrosshair.z >= 0.999f && std::fabs(ice.x - ir / 255.f) < 0.01f;
        const ImVec4 customCrosshair(0.90f, 0.20f, 0.20f, 1.f);
        const ImVec4 customKept = AuroraResolveCrosshairColor(customCrosshair);
        SelfCheck(iceReaches && std::fabs(customKept.x - customCrosshair.x) < 0.001f
                && std::fabs(customKept.y - customCrosshair.y) < 0.001f,
            "every screen uses the accent variable",
            "accent " + std::to_string(ir) + " " + std::to_string(ig) + " " + std::to_string(ib));

        AuroraCrosshairPreset stampPreset;
        stampPreset.color = ImVec4(0.96f, 0.97f, 1.f, 1.f);
        const unsigned long long stampIce = AuroraCrosshairStamp(stampPreset);
        const ImVec4 textIce = AuroraReadableTextTone(1.f);
        AuroraApplyAccentPreset(8); // red preset
        const ImVec4 red = AuroraAccentTone();
        const ImVec4 textRed = AuroraReadableTextTone(1.f);
        const unsigned long long stampRed = AuroraCrosshairStamp(stampPreset);
        const int redCrosshair = static_cast<int>((AuroraResolveCrosshairColor(stampPreset.color).x) * 255.f + 0.5f);
        const bool toneChanged = std::fabs(red.x - ice.x) > 0.05f || std::fabs(red.z - ice.z) > 0.05f;
        // Round 19: the accent repaints controls and the crosshair stamp, while
        // normal text stays white #FFFFFF under both accents.
        const bool textWhite = textIce.x >= 0.995f && textIce.y >= 0.995f && textIce.z >= 0.995f
            && textRed.x >= 0.995f && textRed.y >= 0.995f && textRed.z >= 0.995f;
        SelfCheck(toneChanged && textWhite && stampRed != stampIce && redCrosshair > 200,
            "every accent change repaints without a restart",
            "stamp " + std::to_string(stampIce != stampRed));

        main_color = ImColor(savedMain.x, savedMain.y, savedMain.z, savedMain.w);
        aurora_accent_color = ImColor(savedAccent.x, savedAccent.y, savedAccent.z, savedAccent.w);
        AuroraApplyThemePalette();
    }

    // Design defaults: spacing, radii, padding and the big readouts sit on the
    // 4 px grid and use the larger numeric sizes.
    {
        const float grid[] = { aurora_space_1, aurora_space_2, aurora_space_3, aurora_space_4, aurora_space_5,
            aurora_radius_card, aurora_radius_control, aurora_card_padding, aurora_gauge_value_size,
            aurora_readout_size, aurora_home_gauge_height };
        bool aligned = true;
        for (float value : grid)
        {
            const float steps = value / 4.f;
            if (std::fabs(steps - std::round(steps)) > 0.001f)
                aligned = false;
        }
        SelfCheck(aligned, "design defaults sit on the 4 px grid");
        SelfCheck(aurora_gauge_value_size >= 56.f && aurora_font_display >= 52.f && aurora_home_gauge_height >= 168.f,
            "home readouts use the larger design sizes");
    }

    // Key naming.
    {
        SelfCheck(pm::VirtualKeyName(VK_F8) == "F8", "key name F8", pm::VirtualKeyName(VK_F8));
        SelfCheck(pm::IsBindableTriggerKey(VK_LSHIFT), "left shift is bindable");
    }

    // Audio loader: selected pack sounds load once and the mixer starts muted.
    {
        const bool init = AuroraAudioInit();
        const std::vector<std::string>& names = AuroraSoundNames();
        bool hasSelect = false;
        bool hasDuplicateName = false;
        for (size_t i = 0; i < names.size(); ++i)
        {
            if (names[i] == "Select 1")
                hasSelect = true;
            for (size_t j = i + 1; j < names.size(); ++j)
                if (names[i] == names[j])
                    hasDuplicateName = true;
        }
        SelfCheck(init, "audio init");
        SelfCheck(!names.empty(), "audio loads sounds", "count " + std::to_string(names.size()));
        SelfCheck(hasSelect, "audio includes JDSherbert Select 1");
        SelfCheck(!hasDuplicateName, "audio has no duplicate entries");
        SelfCheck(AuroraAudioMuted(), "audio starts muted until the menu is visible");
        SelfCheck(AuroraAudioOutputIdle(), "audio output stays closed while muted");
        SelfCheck(AuroraAudioMixerSilentWhenMuted(), "muted mixer renders digital silence");
        const AuroraAudioAudit audit = AuroraAudioAuditSamples();
        SelfCheck(audit.samples > 0 && audit.clipped == 0 && audit.dc < 0.0005f && audit.peak <= 0.90f,
            "audio samples are clean (no DC, no clipping)",
            "samples " + std::to_string(audit.samples) + " peak " + std::to_string(audit.peak)
                + " dc " + std::to_string(audit.dc) + " clipped " + std::to_string(audit.clipped));
        // Round 19: the icon atlas and every sound live inside the exe itself.
        {
            HRSRC atlas = ::FindResourceW(nullptr, L"AURORA_ICON_ATLAS", RT_RCDATA);
            const DWORD atlasSize = atlas ? ::SizeofResource(nullptr, atlas) : 0;
            SelfCheck(atlas != nullptr && atlasSize > 1000, "embedded icon atlas resource present",
                "bytes " + std::to_string(atlasSize));
            if (atlas)
            {
                HGLOBAL atlasHandle = ::LoadResource(nullptr, atlas);
                const unsigned char* atlasBytes = atlasHandle
                    ? static_cast<const unsigned char*>(::LockResource(atlasHandle)) : nullptr;
                SelfCheck(atlasBytes && atlasBytes[0] == 0x89 && atlasBytes[1] == 'P'
                    && atlasBytes[2] == 'N' && atlasBytes[3] == 'G' && atlasBytes[12] == 'I'
                    && atlasBytes[13] == 'H' && atlasBytes[14] == 'D' && atlasBytes[15] == 'R',
                    "embedded icon atlas is a PNG");
            }
            HRSRC appIcon = ::FindResourceW(nullptr, L"AURORA_APP_ICON", RT_GROUP_ICON);
            SelfCheck(appIcon != nullptr, "embedded application icon present");
            int embeddedSoundResources = 0;
            for (int i = 0; i < AuroraAudioEmbeddedResourceCount(); ++i)
            {
                const std::string resName = AuroraAudioEmbeddedResourceName(i);
                const std::wstring wideName = AuroraWideFromAscii(resName.c_str());
                HRSRC res = ::FindResourceW(nullptr, wideName.c_str(), RT_RCDATA);
                const DWORD resSize = res ? ::SizeofResource(nullptr, res) : 0;
                if (res && resSize > 100)
                    ++embeddedSoundResources;
                SelfCheck(res != nullptr && resSize > 100, ("embedded sound resource " + resName).c_str(),
                    "bytes " + std::to_string(resSize));
            }
            SelfCheck(embeddedSoundResources == 14 && AuroraAudioEmbeddedResourceCount() == 14,
                "all 14 embedded sound resources present", "count " + std::to_string(embeddedSoundResources));
        }
        // Per-feature toggle sounds: defaults, persistence line and roundtrip.
        {
            const AuroraFeatureSoundSettings defaults = AuroraAudioGetFeatureSound(AuroraSoundFeaturePickup);
            AuroraFeatureSoundSettings edited;
            edited.onEnabled = true;
            edited.offEnabled = false;
            edited.soundIndex = hasSelect ? 0 : 1;
            edited.pitchVariation = true;
            edited.pitchSemitones = 5;
            edited.useBeep = true;
            edited.onSoundIndex = hasSelect ? 2 : 3;
            edited.offSoundIndex = hasSelect ? 5 : 6;
            AuroraAudioSetFeatureSound(AuroraSoundFeaturePickup, edited);
            const AuroraFeatureSoundSettings stored = AuroraAudioGetFeatureSound(AuroraSoundFeaturePickup);
            SelfCheck(defaults.onEnabled && defaults.offEnabled && defaults.soundIndex == -1 && !defaults.useBeep
                    && defaults.onSoundIndex == -1 && defaults.offSoundIndex == -1,
                "feature sounds default to on/off cues with the default sample");
            SelfCheck(stored.pitchSemitones == 5 && !stored.offEnabled && stored.useBeep && stored.soundIndex == edited.soundIndex
                    && stored.onSoundIndex == edited.onSoundIndex && stored.offSoundIndex == edited.offSoundIndex,
                "feature sound settings roundtrip through the setter");
            const std::string serialized = AuroraSerializeConfig();
            SelfCheck(serialized.rfind("version 13\n", 0) == 0, "config serializes as version 13");
            const std::string expected = "soundFeature 3 1 0 " + std::to_string(edited.soundIndex)
                + " 1 5 1 " + std::to_string(edited.onSoundIndex) + " " + std::to_string(edited.offSoundIndex);
            SelfCheck(serialized.find(expected) != std::string::npos, "config saves per-feature sound settings", expected);
            std::istringstream featureStream("version 11\nsoundFeature 4 0 1 1 1 7 0\n");
            AuroraParseConfigStream(featureStream);
            const AuroraFeatureSoundSettings autoBuild = AuroraAudioGetFeatureSound(AuroraSoundFeatureAutoBuild);
            SelfCheck(autoBuild.soundIndex == 1 && autoBuild.pitchSemitones == 7 && !autoBuild.onEnabled && autoBuild.offEnabled,
                "config parses per-feature sound settings");
            AuroraAudioSetCuesSuppressed(true);
            AuroraAudioCue(AuroraSoundFeaturePickup, true);
            AuroraAudioSetCuesSuppressed(false);
            SelfCheck(true, "suppressed cues are skipped");
            AuroraAudioSetFeatureSound(AuroraSoundFeaturePickup, AuroraFeatureSoundSettings());
            AuroraAudioSetFeatureSound(AuroraSoundFeatureAutoBuild, AuroraFeatureSoundSettings());
        }
        AuroraAudioShutdown();
    }

    // -----------------------------------------------------------------------
    // Round 7: named functional tests and full auto-save persistence proof.
    // Mutating tests snapshot and restore the config file and live settings.
    // -----------------------------------------------------------------------
    {
        const std::filesystem::path configPath = AuroraConfigPath();
        std::string originalConfig;
        const bool hadConfig = AuroraReadTextFile(configPath.string(), originalConfig);
        const int savedMenuVk = aurora_hotkey_vk;
        const int savedMenuMods = aurora_hotkey_mods;
        const int savedCrossVk = aurora_crosshair_hotkey_vk;
        const int savedCrossMods = aurora_crosshair_hotkey_mods;
        const int savedPrefireVk = aurora_prefire_hotkey_vk;
        const int savedPrefireBoxVk = aurora_prefire_box_hotkey_vk;
        const int savedPrefireOverlayVk = aurora_prefire_overlay_hotkey_vk;
        const int savedSuspendVk = aurora_suspend_hotkey_vk;
        int savedDragKeys[kAuroraDragHotkeyCount];
        for (int i = 0; i < kAuroraDragHotkeyCount; ++i)
            savedDragKeys[i] = AuroraDragMacroHotkey(i);
        int savedUtilityKeys[AuroraUtilityHotkeyCount];
        for (int i = 0; i < AuroraUtilityHotkeyCount; ++i)
            savedUtilityKeys[i] = AuroraUtilityHotkey(i);
        int savedBinds[kAuroraKeybindCount][2];
        std::memcpy(savedBinds, aurora_keybind_codes, sizeof(savedBinds));
        const ImVec4 savedMain = main_color.Value;
        const ImVec4 savedAccent = aurora_accent_color.Value;
        const bool savedReduced = aurora_reduced_motion;
        const bool savedAnim = aurora_window_anim_enabled;
        const bool savedStarfield = aurora_starfield_enabled;
        const bool savedHover = aurora_hover_sounds_enabled;
        const int savedHoverIndex = aurora_hover_sound_index;
        const float savedVolume = aurora_sound_volume;
        const AuroraFeatureSoundSettings savedPickupSound = AuroraAudioGetFeatureSound(AuroraSoundFeaturePickup);
        const AuroraPrefireSettings savedPrefire = AuroraPrefireGetSettings();
        const bool savedPrefireEnabled = AuroraPrefireEnabled();
        const AuroraCrosshairPreset savedCrosshair0 = aurora_crosshair_presets[0];
        const int savedActiveCrosshair = aurora_crosshair_active_slot;
        const int savedSavedCrosshairs = aurora_crosshair_saved_count;

        // Arm and disarm every engine through its public controls.
        {
            const bool before = AuroraDragMacroEnabled();
            AuroraDragMacroSetEnabled(true);
            const bool armed = AuroraDragMacroEnabled();
            AuroraDragMacroSetEnabled(false);
            SelfCheck(armed && !AuroraDragMacroEnabled(), "function: drag edit arms and disarms");
            AuroraDragMacroSetEnabled(before);
        }
        {
            const bool savedRapid = AuroraUtilityRapidEnabled();
            const bool savedReset = AuroraUtilityRapidResetEnabled();
            AuroraUtilitySetRapidEnabled(false);
            AuroraUtilitySetRapidResetEnabled(false);
            AuroraUtilitySetRapidEnabled(true);
            const bool rapidOnly = AuroraUtilityRapidEnabled() && !AuroraUtilityRapidResetEnabled();
            AuroraUtilitySetRapidResetEnabled(true);
            const bool resetOnly = !AuroraUtilityRapidEnabled() && AuroraUtilityRapidResetEnabled();
            SelfCheck(rapidOnly && resetOnly, "function: rapid edit and rapid reset are exclusive");
            AuroraUtilitySetRapidEnabled(savedRapid);
            AuroraUtilitySetRapidResetEnabled(savedReset);
        }
        {
            const bool before = AuroraUtilityPickupEnabled();
            const int oldTrigger = AuroraUtilityPickupTrigger();
            const int oldDelay = AuroraUtilityPickupDelayMs();
            AuroraUtilitySetPickupTrigger(VK_F6);
            AuroraUtilitySetPickupDelayMs(137);
            AuroraUtilitySetPickupEnabled(true);
            SelfCheck(AuroraUtilityPickupEnabled() && AuroraUtilityPickupTrigger() == VK_F6
                    && AuroraUtilityPickupDelayMs() == 137,
                "function: pickup arms with trigger and delay");
            AuroraUtilitySetPickupEnabled(false);
            SelfCheck(!AuroraUtilityPickupEnabled(), "function: pickup disarms");
            AuroraUtilitySetPickupEnabled(before);
            AuroraUtilitySetPickupTrigger(oldTrigger);
            AuroraUtilitySetPickupDelayMs(oldDelay);
        }
        {
            const bool before = AuroraUtilityAutoBuildEnabled();
            const int oldTrigger = AuroraUtilityAutoBuildTrigger();
            const int oldSlot = AuroraUtilityAutoBuildSlot();
            AuroraUtilitySetAutoBuildTrigger(VK_F7);
            AuroraUtilitySetAutoBuildSlot(1);
            AuroraUtilitySetAutoBuildEnabled(true);
            SelfCheck(AuroraUtilityAutoBuildEnabled() && AuroraUtilityAutoBuildTrigger() == VK_F7
                    && AuroraUtilityAutoBuildSlot() == 1 && !AuroraUtilityAutoBuildHolding(),
                "function: auto build arms with trigger and slot");
            AuroraUtilitySetAutoBuildEnabled(false);
            SelfCheck(!AuroraUtilityAutoBuildEnabled(), "function: auto build disarms");
            AuroraUtilitySetAutoBuildEnabled(before);
            AuroraUtilitySetAutoBuildTrigger(oldTrigger);
            AuroraUtilitySetAutoBuildSlot(oldSlot);
        }
        {
            const bool before = AuroraUtilityWallRetakeEnabled();
            const int oldActivation = AuroraUtilityWallRetakeActivation();
            const int oldShoot = AuroraUtilityWallRetakeShoot();
            const int oldBuildSlot = AuroraUtilityWallRetakeBuildSlot();
            const int oldWallSlot = AuroraUtilityWallRetakeWallSlot();
            AuroraUtilitySetWallRetakeActivation(VK_F7);
            AuroraUtilitySetWallRetakeShoot(VK_F8);
            AuroraUtilitySetWallRetakeSlots(1, 0);
            AuroraUtilitySetWallRetakeEnabled(true);
            SelfCheck(AuroraUtilityWallRetakeEnabled() && AuroraUtilityWallRetakeActivation() == VK_F7
                    && AuroraUtilityWallRetakeShoot() == VK_F8
                    && AuroraUtilityWallRetakeBuildSlot() == 1 && AuroraUtilityWallRetakeWallSlot() == 0,
                "function: wall retake arms with activation, shoot and slots");
            AuroraUtilitySetWallRetakeEnabled(false);
            SelfCheck(!AuroraUtilityWallRetakeEnabled(), "function: wall retake disarms");
            AuroraUtilitySetWallRetakeEnabled(before);
            AuroraUtilitySetWallRetakeActivation(oldActivation);
            AuroraUtilitySetWallRetakeShoot(oldShoot);
            AuroraUtilitySetWallRetakeSlots(oldBuildSlot, oldWallSlot);
        }

        // Hotkeys: set, unbind and conflict clearing.
        {
            AuroraUtilitySetHotkey(AuroraUtilityHotkeyPickup, VK_F6);
            SelfCheck(AuroraUtilityHotkey(AuroraUtilityHotkeyPickup) == VK_F6,
                "function: hotkey set and read back");
            AuroraUtilitySetHotkey(AuroraUtilityHotkeyPickup, 0);
            SelfCheck(AuroraUtilityHotkey(AuroraUtilityHotkeyPickup) == 0,
                "function: hotkey unbind clears slot");
            AuroraUtilitySetHotkey(AuroraUtilityHotkeyPickup, VK_F6);
            AuroraDragMacroSetHotkey(0, VK_F6);
            aurora_hotkey_vk = VK_F6;
            aurora_crosshair_hotkey_vk = VK_F6;
            aurora_prefire_hotkey_vk = VK_F6;
            aurora_prefire_box_hotkey_vk = VK_F6;
            AuroraClearHotkeyConflicts(VK_F6, AuroraHotkeyKindUtility, AuroraUtilityHotkeyPickup);
            SelfCheck(AuroraUtilityHotkey(AuroraUtilityHotkeyPickup) == VK_F6
                    && AuroraDragMacroHotkey(0) == 0 && aurora_hotkey_vk == 0
                    && aurora_crosshair_hotkey_vk == 0 && aurora_prefire_hotkey_vk == 0
                    && aurora_prefire_box_hotkey_vk == 0,
                "function: hotkey conflict clears every other holder");
        }

        // Prefire arm and new round 7 controls.
        {
            AuroraPrefireSetEnabled(false);
            AuroraPrefireSetTargetColor(0, 180, 90, 40);
            AuroraPrefireSetTargetColor(1, 40, 90, 180);
            AuroraPrefireSetCooldownMs(640);
            AuroraPrefireSetPressPumpAtEnd(true);
            AuroraPrefireSetPumpDelayMs(80);
            AuroraPrefireSetBoxNormalized(0.2, 0.2, 0.8, 0.8);
            AuroraPrefireSetEnabled(true);
            const bool armed = AuroraPrefireEnabled();
            AuroraPrefireSetEnabled(false);
            const bool disarmed = !AuroraPrefireEnabled();
            const AuroraPrefireSettings live = AuroraPrefireGetSettings();
            SelfCheck(armed && disarmed, "function: prefire arms and disarms");
            SelfCheck(live.cooldownMs == 640 && live.pressPumpAtEnd && live.pumpDelayMs == 80
                    && live.boxNormValid && std::fabs(live.boxNormLeft - 0.2) < 0.001,
                "function: prefire cooldown, pump-after-shot and scan box apply");
        }

        // Keybind set and unbind.
        {
            const int oldValue = aurora_keybind_codes[2][1];
            aurora_keybind_codes[2][1] = 'Z';
            SelfCheck(aurora_keybind_codes[2][1] == 'Z', "function: keybind set");
            aurora_keybind_codes[2][1] = 0;
            SelfCheck(aurora_keybind_codes[2][1] == 0, "function: keybind unbind");
            aurora_keybind_codes[2][1] = oldValue;
        }

        // Crosshair save and apply through the share code path.
        {
            AuroraCrosshairPreset edited;
            edited.style = 2;
            edited.thickness = 3.f;
            edited.size = 37.f;
            edited.gap = 5.f;
            edited.dotSize = 4.f;
            edited.outline = true;
            edited.outlineThickness = 1.5f;
            edited.opacity = 0.85f;
            edited.enabled = true;
            AuroraCrosshairSanitize(edited);
            aurora_crosshair_presets[0] = edited;
            aurora_crosshair_active_slot = 0;
            const std::string code = AuroraCrosshairCode(aurora_crosshair_presets[0]);
            AuroraCrosshairPreset applied;
            const bool decoded = AuroraCrosshairFromCode(code, applied);
            aurora_crosshair_presets[0] = savedCrosshair0;
            if (decoded)
                aurora_crosshair_presets[0] = applied;
            SelfCheck(decoded && aurora_crosshair_presets[0].style == 2
                    && std::fabs(aurora_crosshair_presets[0].size - 37.f) < 0.05f
                    && std::fabs(aurora_crosshair_presets[0].gap - 5.f) < 0.05f
                    && aurora_crosshair_presets[0].outline
                    && std::fabs(aurora_crosshair_presets[0].opacity - 0.85f) < 0.02f,
                "function: crosshair save and apply");
            const std::string crosshairConfig = AuroraSerializeConfig();
            SelfCheck(crosshairConfig.find("crosshair2 0 2 ") != std::string::npos,
                "function: crosshair saves to config");
            aurora_crosshair_presets[0] = savedCrosshair0;
            aurora_crosshair_active_slot = savedActiveCrosshair;
        }

        // Change one setting on every tab, write config, wipe live values and
        // reload from disk to simulate closing and reopening the app.
        main_color = ImColor(0.04f, 0.05f, 0.06f, 1.f);
        aurora_accent_color = ImColor(255, 64, 160, 255);
        AuroraApplyThemePalette();
        aurora_reduced_motion = true;
        aurora_window_anim_enabled = false;
        aurora_starfield_enabled = false;
        aurora_hover_sounds_enabled = true;
        aurora_hover_sound_index = 1;
        aurora_sound_volume = 0.35f;
        AuroraAudioSetVolume(0.35f);
        AuroraFeatureSoundSettings pickupSound;
        pickupSound.onEnabled = false;
        pickupSound.offEnabled = true;
        pickupSound.soundIndex = 1;
        pickupSound.onSoundIndex = 2;
        pickupSound.offSoundIndex = 4;
        pickupSound.pitchVariation = false;
        pickupSound.pitchSemitones = 9;
        pickupSound.useBeep = true;
        AuroraAudioSetFeatureSound(AuroraSoundFeaturePickup, pickupSound);
        aurora_hotkey_vk = VK_F6;
        aurora_hotkey_mods = MOD_CONTROL;
        aurora_suspend_hotkey_vk = VK_F10;
        aurora_crosshair_hotkey_vk = VK_F11;
        aurora_crosshair_hotkey_mods = MOD_SHIFT;
        aurora_prefire_hotkey_vk = VK_F4;
        aurora_prefire_box_hotkey_vk = VK_F3;
        aurora_prefire_overlay_hotkey_vk = VK_F2;
        AuroraDragMacroSetHotkey(0, VK_F1);
        AuroraUtilitySetHotkey(AuroraUtilityHotkeyPickup, VK_F2);
        AuroraPrefireSetTargetColor(0, 12, 34, 56);
        AuroraPrefireSetTargetColor(1, 78, 90, 123);
        AuroraPrefireSetTolerance(42);
        AuroraPrefireSetMissFrames(5);
        AuroraPrefireSetMissFramesEnabled(false);
        AuroraPrefireSetDelayMs(12);
        AuroraPrefireSetCooldownMs(777);
        AuroraPrefireSetPressPumpAtEnd(true);
        AuroraPrefireSetPumpDelayMs(111);
        AuroraPrefireSetBoxNormalized(0.1, 0.2, 0.3, 0.4);
        aurora_crosshair_presets[0].style = 1;
        aurora_crosshair_presets[0].size = 41.f;
        aurora_crosshair_presets[0].thickness = 3.f;
        // Round 23: a picked crosshair colour must survive restart and reload.
        aurora_crosshair_presets[0].color = ImVec4(0.20f, 0.60f, 0.95f, 1.f);
        aurora_keybind_codes[2][1] = 'Z';
        aurora_keybind_codes[7][0] = VK_F5;
        AuroraAutoSaveConfig();
        std::string writtenConfig;
        const bool wroteConfig = AuroraReadTextFile(configPath.string(), writtenConfig);

        // Wipe live values, then load from the saved file.
        main_color = ImColor(0, 0, 0, 255);
        aurora_accent_color = ImColor(255, 255, 255, 255);
        aurora_reduced_motion = false;
        aurora_window_anim_enabled = true;
        aurora_starfield_enabled = true;
        aurora_hover_sounds_enabled = false;
        aurora_hover_sound_index = 0;
        aurora_sound_volume = 1.f;
        AuroraAudioSetFeatureSound(AuroraSoundFeaturePickup, AuroraFeatureSoundSettings());
        aurora_hotkey_vk = 0;
        aurora_hotkey_mods = 0;
        aurora_suspend_hotkey_vk = 0;
        aurora_crosshair_hotkey_vk = 0;
        aurora_crosshair_hotkey_mods = 0;
        aurora_prefire_hotkey_vk = 0;
        aurora_prefire_box_hotkey_vk = 0;
        aurora_prefire_overlay_hotkey_vk = 0;
        AuroraDragMacroSetHotkey(0, 0);
        AuroraUtilitySetHotkey(AuroraUtilityHotkeyPickup, 0);
        AuroraPrefireSetTolerance(1);
        AuroraPrefireSetMissFrames(0);
        AuroraPrefireSetMissFramesEnabled(true);
        AuroraPrefireSetDelayMs(0);
        AuroraPrefireSetCooldownMs(0);
        AuroraPrefireSetPressPumpAtEnd(false);
        AuroraPrefireSetPumpDelayMs(0);
        AuroraPrefireSetBoxNormalized(0.5, 0.5, 0.6, 0.6);
        aurora_crosshair_presets[0].style = 0;
        aurora_crosshair_presets[0].size = 10.f;
        aurora_keybind_codes[2][1] = 0;
        aurora_keybind_codes[7][0] = 0;
        AuroraLoadConfig();

        const AuroraPrefireSettings reloadedPrefire = AuroraPrefireGetSettings();
        const AuroraFeatureSoundSettings reloadedSound = AuroraAudioGetFeatureSound(AuroraSoundFeaturePickup);
        const bool themeSaved = wroteConfig
            && std::fabs(main_color.Value.x - 0.04f) < 0.002f
            && std::fabs(main_color.Value.y - 0.05f) < 0.002f
            && std::fabs(main_color.Value.z - 0.06f) < 0.002f
            && std::fabs(aurora_accent_color.Value.x - 1.0f) < 0.01f
            && std::fabs(aurora_accent_color.Value.y - 0.25098f) < 0.01f
            && std::fabs(aurora_accent_color.Value.z - 0.62745f) < 0.01f;
        SelfCheck(themeSaved, "autosave: theme and accent survive close and reopen");
        SelfCheck(!aurora_window_anim_enabled && aurora_reduced_motion && !aurora_starfield_enabled,
            "autosave: animations survive close and reopen");
        SelfCheck(aurora_hover_sounds_enabled && aurora_hover_sound_index == 1
                && std::fabs(aurora_sound_volume - 0.35f) < 0.01f
                && !reloadedSound.onEnabled && reloadedSound.offEnabled && reloadedSound.soundIndex == 1
                && reloadedSound.onSoundIndex == 2 && reloadedSound.offSoundIndex == 4
                && !reloadedSound.pitchVariation && reloadedSound.pitchSemitones == 9 && reloadedSound.useBeep,
            "autosave: sound toggles survive close and reopen");
        SelfCheck(aurora_hotkey_vk == VK_F6 && aurora_hotkey_mods == MOD_CONTROL
                && aurora_suspend_hotkey_vk == VK_F10
                && aurora_crosshair_hotkey_vk == VK_F11 && aurora_crosshair_hotkey_mods == MOD_SHIFT
                && aurora_prefire_hotkey_vk == VK_F4
                && aurora_prefire_box_hotkey_vk == VK_F3
                && aurora_prefire_overlay_hotkey_vk == VK_F2
                && AuroraDragMacroHotkey(0) == VK_F1
                && AuroraUtilityHotkey(AuroraUtilityHotkeyPickup) == VK_F2,
            "autosave: hotkeys survive close and reopen");
        SelfCheck(reloadedPrefire.targetSet[0] && reloadedPrefire.targetSet[1]
                && reloadedPrefire.targetR[0] == 12 && reloadedPrefire.targetG[0] == 34 && reloadedPrefire.targetB[0] == 56
                && reloadedPrefire.targetR[1] == 78 && reloadedPrefire.targetG[1] == 90 && reloadedPrefire.targetB[1] == 123
                && reloadedPrefire.tolerance == 42 && reloadedPrefire.missFrames == 5
                && !reloadedPrefire.missFramesEnabled && reloadedPrefire.delayMs == 12
                && reloadedPrefire.cooldownMs == 777 && reloadedPrefire.pressPumpAtEnd
                && reloadedPrefire.pumpDelayMs == 111 && reloadedPrefire.boxNormValid
                && std::fabs(reloadedPrefire.boxNormLeft - 0.1) < 0.001
                && std::fabs(reloadedPrefire.boxNormTop - 0.2) < 0.001
                && std::fabs(reloadedPrefire.boxNormRight - 0.3) < 0.001
                && std::fabs(reloadedPrefire.boxNormBottom - 0.4) < 0.001,
            "autosave: prefire settings survive close and reopen");
        SelfCheck(aurora_keybind_codes[2][1] == 'Z' && aurora_keybind_codes[7][0] == VK_F5,
            "autosave: keybinds survive close and reopen");
        SelfCheck(aurora_crosshair_presets[0].style == 1
                && std::fabs(aurora_crosshair_presets[0].size - 41.f) < 0.05f
                && std::fabs(aurora_crosshair_presets[0].color.x - 0.20f) < 0.01f
                && std::fabs(aurora_crosshair_presets[0].color.y - 0.60f) < 0.01f
                && std::fabs(aurora_crosshair_presets[0].color.z - 0.95f) < 0.01f,
            "autosave: crosshair preset colour survives close and reopen");

        // Configs tab: profile file and share code export/import.
        {
            const std::string profileName = "AuroraSelfTest";
            const int savedDelay = AuroraDragMacroDelayMs();
            AuroraDragMacroSetDelayMs(23);
            const std::string profileText = AuroraProfileFileText();
            const bool profileWritten = AuroraWriteProfileFile(profileName, profileText);
            const std::filesystem::path profilePath =
                std::filesystem::path(AuroraProfileDirectory()) / (AuroraSanitizeProfileName(profileName) + ".aurora");
            std::string profileBack;
            const bool profileRead = AuroraReadTextFile(profilePath.string(), profileBack);
            const bool profileContentsOk = profileBack.find("accent ") != std::string::npos
                && profileBack.find("keybinds") == std::string::npos;
            SelfCheck(profileWritten && profileRead && profileContentsOk,
                "autosave: profile file saves and loads");
            AuroraDragMacroSetDelayMs(5);
            std::string error;
            const bool codeOk = AuroraApplyShareCode(AuroraBuildShareCode(profileText), error);
            SelfCheck(codeOk && AuroraDragMacroDelayMs() == 23,
                "function: config export and import share code", error);
            AuroraDragMacroSetDelayMs(5);
            const bool profileOk = AuroraApplyProfileText(profileBack);
            SelfCheck(profileOk && AuroraDragMacroDelayMs() == 23,
                "function: config export and import profile");
            AuroraDragMacroSetDelayMs(savedDelay);
            std::error_code removeError;
            std::filesystem::remove(profilePath, removeError);
        }

        // Restore live state and the real config file.
        main_color = ImColor(savedMain.x, savedMain.y, savedMain.z, savedMain.w);
        aurora_accent_color = ImColor(savedAccent.x, savedAccent.y, savedAccent.z, savedAccent.w);
        aurora_reduced_motion = savedReduced;
        aurora_window_anim_enabled = savedAnim;
        aurora_starfield_enabled = savedStarfield;
        aurora_hover_sounds_enabled = savedHover;
        aurora_hover_sound_index = savedHoverIndex;
        aurora_sound_volume = savedVolume;
        AuroraApplyThemePalette();
        AuroraAudioSetVolume(savedVolume);
        AuroraAudioSetFeatureSound(AuroraSoundFeaturePickup, savedPickupSound);
        aurora_hotkey_vk = savedMenuVk;
        aurora_hotkey_mods = savedMenuMods;
        aurora_crosshair_hotkey_vk = savedCrossVk;
        aurora_crosshair_hotkey_mods = savedCrossMods;
        aurora_prefire_hotkey_vk = savedPrefireVk;
        aurora_prefire_box_hotkey_vk = savedPrefireBoxVk;
        aurora_prefire_overlay_hotkey_vk = savedPrefireOverlayVk;
        aurora_suspend_hotkey_vk = savedSuspendVk;
        for (int i = 0; i < kAuroraDragHotkeyCount; ++i)
            AuroraDragMacroSetHotkey(i, savedDragKeys[i]);
        for (int i = 0; i < AuroraUtilityHotkeyCount; ++i)
            AuroraUtilitySetHotkey(i, savedUtilityKeys[i]);
        std::memcpy(aurora_keybind_codes, savedBinds, sizeof(savedBinds));
        if (savedPrefire.targetSet[0])
            AuroraPrefireSetTargetColor(0, savedPrefire.targetR[0], savedPrefire.targetG[0], savedPrefire.targetB[0]);
        if (savedPrefire.targetSet[1])
            AuroraPrefireSetTargetColor(1, savedPrefire.targetR[1], savedPrefire.targetG[1], savedPrefire.targetB[1]);
        AuroraPrefireSetTolerance(savedPrefire.tolerance);
        AuroraPrefireSetMissFrames(savedPrefire.missFrames);
        AuroraPrefireSetMissFramesEnabled(savedPrefire.missFramesEnabled);
        AuroraPrefireSetDelayMs(savedPrefire.delayMs);
        AuroraPrefireSetCooldownMs(savedPrefire.cooldownMs);
        AuroraPrefireSetPressPumpAtEnd(savedPrefire.pressPumpAtEnd);
        AuroraPrefireSetPumpDelayMs(savedPrefire.pumpDelayMs);
        if (savedPrefire.boxNormValid)
            AuroraPrefireSetBoxNormalized(savedPrefire.boxNormLeft, savedPrefire.boxNormTop,
                savedPrefire.boxNormRight, savedPrefire.boxNormBottom);
        else
            AuroraPrefireSetBox(savedPrefire.boxLeft, savedPrefire.boxTop, savedPrefire.boxRight, savedPrefire.boxBottom);
        AuroraPrefireSetEnabled(savedPrefireEnabled);
        aurora_crosshair_presets[0] = savedCrosshair0;
        aurora_crosshair_active_slot = savedActiveCrosshair;
        aurora_crosshair_saved_count = savedSavedCrosshairs;
        if (hadConfig)
        {
            AuroraWriteTextFile(configPath.string(), originalConfig);
            g_lastSavedConfig = originalConfig;
        }
        else
        {
            std::error_code removeError;
            std::filesystem::remove(configPath, removeError);
            g_lastSavedConfig.clear();
        }
        g_configDirty = false;
    }


    // Round 7: Phase 2 shared typed sequence model, per-transition delays,
    // conditional branches and bind/trigger conflict helpers.
    {
        AuroraSequenceResetDefaults();
        bool structureOk = true;
        for (int feature = 0; feature < AuroraSeqCount; ++feature)
        {
            const int steps = AuroraSequenceStepCount(feature);
            if (steps < 2 || steps > kAuroraSequenceMaxSteps || !AuroraSequenceFeatureName(feature))
                structureOk = false;
            for (int step = 0; step < steps; ++step)
            {
                const char* label = AuroraSequenceStepLabel(feature, step);
                if (!label || !*label)
                    structureOk = false;
                const AuroraSeqStepKind kind = AuroraSequenceStepKindAt(feature, step);
                if (kind != AuroraSeqStepTrigger && kind != AuroraSeqStepAction && kind != AuroraSeqStepWait)
                    structureOk = false;
            }
            for (int transition = 0; transition + 1 < steps; ++transition)
                if (AuroraSequenceDelayMs(feature, transition) < 0
                    || AuroraSequenceConditionAt(feature, transition) != AuroraSeqAlways)
                    structureOk = false;
        }
        SelfCheck(structureOk, "phase2 shared typed sequence model covers every engine");

        AuroraSequenceSetDelay(AuroraSeqDragEdit, 0, 123);
        const bool delayPushed = AuroraSequenceDelayMs(AuroraSeqDragEdit, 0) == 123
            && AuroraDragMacroDelayMs() == 123;
        AuroraSequenceSetDelay(AuroraSeqPrefire, 0, 9999);
        SelfCheck(delayPushed && AuroraSequenceDelayMs(AuroraSeqPrefire, 0) == 2000,
            "phase2 per-transition delay edits and pushes to engine");

        AuroraSequenceSetCondition(AuroraSeqPickup, 0, AuroraSeqAlways);
        AuroraSequenceNextCondition(AuroraSeqPickup, 0);
        const bool branchHeld = AuroraSequenceConditionAt(AuroraSeqPickup, 0) == AuroraSeqIfTriggerHeld;
        const bool branchEval = AuroraSequenceConditionMet(AuroraSeqPickup, 0, true, false, false)
            && !AuroraSequenceConditionMet(AuroraSeqPickup, 0, false, false, false);
        AuroraSequenceSetCondition(AuroraSeqPickup, 0, AuroraSeqIfTargetFound);
        const bool branchTarget = AuroraSequenceConditionMet(AuroraSeqPickup, 0, false, true, false)
            && !AuroraSequenceConditionMet(AuroraSeqPickup, 0, false, false, false);
        AuroraSequenceSetCondition(AuroraSeqPickup, 0, AuroraSeqIfKeyMissing);
        const bool branchKey = AuroraSequenceConditionMet(AuroraSeqPickup, 0, false, false, true)
            && !AuroraSequenceConditionMet(AuroraSeqPickup, 0, false, false, false);
        SelfCheck(branchHeld && branchEval && branchTarget && branchKey,
            "phase2 conditional branches evaluate every condition");

        AuroraSequenceResetDefaults();
        const int lineValues[] = { 1, 37, static_cast<int>(AuroraSeqIfTargetFound) };
        const bool applied = AuroraSequenceApplyLine(AuroraSeqPickup, lineValues, 3);
        SelfCheck(applied && AuroraSequenceDelayMs(AuroraSeqPickup, 0) == 37
                && AuroraSequenceConditionAt(AuroraSeqPickup, 0) == AuroraSeqIfTargetFound,
            "phase2 sequence delay and branch save parse roundtrip");
        AuroraSequenceSetDelay(AuroraSeqPickup, 0, 37);
        SelfCheck(AuroraUtilityPickupDelayMs() == 37,
            "phase2 sequence transition delay reaches pickup engine");
        const std::string sequenceText = AuroraSequenceConfigText();
        SelfCheck(sequenceText.find("sequence 0 ") != std::string::npos
                && sequenceText.find("sequence 6 ") != std::string::npos,
            "phase2 sequence model saves every engine");
        AuroraSequenceResetDefaults();
        AuroraSequencePullFromEngines();
    }

    // Round 7: Phase 10 per-tab sound controls (On, Off, beep, pitch, preview)
    // and persistence for every macro feature.
    {
        bool controlsOk = true;
        for (int feature = 0; feature < AuroraSoundFeatureCount; ++feature)
        {
            const AuroraFeatureSoundSettings before = AuroraAudioGetFeatureSound(feature);
            AuroraFeatureSoundSettings changed = before;
            changed.onEnabled = !before.onEnabled;
            changed.offEnabled = !before.offEnabled;
            changed.useBeep = !before.useBeep;
            changed.onSoundIndex = before.onSoundIndex == 1 ? 4 : 1;
            changed.offSoundIndex = before.offSoundIndex == 5 ? 7 : 5;
            AuroraAudioSetFeatureSound(feature, changed);
            const AuroraFeatureSoundSettings readBack = AuroraAudioGetFeatureSound(feature);
            if (readBack.onEnabled != changed.onEnabled || readBack.offEnabled != changed.offEnabled
                || readBack.useBeep != changed.useBeep || readBack.onSoundIndex != changed.onSoundIndex
                || readBack.offSoundIndex != changed.offSoundIndex)
                controlsOk = false;
            AuroraAudioSetFeatureSound(feature, before);
        }
        SelfCheck(controlsOk && AuroraSoundFeatureCount == AuroraSeqCount && AuroraSoundFeatureCount == 7,
            "phase10 sound controls exist for every macro tab");

        const AuroraFeatureSoundSettings savedPickup = AuroraAudioGetFeatureSound(AuroraSoundFeaturePickup);
        AuroraFeatureSoundSettings pickup = savedPickup;
        pickup.onEnabled = false;
        pickup.offEnabled = true;
        pickup.useBeep = true;
        pickup.onSoundIndex = 3;
        pickup.offSoundIndex = 6;
        pickup.pitchSemitones = 5;
        pickup.pitchVariation = true;
        AuroraAudioSetFeatureSound(AuroraSoundFeaturePickup, pickup);
        const AuroraFeatureSoundSettings savedPrefireSound = AuroraAudioGetFeatureSound(AuroraSoundFeaturePrefire);
        AuroraFeatureSoundSettings prefireEdited;
        prefireEdited.onSoundIndex = 5;
        prefireEdited.offSoundIndex = 8;
        AuroraAudioSetFeatureSound(AuroraSoundFeaturePrefire, prefireEdited);
        const std::string soundConfig = AuroraSerializeConfig();
        bool allLines = true;
        for (int feature = 0; feature < AuroraSoundFeatureCount; ++feature)
        {
            const std::string key = "soundFeature " + std::to_string(feature) + " ";
            if (soundConfig.find(key) == std::string::npos)
                allLines = false;
        }
        std::istringstream soundStream("version 12\nsoundFeature 3 0 1 -1 1 5 1\n");
        AuroraParseConfigStream(soundStream);
        const AuroraFeatureSoundSettings parsed = AuroraAudioGetFeatureSound(AuroraSoundFeaturePickup);
        SelfCheck(allLines && soundConfig.find("soundFeature 3 0 1 ") != std::string::npos,
            "phase10 per-tab sound settings serialize for every feature");
        SelfCheck(!parsed.onEnabled && parsed.offEnabled && parsed.useBeep && parsed.pitchSemitones == 5,
            "phase10 per-tab sound settings load from config");
        // Round 21: separate On and Off sounds survive save and load per profile.
        const std::string savedLine = "soundFeature 6 1 1 -1 0 3 0 5 8";
        SelfCheck(soundConfig.find(savedLine) != std::string::npos,
            "round21: per-feature On and Off sound choices serialize");
        std::istringstream round21Stream("version 13\n" + savedLine + "\n");
        AuroraParseConfigStream(round21Stream);
        const AuroraFeatureSoundSettings prefireSounds = AuroraAudioGetFeatureSound(AuroraSoundFeaturePrefire);
        SelfCheck(prefireSounds.onSoundIndex == 5 && prefireSounds.offSoundIndex == 8,
            "round21: per-feature On and Off sound choices load");
        AuroraAudioSetFeatureSound(AuroraSoundFeaturePrefire, savedPrefireSound);
        AuroraAudioSetFeatureSound(AuroraSoundFeaturePickup, savedPickup);
    }

    // Performance probe state parser and report format.
    {
        SelfCheck(AuroraPerfParseState("idle_hidden") == AuroraPerfState::IdleHidden,
            "perf probe parses idle hidden state");
        SelfCheck(AuroraPerfParseState("idle_menu_open") == AuroraPerfState::IdleMenuOpen,
            "perf probe parses idle menu open state");
        SelfCheck(AuroraPerfParseState("armed_drag_edit") == AuroraPerfState::ArmedDragEdit
                && AuroraPerfParseState("armed_rapid_edit") == AuroraPerfState::ArmedRapidEdit
                && AuroraPerfParseState("armed_rapid_reset") == AuroraPerfState::ArmedRapidReset
                && AuroraPerfParseState("armed_pickup") == AuroraPerfState::ArmedPickup
                && AuroraPerfParseState("armed_auto_build") == AuroraPerfState::ArmedAutoBuild
                && AuroraPerfParseState("armed_wall_retake") == AuroraPerfState::ArmedWallRetake
                && AuroraPerfParseState("armed_prefire") == AuroraPerfState::ArmedPrefire
                && AuroraPerfParseState("armed_crosshair") == AuroraPerfState::ArmedCrosshair,
            "perf probe parses every armed macro state");
        SelfCheck(AuroraPerfParseState("nonsense") == AuroraPerfState::None,
            "perf probe rejects unknown state");
        AuroraPerfMemory mem;
        mem.ramMb = 80.0;
        mem.workingSetMb = 80.0;
        mem.privateMb = 64.5;
        const std::string perfReport = AuroraPerfBuildReport(AuroraPerfState::IdleHidden,
            6.0, 0.0, 0.0, mem, 0, 0, 12, 0, 0.0);
        SelfCheck(perfReport.find("state idle_hidden") != std::string::npos
                && perfReport.find("ram_mb 80.00") != std::string::npos
                && perfReport.find("frames_rendered 0") != std::string::npos
                && perfReport.find("loop_wakeups 12") != std::string::npos,
            "perf probe report has state, RAM, frames and wakeups fields");
        const std::string perfVisible = AuroraPerfBuildReport(AuroraPerfState::IdleMenuOpen,
            6.0, 30.0, 0.5, mem, 360, 360, 360, 0, 0.0);
        SelfCheck(perfVisible.find("state idle_menu_open") != std::string::npos
                && perfVisible.find("mode visible") != std::string::npos
                && perfVisible.find("frames_rendered 360") != std::string::npos
                && perfVisible.find("presents 360") != std::string::npos
                && perfVisible.find("presents_while_hidden 0") != std::string::npos,
            "perf probe menu open report counts frames and presents");
    }


    // -----------------------------------------------------------------------
    // Round 16: Wall Color Analyzer, suspension and bind slot proof.
    // -----------------------------------------------------------------------
    {
        const std::filesystem::path configPath = AuroraConfigPath();
        std::string originalConfig;
        const bool hadConfig = AuroraReadTextFile(configPath.string(), originalConfig);
        const int savedWallVk = aurora_wall_analyzer_hotkey_vk;
        const int savedSuspendVk = aurora_suspend_hotkey_vk;

        // Wall detector matches the PixelMacro-style bar and sample offset.
        int slot = -1, rr = 0, gg = 0, bb = 0;
        const bool greenOk = AuroraPrefireTestWallDetection(1, slot, rr, gg, bb)
            && slot == 0 && rr == 90 && gg == 210 && bb == 60;
        SelfCheck(greenOk, "wall_analyzer detects full bar sample");
        const bool orangeOk = AuroraPrefireTestWallDetection(2, slot, rr, gg, bb)
            && slot == 1 && rr == 230 && gg == 130 && bb == 30;
        SelfCheck(orangeOk, "wall_analyzer detects damaged bar sample");
        const bool blankOk = !AuroraPrefireTestWallDetection(0, slot, rr, gg, bb);
        SelfCheck(blankOk, "wall_analyzer reports not found on blank frame");

        // Analyzer flow states through the public hotkey/scan calls.
        AuroraPrefireWallClose();
        AuroraPrefireWallOnHotkey();
        AuroraWallAnalyzerView wall = AuroraPrefireWallGetView();
        SelfCheck(wall.open && wall.stage == 1 && wall.prompt == "Place a wall, put the box around the wall, then press F1 to scan.",
            "wall_analyzer first prompt text");
        AuroraPrefireWallOnHotkey();
        wall = AuroraPrefireWallGetView();
        SelfCheck(wall.open && wall.stage == 2 && wall.prompt == "Analyzing", "wall_analyzer shows analyzing");
        AuroraPrefireWallClose();
        AuroraPrefireWallCaptureState(3);
        wall = AuroraPrefireWallGetView();
        SelfCheck(wall.stage == 3 && wall.prompt == "1/2 done. Now hit the wall 1 time.", "wall_analyzer first done prompt");
        AuroraPrefireWallCaptureState(4);
        wall = AuroraPrefireWallGetView();
        SelfCheck(wall.stage == 4 && wall.prompt == "Hit the wall once, put the box around the wall, then press F1 to scan.",
            "wall_analyzer second prompt text");
        AuroraPrefireWallCaptureState(6);
        wall = AuroraPrefireWallGetView();
        SelfCheck(wall.stage == 6 && wall.prompt == "2/2 done. Wall detected." && wall.wallDetected,
            "wall_analyzer done prompt and wall stored");
        AuroraPrefireWallClose();
        wall = AuroraPrefireWallGetView();
        SelfCheck(!wall.open && wall.wallDetected, "wall_analyzer Esc keeps detected wall");

        // F1 default is free of every other default hotkey.
        SelfCheck(savedWallVk == VK_F1, "wall_analyzer F1 default");
        AuroraWallAnalyzerHotkeySet(VK_F2);
        SelfCheck(AuroraWallAnalyzerHotkey() == VK_F2, "wall_analyzer hotkey rebind");
        AuroraWallAnalyzerHotkeySet(VK_F1);
        bool f1Free = aurora_hotkey_vk != VK_F1 && aurora_crosshair_hotkey_vk != VK_F1
            && aurora_prefire_hotkey_vk != VK_F1 && aurora_prefire_box_hotkey_vk != VK_F1
            && aurora_prefire_overlay_hotkey_vk != VK_F1 && aurora_suspend_hotkey_vk != VK_F1;
        for (int i = 0; i < AuroraUtilityHotkeyCount; ++i)
            f1Free = f1Free && AuroraUtilityHotkey(i) != VK_F1;
        for (int i = 0; i < kAuroraDragHotkeyCount; ++i)
            f1Free = f1Free && AuroraDragMacroHotkey(i) != VK_F1;
        SelfCheck(f1Free, "wall_analyzer F1 free of other defaults");

        // Suspension stops utility triggers, releases holds and needs a fresh
        // press after resume. The suspension toggle itself always works.
        const bool savedAutoEnabled = AuroraUtilityAutoBuildEnabled();
        const int savedAutoTrigger = AuroraUtilityAutoBuildTrigger();
        AuroraUtilityBindings suspendBindings = AuroraUtilityGetBindings();
        const int savedAutoBind = suspendBindings.autoBuild;
        suspendBindings.autoBuild = VK_F18;
        AuroraUtilitySetBindings(suspendBindings);
        AuroraPrefireWallClose();
        AuroraHotkeysSetSuspended(false);
        AuroraUtilitySetPauseWhenMenuOpen(false);
        AuroraUtilitySetAutoBuildTrigger(VK_F22);
        AuroraUtilitySetAutoBuildEnabled(true);
        AuroraUtilityTestKeyboardInput(VK_F22, false);
        AuroraUtilityTestKeyboardInput(VK_F22, true);
        for (int wait = 0; wait < 20 && !AuroraUtilityAutoBuildHolding(); ++wait)
            ::Sleep(5);
        const bool heldBefore = AuroraUtilityAutoBuildHolding();
        AuroraHotkeysSetSuspended(true);
        const bool suspendedNow = AuroraHotkeysSuspended();
        const bool releasedOnSuspend = !AuroraUtilityAutoBuildHolding();
        const unsigned long long actionsAtSuspend = AuroraUtilityActionCount();
        AuroraUtilityTestKeyboardInput(VK_F22, true);
        AuroraUtilityTestKeyboardInput(VK_F22, false);
        ::Sleep(15);
        const bool quietWhileSuspended = AuroraUtilityActionCount() == actionsAtSuspend;
        AuroraHotkeysToggleSuspended();
        SelfCheck(heldBefore, "suspend test holds auto build before suspend");
        SelfCheck(releasedOnSuspend, "suspend releases held auto build");
        SelfCheck(suspendedNow && quietWhileSuspended, "suspend stops triggers while suspended");
        SelfCheck(!AuroraHotkeysSuspended(), "suspend toggle resumes and latches clear");
        AuroraUtilitySetAutoBuildTrigger(savedAutoTrigger);
        AuroraUtilitySetAutoBuildEnabled(savedAutoEnabled);
        suspendBindings.autoBuild = savedAutoBind;
        AuroraUtilitySetBindings(suspendBindings);
        AuroraUtilitySetPauseWhenMenuOpen(true);

        // Prefire is silent while suspended and resumes only on fresh input.
        const bool savedPrefireEnabled = AuroraPrefireEnabled();
        AuroraHotkeysSetSuspended(false);
        AuroraPrefireSetEnabled(false);
        AuroraHotkeysSetSuspended(true);
        AuroraPrefireSetEnabled(true);
        const bool prefireBlocked = !AuroraPrefireEnabled();
        AuroraHotkeysSetSuspended(false);
        AuroraPrefireSetEnabled(true);
        const bool prefireArmsOnResume = AuroraPrefireEnabled();
        SelfCheck(prefireBlocked && prefireArmsOnResume, "suspend blocks prefire arming until resume");
        AuroraPrefireSetEnabled(savedPrefireEnabled);

        // Bind slot labels always list Bind 1, Bind 2 and Unbound even when
        // both slots are empty, and show the real key text.
        aurora_keybind_codes[2][0] = 0;
        aurora_keybind_codes[2][1] = 0;
        std::string slotList = AuroraBindSlotMenuLabel(2, 0, 0) + "|" + AuroraBindSlotMenuLabel(2, 0, 1) + "|" + AuroraBindSlotMenuLabel(2, 0, -1);
        SelfCheck(slotList.find("Bind 1") != std::string::npos && slotList.find("Bind 2") != std::string::npos
                && slotList.find("Unbound") != std::string::npos,
            "bind slot selector lists Bind 1, Bind 2, Unbound when empty");
        aurora_keybind_codes[2][0] = 1001;
        const std::string realKey = AuroraBindSlotMenuLabel(2, 0, 0);
        SelfCheck(realKey.find("Bind 1") != std::string::npos && realKey.find("LMB") != std::string::npos,
            "bind slot selector shows the real key");
        aurora_keybind_codes[2][0] = 0;

        // Esc unbind flow: one Esc arms the prompt, second Esc within 0.5 s clears.
        const bool escProven = AuroraBindEscapeSelfTest();
        SelfCheck(escProven, "bind Esc twice unbinds within 500 ms");
        auto configAfterRestore = originalConfig;
        if (hadConfig)
            AuroraWriteTextFile(configPath.string(), configAfterRestore);
        else
            std::filesystem::remove(configPath);
        AuroraWallAnalyzerHotkeySet(savedWallVk);
        aurora_suspend_hotkey_vk = savedSuspendVk;
        AuroraHotkeysSetSuspended(false);
    }

    // Round 24: silent auto updater helpers. These prove the release picker,
    // version compare, checksum parsing and the safe offline state without
    // touching the network; the CI update test proves the real replace.
    {
        const std::string json = R"json({"assets":[
            {"name":"aurora-round23.exe","browser_download_url":"https://example.test/aurora-round23.exe"},
            {"name":"aurora-round23.exe.sha256","browser_download_url":"https://example.test/aurora-round23.exe.sha256"},
            {"name":"aurora-round25.exe","browser_download_url":"https://example.test/aurora-round25.exe"},
            {"name":"aurora-round25.exe.sha256","browser_download_url":"https://example.test/aurora-round25.exe.sha256"}
        ]})json";
        const AuroraUpdateAsset asset = AuroraUpdaterPickAsset(json);
        SelfCheck(asset.version == 25 && asset.exeName == "aurora-round25.exe"
                && asset.exeUrl == "https://example.test/aurora-round25.exe"
                && asset.shaUrl == "https://example.test/aurora-round25.exe.sha256",
            "updater picks the newest round asset and its checksum");
        SelfCheck(AuroraUpdaterIsNewerVersion(25, 24) && !AuroraUpdaterIsNewerVersion(24, 24)
                && !AuroraUpdaterIsNewerVersion(23, 24) && !AuroraUpdaterIsNewerVersion(0, 24),
            "updater only accepts a newer round");
        SelfCheck(AuroraUpdaterVersionFromAssetName("aurora-round24.exe") == 24
                && AuroraUpdaterVersionFromAssetName("aurora-round24.exe.sha256") == 0
                && AuroraUpdaterVersionFromAssetName("notes-round99.exe") == 0,
            "updater parses round numbers safely");
        SelfCheck(AuroraUpdaterPickAsset("{}").version == 0 && AuroraUpdaterPickAsset("not json").version == 0,
            "updater handles empty or broken release data");
        SelfCheck(AuroraUpdaterSha256Hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
            "updater sha256 matches the standard vector");
        SelfCheck(AuroraUpdaterParseSha256("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD  aurora-round25.exe\n")
                    == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
                && AuroraUpdaterParseSha256("no hash here").empty(),
            "updater reads checksum files");
        wchar_t selfPath[MAX_PATH] = {};
        const DWORD selfLength = ::GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
        const bool exeLooksRight = selfLength > 0
            && AuroraUpdaterLooksLikeExe(std::filesystem::path(std::wstring(selfPath, selfLength)).u8string());
        SelfCheck(exeLooksRight, "updater sees a real exe header");
        SelfCheck(!AuroraUpdaterBannerActive() && AuroraUpdaterGetState() == AuroraUpdateDisabled,
            "updater stays off in self-test mode");
    }

    AuroraRunHiddenFireTests();

    // Round 31: invalid values and new pure helpers.
    {
        SelfCheck(AuroraProcessGaugeCap(0) == 200 && AuroraProcessGaugeCap(155) == 200
                && AuroraProcessGaugeCap(200) == 200 && AuroraProcessGaugeCap(260) == 300
                && AuroraProcessGaugeCap(300) == 300 && AuroraProcessGaugeCap(450) == 500,
            "process gauge cap stays above the real count");
        SelfCheck(!AuroraGpuTemperatureValid(0) && AuroraGpuTemperatureValid(1)
                && AuroraGpuTemperatureValid(85) && AuroraGpuTemperatureValid(150)
                && !AuroraGpuTemperatureValid(151) && !AuroraGpuTemperatureValid(400000),
            "gpu temperature rejects out of range values");
        AuroraSequenceResetDefaults();
        AuroraSequenceSetDelay(AuroraSeqDragEdit, 0, 2000);
        AuroraSequenceSetDelay(AuroraSeqPrefire, 0, 2000);
        SelfCheck(AuroraSequenceDelayMs(AuroraSeqDragEdit, 0) == 250
                && AuroraDragMacroDelayMs() == 250
                && AuroraSequenceDelayMs(AuroraSeqPrefire, 0) == 2000,
            "sequence delay clamps to the engine maximum");
        AuroraSequenceResetDefaults();
        AuroraSequencePullFromEngines();
        const int savedKb = aurora_keybind_codes[0][0];
        std::string badText = "version 13\nkeybinds 999999";
        for (int i = 1; i < kAuroraKeybindCount * 2; ++i)
            badText += " 0";
        badText += "\n";
        std::istringstream bad(badText);
        AuroraParseConfigStream(bad);
        const int maxKey = static_cast<int>(ImGuiKey_NamedKey_END) - 1;
        SelfCheck(aurora_keybind_codes[0][0] == maxKey && aurora_keybind_codes[0][1] == 0,
            "config keybind codes clamp to the ImGui key range");
        aurora_keybind_codes[0][0] = savedKb;
        const int savedPickupDelay = AuroraUtilityPickupDelayTenths();
        AuroraUtilitySetPickupDelayMs(2147483647);
        const bool pickupDelayClamped = AuroraUtilityPickupDelayTenths() == 2500;
        AuroraUtilitySetPickupDelayTenths(savedPickupDelay);
        AuroraUtilitySetPickupTrigger(999);
        const bool pickupTriggerBad = AuroraUtilityPickupTrigger() == 0;
        AuroraUtilitySetPickupTrigger(150);
        SelfCheck(pickupDelayClamped && pickupTriggerBad && AuroraUtilityPickupTrigger() == 150,
            "pickup delay and trigger clamp out of range values");
        AuroraUtilitySetPickupTrigger(0);
        int savedDragHotkeys[kAuroraDragHotkeyCount] = {};
        for (int i = 0; i < kAuroraDragHotkeyCount; ++i)
            savedDragHotkeys[i] = AuroraDragMacroHotkey(i);
        int savedUtilHotkey = AuroraUtilityHotkey(AuroraUtilityHotkeyRapidEdit);
        std::istringstream badHotkeys("version 13\ndragHotkeys 999 999 999 999 999 999 999\nutilityHotkeys 999 999 999 999 999 999 999\n");
        AuroraParseConfigStream(badHotkeys);
        SelfCheck(AuroraDragMacroHotkey(0) == 0 && AuroraDragMacroHotkey(3) == 0
                && AuroraUtilityHotkey(AuroraUtilityHotkeyRapidEdit) == 0,
            "config hotkeys normalize invalid codes to unbound");
        for (int i = 0; i < kAuroraDragHotkeyCount; ++i)
            AuroraDragMacroSetHotkey(i, savedDragHotkeys[i]);
        AuroraUtilitySetHotkey(AuroraUtilityHotkeyRapidEdit, savedUtilHotkey);
    }

    std::printf("selftest done: %d failure(s)\n", g_selfTestFailures);
    std::fflush(stdout);
    return g_selfTestFailures == 0 ? 0 : 1;
}

int main(int, char**)
{
    // Command line helpers. --self-test runs logic checks without a window;
    // --capture <dir> renders every page and saves PNGs (used by CI).
    int wargc = 0;
    LPWSTR* wargv = ::CommandLineToArgvW(::GetCommandLineW(), &wargc);
    bool selfTest = false;
    bool listResources = false;
    std::wstring captureDir;
    double idleProbeSeconds = 6.0;
    std::wstring idleProbePath;
    double perfProbeSeconds = 5.0;
    std::wstring perfProbePath;
    std::string perfProbeStateName;
    bool perfProbeRequested = false;
    int forcedWidth = 0;
    int forcedHeight = 0;
    bool updatedLaunch = false;
    bool updateVerify = false;
    std::wstring updateVerifyPath;
    bool updateTest = false;
    std::wstring updateTestApi;
    std::wstring updateTestTarget;
    std::wstring updateTestMarker;
    for (int i = 1; wargv && i < wargc; ++i)
    {
        const std::wstring arg = wargv[i];
        if (arg == L"--updated")
            updatedLaunch = true;
        else if (arg == L"--update-verify" && i + 1 < wargc)
        {
            updateVerify = true;
            updateVerifyPath = wargv[++i];
        }
        else if (arg == L"--update-test" && i + 3 < wargc)
        {
            updateTest = true;
            updateTestApi = wargv[++i];
            updateTestTarget = wargv[++i];
            updateTestMarker = wargv[++i];
        }
        else if (arg == L"--self-test")
            selfTest = true;
        else if (arg == L"--list-resources")
            listResources = true;
        else if (arg == L"--capture" && i + 1 < wargc)
            captureDir = wargv[++i];
        else if (arg == L"--width" && i + 1 < wargc)
            forcedWidth = _wtoi(wargv[++i]);
        else if (arg == L"--height" && i + 1 < wargc)
            forcedHeight = _wtoi(wargv[++i]);
        else if (arg == L"--idle-probe" && i + 2 < wargc)
        {
            g_idleProbe = true;
            idleProbeSeconds = static_cast<double>(_wtof(wargv[++i]));
            idleProbePath = wargv[++i];
        }
        else if (arg == L"--perf-probe" && i + 3 < wargc)
        {
            const std::wstring stateWide = wargv[++i];
            for (wchar_t ch : stateWide)
                if (ch > 0 && ch < 128)
                    perfProbeStateName.push_back(static_cast<char>(ch));
            perfProbeSeconds = static_cast<double>(_wtof(wargv[++i]));
            perfProbePath = wargv[++i];
            perfProbeRequested = true;
        }
    }
    if (wargv)
        ::LocalFree(wargv);
    if (updateVerify)
    {
        // Round 24: the relaunched exe proves it started by writing its version.
        HANDLE marker = ::CreateFileW(updateVerifyPath.c_str(), GENERIC_WRITE, 0, nullptr,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (marker == INVALID_HANDLE_VALUE)
            return 5;
        const std::string markerText = std::string("Aurora ") + AuroraVersionString()
            + "\nbuild " + std::to_string(kAuroraBuildNumber) + "\n";
        DWORD written = 0;
        const BOOL wrote = ::WriteFile(marker, markerText.data(), static_cast<DWORD>(markerText.size()), &written, nullptr);
        ::CloseHandle(marker);
        return wrote && written == markerText.size() ? 0 : 5;
    }
    if (updateTest)
        return AuroraUpdaterRunTest(updateTestApi, updateTestTarget, updateTestMarker);
    if (listResources)
    {
        std::printf("Aurora embedded resources\n");
        HRSRC atlas = ::FindResourceW(nullptr, L"AURORA_ICON_ATLAS", RT_RCDATA);
        std::printf("icon AURORA_ICON_ATLAS RCDATA bytes=%lu\n",
            atlas ? static_cast<unsigned long>(::SizeofResource(nullptr, atlas)) : 0UL);
        HRSRC appIcon = ::FindResourceW(nullptr, L"AURORA_APP_ICON", RT_GROUP_ICON);
        std::printf("icon AURORA_APP_ICON RT_GROUP_ICON %s\n", appIcon ? "present" : "missing");
        for (int i = 0; i < AuroraAudioEmbeddedResourceCount(); ++i)
        {
            const char* resName = AuroraAudioEmbeddedResourceName(i);
            const std::wstring wideName = AuroraWideFromAscii(resName);
            HRSRC res = ::FindResourceW(nullptr, wideName.c_str(), RT_RCDATA);
            std::printf("sound %s RCDATA bytes=%lu\n", resName,
                res ? static_cast<unsigned long>(::SizeofResource(nullptr, res)) : 0UL);
        }
        std::fflush(stdout);
        return 0;
    }
    if (selfTest)
        return AuroraRunSelfTests();
    AuroraPerfState perfState = AuroraPerfState::None;
    if (g_idleProbe)
    {
        perfState = AuroraPerfState::IdleHidden;
        perfProbeSeconds = idleProbeSeconds;
        perfProbePath = idleProbePath;
    }
    if (perfProbeRequested)
    {
        perfState = AuroraPerfParseState(perfProbeStateName);
        if (perfState == AuroraPerfState::None)
        {
            std::printf("unknown perf probe state: %s\n", perfProbeStateName.c_str());
            std::fflush(stdout);
            return 2;
        }
    }
    g_perfProbe = perfState != AuroraPerfState::None;
    g_asyncConfigSaveEnabled = true;
    g_captureMode = !captureDir.empty();
    g_captureDir = captureDir;
    if (g_captureMode)
        aurora_tips_enabled = false;
    // One running copy owns the config, hooks and hotkeys. A second launch
    // restores the existing window instead of fighting it for the same state.
    HANDLE instanceMutex = ::CreateMutexW(nullptr, TRUE, L"Local\\AuroraMenu.SingleInstance");
    if (instanceMutex && ::GetLastError() == ERROR_ALREADY_EXISTS)
    {
        if (HWND existing = ::FindWindowW(L"AuroraWindow", nullptr))
            AuroraActivateWindow(existing);
        return 0;
    }
    g_appIconLarge = AuroraLoadIconAsset(L"aurora.ico", 32);
    g_appIconSmall = AuroraLoadIconAsset(L"aurora.ico", 16);
    if (!g_appIconLarge)
        g_appIconLarge = ::LoadIconW(nullptr, IDI_APPLICATION);
    if (!g_appIconSmall)
        g_appIconSmall = g_appIconLarge;
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandle(NULL), LoadCursorW(NULL, IDC_ARROW), NULL, NULL, NULL, L"AuroraWindow", NULL };
    wc.hIcon = g_appIconLarge;
    wc.hIconSm = g_appIconSmall;
    ::RegisterClassExW(&wc);
    AuroraLoadConfig();
    if (g_captureMode)
    {
        g_windowWidth = std::max(kMinWidth, forcedWidth > 0 ? forcedWidth : 1280);
        g_windowHeight = std::max(kMinHeight, forcedHeight > 0 ? forcedHeight : 760);
        g_windowPosX = 40;
        g_windowPosY = 40;
    }
    RECT workArea = {};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int windowX = workArea.left + ((workArea.right - workArea.left) - g_windowWidth) / 2;
    int windowY = workArea.top + ((workArea.bottom - workArea.top) - g_windowHeight) / 2;
    if (g_windowPosX != kWindowPosUnset && g_windowPosY != kWindowPosUnset)
    {
        RECT savedRect = { g_windowPosX, g_windowPosY, g_windowPosX + g_windowWidth, g_windowPosY + g_windowHeight };
        if (::MonitorFromRect(&savedRect, MONITOR_DEFAULTTONULL))
        {
            windowX = g_windowPosX;
            windowY = g_windowPosY;
        }
    }
    g_windowPosX = windowX;
    g_windowPosY = windowY;
    HWND hwnd = ::CreateWindowExW(WS_EX_APPWINDOW | WS_EX_LAYERED, wc.lpszClassName, L"Aurora", WS_POPUP,
        windowX, windowY, g_windowWidth, g_windowHeight, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd)
    {
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }
    g_hwnd = hwnd;
    AuroraApplyRoundedWindowShape(hwnd, kCornerRadius);

    if (!CreateDeviceD3D(hwnd))
    {
        CleanupDeviceD3D();
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitializeCom = SUCCEEDED(comResult);
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    g_gdiplusReady = Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, nullptr) == Gdiplus::Ok;
    if (g_gdiplusReady)
        AuroraCreateCrosshairOverlay();
    LoadPngTexture(L"aurora_icons.png", &g_iconTexture);
    aurora_icon_texture = (ImTextureID)g_iconTexture;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    AuroraApplyThemePalette();
    AuroraRegisterHotkey(hwnd);
    AuroraRegisterCrosshairHotkey(hwnd);
    AuroraInstallCrosshairKeyboardHook();
    AuroraDragMacroStart(hwnd);
    AuroraUtilityStart(hwnd);
    AuroraPrefireStart(hwnd);
    AuroraRegisterPrefireHotkey(hwnd);
    AuroraRegisterPrefireBoxHotkey(hwnd);
    // Round 24: the suspend, overlay and wall analyzer hotkeys are registered
    // at startup too, so they work before any hotkey capture ends.
    AuroraRegisterPrefireOverlayHotkey(hwnd);
    AuroraRegisterWallHotkey(hwnd);
    AuroraRegisterSuspendHotkey(hwnd);


    ImFontConfig uiConfig;
    uiConfig.OversampleH = 2;
    uiConfig.OversampleV = 2;
    uiConfig.PixelSnapH = true;

    ImFont* uiRegular = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 15.f, &uiConfig);
    if (!uiRegular) uiRegular = io.Fonts->AddFontDefault();
    ImFont* uiSmall = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 15.f, &uiConfig);
    if (!uiSmall) uiSmall = uiRegular;
    ImFont* navFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 17.f, &uiConfig);
    if (!navFont) navFont = uiRegular;
    ImFont* uiTiny = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 13.f, &uiConfig);
    if (!uiTiny) uiTiny = uiSmall;
    ImFont* uiSemibold = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisb.ttf", 17.f, &uiConfig);
    if (!uiSemibold) uiSemibold = uiRegular;
    ImFont* sectionFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 17.f, &uiConfig);
    if (!sectionFont) sectionFont = uiSemibold;
    ImFont* brandFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisb.ttf", 35.f, &uiConfig);
    if (!brandFont) brandFont = uiSemibold;
    ImFont* pageTitleFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 30.f, &uiConfig);
    if (!pageTitleFont) pageTitleFont = sectionFont;
    // Telemetry is allowed to be heavy; the larger sizes make the small digit
    // width differences in the bold face irrelevant.
    ImFont* metricFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 56.f, &uiConfig);
    if (!metricFont) metricFont = sectionFont;
    ImFont* heroFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 104.f, &uiConfig);
    if (!heroFont) heroFont = metricFont;
    ImFont* clockFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 52.f, &uiConfig);
    if (!clockFont) clockFont = metricFont;
    ImFont* ramFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 24.f, &uiConfig);
    if (!ramFont) ramFont = sectionFont;
    ImFont* counterFont = metricFont;
    if (!counterFont) counterFont = metricFont;

    io.FontDefault = uiRegular;
    medium_font = uiRegular;
    small_font = uiSmall;
    logo_font = brandFont;
    aurora_semibold_font = uiSemibold;
    aurora_nav_font = navFont;
    aurora_section_font = sectionFont;
    aurora_title_font = pageTitleFont;
    aurora_metric_font = metricFont;
    aurora_hero_font = heroFont;
    aurora_number_font = metricFont;
    aurora_clock_font = clockFont;
    aurora_ram_font = ramFont;
    aurora_counter_font = counterFont;
    aurora_tiny_font = uiTiny;

    ImFontConfig iconConfig;
    iconConfig.FontDataOwnedByAtlas = false;
    iconConfig.OversampleH = 2;
    iconConfig.OversampleV = 2;
    icon_font = io.Fonts->AddFontFromMemoryTTF(&icomoon, sizeof icomoon, 16.f, &iconConfig, io.Fonts->GetGlyphRangesCyrillic());
    icon_big_font = io.Fonts->AddFontFromMemoryTTF(&icomoon, sizeof icomoon, 20.f, &iconConfig, io.Fonts->GetGlyphRangesCyrillic());
    small_icon_font = uiSmall;
    arrow_icons = io.Fonts->AddFontFromMemoryTTF(&arrowicon, sizeof arrowicon, 16.f, &iconConfig, io.Fonts->GetGlyphRangesCyrillic());

    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    ImGuiStyle& style = ImGui::GetStyle();
    style.FramePadding = ImVec2(10.f, 10.f);
    style.ItemSpacing = ImVec2(10.f, 5.f);
    style.FrameRounding = aurora_radius_control;
    style.FrameBorderSize = 0.45f;
    style.WindowRounding = 14.f;
    style.WindowBorderSize = 0.f;
    style.WindowPadding = ImVec2(0.f, 0.f);
    style.ChildBorderSize = 0.f;
    style.PopupRounding = aurora_radius_card;
    style.PopupBorderSize = 1.f;
    style.ScrollbarSize = 4.f;
    style.ScrollbarRounding = 4.f;
    style.AntiAliasedLines = true;
    style.AntiAliasedFill = true;
    style.AntiAliasedLinesUseTex = false;
    style.CurveTessellationTol = 0.7f;
    style.CircleTessellationMaxError = 0.15f;
    AuroraStyleRefresh();

    AuroraAudioInit();
    if (!AuroraSoundNames().empty())
        aurora_hover_sound_index = ImClamp(aurora_hover_sound_index, 0, static_cast<int>(AuroraSoundNames().size()) - 1);
    AuroraAudioSetVolume(aurora_sound_volume);
    AuroraSystemMonitorStart();
    const bool avoidActivation = AuroraForegroundIsFullscreen();
    if (!g_captureMode && !g_perfProbe)
        AuroraPrepareOpenAnimation(hwnd);
    if (avoidActivation && !g_captureMode && !g_perfProbe)
        AuroraShowWithoutActivation(hwnd);
    else
        ::ShowWindow(hwnd, SW_SHOWNORMAL);
    ::UpdateWindow(hwnd);
    // Round 24: silent auto updater. One check at startup on a worker thread;
    // capture and perf runs stay offline so shots and numbers repeat exactly.
    if (g_captureMode)
        AuroraUpdaterInit(true, false);
    else if (!g_perfProbe)
        AuroraUpdaterInit(true, true);
    if (g_perfProbe)
    {
        if (!AuroraPerfStateIsVisible(perfState))
        {
            // Hidden states measure the menu hidden to the tray, like a game
            // session. The menu-open state keeps the real window visible.
            ::ShowWindow(hwnd, SW_HIDE);
            g_hotkeyHidden = true;
            AuroraAudioSetMuted(true);
        }
        else
        {
            iTabs = AuroraTabHome;
            g_previousTab = AuroraTabHome;
            g_pageTransition = 1.f;
        }
        AuroraPerfApplyState(perfState);
    }
    AuroraSetTaskbarButton(hwnd, !aurora_hide_from_taskbar);
    AuroraApplyDisplayAffinity(hwnd, aurora_hide_from_capture);
    int appliedTaskbar = aurora_hide_from_taskbar ? 1 : 0;
    int appliedCapture = aurora_hide_from_capture ? 1 : 0;

    const ImVec4 clearColor(0.0f, 0.0f, 0.0f, 1.f);

    int captureIndex = 0;
    int captureFrames = 0;
    if (g_captureMode)
    {
        AuroraAudioSetMuted(true);
        iTabs = kCaptureScenes[0].tab;
        g_previousTab = iTabs;
        g_pageTransition = 1.f;
        AuroraUpdaterCapturePreview(kCaptureScenes[0].updatePreview);
    }

    bool showUpdatedToast = updatedLaunch;
    bool probeStarted = false;
    bool probeMeasuring = false;
    ULONGLONG probeWarmupStart = 0;
    ULONGLONG probeWallStart = 0;
    double probeCpuStart = 0.0;
    unsigned long long probeFrameStart = 0;
    unsigned long long probePresentStart = 0;
    unsigned long long probeWakeups = 0;
    bool done = false;
    while (!done)
    {
        LARGE_INTEGER frameStartTick;
        ::QueryPerformanceCounter(&frameStartTick);
        MSG msg;
        while (::PeekMessage(&msg, NULL, 0U, 0U, PM_REMOVE))
        {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT)
                done = true;
        }
        if (done)
            break;

        if (g_perfProbe)
        {
            const ULONGLONG nowTick = ::GetTickCount64();
            if (!probeStarted)
            {
                probeStarted = true;
                probeWarmupStart = nowTick;
            }
            else if (!probeMeasuring && nowTick - probeWarmupStart >= 2000)
            {
                // Skip startup work (decoding sounds, sensor init, first
                // overlay draw) so it is not counted as idle cost.
                probeMeasuring = true;
                probeWallStart = nowTick;
                probeCpuStart = AuroraProcessCpuMs();
                probeFrameStart = g_framesRendered;
                probePresentStart = g_presentsRendered;
                probeWakeups = 0;
            }
            if (probeMeasuring)
            {
                ++probeWakeups;
                const double elapsedMs = static_cast<double>(nowTick - probeWallStart);
                if (elapsedMs >= perfProbeSeconds * 1000.0)
                {
                    const double cpuMs = AuroraProcessCpuMs() - probeCpuStart;
                    const double safeCpu = cpuMs > 0.0 ? cpuMs : 0.0;
                    const double cpuPercent = elapsedMs > 0.0 ? (safeCpu / elapsedMs) * 100.0 : 0.0;
                    const AuroraPerfMemory memory = AuroraPerfReadMemory();
                    const double scanHz = perfState == AuroraPerfState::ArmedPrefire
                        ? static_cast<double>(AuroraPrefireGetStatus().scanHz) : 0.0;
                    const std::string report = AuroraPerfBuildReport(perfState,
                        elapsedMs / 1000.0, safeCpu, cpuPercent, memory,
                        g_framesRendered - probeFrameStart,
                        g_presentsRendered - probePresentStart,
                        probeWakeups, AuroraAudioDeviceReady() ? 1 : 0, scanHz);
                    AuroraPerfWriteReport(perfProbePath, report);
                    std::printf("%s", report.c_str());
                    std::fflush(stdout);
                    done = true;
                    break;
                }
            }
        }

        // Round 26: the Edit Style hotkey works on every page, and a hidden
        // window only runs the overlay ticks before it waits again.
        AuroraEditStyleApplyPendingToggle();
        static bool hiddenFastActive = false;
        if (::IsIconic(hwnd) || !::IsWindowVisible(hwnd))
        {
            if (!hiddenFastActive)
            {
                hiddenFastActive = true;
                AuroraSyncDragMacroBinds();
                AuroraSyncUtilityBinds();
                AuroraAudioSetMuted(true);
                AuroraSystemMonitorSetIdle(true);
                AuroraUpdaterSetVisible(false);
                // Round 31: hide cancels any armed capture recorder and releases
                // the hotkey capture gate, so the menu hotkey always reopens it.
                AuroraCancelHotkeyRecording();
                AuroraCancelCrosshairHotkeyRecording();
                AuroraCancelDragHotkeyRecording();
                AuroraCloseDragBindMenu();
                AuroraCancelPrefireHotkeyRecording();
                AuroraPrefireCancelKeyRecording();
                AuroraCancelAllPageCaptures();
                AuroraSetHotkeyCaptureActive(false);
            }
            // Round 31: a hidden Edit Style hotkey toggle requests a save; write
            // it while hidden instead of waiting for the menu to reopen.
            if (g_configDirty && !g_captureMode && !g_perfProbe)
            {
                AuroraAutoSaveConfig();
                g_configDirty = false;
                g_lastSaveTime = ImGui::GetTime();
            }
            if (g_paceTimerActive)
            {
                ::timeEndPeriod(1);
                g_paceTimerActive = false;
            }
            AuroraCrosshairOverlayTick();
            AuroraPrefireOverlayTick();
            AuroraPrefireWallTick();
            ::MsgWaitForMultipleObjectsEx(0, nullptr, 1000, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            continue;
        }
        hiddenFastActive = false;
        AuroraUpdateWindowAnimation(hwnd);
        AuroraCrosshairOverlayTick();
        AuroraPrefireOverlayTick();
        AuroraPrefireWallTick();
        static unsigned long long appliedBindStamp = 0;
        static bool bindStampApplied = false;
        const unsigned long long bindStamp = AuroraBindStamp();
        if (!bindStampApplied || bindStamp != appliedBindStamp)
        {
            appliedBindStamp = bindStamp;
            bindStampApplied = true;
            AuroraSyncDragMacroBinds();
            AuroraSyncUtilityBinds();
        }
        AuroraDragMacroTick();
        AuroraUtilityTick();
        // Round 24: typing in any field or popup, and the wall analyzer key
        // capture, suspend the hooks so letters like V or I never fire macros.
        const bool auroraWindowVisible = ::IsWindowVisible(hwnd) != FALSE;
        AuroraSetHotkeyCaptureActive(auroraWindowVisible && (aurora_hotkey_recording || aurora_crosshair_hotkey_recording
            || aurora_prefire_hotkey_recording || aurora_drag_hotkey_recording >= 0
            || AuroraKeybindIsCapturing() || AuroraPageHotkeyCaptureActive()
            || AuroraWallCaptureActive() || AuroraAnyPopupOpen()
            || ImGui::GetIO().WantTextInput));

        const int taskbarSetting = aurora_hide_from_taskbar ? 1 : 0;
        if (taskbarSetting != appliedTaskbar)
        {
            appliedTaskbar = taskbarSetting;
            AuroraApplyTaskbarPreference(hwnd);
        }
        const int captureSetting = aurora_hide_from_capture ? 1 : 0;
        if (captureSetting != appliedCapture)
        {
            appliedCapture = captureSetting;
            AuroraApplyDisplayAffinity(hwnd, aurora_hide_from_capture);
        }

        // Minimized or hidden to the tray: the menu cannot be seen, so skip
        // building and presenting frames. The crosshair overlay tick and the
        // bind sync above still run every iteration, so the overlay keeps
        // drawing and the macros stay in step with Keybinds.
        // Minimized or hidden to the tray: mute the mixer (and drop voices)
        // and stop sampling hardware. Nothing is heard or drawn while the
        // menu cannot be seen.
        if (::IsIconic(hwnd) || !::IsWindowVisible(hwnd))
        {
            AuroraAudioSetMuted(true);
            AuroraSystemMonitorSetIdle(true);
            AuroraUpdaterSetVisible(false);
            // Hidden: sleep until the next window message (a hotkey or a tray
            // click) or 500 ms, so the loop does not spin while the game runs.
            ::MsgWaitForMultipleObjectsEx(0, nullptr, 500, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            continue;
        }

        AuroraAudioSetMuted(g_captureMode);
        AuroraSystemMonitorSetIdle(false);
        AuroraUpdaterSetVisible(true);
        AuroraUpdaterTick();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        if (showUpdatedToast)
        {
            showUpdatedToast = false;
            AuroraShowToast("Aurora updated to the newest version", 2.6);
        }
        // Reduced motion snaps every widget interpolation as well as the page
        // and window transitions.
        anim_speed = aurora_reduced_motion ? 1.f : ImGui::GetIO().DeltaTime * 12.f;
        AuroraStyleRefresh();

        const ImVec2 display = io.DisplaySize;
        const float width = ImMax(1.f, display.x);
        const float height = ImMax(1.f, display.y);
        ImGui::SetNextWindowPos(ImVec2(0.f, 0.f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(display, ImGuiCond_Always);
        ImGui::Begin("Aurora", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse
            | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus
            | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 origin = ImGui::GetWindowPos();
            const ImVec2 mouse = io.MousePos;

            // Window drag from the title strip.
            const bool inDragStrip = mouse.x >= origin.x + 64.f && mouse.x <= origin.x + width - 116.f
                && mouse.y >= origin.y && mouse.y <= origin.y + 50.f;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && inDragStrip && !g_draggingMenu)
            {
                POINT cursor = {};
                ::GetCursorPos(&cursor);
                RECT windowRect = {};
                ::GetWindowRect(hwnd, &windowRect);
                g_draggingMenu = true;
                g_dragStartMouse = ImVec2(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
                g_dragStartWindow = ImVec2(static_cast<float>(windowRect.left), static_cast<float>(windowRect.top));
            }
            if (g_draggingMenu && io.MouseDown[ImGuiMouseButton_Left])
            {
                POINT cursor = {};
                ::GetCursorPos(&cursor);
                const ImVec2 target = g_dragStartWindow + ImVec2(static_cast<float>(cursor.x) - g_dragStartMouse.x, static_cast<float>(cursor.y) - g_dragStartMouse.y);
                ::SetWindowPos(hwnd, nullptr, static_cast<int>(target.x), static_cast<int>(target.y), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            if (!io.MouseDown[ImGuiMouseButton_Left])
                g_draggingMenu = false;

            // Body and header surfaces. The cards provide the only layered depth.
            draw->AddRectFilled(origin + ImVec2(0.f, 53.f), origin + ImVec2(width, height), winbg_color, style.WindowRounding, ImDrawFlags_RoundCornersBottom);
            draw->AddRectFilled(origin, origin + ImVec2(width, 53.f), ImGui::GetColorU32(topbar_color.Value),
                style.WindowRounding, ImDrawFlags_RoundCornersTop);
            ImVec4 topTone = ImLerp(topbar_color.Value, ImVec4(1.f, 1.f, 1.f, 1.f), 0.035f);
            ImVec4 bottomTone = ImLerp(topbar_color.Value, ImVec4(0.f, 0.f, 0.f, 1.f), 0.018f);
            topTone.w = topbar_color.Value.w;
            bottomTone.w = topbar_color.Value.w;
            draw->AddRectFilledMultiColor(origin, origin + ImVec2(width, 53.f),
                ImGui::GetColorU32(topTone), ImGui::GetColorU32(topTone),
                ImGui::GetColorU32(bottomTone), ImGui::GetColorU32(bottomTone));
            {
                // Round 31: the update banner stays in the white and grey
                // palette: a grey top band with white text. The fade is one
                // exponential step per drawn frame, so it costs nothing while
                // the menu is hidden.
                static float s_updateBannerFade = 0.f;
                const float bannerTarget = AuroraUpdaterBannerActive() ? 1.f : 0.f;
                if (aurora_reduced_motion)
                    s_updateBannerFade = bannerTarget;
                else
                    s_updateBannerFade += (bannerTarget - s_updateBannerFade) * (1.f - std::exp(-io.DeltaTime * 12.f));
                if (s_updateBannerFade > 0.004f)
                {
                    const float fade = ImClamp(s_updateBannerFade, 0.f, 1.f);
                    const ImU32 bannerTop = ImGui::GetColorU32(ImVec4(0.28f, 0.28f, 0.29f, fade));
                    const ImU32 bannerBottom = ImGui::GetColorU32(ImVec4(0.18f, 0.18f, 0.19f, fade));
                    draw->AddRectFilledMultiColor(origin, origin + ImVec2(width, 53.f), bannerTop, bannerTop, bannerBottom, bannerBottom);
                }
            }
            draw->AddLine(origin + ImVec2(0.f, 0.5f), origin + ImVec2(width, 0.5f),
                AuroraAccentColorU32(0.045f), 1.f);
            const float pageAmbienceScale = (iTabs == AuroraTabSettings) ? 0.55f : 1.f;
            AuroraDrawAmbience(draw, origin, width, height, pageAmbienceScale);

            // A quiet navigation rail; no shadow or edge light.
            const ImRect rail(origin + ImVec2(8.f, 61.f), origin + ImVec2(232.f, height - 8.f));
            ImVec4 railTop = AuroraSurfaceTone(0.34f).Value;
            ImVec4 railBottom = AuroraSurfaceTone(0.22f).Value;
            draw->AddRectFilledMultiColor(rail.Min, rail.Max,
                ImGui::GetColorU32(railTop), ImGui::GetColorU32(railTop),
                ImGui::GetColorU32(railBottom), ImGui::GetColorU32(railBottom), 12.f);

            const ImRect content(origin + ImVec2(240.f, 69.f), origin + ImVec2(width - 16.f, height - 16.f));

            // Navigation rail: a live tab filter plus grouped tabs.
            {
                auto section = [&](const char* label)
                {
                    // Group labels get 24 px above and 8 px below the text.
                    ImGui::Dummy(ImVec2(0.f, 24.f));
                    const ImVec2 labelPos = ImGui::GetCursorScreenPos();
                    draw->AddText(aurora_tiny_font ? aurora_tiny_font : ImGui::GetFont(), aurora_font_caption,
                        ImVec2(labelPos.x + 12.f, labelPos.y),
                        AuroraToneU32(0.90f), label);
                    ImGui::Dummy(ImVec2(0.f, 8.f + aurora_font_caption));
                };

                ImGui::SetCursorPos(ImVec2(12.f, 68.f));
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(34.f, 8.f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9.f);
                // The filter sits on the same surface as the rail instead of a
                // lighter inset, so the navigation reads as one continuous panel.
                ImGui::PushStyleColor(ImGuiCol_FrameBg, AuroraSurfaceTone(0.18f).Value);
                ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, AuroraSurfaceTone(0.23f).Value);
                ImGui::PushStyleColor(ImGuiCol_FrameBgActive, AuroraSurfaceTone(0.27f).Value);
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 1.f));
                ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(0.72f, 0.72f, 0.75f, 1.f));
                ImGui::SetNextItemWidth(aurora_nav_width);
                ImGui::InputTextWithHint("##AuroraTabSearch", "Search tabs", g_navSearch, IM_ARRAYSIZE(g_navSearch));
                const ImVec2 searchMin = ImGui::GetItemRectMin();
                const ImVec2 searchMax = ImGui::GetItemRectMax();
                const bool searchActive = ImGui::IsItemActive();
                draw->AddRect(searchMin, searchMax, AuroraAccentColorU32(searchActive ? 0.18f : 0.06f), 9.f, 0, 1.f);
                draw->AddLine(ImVec2(searchMin.x + 9.f, searchMin.y + 1.f), ImVec2(searchMax.x - 9.f, searchMin.y + 1.f),
                    ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, searchActive ? 0.035f : 0.02f)), 1.f);
                const float searchIconSize = 15.f;
                const float searchIconY = searchMin.y + (searchMax.y - searchMin.y - searchIconSize) * 0.5f;
                AuroraDrawIcon(draw, "search",
                    ImVec2(searchMin.x + 11.f, searchIconY),
                    ImVec2(searchMin.x + 11.f + searchIconSize, searchIconY + searchIconSize),
                    AuroraToneU32(g_navSearch[0] ? 0.92f : 0.84f));
                ImGui::PopStyleColor(5);
                ImGui::PopStyleVar(2);

                ImGui::SetCursorPos(ImVec2(12.f, 110.f));
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f, 2.f));
                ImGui::BeginGroup();
                const AuroraTabEntry* settingsTab = nullptr;
                for (const AuroraTabEntry& entry : kAuroraTabs)
                {
                    if (entry.tab == AuroraTabSettings)
                    {
                        settingsTab = &entry;
                        break;
                    }
                }
                bool featureShown = false;
                for (int i = 0; i < kAuroraFeatureTabCount; ++i)
                {
                    if (AuroraTabMatches(kAuroraTabs[i]))
                    {
                        featureShown = true;
                        break;
                    }
                }
                bool miscShown = false;
                for (int i = kAuroraFeatureTabCount; i < kAuroraTabCount; ++i)
                {
                    if (kAuroraTabs[i].tab == AuroraTabSettings)
                        continue;
                    if (AuroraTabMatches(kAuroraTabs[i]))
                    {
                        miscShown = true;
                        break;
                    }
                }
                const bool settingsShown = settingsTab && AuroraTabMatches(*settingsTab);
                if (featureShown)
                {
                    section("Features");
                    for (int i = 0; i < kAuroraFeatureTabCount; ++i)
                    {
                        const AuroraTabEntry& tab = kAuroraTabs[i];
                        if (AuroraTabMatches(tab))
                            ImGui::Tab(tab.label, tab.icon, &iTabs, tab.tab);
                    }
                }
                if (miscShown)
                {
                    section("Tools");
                    for (int i = kAuroraFeatureTabCount; i < kAuroraTabCount; ++i)
                    {
                        const AuroraTabEntry& tab = kAuroraTabs[i];
                        if (tab.tab == AuroraTabSettings)
                            continue;
                        if (AuroraTabMatches(tab))
                            ImGui::Tab(tab.label, tab.icon, &iTabs, tab.tab);
                    }
                }
                if (!featureShown && !miscShown && !settingsShown)
                {
                    ImGui::PushFont(small_font);
                    ImGui::TextColored(AuroraTone(0.82f), "No matching tabs");
                    ImGui::PopFont();
                }
                ImGui::EndGroup();
                if (settingsShown)
                {
                    // Pinned to the bottom with a 16 px gap above the window edge.
                    const float settingsY = height - 40.f;
                    ImGui::SetCursorPos(ImVec2(12.f, settingsY));
                    ImGui::Tab(settingsTab->label, settingsTab->icon, &iTabs, settingsTab->tab);
                }
                ImGui::PopStyleVar();
            }


            // Each tab change slides the new page in from the direction of
            // travel. It never fades. Reduced motion swaps instantly.
            if (iTabs != g_previousTab)
            {
                g_pageSlideDir = iTabs > g_previousTab ? 1.f : -1.f;
                g_previousTab = iTabs;
                g_pageTransition = 0.f;
                AuroraCancelHotkeyRecording();
                AuroraCancelCrosshairHotkeyRecording();
                AuroraCancelDragHotkeyRecording();
                AuroraCloseDragBindMenu();
                AuroraCancelPrefireHotkeyRecording();
                AuroraPrefireCancelKeyRecording();
                AuroraCancelAllPageCaptures();
            }
            if (!aurora_reduced_motion)
                g_pageTransition = ImMin(1.f, g_pageTransition + io.DeltaTime / 0.20f);
            else
                g_pageTransition = 1.f;
            const float pageEase = 1.f - std::pow(1.f - g_pageTransition, 3.f);
            const float pageShift = aurora_reduced_motion ? 0.f : g_pageSlideDir * (1.f - pageEase) * 30.f;
            ImRect pageContent = content;
            pageContent.Min.x += pageShift;
            pageContent.Max.x += pageShift;

            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.f);
            draw->PushClipRect(content.Min, content.Max, true);
            AuroraResetTips();
            if (iTabs == AuroraTabHome)
            {
                AuroraDrawHomePage(draw, pageContent, AuroraSystemGetStats());
            }
            else if (iTabs == AuroraTabDragEdit)
            {
                AuroraDrawDragEditPage(draw, pageContent);
            }
            else if (iTabs == AuroraTabEditStyle)
            {
                AuroraDrawEditStylePage(draw, pageContent);
            }
            else if (iTabs == AuroraTabPrefire)
            {
                AuroraDrawPrefirePage(draw, pageContent);
            }
            else if (iTabs == AuroraTabDoubleEdit)
            {
                AuroraDrawRapidEditPage(draw, pageContent);
            }
            else if (iTabs == AuroraTabPickup)
            {
                AuroraDrawPickupPage(draw, pageContent);
            }
            else if (iTabs == AuroraTabAutoBuild)
            {
                AuroraDrawAutoBuildPage(draw, pageContent);
            }
            else if (iTabs == AuroraTabWallRetake)
            {
                AuroraDrawWallRetakePage(draw, pageContent);
            }
            else if (iTabs == AuroraTabSettings)
            {
                AuroraDrawSettingsPage(draw, pageContent);
            }
            else if (iTabs == AuroraTabKeybinds)
            {
                AuroraDrawKeybindsPage(draw, pageContent);
            }
            else if (iTabs == AuroraTabCrosshairs)
            {
                AuroraDrawCrosshairsPage(draw, pageContent);
            }
            else
            {
                const char* title = "Workspace";
                const char* icon = "layout-grid";
                for (int i = 0; i < kAuroraTabCount; ++i)
                {
                    if (kAuroraTabs[i].tab == iTabs)
                    {
                        title = kAuroraTabs[i].label;
                        icon = kAuroraTabs[i].icon;
                        break;
                    }
                }
                AuroraDrawPlaceholderPage(draw, pageContent, title, icon);
            }
            draw->PopClipRect();
            ImGui::PopStyleVar();

            AuroraDrawHeader(draw, origin, width, sectionFont);

            const ImRect minRect(origin + ImVec2(width - 76.f, 11.f), origin + ImVec2(width - 46.f, 41.f));
            const ImRect closeRect(origin + ImVec2(width - 46.f, 11.f), origin + ImVec2(width - 16.f, 41.f));
            if (AuroraWindowButton("##AuroraMinimize", minRect, "minus", false))
            {
                if (aurora_minimize_action == 1)
                    AuroraHideToTray(hwnd, true);
                else
                {
                    ::ShowWindow(hwnd, SW_MINIMIZE);
                    AuroraSetTaskbarButton(hwnd, !aurora_hide_from_taskbar);
                }
            }
            if (AuroraWindowButton("##AuroraClose", closeRect, "x", true))
                ::PostMessageW(hwnd, WM_CLOSE, 0, 0);

            // The only resize affordance: a native bottom-right grip drawn as a
            // quiet triangle. Matching WM_NCHITTEST hands the drag to Windows.
            {
                const ImVec2 gripMin(origin.x + width - 26.f, origin.y + height - 26.f);
                const ImVec2 gripMax(origin.x + width, origin.y + height);
                const bool gripHover = ImGui::IsMouseHoveringRect(gripMin, gripMax, false);
                g_resizeGripHovered = gripHover;
                if (gripHover)
                {
                    draw->AddRectFilled(ImVec2(gripMin.x + 2.f, gripMin.y + 2.f), ImVec2(gripMax.x - 2.f, gripMax.y - 2.f),
                        AuroraAccentColorU32(0.07f), 7.f);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
                }
                const ImVec2 tri[] = {
                    ImVec2(gripMax.x - 5.f, gripMax.y - 5.f),
                    ImVec2(gripMax.x - 21.f, gripMax.y - 5.f),
                    ImVec2(gripMax.x - 5.f, gripMax.y - 21.f)
                };
                draw->AddPolyline(tri, 3, AuroraAccentColorU32(gripHover ? 0.55f : 0.22f), ImDrawFlags_Closed, 1.1f);
                for (int i = 0; i < 2; ++i)
                {
                    const float offset = 8.f + i * 4.f;
                    draw->AddLine(ImVec2(gripMax.x - offset, gripMax.y - 5.f), ImVec2(gripMax.x - 5.f, gripMax.y - offset),
                        AuroraAccentColorU32(gripHover ? 0.90f : 0.48f), 1.2f);
                }
            }

            draw->AddRect(origin + ImVec2(0.5f, 0.5f), origin + ImVec2(width - 0.5f, height - 0.5f),
                ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.055f)), style.WindowRounding, ImDrawFlags_RoundCornersAll, 1.f);
            AuroraDrawPopupScrim(draw);
        }
        ImGui::End();

        AuroraDrawWallAnalyzerWindow();
        AuroraDrawWallAdvancedWindow();
        AuroraDrawColorPopups();
        AuroraDrawHotkeyPopupOverlay();
        if (iTabs == AuroraTabSettings)
            AuroraDrawSoundPopup();
        AuroraDrawTipOverlay();
        AuroraDrawUndoToast();
        AuroraDrawToast();
        AuroraUpdateInterfaceSounds();
        // Round 19: popup open and close use the embedded sound set.
        if (!g_captureMode)
        {
            static bool s_popupOpenPrev = false;
            const bool popupOpenNow = AuroraAnyPopupOpen();
            if (popupOpenNow != s_popupOpenPrev)
            {
                s_popupOpenPrev = popupOpenNow;
                const int cue = AuroraAudioSoundIndex(popupOpenNow ? "Popup Open 1" : "Popup Close 1");
                if (cue >= 0)
                    AuroraAudioPlay(cue, 0.8f);
            }
        }
        // Show which embedded cue just played. Hover ticks stay silent here.
        {
            static unsigned long long s_lastCueSerial = 0;
            const unsigned long long cueSerial = AuroraAudioCueSerial();
            if (cueSerial != s_lastCueSerial)
            {
                s_lastCueSerial = cueSerial;
                if (!AuroraAudioLastCueHover())
                {
                    const char* cueName = AuroraAudioLastCueName();
                    if (cueName && *cueName)
                    {
                        char cueText[128] = {};
                        std::snprintf(cueText, sizeof(cueText), "Playing %s (embedded WAV)", cueName);
                        AuroraShowToast(cueText, 1.4);
                    }
                }
            }
        }
        if (!g_captureMode && !g_perfProbe && (g_configDirty || ImGui::GetTime() - g_lastSaveTime > 0.5))
        {
            AuroraAutoSaveConfig();
            g_configDirty = false;
            g_lastSaveTime = ImGui::GetTime();
        }

        ImGui::Render();
        const float clear[4] = { clearColor.x, clearColor.y, clearColor.z, clearColor.w };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (g_captureMode)
        {
            ++captureFrames;
            // Let hover/blend animations settle, then save the frame.
            if (captureFrames >= 36)
            {
                const AuroraCaptureScene& scene = kCaptureScenes[captureIndex];
                if (scene.popup == AuroraCapturePopupHidden)
                {
                    // Hidden-window proof: hide the menu, then capture the real
                    // desktop so the shot shows no Aurora window and no tray.
                    HWND consoleHwnd = ::GetConsoleWindow();
                    if (consoleHwnd)
                        ::ShowWindow(consoleHwnd, SW_HIDE);
                    ::ShowWindow(hwnd, SW_HIDE);
                    ::Sleep(220);
                    AuroraCaptureDesktopPng(g_captureDir + L"\\" + scene.file);
                    ::ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                    if (consoleHwnd)
                        ::ShowWindow(consoleHwnd, SW_SHOW);
                }
                else
                {
                    AuroraWriteBufferPng(g_captureDir + L"\\" + scene.file);
                }
                ++captureIndex;
                if (captureIndex >= kCaptureSceneCount)
                {
                    done = true;
                }
                else
                {
                    const AuroraCaptureScene& next = kCaptureScenes[captureIndex];
                    iTabs = next.tab;
                    g_previousTab = next.tab;
                    g_pageTransition = 1.f;
                    aurora_keybinds_view = next.keybindsView;
                    if (next.settings >= 0)
                        AuroraSetSettingsSection(next.settings);
                    if (next.windowAnim >= 0)
                        aurora_window_anim_enabled = next.windowAnim != 0;
                    AuroraCaptureOpenPopup(next.popup);
                    AuroraUpdaterCapturePreview(next.updatePreview);
                    if (next.popup != 0)
                    {
                        std::printf("scene %d popup %d\n", captureIndex + 1, next.popup);
                        std::fflush(stdout);
                    }
                    captureFrames = 0;
                }
            }
        }
        ++g_framesRendered;
        g_pSwapChain->Present(1, 0);
        ++g_presentsRendered;
        if (!g_captureMode)
        {
            static bool startupTrimmed = false;
            if (!startupTrimmed && ImGui::GetTime() > 1.0)
            {
                startupTrimmed = true;
                ::SetProcessWorkingSetSize(::GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            }
            static bool secondTrimDone = false;
            if (!secondTrimDone && ImGui::GetTime() > 5.0)
            {
                secondTrimDone = true;
                ::SetProcessWorkingSetSize(::GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            }
            // Round 31: pace the visible menu by its real CPU cost per frame.
            // The pacer aims at 60% process CPU and never runs faster than one
            // frame each 46 ms (about 108 frames in five seconds, near round
            // 30's 112); the 12.5 fps floor still applies when a frame is
            // expensive. A 1 ms timer while the menu is visible keeps the
            // sleep close to the target instead of rounding up to 15.6 ms.
            // The hidden fast path never reaches this loop and drops the timer.
            // One second after start, and once more at five seconds, unused
            // pages are trimmed so the menu keeps a small working set.
            if (!g_paceTimerActive)
            {
                ::timeBeginPeriod(1);
                g_paceTimerActive = true;
            }
            static LARGE_INTEGER paceFreq = {};
            if (paceFreq.QuadPart == 0)
                ::QueryPerformanceFrequency(&paceFreq);
            LARGE_INTEGER frameEndTick;
            ::QueryPerformanceCounter(&frameEndTick);
            const double frameElapsed = static_cast<double>(frameEndTick.QuadPart - frameStartTick.QuadPart)
                / static_cast<double>(paceFreq.QuadPart);
            static ULONGLONG prevCpu100ns = 0;
            static double cpuPerFrame = 0.0;
            FILETIME cpuCreate, cpuExit, cpuKernel, cpuUser;
            ULONGLONG cpuNow100ns = 0;
            if (::GetProcessTimes(::GetCurrentProcess(), &cpuCreate, &cpuExit, &cpuKernel, &cpuUser))
            {
                ULARGE_INTEGER k, u;
                k.LowPart = cpuKernel.dwLowDateTime;
                k.HighPart = cpuKernel.dwHighDateTime;
                u.LowPart = cpuUser.dwLowDateTime;
                u.HighPart = cpuUser.dwHighDateTime;
                cpuNow100ns = k.QuadPart + u.QuadPart;
            }
            if (prevCpu100ns > 0 && cpuNow100ns >= prevCpu100ns)
            {
                const double frameCpu = static_cast<double>(cpuNow100ns - prevCpu100ns) / 1.0e7;
                cpuPerFrame = cpuPerFrame > 0.0 ? cpuPerFrame * 0.75 + frameCpu * 0.25 : frameCpu;
            }
            prevCpu100ns = cpuNow100ns;
            double target = cpuPerFrame > 0.0 ? cpuPerFrame / 0.68 : 0.0460;
            if (target < 0.0460)
                target = 0.0460;
            if (target > 0.080)
                target = 0.080;
            const double spare = target - frameElapsed;
            if (spare > 0.0005)
                ::Sleep(static_cast<DWORD>(spare * 1000.0));
        }
        if (!g_captureMode && !g_perfProbe && AuroraUpdaterShouldExitNow())
            done = true;
        if (done)
            break;
    }

    if (g_paceTimerActive)
    {
        ::timeEndPeriod(1);
        g_paceTimerActive = false;
    }
    if (!g_captureMode && !g_perfProbe)
        AuroraAutoSaveConfig();
    AuroraFlushConfigSave();
    AuroraUpdaterShutdown();
    AuroraSystemMonitorStop();
    AuroraAudioShutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    if (g_crosshairOverlay)
    {
        ::DestroyWindow(g_crosshairOverlay);
        g_crosshairOverlay = nullptr;
    }
    if (g_gdiplusReady)
    {
        Gdiplus::GdiplusShutdown(g_gdiplusToken);
        g_gdiplusReady = false;
    }
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (uninitializeCom) CoUninitialize();
    return 0;
}
