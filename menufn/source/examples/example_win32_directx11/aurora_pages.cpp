#define IMGUI_DEFINE_MATH_OPERATORS
#include "aurora_pages.h"
#include "imgui_settings.h"
#include "aurora_audio.h"
#include "aurora_dragmacro.h"
#include "aurora_prefire.h"
#include "Types.h"
#include "aurora_utility.h"
#include "aurora_suspend.h"
#include "aurora_sequence.h"
#include "aurora_feature_ui.h"
#include "aurora_updater.h"

#include <windows.h>

#pragma comment(lib, "comdlg32.lib")

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <vector>

bool aurora_hover_sounds_enabled = true;
int aurora_hover_sound_index = 0;
float aurora_sound_volume = 0.65f;
bool aurora_cpu_temp_enabled = true;
bool aurora_gpu_temp_enabled = true;
int aurora_close_action = 0;
int aurora_minimize_action = 0;
bool aurora_hide_from_taskbar = false;
bool aurora_hide_from_capture = false;
bool aurora_tips_enabled = true;
bool aurora_pause_when_menu_open = true;
int aurora_keybind_codes[kAuroraKeybindCount][2] = {};
int aurora_keybinds_view = 0;
int aurora_weapon_types[kAuroraWeaponSlotCount] = { 0, 1, 2, 3, 4 };
int aurora_weapon_named[kAuroraWeaponSlotCount] = { 0, 0, 0, 0, 0 };

const char* AuroraWeaponTypeName(int type)
{
    static const char* names[kAuroraWeaponSlotCount] = { "Rifle", "Shotgun", "SMG", "Heals", "Util" };
    return names[type >= 0 && type < kAuroraWeaponSlotCount ? type : 0];
}

int AuroraWeaponRowForType(int type)
{
    for (int slot = 0; slot < kAuroraWeaponSlotCount; ++slot)
        if (aurora_weapon_types[slot] == type)
            return 14 + slot;
    return 14;
}

static std::string g_aurora_tip;
float AuroraAnimatedValue(ImGuiID id, float target, float speed);


static char g_auroraToastText[160] = {};
static double g_auroraToastUntil = 0.0;

void AuroraResetTips()
{
    g_aurora_tip.clear();
}

static void AuroraSetTip(const char* text)
{
    if (aurora_tips_enabled && text && *text)
        g_aurora_tip = text;
}

float AuroraHoverBlend(const char* id, bool hovered)
{
    return AuroraAnimatedValue(ImGui::GetID(id), hovered ? 1.f : 0.f, 18.f);
}

ImVec4 AuroraRunningTone()
{
    // Round 27: one white/grey status tone, no green fill.
    return ImVec4(0.93f, 0.93f, 0.95f, 1.f);
}

ImVec4 AuroraPausedTone()
{
    return ImVec4(0.66f, 0.66f, 0.66f, 1.f);
}

AuroraCrosshairPreset aurora_crosshair_presets[kAuroraCrosshairSlotCount] = {
    { 0, 2.2f, 26.f, ImVec4(1.f, 1.f, 1.f, 1.f), true },
    { 2, 2.0f, 24.f, ImVec4(1.f, 1.f, 1.f, 1.f), true },
    { 1, 2.2f, 23.f, ImVec4(1.f, 1.f, 1.f, 1.f), true },
    { 3, 2.0f, 22.f, ImVec4(1.f, 1.f, 1.f, 1.f), true },
    { 4, 2.2f, 24.f, ImVec4(1.f, 1.f, 1.f, 1.f), true },
    { 6, 2.0f, 24.f, ImVec4(1.f, 1.f, 1.f, 1.f), true }
};
int aurora_crosshair_active_slot = 0;
bool aurora_crosshair_overlay_enabled = true;
int aurora_crosshair_screen_width = 0;
int aurora_crosshair_screen_height = 0;
int aurora_crosshair_offset_x = 0;
int aurora_crosshair_offset_y = 0;

constexpr float kCardRounding = aurora_radius_card;
constexpr float kControlRounding = aurora_radius_control;

ImVec4 AuroraTone(float alpha);

ImU32 AuroraToneU32(float alpha)
{
    return ImGui::GetColorU32(AuroraTone(alpha));
}

ImVec4 AuroraTone(float alpha)
{
    // Round 19: primary labels and values (alpha 0.80 and up) are pure white
    // #FFFFFF. Lower values stay white with alpha and read as light gray, which
    // is kept only for muted, inactive or hint text.
    if (alpha >= 0.80f)
        return ImVec4(1.f, 1.f, 1.f, 1.f);
    return ImVec4(1.f, 1.f, 1.f, alpha);
}

ImVec4 AuroraVioletTone(float alpha)
{
    // Every highlight follows the theme accent now; nothing is pinned to the
    // old violet swatch.
    ImVec4 c = AuroraAccentTone();
    c.w = alpha;
    return c;
}

ImU32 AuroraVioletU32(float alpha)
{
    return ImGui::GetColorU32(AuroraVioletTone(alpha));
}

ImVec4 AuroraFaded(const ImVec4& color, float alpha)
{
    ImVec4 c = color;
    c.w = alpha;
    return c;
}

ImVec4 AuroraSurface(float alpha)
{
    return AuroraSurfaceTone(alpha).Value;
}

// One readable control step above the darkened panels. Every button, field,
// key box, toggle and chip uses this so controls never sink into the cards.
ImVec4 AuroraControlSurface(float alpha)
{
    return AuroraControlTone(alpha).Value;
}

ImU32 AuroraControlU32(float alpha)
{
    return ImGui::GetColorU32(AuroraControlTone(alpha).Value);
}

ImFont* AuroraFont(ImFont* font)
{
    return font ? font : ImGui::GetFont();
}

void AuroraDrawPopupBackdrop()
{
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    if (!bg)
        return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    bg->AddRectFilled(ImVec2(0.f, 0.f), display, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.62f)));
    // Round 20: dialogs that are drawn after the main window ended did not get
    // the main-window dim, so add one real scrim layer once per frame. It is
    // created before the dialog window, so it sits under the dialog and over
    // every page.
    static int s_backdropFrame = -1;
    const int frame = ImGui::GetFrameCount();
    if (s_backdropFrame == frame)
        return;
    s_backdropFrame = frame;
    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.62f));
    const ImGuiWindowFlags scrimFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav
        | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ImGui::Begin("AuroraPopupScrim", nullptr, scrimFlags))
        ImGui::End();
    else
        ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}



float AuroraPulse(float speed)
{
    if (aurora_reduced_motion)
        return 0.5f;
    return 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * speed);
}

float AuroraAnimatedValue(ImGuiID id, float target, float speed)
{
    static std::map<ImGuiID, float> values;
    auto it = values.find(id);
    if (it == values.end())
    {
        values.emplace(id, 0.f);
        it = values.find(id);
    }
    if (aurora_reduced_motion)
    {
        it->second = target;
        return target;
    }
    const float blend = 1.f - std::exp(-ImGui::GetIO().DeltaTime * speed);
    it->second += (target - it->second) * blend;
    if (std::fabs(target - it->second) < 0.04f)
        it->second = target;
    return it->second;
}

float AuroraTextWidth(ImFont* font, float size, const char* text)
{
    if (!font || !text || !*text)
        return 0.f;
    return font->CalcTextSizeA(size, FLT_MAX, 0.f, text).x;
}

// Lucide arrow-right (24x24, 2px stroke) rendered as vectors so the sequence
// arrows stay sharp at every size. Path data from lucide-static 1.77.0.
static void AuroraDrawLucideArrowRight(ImDrawList* draw, const ImVec2& min, const ImVec2& max, ImU32 tint)
{
    if (!draw || max.x <= min.x || max.y <= min.y)
        return;
    const float size = ImMin(max.x - min.x, max.y - min.y);
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const float scale = size / 24.f;
    const float thickness = ImMax(1.1f, 2.f * scale);
    auto point = [&](float x, float y)
    {
        return ImVec2(center.x + (x - 12.f) * scale, center.y + (y - 12.f) * scale);
    };
    draw->AddLine(point(5.f, 12.f), point(18.4f, 12.f), tint, thickness);
    const ImVec2 head[3] = { point(12.f, 5.f), point(19.f, 12.f), point(12.f, 19.f) };
    draw->AddPolyline(head, IM_ARRAYSIZE(head), tint, ImDrawFlags_None, thickness);
    draw->AddCircleFilled(point(5.f, 12.f), thickness * 0.5f, tint, 8);
    draw->AddCircleFilled(point(19.f, 12.f), thickness * 0.5f, tint, 8);
}

void AuroraCard(ImDrawList* draw, const ImRect& rect, float alpha = 0.80f, float rounding = kCardRounding)
{
    if (!draw || rect.GetWidth() < 2.f || rect.GetHeight() < 2.f)
        return;
    draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(AuroraSurface(alpha)), rounding);
    draw->AddRect(rect.Min + ImVec2(0.5f, 0.5f), rect.Max - ImVec2(0.5f, 0.5f),
        AuroraAccentColorU32(0.11f), rounding, 0, 1.f);
}

void AuroraIconTile(ImDrawList* draw, const ImRect& rect)
{
    if (!draw || rect.GetWidth() < 2.f || rect.GetHeight() < 2.f)
        return;
    draw->AddRectFilled(rect.Min, rect.Max, AuroraToneU32(0.055f), 8.f);
    draw->AddRect(rect.Min, rect.Max, AuroraAccentColorU32(0.14f), 8.f, 0, 1.f);
}

float AuroraPageHeader(ImDrawList* draw, const ImRect& content, const char* title)
{
    draw->AddText(AuroraFont(aurora_title_font), aurora_font_title, content.Min + ImVec2(0.f, 3.f), AuroraToneU32(0.97f), title);
    return kAuroraPageHeaderHeight;
}

float AuroraPageStatusHeader(ImDrawList* draw, const ImRect& content, const char* title,
    const char* stateText, int stateKind, const char* hotkeyText, bool recording,
    bool* hotkeyClicked, bool* clearClicked, const char* tip, bool* stateClicked)
{
    draw->AddText(AuroraFont(aurora_title_font), aurora_font_title, content.Min + ImVec2(0.f, 3.f), AuroraToneU32(0.97f), title);

    // One 36 px row on a single centre line: status dot + label, 8 px gap,
    // hotkey pill, 8 px gap, clear button. The clear button only shows on hover.
    const float rowH = 36.f;
    const float rowTop = content.Min.y + 32.f;
    const float rowCenter = rowTop + rowH * 0.5f;
    const float gap = 8.f;
    const float pillWidth = 160.f;
    const float clearWidth = 36.f;
    const ImRect clearRect(ImVec2(content.Max.x - clearWidth, rowTop),
        ImVec2(content.Max.x, rowTop + rowH));
    // Round 24: the hotkey pill sits flush with the card edge whether or not
    // the hover-only clear button is shown; the clear zone is its right end.
    const ImRect chip(ImVec2(content.Max.x - pillWidth, rowTop),
        ImVec2(content.Max.x, rowTop + rowH));

    const ImVec4 stateTone = stateKind == 1 ? AuroraRunningTone()
        : stateKind == 2 ? AuroraPausedTone()
        : stateKind == 3 ? ImVec4(0.66f, 0.66f, 0.66f, 1.f) : AuroraTone(0.48f);
    const char* stateLabel = stateText && *stateText ? stateText : "Off";
    ImFont* stateFont = AuroraFont(aurora_semibold_font);
    const float stateSize = 17.f;
    const ImVec2 stateTextExtent = stateFont->CalcTextSizeA(stateSize, FLT_MAX, 0.f, stateLabel);
    const float stateWidth = stateTextExtent.x;
    const float stateRight = chip.Min.x - gap;
    const ImVec2 dot(stateRight - stateWidth - 14.f, rowCenter);
    if (stateKind == 1)
        draw->AddCircleFilled(dot, 4.2f + AuroraPulse(2.4f), ImGui::GetColorU32(stateTone), 16);
    else
        draw->AddCircleFilled(dot, 4.0f, ImGui::GetColorU32(stateTone), 16);
    draw->AddText(stateFont, stateSize,
        ImVec2(dot.x + 10.f, rowCenter - stateTextExtent.y * 0.5f),
        ImGui::GetColorU32(stateTone), stateLabel);
    const ImRect stateHit(ImVec2(dot.x - 8.f, rowTop), ImVec2(chip.Min.x - gap + 2.f, rowTop + rowH));

    ImGui::PushID("##AuroraStatusHeaderHotkey");
    ImGui::SetCursorScreenPos(stateHit.Min);
    ImGui::InvisibleButton("##stateToggle", stateHit.GetSize());
    const bool stateHovered = ImGui::IsItemHovered();
    if (stateHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked() && stateClicked)
        *stateClicked = true;

    ImGui::SetCursorScreenPos(chip.Min);
    ImGui::InvisibleButton("##hotkey", chip.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (tip)
            AuroraSetTip(tip);
    }
    if (ImGui::IsItemClicked() && hotkeyClicked)
        *hotkeyClicked = true;
    const float hotkeyHover = AuroraHoverBlend("##headerHotkeyHover", hovered);
    ImVec4 fill = AuroraControlSurface(0.46f + hotkeyHover * 0.06f);
    if (recording)
        fill = ImLerp(fill, AuroraAccentTone(), 0.24f);
    draw->AddRectFilled(chip.Min, chip.Max, ImGui::GetColorU32(fill), 8.f);
    draw->AddRect(chip.Min, chip.Max,
        recording ? AuroraAccentColorU32(0.55f) : AuroraToneU32(0.14f + hotkeyHover * 0.06f), 8.f, 0, 1.f);
    const bool notSet = !recording && (!hotkeyText || !*hotkeyText);
    std::string text = recording ? "Press a key..." : (hotkeyText && *hotkeyText ? hotkeyText : "Not set");
    ImFont* pillFont = AuroraFont(small_font);
    float fontSize = aurora_font_body;
    while (fontSize > aurora_font_caption
        && AuroraTextWidth(pillFont, fontSize, text.c_str()) > chip.GetWidth() - 18.f)
        fontSize -= 0.5f;
    const ImVec2 pillExtent = pillFont->CalcTextSizeA(fontSize, FLT_MAX, 0.f, text.c_str());
    draw->AddText(pillFont, fontSize,
        ImVec2(chip.GetCenter().x - pillExtent.x * 0.5f, rowCenter - pillExtent.y * 0.5f),
        AuroraToneU32(recording ? 0.96f : (notSet ? 0.80f : 0.90f)), text.c_str());

    ImGui::SetCursorScreenPos(clearRect.Min);
    ImGui::InvisibleButton("##clearHotkey", clearRect.GetSize());
    const bool clearHovered = ImGui::IsItemHovered();
    if (clearHovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        AuroraSetTip("Remove this hotkey.");
    }
    if (ImGui::IsItemClicked() && clearClicked)
        *clearClicked = true;
    const float clearHover = AuroraHoverBlend("##headerHotkeyClearHover", clearHovered ? 1.f : 0.f);
    const float reveal = ImMax(clearHover, hovered ? 0.45f : 0.f);
    if (reveal > 0.01f)
    {
        draw->AddRectFilled(clearRect.Min, clearRect.Max,
            ImGui::GetColorU32(AuroraControlSurface((0.28f + clearHover * 0.24f) * reveal)), 8.f);
        draw->AddRect(clearRect.Min, clearRect.Max,
            AuroraToneU32((0.10f + clearHover * 0.12f) * reveal), 8.f, 0, 1.f);
        const ImVec2 crossCenter = clearRect.GetCenter();
        const ImU32 crossTone = AuroraToneU32((0.50f + clearHover * 0.36f) * reveal);
        const float r = 5.f;
        draw->AddLine(crossCenter - ImVec2(r, r), crossCenter + ImVec2(r, r), crossTone, 1.3f);
        draw->AddLine(crossCenter + ImVec2(-r, r), crossCenter + ImVec2(r, -r), crossTone, 1.3f);
    }
    ImGui::PopID();
    return kAuroraStatusHeaderHeight;
}

void AuroraDrawLogoMark(ImDrawList* draw, const ImVec2& min, const ImVec2& max, float opacity)
{
    if (!draw)
        return;
    const float width = max.x - min.x;
    const float height = max.y - min.y;
    const float size = ImMin(width, height);
    if (size < 6.f)
        return;
    const float alpha = ImClamp(opacity, 0.f, 1.f);
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const ImVec4 accent = AuroraAccentTone();
    const ImVec4 light = ImLerp(accent, ImVec4(1.f, 1.f, 1.f, 1.f), 0.72f);
    const float planet = size * 0.265f;
    const float orbitX = size * 0.455f;
    const float orbitY = size * 0.160f;
    const float rotation = -0.42f;
    const float rotationCos = std::cos(rotation);
    const float rotationSin = std::sin(rotation);
    auto orbitPoint = [&](float t, ImVec2& out)
    {
        const float x = std::cos(t) * orbitX;
        const float y = std::sin(t) * orbitY;
        out = ImVec2(center.x + x * rotationCos - y * rotationSin,
            center.y + x * rotationSin + y * rotationCos);
    };

    ImVec2 orbit[65];
    for (int i = 0; i < 65; ++i)
        orbitPoint(6.2831853f * static_cast<float>(i) / 64.f, orbit[i]);

    draw->AddCircleFilled(center, size * 0.44f, AuroraToneU32(0.030f * alpha), 48);
    const ImU32 backOrbit = ImGui::GetColorU32(ImVec4(light.x, light.y, light.z, 0.30f * alpha));
    draw->AddPolyline(orbit + 32, 33, backOrbit, 0, 1.1f);

    ImVec4 planetFill = ImLerp(main_color.Value, ImVec4(0.015f, 0.015f, 0.015f, 1.f), 0.42f);
    planetFill.w = 0.82f * alpha;
    draw->AddCircleFilled(center, planet, ImGui::GetColorU32(planetFill), 56);
    draw->AddCircle(center, planet, ImGui::GetColorU32(ImVec4(light.x, light.y, light.z, 0.92f * alpha)), 64, 1.35f);

    draw->AddPolyline(orbit, 33, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.86f * alpha)), 0, 1.45f);
    ImVec2 satellite;
    orbitPoint(5.60f, satellite);
    draw->AddCircleFilled(satellite, size * 0.028f, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.95f * alpha)), 12);
}

static ImFont* AuroraWordmarkFont(float size)
{
    if (size >= 24.f && logo_font)
        return logo_font;
    return AuroraFont(aurora_semibold_font);
}

float AuroraWordmarkWidth(const char* text, float size, float spacing)
{
    ImFont* font = AuroraWordmarkFont(size);
    if (!text || !*text)
        return 0.f;
    float width = 0.f;
    int glyphs = 0;
    for (int i = 0; text[i]; ++i)
    {
        char glyph[2] = { text[i], 0 };
        width += font->CalcTextSizeA(size, FLT_MAX, 0.f, glyph).x;
        ++glyphs;
    }
    return width + spacing * ImMax(0, glyphs - 1);
}

void AuroraDrawWordmark(ImDrawList* draw, float centerX, float top, const char* text, float size, float spacing, float alpha)
{
    if (!draw || !text || !*text)
        return;
    ImFont* font = AuroraWordmarkFont(size);
    const float width = AuroraWordmarkWidth(text, size, spacing);
    float x = centerX - width * 0.5f;
    const int length = static_cast<int>(std::strlen(text));
    ImVec4 color(1.f, 1.f, 1.f, alpha);
    for (int i = 0; i < length; ++i)
    {
        char glyph[2] = { text[i], 0 };
        draw->AddText(font, size, ImVec2(x, top), ImGui::GetColorU32(color), glyph);
        x += font->CalcTextSizeA(size, FLT_MAX, 0.f, glyph).x + spacing;
    }
}

void AuroraArc(ImDrawList* draw, const ImVec2& center, float radius, float start, float end, float thickness, ImU32 color, bool roundCaps = false)
{
    if (end <= start)
        return;
    const int segments = ImMax(8, static_cast<int>((end - start) * radius * 0.5f));
    draw->PathArcTo(center, radius, start, end, segments);
    draw->PathStroke(color, 0, thickness);
    if (roundCaps)
    {
        const ImVec2 p0(center.x + std::cos(start) * radius, center.y + std::sin(start) * radius);
        const ImVec2 p1(center.x + std::cos(end) * radius, center.y + std::sin(end) * radius);
        draw->AddCircleFilled(p0, thickness * 0.5f, color, 10);
        draw->AddCircleFilled(p1, thickness * 0.5f, color, 10);
    }
}

const char* PercentText(char* buffer, size_t size, float value, bool valid)
{
    if (!valid)
        return "--";
    std::snprintf(buffer, size, "%.0f%%", ImClamp(value, 0.f, 100.f));
    return buffer;
}

static int g_tempSensor = 0;
bool aurora_ram_show_bytes = false;

int AuroraProcessGaugeCap(int count)
{
    if (count <= 200)
        return 200;
    return ((count + 99) / 100) * 100;
}

void AuroraSetHomeTempSensor(int sensor)
{
    g_tempSensor = sensor != 0 ? 1 : 0;
    AuroraSystemSetTempSensor(g_tempSensor);
}

int AuroraHomeTempSensor()
{
    return g_tempSensor;
}

static void AuroraTempSensorToggle(ImDrawList* draw, const ImRect& outer, int* sensor)
{
    ImGui::PushID("##AuroraTempSensorToggle");
    draw->AddRectFilled(outer.Min, outer.Max, AuroraControlU32(0.46f), aurora_radius_control);
    draw->AddRect(outer.Min, outer.Max, AuroraAccentColorU32(0.10f), aurora_radius_control, 0, 1.f);
    static const char* labels[2] = { "GPU", "CPU" };
    const float segmentWidth = (outer.GetWidth() - 4.f) * 0.5f;
    for (int i = 0; i < 2; ++i)
    {
        const ImRect segment(ImVec2(outer.Min.x + 2.f + i * segmentWidth, outer.Min.y + 2.f),
            ImVec2(outer.Min.x + 2.f + (i + 1) * segmentWidth - 1.f, outer.Max.y - 2.f));
        ImGui::SetCursorScreenPos(segment.Min);
        ImGui::InvisibleButton(i == 0 ? "##GPU" : "##CPU", segment.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        const bool selected = *sensor == i;
        if (selected)
        {
            draw->AddRectFilled(segment.Min, segment.Max, AuroraAccentColorU32(0.09f), 6.f);
            draw->AddRect(segment.Min, segment.Max, AuroraAccentColorU32(0.14f), 6.f, 0, 1.f);
        }
        else if (hovered)
            draw->AddRectFilled(segment.Min, segment.Max, AuroraToneU32(0.045f), 6.f);
        const float width = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, labels[i]);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(segment.GetCenter().x - width * 0.5f, segment.GetCenter().y - 7.f),
            AuroraToneU32(selected ? 0.96f : hovered ? 0.90f : 0.84f), labels[i]);
        if (ImGui::IsItemClicked())
        {
            *sensor = i;
            AuroraRequestConfigSave();
        }
    }
    ImGui::PopID();
}

static void AuroraFormatMemory(char* buffer, size_t size, float usedMb, float totalMb)
{
    if (totalMb <= 0.f)
    {
        std::snprintf(buffer, size, "Memory in use");
        return;
    }
    if (totalMb >= 1024.f)
        std::snprintf(buffer, size, "%.1f / %.1f GB", usedMb / 1024.f, totalMb / 1024.f);
    else
        std::snprintf(buffer, size, "%.0f / %.0f MB", usedMb, totalMb);
}

static const char* AuroraFormatMemoryCompact(char* buffer, size_t size, float usedMb, float totalMb)
{
    if (totalMb <= 0.f)
    {
        std::snprintf(buffer, size, "--");
        return "";
    }
    if (totalMb >= 1024.f)
    {
        std::snprintf(buffer, size, "%.1f/%.1f", usedMb / 1024.f, totalMb / 1024.f);
        return "GB";
    }
    std::snprintf(buffer, size, "%.0f/%.0f", usedMb, totalMb);
    return "MB";
}

static std::string AuroraDragKeyLabel(int virtualKey);
static std::string AuroraCrosshairFitText(ImFont* font, float size, const std::string& text, float maxWidth);

static bool g_editStyleActive = false;

void AuroraSyncEditStyleFromEngine()
{
    g_editStyleActive = AuroraDragMacroEditStyleMode();
}

void AuroraDrawHomePage(ImDrawList* draw, const ImRect& content, const AuroraSystemStats& stats)
{
    AuroraPageHeader(draw, content, "Home");

    const float pad = aurora_card_padding;
    const float gap = 16.f;
    const float top = content.Min.y + 42.f;
    const bool cpuSelected = g_tempSensor == 1;
    const bool sensorValid = cpuSelected ? stats.cpuTempValid : stats.gpuTempValid;
    const float sensorValue = cpuSelected ? stats.cpuTempC : stats.gpuTempC;
    // A missing temperature sensor gets one compact 44 px row. The gauge
    // cards follow their content rhythm, so no blank block sits under the arc.
    const float fullHeroHeight = 148.f;
    const float compactHeroHeight = 44.f;
    const float gaugeReadoutSize = 52.f;
    const float gaugeArcRadius = 26.f;
    const float gaugeLabelH = AuroraFont(small_font)->CalcTextSizeA(aurora_font_label, FLT_MAX, 0.f, "CPU").y;
    const float gaugeNumberH = AuroraFont(aurora_number_font)->CalcTextSizeA(gaugeReadoutSize, FLT_MAX, 0.f, "99%").y;
    const float gaugeArcH = gaugeArcRadius * 2.f;
    const float gaugeHeight = pad + gaugeLabelH + 8.f + gaugeNumberH + 8.f + gaugeArcH + pad;
    const float macroTileHeight = 78.f;
    const float macrosBarHeight = 48.f + macroTileHeight * 2.f + 8.f + pad;
    // Round 31: a valid sensor still uses the compact row when the full hero
    // would push the Active macros card past the page bottom (900x680 or the
    // 640 px minimum height).
    const float fullNeeded = 42.f + fullHeroHeight + gap + gaugeHeight + gap + macrosBarHeight + 8.f;
    const float heroHeight = (sensorValid && content.GetHeight() >= fullNeeded) ? fullHeroHeight : compactHeroHeight;

    ImRect heroCard(ImVec2(content.Min.x, top), ImVec2(content.Max.x, top + heroHeight));
    const float gaugesTop = heroCard.Max.y + gap;
    const float gaugeGap = gap;
    const float gaugeWidth = (content.GetWidth() - gaugeGap * 3.f) / 4.f;
    ImRect gaugeCards[4];
    for (int i = 0; i < 4; ++i)
    {
        const float cardX = content.Min.x + i * (gaugeWidth + gaugeGap);
        gaugeCards[i] = ImRect(ImVec2(cardX, gaugesTop), ImVec2(cardX + gaugeWidth, gaugesTop + gaugeHeight));
    }
    const float macrosTop = gaugesTop + gaugeHeight + gap;
    const ImRect macrosBar(ImVec2(content.Min.x, macrosTop),
        ImVec2(content.Max.x, ImMax(macrosTop + macrosBarHeight, content.Max.y)));

    AuroraCard(draw, heroCard);
    for (int i = 0; i < 4; ++i)
        AuroraCard(draw, gaugeCards[i]);
    AuroraCard(draw, macrosBar, 0.78f, 16.f);

    const float sensorAnimated = AuroraAnimatedValue(ImGui::GetID("##AuroraTempReadout"), sensorValid ? sensorValue : 0.f, 5.f);
    char tempReadout[16];
    if (sensorValid)
        std::snprintf(tempReadout, sizeof(tempReadout), "%.0f", sensorAnimated);
    else
        std::snprintf(tempReadout, sizeof(tempReadout), "--");

    if (!sensorValid)
    {
        const float centerY = heroCard.GetCenter().y;
        const char* sensorLabel = cpuSelected ? "CPU temperature" : "GPU temperature";
        ImFont* sensorLabelFont = AuroraFont(aurora_semibold_font);
        const ImVec2 sensorLabelExtent = sensorLabelFont->CalcTextSizeA(16.f, FLT_MAX, 0.f, sensorLabel);
        draw->AddText(sensorLabelFont, 16.f,
            ImVec2(heroCard.Min.x + pad, centerY - sensorLabelExtent.y * 0.5f),
            AuroraToneU32(0.94f), sensorLabel);
        const float labelWidth = AuroraTextWidth(sensorLabelFont, 16.f, sensorLabel);
        const char* noSensor = "No sensor";
        ImFont* pillFont = AuroraFont(small_font);
        const ImVec2 pillExtent = pillFont->CalcTextSizeA(14.f, FLT_MAX, 0.f, noSensor);
        const float pillWidth = pillExtent.x + 20.f;
        const ImRect pill(ImVec2(heroCard.Min.x + pad + labelWidth + 14.f, centerY - 13.f),
            ImVec2(heroCard.Min.x + pad + labelWidth + 14.f + pillWidth, centerY + 13.f));
        draw->AddRectFilled(pill.Min, pill.Max, ImGui::GetColorU32(AuroraControlSurface(0.34f)), 12.f);
        draw->AddRect(pill.Min, pill.Max, AuroraToneU32(0.08f), 12.f, 0, 1.f);
        draw->AddText(pillFont, 14.f,
            ImVec2(pill.GetCenter().x - pillExtent.x * 0.5f, centerY - pillExtent.y * 0.5f),
            AuroraToneU32(0.97f), noSensor);
        const ImRect selector(ImVec2(heroCard.Max.x - pad - 96.f, centerY - 20.f),
            ImVec2(heroCard.Max.x - pad, centerY + 20.f));
        AuroraTempSensorToggle(draw, selector, &g_tempSensor);
    }
    else
    {
    draw->AddText(AuroraFont(small_font), aurora_font_label, heroCard.Min + ImVec2(pad, pad - 4.f),
        AuroraToneU32(0.90f), cpuSelected ? "CPU temperature" : "GPU temperature");
    const ImRect selector(ImVec2(heroCard.Max.x - pad - 96.f, heroCard.Min.y + pad - 5.f),
        ImVec2(heroCard.Max.x - pad, heroCard.Min.y + pad + 25.f));
    AuroraTempSensorToggle(draw, selector, &g_tempSensor);

    const float dividerX = heroCard.Max.x - 196.f;
    draw->AddRectFilled(ImVec2(dividerX, heroCard.Min.y + 32.f), ImVec2(dividerX + 1.f, heroCard.Max.y - pad),
        AuroraAccentColorU32(0.09f), 1.f);

    const float tempTop = heroCard.Min.y + 22.f;
    draw->AddText(AuroraFont(aurora_hero_font), 104.f, ImVec2(heroCard.Min.x + pad, tempTop),
        AuroraToneU32(0.99f), tempReadout);
    const float tempWidth = AuroraTextWidth(AuroraFont(aurora_hero_font), 104.f, tempReadout);
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label,
        ImVec2(heroCard.Min.x + pad + tempWidth + 9.f, tempTop + 62.f),
        AuroraToneU32(0.86f), "\xC2\xB0" "C");

    if (cpuSelected)
    {
        const float cpuGhz = AuroraAnimatedValue(ImGui::GetID("##AuroraCpuGhz"), stats.cpuGhz, 5.f);
        char ghzText[24];
        if (stats.cpuGhzValid)
            std::snprintf(ghzText, sizeof(ghzText), "%.2f", cpuGhz);
        else
            std::snprintf(ghzText, sizeof(ghzText), "--");
        draw->AddText(AuroraFont(small_font), aurora_font_label, ImVec2(dividerX + 18.f, heroCard.Min.y + 31.f),
            AuroraToneU32(0.88f), "CPU clock");
        draw->AddText(AuroraFont(aurora_clock_font), aurora_font_display, ImVec2(dividerX + 18.f, heroCard.Min.y + 42.f),
            AuroraToneU32(stats.cpuGhzValid ? 0.98f : 0.72f), ghzText);
        const float ghzWidth = AuroraTextWidth(AuroraFont(aurora_clock_font), aurora_font_display, ghzText);
        draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_label,
            ImVec2(dividerX + 24.f + ghzWidth, heroCard.Min.y + 72.f),
            AuroraToneU32(stats.cpuGhzValid ? 0.86f : 0.72f), "GHz");
    }
    else
    {
        const float usedGb = stats.vramUsedMb / 1024.f;
        const float totalGb = stats.vramTotalMb / 1024.f;
        char vramValue[24];
        char vramCaption[32];
        if (stats.vramValid)
        {
            std::snprintf(vramValue, sizeof(vramValue), "%.1f", usedGb);
            std::snprintf(vramCaption, sizeof(vramCaption), "of %.1f GB", totalGb);
        }
        else
        {
            std::snprintf(vramValue, sizeof(vramValue), "--");
            std::snprintf(vramCaption, sizeof(vramCaption), "Memory unavailable");
        }
        draw->AddText(AuroraFont(small_font), aurora_font_label, ImVec2(dividerX + 18.f, heroCard.Min.y + 31.f),
            AuroraToneU32(0.88f), "VRAM used");
        draw->AddText(AuroraFont(aurora_clock_font), aurora_font_display, ImVec2(dividerX + 18.f, heroCard.Min.y + 42.f),
            AuroraToneU32(stats.vramValid ? 0.98f : 0.72f), vramValue);
        const float vramWidth = AuroraTextWidth(AuroraFont(aurora_clock_font), aurora_font_display, vramValue);
        draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_label,
            ImVec2(dividerX + 24.f + vramWidth, heroCard.Min.y + 72.f),
            AuroraToneU32(stats.vramValid ? 0.86f : 0.72f), "GB");
        const ImRect vramBar(ImVec2(dividerX + 18.f, heroCard.Max.y - pad - 4.f),
            ImVec2(heroCard.Max.x - pad - 2.f, heroCard.Max.y - pad));
        draw->AddText(AuroraFont(small_font), 13.f,
            ImVec2(dividerX + 18.f, vramBar.Min.y - 14.f - 18.f),
            AuroraToneU32(0.86f), vramCaption);
        draw->AddRectFilled(vramBar.Min, vramBar.Max, AuroraToneU32(0.10f), 2.f);
        if (stats.vramValid && stats.vramTotalMb > 0.f)
        {
            const float ratio = ImClamp(stats.vramUsedMb / stats.vramTotalMb, 0.f, 1.f);
            draw->AddRectFilled(vramBar.Min, ImVec2(vramBar.Min.x + vramBar.GetWidth() * ratio, vramBar.Max.y),
                AuroraAccentColorU32(0.82f), 2.f);
        }
    }
    }

    const float cpuPercent = AuroraAnimatedValue(ImGui::GetID("##AuroraCpuPercent"), stats.cpuPercent, 6.f);
    const float gpuPercent = AuroraAnimatedValue(ImGui::GetID("##AuroraGpuPercent"), stats.gpuPercent, 6.f);
    const float ramPercent = AuroraAnimatedValue(ImGui::GetID("##AuroraRamPercent"), stats.ramPercent, 6.f);
    char cpuBuffer[16];
    char gpuBuffer[16];
    const char* cpuValue = PercentText(cpuBuffer, sizeof(cpuBuffer), cpuPercent, true);
    const char* gpuValue = PercentText(gpuBuffer, sizeof(gpuBuffer), gpuPercent, stats.gpuPercentValid);

    const float readoutSize = gaugeReadoutSize;
    const float unitSize = 20.f;
    const float arcRadius = gaugeArcRadius;
    const float gaugeLabelTop = 16.f;
    const float gaugeNumberTop = gaugeLabelTop + gaugeLabelH + 8.f;
    const float gaugeArcCenter = gaugeNumberTop + gaugeNumberH + 8.f + arcRadius;
    auto fittedSize = [&](ImFont* font, float preferred, const char* text, float maxWidth)
    {
        float size = preferred;
        while (size > 34.f && AuroraTextWidth(font, size, text) > maxWidth)
            size -= 1.f;
        return size;
    };
    auto drawGaugeArc = [&](const ImRect& card, float ratio, bool valid)
    {
        const ImVec2 center(card.GetCenter().x, card.Min.y + gaugeArcCenter);
        const float start = -1.5707963f;
        const float full = 6.2831853f;
        AuroraArc(draw, center, arcRadius, 0.f, full, 5.f, AuroraToneU32(0.30f), false);
        if (valid)
            AuroraArc(draw, center, arcRadius, start, start + full * ImClamp(ratio, 0.f, 1.f), 5.f,
                AuroraAccentColorU32(0.94f), true);
    };
    auto gauge = [&](const ImRect& card, const char* label, const char* value, const char* unit,
        float ratio, bool valid, bool interactive)
    {
        draw->AddText(AuroraFont(small_font), aurora_font_label, card.Min + ImVec2(pad, gaugeLabelTop),
            AuroraToneU32(0.97f), label);

        bool hovered = false;
        const float numberTop = card.Min.y + gaugeNumberTop;
        const float innerWidth = ImMax(20.f, card.GetWidth() - pad * 2.f);
        if (interactive)
        {
            ImGui::PushID("##AuroraRamValue");
            ImGui::SetCursorScreenPos(ImVec2(card.Min.x + pad, numberTop - 4.f));
            ImGui::InvisibleButton("##toggle", ImVec2(innerWidth, 68.f));
            hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
            {
                aurora_ram_show_bytes = !aurora_ram_show_bytes;
                AuroraRequestConfigSave();
            }
            ImGui::PopID();
        }

        if (interactive)
        {
            const float blend = AuroraAnimatedValue(ImGui::GetID("##AuroraRamModeBlend"),
                aurora_ram_show_bytes ? 1.f : 0.f, 16.f);
            char percentText[16] = {};
            std::snprintf(percentText, sizeof(percentText), "%.0f%%", ImClamp(ramPercent, 0.f, 100.f));
            if (blend < 0.999f)
            {
                const float size = fittedSize(AuroraFont(aurora_number_font), readoutSize, percentText, innerWidth);
                const float percentWidth = AuroraTextWidth(AuroraFont(aurora_number_font), size, percentText);
                draw->AddText(AuroraFont(aurora_number_font), size,
                    ImVec2(card.GetCenter().x - percentWidth * 0.5f, numberTop),
                    AuroraToneU32((1.f - blend) * (hovered ? 1.f : 0.97f)), percentText);
            }
            if (blend > 0.001f)
            {
                char usedText[16] = {};
                char totalText[32] = {};
                const bool gigabytes = stats.ramTotalMb >= 1024.f;
                if (gigabytes)
                {
                    std::snprintf(usedText, sizeof(usedText), "%.1f", stats.ramUsedMb / 1024.f);
                    std::snprintf(totalText, sizeof(totalText), "of %.1f GB", stats.ramTotalMb / 1024.f);
                }
                else
                {
                    std::snprintf(usedText, sizeof(usedText), "%.0f", stats.ramUsedMb);
                    std::snprintf(totalText, sizeof(totalText), "of %.0f MB", stats.ramTotalMb);
                }
                const char* unitText = gigabytes ? "GB" : "MB";
                const float unitWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), unitSize, unitText);
                float usedSize = readoutSize;
                while (usedSize > 34.f && AuroraTextWidth(AuroraFont(aurora_number_font), usedSize, usedText) + 4.f + unitWidth > innerWidth)
                    usedSize -= 1.f;
                const float usedWidth = AuroraTextWidth(AuroraFont(aurora_number_font), usedSize, usedText);
                const float totalWidth = usedWidth + 4.f + unitWidth;
                const float startX = card.GetCenter().x - totalWidth * 0.5f;
                draw->AddText(AuroraFont(aurora_number_font), usedSize, ImVec2(startX, numberTop),
                    AuroraToneU32(blend * (hovered ? 1.f : 0.97f)), usedText);
                draw->AddText(AuroraFont(aurora_semibold_font), unitSize,
                    ImVec2(startX + usedWidth + 4.f, numberTop + 28.f),
                    AuroraToneU32(0.86f * blend), unitText);
            }
        }
        else
        {
            const float size = fittedSize(AuroraFont(aurora_number_font), readoutSize, value, innerWidth);
            const float valueWidth = AuroraTextWidth(AuroraFont(aurora_number_font), size, value);
            const float unitWidth = unit ? AuroraTextWidth(AuroraFont(aurora_semibold_font), unitSize, unit) : 0.f;
            const float totalWidth = valueWidth + (unit ? 4.f + unitWidth : 0.f);
            const float valueX = card.GetCenter().x - totalWidth * 0.5f;
            draw->AddText(AuroraFont(aurora_number_font), size, ImVec2(valueX, numberTop),
                AuroraToneU32(valid ? 0.97f : 0.72f), value);
            if (unit)
                draw->AddText(AuroraFont(aurora_semibold_font), unitSize,
                    ImVec2(valueX + valueWidth + 4.f, numberTop + 28.f),
                    AuroraToneU32(valid ? 0.86f : 0.72f), unit);
        }

        drawGaugeArc(card, ratio, valid);
    };

    gauge(gaugeCards[0], "CPU", cpuValue, nullptr, cpuPercent / 100.f, stats.sample > 0, false);
    gauge(gaugeCards[1], "GPU", gpuValue, nullptr, gpuPercent / 100.f, stats.gpuPercentValid, false);
    gauge(gaugeCards[2], "RAM", nullptr, nullptr, ramPercent / 100.f, true, true);
    {
        char caption[32] = {};
        if (stats.ramTotalMb >= 1024.f)
            std::snprintf(caption, sizeof(caption), "of %.1f GB", stats.ramTotalMb / 1024.f);
        else
            std::snprintf(caption, sizeof(caption), "of %.0f MB", stats.ramTotalMb);
        const ImVec2 captionExtent = AuroraFont(small_font)->CalcTextSizeA(14.f, FLT_MAX, 0.f, caption);
        draw->AddText(AuroraFont(small_font), 14.f,
            ImVec2(gaugeCards[2].Max.x - pad - captionExtent.x, gaugeCards[2].Min.y + gaugeLabelTop - 1.f),
            AuroraToneU32(0.97f), caption);
    }

    {
        const ImRect& card = gaugeCards[3];
        draw->AddText(AuroraFont(small_font), aurora_font_label, card.Min + ImVec2(pad, gaugeLabelTop),
            AuroraToneU32(0.90f), "Processes");
        const int processCap = AuroraProcessGaugeCap(stats.processCount);
        char subLabel[24] = {};
        std::snprintf(subLabel, sizeof(subLabel), "of %d", processCap);
        const ImVec2 subExtent = AuroraFont(small_font)->CalcTextSizeA(14.f, FLT_MAX, 0.f, subLabel);
        draw->AddText(AuroraFont(small_font), 14.f,
            ImVec2(card.Max.x - pad - subExtent.x, card.Min.y + gaugeLabelTop - 1.f),
            AuroraToneU32(0.97f), subLabel);
        char processText[24] = {};
        std::snprintf(processText, sizeof(processText), "%d", stats.processCount);
        const float innerWidth = ImMax(20.f, card.GetWidth() - pad * 2.f);
        const float processSize = fittedSize(AuroraFont(aurora_number_font), readoutSize, processText, innerWidth);
        const float processWidth = AuroraTextWidth(AuroraFont(aurora_number_font), processSize, processText);
        draw->AddText(AuroraFont(aurora_number_font), processSize,
            ImVec2(card.GetCenter().x - processWidth * 0.5f, card.Min.y + gaugeNumberTop),
            AuroraToneU32(stats.processCount > 0 ? 0.97f : 0.80f), processText);
        drawGaugeArc(card, static_cast<float>(ImClamp(stats.processCount, 0, processCap)) / static_cast<float>(processCap), stats.processCount > 0);
    }

    // ---- Active macros -----------------------------------------------------
    const AuroraPrefireStatus prefire = AuroraPrefireGetStatus();
    const bool dragOn = AuroraDragMacroEnabled();
    const bool dragPaused = AuroraDragMacroPausedByMenu();
    const bool prefireOn = prefire.enabled;
    const bool prefirePaused = prefire.pausedByMenu;
    const bool editStyleOn = dragOn && g_editStyleActive;
    const bool rapidModeReset = AuroraUtilityRapidSelectedMode() == 1;
    const bool rapidOn = rapidModeReset ? AuroraUtilityRapidResetEnabled() : AuroraUtilityRapidEnabled();
    const bool pickupOn = AuroraUtilityPickupEnabled();
    const bool autoBuildOn = AuroraUtilityAutoBuildEnabled();
    const bool wallOn = AuroraUtilityWallRetakeEnabled();

    struct HomeMacro
    {
        const char* name;
        const char* icon;
        bool on;
        bool paused;
        const char* state;
    };
    static const char* homeModeNames[4] = { "Normal", "Pickaxe", "Shotgun", "Sprint" };
    char homeDragState[48] = {};
    std::snprintf(homeDragState, sizeof(homeDragState), "%s · %s",
        dragPaused ? "Paused" : "On", homeModeNames[ImClamp(AuroraDragMacroMode() - 1, 0, 3)]);
    HomeMacro macros[7] = {
        { "Drag Edit", "square-pen", dragOn, dragPaused, dragOn ? homeDragState : "Off" },
        { "Edit Style", "brush", editStyleOn, dragPaused, editStyleOn ? (dragPaused ? "Paused" : "On") : "Off" },
        { rapidModeReset ? "Rapid Reset" : "Rapid Edit", "layers-arrow-up", rapidOn, false, rapidOn ? "On" : "Off" },
        { "Pickup", "square-plus", pickupOn, false, pickupOn ? "On" : "Off" },
        { "Auto Build", "layout-grid", autoBuildOn, false, autoBuildOn ? "On" : "Off" },
        { "Wall Retake", "square-arrow-up-right-exit", wallOn, false, wallOn ? "On" : "Off" },
        { "Prefire", "zap", prefireOn, prefirePaused, prefireOn ? (prefirePaused ? "Paused" : "On") : "Off" }
    };
    if (AuroraHotkeysSuspended())
    {
        for (int i = 0; i < 7; ++i)
        {
            if (macros[i].on)
            {
                macros[i].paused = true;
                macros[i].state = "Suspended";
            }
        }
    }
    int activeCount = 0;
    for (int i = 0; i < 7; ++i)
        activeCount += macros[i].on ? 1 : 0;

    draw->AddText(AuroraFont(aurora_semibold_font), 17.f,
        ImVec2(macrosBar.Min.x + pad, macrosBar.Min.y + 14.f),
        AuroraToneU32(0.90f), "Active macros");
    char activeSummary[48];
    std::snprintf(activeSummary, sizeof(activeSummary), "%d / 7", activeCount);
    const float activeSummaryWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, activeSummary);
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(macrosBar.Max.x - pad - activeSummaryWidth, macrosBar.Min.y + 13.f),
        AuroraToneU32(0.97f), activeSummary);

    const ImRect grid(macrosBar.Min + ImVec2(pad, 48.f), macrosBar.Max - ImVec2(pad, pad));
    const float tileGap = 8.f;
    const float tileHeight = ImMax(macroTileHeight, (grid.GetHeight() - tileGap) * 0.5f);
    const float tileWidth = ImMax(40.f, (grid.GetWidth() - tileGap * 3.f) / 4.f);
    const float gridTop = grid.Min.y;
    for (int index = 0; index < 8; ++index)
    {
        const bool secondRow = index >= 4;
        const int column = secondRow ? index - 4 : index;
        const float rowTop = gridTop + (secondRow ? tileHeight + tileGap : 0.f);
        const ImRect tile(ImVec2(grid.Min.x + column * (tileWidth + tileGap), rowTop),
            ImVec2(grid.Min.x + column * (tileWidth + tileGap) + tileWidth, rowTop + tileHeight));

        if (index == 7)
        {
            const float centerY = tile.GetCenter().y;
            draw->AddRectFilled(tile.Min, tile.Max, ImGui::GetColorU32(AuroraSurface(0.24f)), 10.f);
            draw->AddRect(tile.Min, tile.Max, AuroraToneU32(0.10f), 10.f, 0, 1.f);
            draw->AddText(AuroraFont(aurora_semibold_font), 16.f,
                ImVec2(tile.Min.x + 12.f, centerY - 26.f),
                AuroraToneU32(0.90f), "Macro summary");
            const float iconSize = 24.f;
            const ImRect iconRect(ImVec2(tile.Min.x + 12.f, centerY),
                ImVec2(tile.Min.x + 12.f + iconSize, centerY + iconSize));
            if (tile.GetWidth() >= 72.f && tile.GetHeight() >= 56.f)
                AuroraIconTile(draw, iconRect);
            AuroraDrawIcon(draw, "settings-2", iconRect.Min + ImVec2(5.f, 5.f), iconRect.Max - ImVec2(5.f, 5.f),
                AuroraToneU32(activeCount > 0 ? 0.84f : 0.42f));
            char summaryLine[32];
            std::snprintf(summaryLine, sizeof(summaryLine), "%d of 7 on", activeCount);
            const ImVec4 dotTone = activeCount > 0 ? AuroraAccentTone() : AuroraTone(0.42f);
            draw->AddCircleFilled(ImVec2(tile.Min.x + 48.f, centerY + 12.f), 3.6f,
                ImGui::GetColorU32(dotTone), 14);
            draw->AddText(AuroraFont(small_font), 14.f,
                ImVec2(tile.Min.x + 58.f, centerY + 3.f),
                AuroraToneU32(activeCount > 0 ? 0.90f : 0.80f), summaryLine);
            if (ImGui::IsMouseHoveringRect(tile.Min, tile.Max))
                AuroraSetTip("Macro summary: number of macros that are on right now.");
            continue;
        }

        HomeMacro& macro = macros[index];
        ImGui::PushID(600 + index);
        ImGui::SetCursorScreenPos(tile.Min);
        ImGui::InvisibleButton("##homeMacro", tile.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float hover = AuroraHoverBlend("##homeMacroHover", hovered);
        ImGui::PopID();

        const bool highlight = aurora_home_highlight && macro.on;
        ImVec4 fill = ImLerp(AuroraSurface(0.30f), AuroraControlSurface(0.34f + hover * 0.10f), 0.35f + hover * 0.65f);
        if (highlight)
            fill = ImLerp(fill, ImLerp(AuroraControlSurface(0.44f), AuroraAccentTone(), 0.12f), 0.55f);
        draw->AddRectFilled(tile.Min, tile.Max, ImGui::GetColorU32(fill), 10.f);
        draw->AddRect(tile.Min, tile.Max,
            highlight ? AuroraAccentColorU32(0.34f + hover * 0.14f)
                : AuroraToneU32(0.07f + hover * 0.09f), 10.f, 0, highlight ? 1.3f : 1.f);

        // Two compact rows centred in the tile: name on top, icon + state below.
        const float centerY = tile.GetCenter().y;
        draw->AddText(AuroraFont(aurora_semibold_font), 16.f,
            ImVec2(tile.Min.x + 12.f, centerY - 26.f),
            AuroraToneU32(0.92f), macro.name);

        const float iconSize = 24.f;
        const ImRect iconRect(ImVec2(tile.Min.x + 12.f, centerY),
            ImVec2(tile.Min.x + 12.f + iconSize, centerY + iconSize));
        if (tile.GetWidth() >= 72.f && tile.GetHeight() >= 56.f)
            AuroraIconTile(draw, iconRect);
        AuroraDrawIcon(draw, macro.icon, iconRect.Min + ImVec2(5.f, 5.f), iconRect.Max - ImVec2(5.f, 5.f),
            macro.on ? (highlight ? AuroraAccentColorU32(0.94f) : AuroraToneU32(0.84f)) : AuroraToneU32(0.62f));

        const ImVec4 stateTone = macro.paused ? AuroraPausedTone()
            : macro.on ? AuroraRunningTone() : AuroraTone(0.62f);
        const float stateX = iconRect.Max.x + 8.f;
        draw->AddCircleFilled(ImVec2(stateX + 4.f, centerY + 12.f), 3.6f,
            ImGui::GetColorU32(stateTone), 14);
        draw->AddText(AuroraFont(small_font), 14.f,
            ImVec2(stateX + 14.f, centerY + 3.f),
            ImGui::GetColorU32(ImVec4(stateTone.x, stateTone.y, stateTone.z, macro.on ? 0.94f : 0.86f)),
            macro.state);

        if (hovered)
            AuroraSetTip(index == 1
                ? "Edit Style shares the Drag Edit key. Click to switch it on or off."
                : "Click to switch this macro on or off. The change is saved immediately.");
        if (ImGui::IsItemClicked())
        {
            switch (index)
            {
            case 0:
                AuroraDragMacroToggleEnabled();
                break;
            case 1:
                if (editStyleOn)
                {
                    g_editStyleActive = false; AuroraDragMacroSetEditStyleMode(false);
                    AuroraAudioSetCuesSuppressed(true);
                    AuroraDragMacroSetEnabled(false);
                    AuroraAudioSetCuesSuppressed(false);
                    AuroraAudioCue(AuroraSoundFeatureEditStyle, false);
                }
                else
                {
                    g_editStyleActive = true; AuroraDragMacroSetEditStyleMode(true);
                    if (AuroraDragMacroMode() < 2)
                        AuroraDragMacroSetMode(2);
                    AuroraAudioSetCuesSuppressed(true);
                    AuroraDragMacroSetEnabled(true);
                    AuroraAudioSetCuesSuppressed(false);
                    AuroraAudioCue(AuroraSoundFeatureEditStyle, true);
                }
                break;
            case 2:
                if (rapidModeReset)
                    AuroraUtilitySetRapidResetEnabled(!rapidOn);
                else
                    AuroraUtilitySetRapidEnabled(!rapidOn);
                break;
            case 3:
                AuroraUtilitySetPickupEnabled(!pickupOn);
                break;
            case 4:
                AuroraUtilitySetAutoBuildEnabled(!autoBuildOn);
                break;
            case 5:
                AuroraUtilitySetWallRetakeEnabled(!wallOn);
                break;
            case 6:
                AuroraPrefireToggleEnabled();
                break;
            default:
                break;
            }
            AuroraRequestConfigSave();
        }
    }
}


struct PickerState
{
    bool open = false;
    int openedFrame = 0;
    float hue = 0.f;
    float saturation = 0.f;
    float value = 1.f;
    ImVec2 anchor = ImVec2(0.f, 0.f);
};

PickerState g_pickers[4];
static ImColor g_prefireTargetColors[2] = { ImColor(1.f, 1.f, 1.f, 1.f), ImColor(1.f, 1.f, 1.f, 1.f) };

static ImColor& AuroraPickerColor(int slot)
{
    if (slot == 1)
        return aurora_accent_color;
    if (slot == 2 || slot == 3)
        return g_prefireTargetColors[slot - 2];
    return main_color;
}

void OpenPicker(int slot, const ImVec2& anchor)
{
    if (slot < 0 || slot >= 4)
        return;
    PickerState& state = g_pickers[slot];
    const ImColor& color = AuroraPickerColor(slot);
    ImGui::ColorConvertRGBtoHSV(color.Value.x, color.Value.y, color.Value.z, state.hue, state.saturation, state.value);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    state.anchor = ImVec2(
        ImClamp(anchor.x, 10.f, ImMax(10.f, display.x - 252.f)),
        ImClamp(anchor.y, 10.f, ImMax(10.f, display.y - 250.f)));
    state.open = true;
    state.openedFrame = ImGui::GetFrameCount();
}

void AuroraColorRow(ImDrawList* draw, const char* id, const char* label, ImColor& color, int slot)
{
    ImGui::PushID(id);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float rowH = 44.f;
    const ImRect swatch(ImVec2(start.x + width - 46.f, start.y + (rowH - 28.f) * 0.5f),
        ImVec2(start.x + width, start.y + (rowH + 28.f) * 0.5f));
    char hex[16] = {};
    std::snprintf(hex, sizeof(hex), "#%02X%02X%02X",
        static_cast<int>(ImClamp(color.Value.x, 0.f, 1.f) * 255.f + 0.5f),
        static_cast<int>(ImClamp(color.Value.y, 0.f, 1.f) * 255.f + 0.5f),
        static_cast<int>(ImClamp(color.Value.z, 0.f, 1.f) * 255.f + 0.5f));
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(start.x, start.y + 13.f),
        AuroraToneU32(0.90f), label);
    const float hexWidth = AuroraTextWidth(AuroraFont(small_font), 13.f, hex);
    draw->AddText(AuroraFont(small_font), 13.f, ImVec2(swatch.Min.x - 12.f - hexWidth, start.y + 14.f),
        AuroraToneU32(0.97f), hex);

    ImGui::SetCursorScreenPos(swatch.Min);
    if (ImGui::InvisibleButton("##swatch", swatch.GetSize()))
    {
        PickerState& state = g_pickers[slot];
        if (state.open)
            state.open = false;
        else
            OpenPicker(slot, ImVec2(swatch.Max.x - 232.f, swatch.Max.y + 8.f));
    }
    const bool hovered = ImGui::IsItemHovered();
    draw->AddRectFilled(swatch.Min, swatch.Max, ImGui::GetColorU32(color.Value), 8.f);
    draw->AddRect(swatch.Min, swatch.Max, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, hovered ? 0.70f : 0.42f)), 8.f, 0, 1.f);
    draw->AddRectFilled(swatch.Min, swatch.Max, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, hovered ? 0.06f : 0.03f)), 8.f);

    draw->AddLine(ImVec2(start.x, start.y + rowH - 0.5f), ImVec2(start.x + width, start.y + rowH - 0.5f),
        AuroraToneU32(0.055f), 1.f);
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + rowH));
    ImGui::PopID();
}

void AuroraAccentEditor(ImDrawList* draw, float bx, float by, float bw)
{
    char accentHex[16];
    std::snprintf(accentHex, sizeof(accentHex), "#%02X%02X%02X",
        static_cast<int>(ImClamp(aurora_accent_color.Value.x, 0.f, 1.f) * 255.f + 0.5f),
        static_cast<int>(ImClamp(aurora_accent_color.Value.y, 0.f, 1.f) * 255.f + 0.5f),
        static_cast<int>(ImClamp(aurora_accent_color.Value.z, 0.f, 1.f) * 255.f + 0.5f));
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(bx, by),
        AuroraToneU32(0.90f), "Accent color");
    const float hexW = AuroraTextWidth(AuroraFont(small_font), 13.f, accentHex);
    draw->AddText(AuroraFont(small_font), 13.f, ImVec2(bx + bw - hexW, by + 2.f),
        AuroraToneU32(0.90f), accentHex);
    const float swatchSize = 24.f;
    const float swatchGap = 8.f;
    float swatchX = bx;
    const float swatchY = by + 28.f;
    for (int index = 0; index < kAuroraAccentPresetCount; ++index)
    {
        const ImVec4 presetColor = AuroraAccentPresetColor(index);
        const ImRect swatch(ImVec2(swatchX, swatchY), ImVec2(swatchX + swatchSize, swatchY + swatchSize));
        ImGui::PushID(9700 + index);
        ImGui::SetCursorScreenPos(swatch.Min);
        ImGui::InvisibleButton("##accentSwatch", swatch.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        const float hover = AuroraHoverBlend("##accentSwatchHover", hovered);
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
        {
            AuroraApplyAccentPreset(index);
            AuroraRequestConfigSave();
        }
        const bool selected = AuroraAccentMatches(presetColor);
        const ImU32 fill = ImGui::GetColorU32(ImVec4(presetColor.x, presetColor.y, presetColor.z, 1.f));
        draw->AddRectFilled(swatch.Min, swatch.Max, fill, 8.f);
        if (selected)
        {
            draw->AddRect(ImVec2(swatch.Min.x - 2.f, swatch.Min.y - 2.f),
                ImVec2(swatch.Max.x + 2.f, swatch.Max.y + 2.f), AuroraToneU32(0.92f), 10.f, 0, 2.f);
            const float lum = AuroraColorLuminance(ImVec4(presetColor.x, presetColor.y, presetColor.z, 1.f));
            const ImU32 mark = lum > 0.55f ? IM_COL32(0, 0, 0, 210) : IM_COL32(255, 255, 255, 225);
            const ImVec2 c = swatch.GetCenter();
            draw->AddLine(ImVec2(c.x - 3.6f, c.y + 0.2f), ImVec2(c.x - 1.0f, c.y + 2.8f), mark, 1.6f);
            draw->AddLine(ImVec2(c.x - 1.0f, c.y + 2.8f), ImVec2(c.x + 3.8f, c.y - 2.8f), mark, 1.6f);
        }
        else
        {
            draw->AddRect(swatch.Min, swatch.Max,
                ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.18f + hover * 0.45f)), 8.f, 0, 1.f);
            if (hover > 0.001f)
                draw->AddRectFilled(swatch.Min, swatch.Max,
                    ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.10f * hover)), 8.f);
        }
        ImGui::PopID();
        swatchX += swatchSize + swatchGap;
    }

    const ImRect custom(ImVec2(swatchX, swatchY), ImVec2(swatchX + swatchSize, swatchY + swatchSize));
    ImGui::PushID("##accentCustom");
    ImGui::SetCursorScreenPos(custom.Min);
    ImGui::InvisibleButton("##accentCustomButton", custom.GetSize());
    const bool customHovered = ImGui::IsItemHovered();
    const float customHover = AuroraHoverBlend("##accentCustomHover", customHovered);
    if (customHovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("Custom color");
    }
    const bool pickerOpen = g_pickers[1].open;
    if (ImGui::IsItemClicked())
    {
        if (pickerOpen)
            g_pickers[1].open = false;
        else
            OpenPicker(1, ImVec2(custom.Max.x - 228.f, custom.Max.y + 8.f));
    }
    draw->AddRectFilled(custom.Min, custom.Max,
        ImGui::GetColorU32(ImLerp(AuroraControlSurface(0.44f), AuroraAccentTone(), 0.10f + customHover * 0.06f)), 8.f);
    draw->AddRect(custom.Min, custom.Max,
        AuroraAccentColorU32(pickerOpen ? 0.78f : 0.22f + customHover * 0.24f), 8.f, 0, 1.f);
    const ImVec2 cc = custom.GetCenter();
    draw->AddLine(ImVec2(cc.x - 5.f, cc.y), ImVec2(cc.x + 5.f, cc.y), AuroraToneU32(0.86f + customHover * 0.10f), 1.6f);
    draw->AddLine(ImVec2(cc.x, cc.y - 5.f), ImVec2(cc.x, cc.y + 5.f), AuroraToneU32(0.86f + customHover * 0.10f), 1.6f);
    ImGui::PopID();
}

void AuroraPaletteStrip(ImDrawList* draw, float width)
{
    const ImVec2 start = ImGui::GetCursorScreenPos();
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, start, AuroraToneU32(0.86f), "PALETTE");
    const float top = start.y + 18.f;
    const float gap = 6.f;
    const float swatchWidth = (width - gap * 2.f) / 3.f;
    const float height = 36.f;

    const char* labels[3] = { "SURFACE", "ACCENT", "TEXT" };
    ImVec4 colors[3] = { second_color.Value, aurora_accent_color.Value, text_color[0].Value };
    for (int i = 0; i < 3; ++i)
    {
        const ImRect rect(ImVec2(start.x + i * (swatchWidth + gap), top), ImVec2(start.x + i * (swatchWidth + gap) + swatchWidth, top + height));
        draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(ImVec4(colors[i].x, colors[i].y, colors[i].z, 1.f)), 6.f);
        draw->AddRect(rect.Min, rect.Max, AuroraToneU32(0.14f), 6.f, 0, 1.f);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, ImVec2(rect.Min.x, rect.Max.y + 5.f), AuroraToneU32(0.86f), labels[i]);
    }
    ImGui::Dummy(ImVec2(width, 64.f));
}

bool g_soundPopupOpen = false;
ImVec2 g_soundPopupAnchor(0.f, 0.f);
float g_soundFieldHeight = 28.f;

bool AuroraSoundDropdown(const char* id, int& current, const std::vector<std::string>& items, const ImVec2& size)
{
    ImGui::PushID(id);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##field", size);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 max = min + size;
    ImDrawList* draw = ImGui::GetWindowDrawList();

    ImVec4 fill = AuroraControlSurface(0.44f);
    if (hovered)
        fill = ImLerp(fill, ImVec4(1.f, 1.f, 1.f, fill.w), 0.05f);
    draw->AddRectFilled(min, max, ImGui::GetColorU32(fill), 8.f);
    draw->AddRect(min, max, AuroraToneU32(hovered ? 0.24f : 0.11f), 8.f, 0, 1.f);

    std::string display = (!items.empty() && current >= 0 && current < static_cast<int>(items.size())) ? items[current] : "No sounds";
    ImFont* font = AuroraFont(small_font);
    const float maxWidth = size.x - 38.f;
    while (display.size() > 4 && AuroraTextWidth(font, aurora_font_body, display.c_str()) > maxWidth)
        display = display.substr(0, display.size() - 4) + "...";
    draw->AddText(font, aurora_font_body, ImVec2(min.x + 12.f, min.y + 9.f), AuroraToneU32(0.88f), display.c_str());
    const float chevronX = max.x - 18.f;
    const float chevronY = min.y + size.y * 0.5f;
    draw->AddLine(ImVec2(chevronX - 4.f, chevronY - 2.f), ImVec2(chevronX, chevronY + 2.f), AuroraToneU32(0.55f), 1.2f);
    draw->AddLine(ImVec2(chevronX, chevronY + 2.f), ImVec2(chevronX + 4.f, chevronY - 2.f), AuroraToneU32(0.55f), 1.2f);

    if (clicked && !items.empty())
    {
        g_soundPopupOpen = !g_soundPopupOpen;
        g_soundPopupAnchor = ImVec2(min.x, max.y);
        g_soundFieldHeight = size.y;
    }
    ImGui::PopID();
    return false;
}

void AuroraDrawSoundPopup()
{
    if (!g_soundPopupOpen)
        return;
    const std::vector<std::string>& items = AuroraSoundNames();
    if (items.empty())
    {
        g_soundPopupOpen = false;
        return;
    }

    // Round 22: all embedded cues in one 2-column grid that fits without
    // scrolling, including at 900x680.
    const int count = static_cast<int>(items.size());
    const int cols = 2;
    const int rows = (count + cols - 1) / cols;
    const float padding = 10.f;
    const float colGap = 10.f;
    const float rowHeight = 32.f;
    const float rowStep = 36.f;
    const float width = 444.f;
    const float headerHeight = 34.f;
    const float gridHeight = rows > 0 ? rows * rowHeight + (rows - 1) * (rowStep - rowHeight) : 0.f;
    const float height = headerHeight + gridHeight + padding * 2.f;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImVec2 position(g_soundPopupAnchor.x, g_soundPopupAnchor.y + 4.f);
    if (position.y + height > display.y - 8.f)
        position.y = g_soundPopupAnchor.y - g_soundFieldHeight - height - 6.f;
    position.x = ImClamp(position.x, 8.f, ImMax(8.f, display.x - width - 8.f));
    position.y = ImClamp(position.y, 8.f, ImMax(8.f, display.y - height - 8.f));

    AuroraDrawPopupBackdrop();
    ImGui::SetNextWindowPos(position, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padding, padding));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetColorU32(AuroraMainBorderTone(0.34f).Value));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##AuroraSoundPopup", nullptr, flags))
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 winPos = ImGui::GetWindowPos();
        const float cellW = (width - padding * 2.f - colGap) / static_cast<float>(cols);
        const float startX = winPos.x + padding;
        draw->AddText(AuroraFont(aurora_semibold_font), 15.f,
            ImVec2(winPos.x + padding, winPos.y + padding - 2.f), AuroraToneU32(0.96f), "Sound picker");
        {
            const ImRect closeRect(ImVec2(winPos.x + width - padding - 24.f, winPos.y + padding - 4.f),
                ImVec2(winPos.x + width - padding, winPos.y + padding + 20.f));
            ImGui::SetCursorScreenPos(closeRect.Min);
            ImGui::InvisibleButton("##SoundClose", closeRect.GetSize());
            const bool closeHovered = ImGui::IsItemHovered();
            if (closeHovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (closeHovered)
                draw->AddRectFilled(closeRect.Min, closeRect.Max, ImGui::GetColorU32(AuroraControlSurface(0.34f)), 6.f);
            const ImVec2 cc = closeRect.GetCenter();
            draw->AddLine(cc - ImVec2(4.f, 4.f), cc + ImVec2(4.f, 4.f), AuroraToneU32(closeHovered ? 0.95f : 0.72f), 1.4f);
            draw->AddLine(cc + ImVec2(-4.f, 4.f), cc + ImVec2(4.f, -4.f), AuroraToneU32(closeHovered ? 0.95f : 0.72f), 1.4f);
            if (ImGui::IsItemClicked())
            {
                g_soundPopupOpen = false;
                ImGui::End();
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(4);
                return;
            }
        }
        const float startY = winPos.y + padding + headerHeight;
        for (int i = 0; i < count; ++i)
        {
            const int col = i % cols;
            const int row = i / cols;
            const ImVec2 rowMin(startX + col * (cellW + colGap), startY + row * rowStep);
            const ImRect box(rowMin, rowMin + ImVec2(cellW, rowHeight));
            ImGui::PushID(i);
            ImGui::SetCursorScreenPos(box.Min);
            ImGui::InvisibleButton("##SoundItem", box.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            const bool selected = i == aurora_hover_sound_index;
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImVec4 fill = AuroraControlSurface(selected ? 0.50f + 0.06f : 0.28f + (hovered ? 0.12f : 0.f));
            if (selected)
                fill = ImLerp(fill, AuroraAccentTone(), 0.16f);
            draw->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(fill), 8.f);
            draw->AddRect(box.Min, box.Max,
                selected ? AuroraAccentColorU32(0.44f) : AuroraToneU32(0.09f + (hovered ? 0.08f : 0.f)),
                8.f, 0, 1.f);
            const std::string& name = items[static_cast<size_t>(i)];
            const float textW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, name.c_str());
            draw->AddText(AuroraFont(small_font), aurora_font_body,
                ImVec2(box.GetCenter().x - textW * 0.5f, box.GetCenter().y - 8.f),
                AuroraToneU32(selected ? 0.98f : 0.88f), name.c_str());
            if (selected)
            {
                const ImVec2 dot(box.Max.x - 12.f, box.GetCenter().y);
                draw->AddCircleFilled(dot, 2.8f, AuroraAccentColorU32(0.90f), 12);
            }
            if (ImGui::IsItemClicked())
            {
                aurora_hover_sound_index = i;
                AuroraAudioPlay(i, 1.f);
                g_soundPopupOpen = false;
            }
            ImGui::PopID();
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(4);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape))
        g_soundPopupOpen = false;
}

bool AuroraVolumeRow(const char* id, float& volume, float width)
{
    ImGui::PushID(id);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    draw->AddText(AuroraFont(small_font), aurora_font_body, start, AuroraToneU32(0.90f), "Volume");
    char value[8];
    std::snprintf(value, sizeof(value), "%d%%", static_cast<int>(volume * 100.f + 0.5f));
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(start.x + width - AuroraTextWidth(AuroraFont(small_font), aurora_font_body, value), start.y),
        AuroraToneU32(0.86f), value);

    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + 20.f));
    ImGui::InvisibleButton("##VolumeTrack", ImVec2(width, 18.f));
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    bool changed = false;
    if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        const float next = ImClamp((ImGui::GetIO().MousePos.x - start.x) / ImMax(1.f, width), 0.f, 1.f);
        if (next != volume)
        {
            volume = next;
            changed = true;
        }
    }
    const float centerY = start.y + 29.f;
    const ImU32 track = AuroraToneU32(0.14f);
    const ImU32 fill = AuroraAccentColorU32(0.90f);
    draw->AddRectFilled(ImVec2(start.x, centerY - 2.f), ImVec2(start.x + width, centerY + 2.f), track, 2.f);
    draw->AddRectFilled(ImVec2(start.x, centerY - 2.f), ImVec2(start.x + width * volume, centerY + 2.f), fill, 2.f);
    const ImVec2 knob(start.x + width * volume, centerY);
    draw->AddCircleFilled(knob, hovered || active ? 6.2f : 5.2f, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.97f)), 16);
    draw->AddCircle(knob, hovered || active ? 7.4f : 6.4f, AuroraAccentColorU32(0.45f), 16, 1.f);

    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + 44.f));
    ImGui::PopID();
    return changed;
}

static int g_settingsSection = 0;
static char g_settingsSearch[64] = {};

int AuroraSettingsSection()
{
    return g_settingsSection;
}

void AuroraSetSettingsSection(int section)
{
    g_settingsSection = ImClamp(section, 0, 3);
}

static bool AuroraSettingsQueryEmpty()
{
    for (const char* c = g_settingsSearch; c && *c; ++c)
    {
        if (!std::isspace(static_cast<unsigned char>(*c)))
            return false;
    }
    return true;
}

static bool AuroraSettingsMatches(std::initializer_list<const char*> parts)
{
    if (AuroraSettingsQueryEmpty())
        return true;
    std::string haystack;
    for (const char* part : parts)
    {
        if (!part)
            continue;
        haystack += ' ';
        haystack += part;
    }
    std::transform(haystack.begin(), haystack.end(), haystack.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const char* cursor = g_settingsSearch;
    while (*cursor)
    {
        while (*cursor && std::isspace(static_cast<unsigned char>(*cursor)))
            ++cursor;
        const char* start = cursor;
        while (*cursor && !std::isspace(static_cast<unsigned char>(*cursor)))
            ++cursor;
        if (cursor > start)
        {
            std::string token(start, cursor);
            std::transform(token.begin(), token.end(), token.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (haystack.find(token) == std::string::npos)
                return false;
        }
    }
    return true;
}

static void AuroraCrosshairSwitch(ImDrawList* draw, const char* id, const ImRect& rect, bool* value);
static void AuroraCrosshairSliderRow(ImDrawList* draw, const char* id, const char* label,
    float* value, float minValue, float maxValue, const char* valueFormat,
    float x, float y, float width, const char* tip = nullptr, float step = 0.f);

static float g_settingsRowLimit = 0.f;
static float g_settingsLastFullRow = 0.f;
static void AuroraSettingsRowDone()
{
    if (g_settingsRowLimit <= 0.f)
        return;
    const float endY = ImGui::GetCursorScreenPos().y;
    if (endY <= g_settingsRowLimit + 0.5f)
        g_settingsLastFullRow = ImMax(g_settingsLastFullRow, endY);
}

static void AuroraSettingsToggleRow(ImDrawList* draw, const char* id, const char* label, bool* value,
    const char* tip)
{
    if (!AuroraSettingsMatches({ label, tip }))
        return;
    ImGui::PushID(id);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float rowH = 37.f;
    ImGui::SetCursorScreenPos(start);
    ImGui::InvisibleButton("##row", ImVec2(ImMax(20.f, width - 48.f), rowH));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
    {
        *value = !*value;
        AuroraRequestConfigSave();
    }
    if (hovered && tip)
        AuroraSetTip(tip);
    draw->AddText(AuroraFont(small_font), aurora_font_label, ImVec2(start.x, start.y + 10.f),
        AuroraToneU32(hovered ? 0.96f : 0.90f), label);
    const ImRect toggle(ImVec2(start.x + width - 40.f, start.y + 8.f),
        ImVec2(start.x + width, start.y + 30.f));
    AuroraCrosshairSwitch(draw, "##switch", toggle, value);
    draw->AddLine(ImVec2(start.x, start.y + rowH - 0.5f), ImVec2(start.x + width, start.y + rowH - 0.5f),
        AuroraToneU32(0.12f), 1.f);
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + rowH));
    AuroraSettingsRowDone();
    ImGui::PopID();
}

static void AuroraSettingsToggleSub(ImDrawList* draw, const char* id, const char* label, bool* value,
    const char* tip)
{
    ImGui::PushID(id);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float rowH = 40.f;
    ImGui::SetCursorScreenPos(start);
    ImGui::InvisibleButton("##row", ImVec2(ImMax(20.f, width - 44.f), rowH));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
        *value = !*value;
    if (hovered && tip)
        AuroraSetTip(tip);
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(start.x + 12.f, start.y + 11.f),
        AuroraToneU32(hovered ? 0.92f : 0.86f), label);
    const ImRect toggle(ImVec2(start.x + width - 40.f, start.y + 9.f),
        ImVec2(start.x + width, start.y + 31.f));
    AuroraCrosshairSwitch(draw, "##switch", toggle, value);
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + rowH));
    AuroraSettingsRowDone();
    ImGui::PopID();
}

static void AuroraSettingsSliderRow(ImDrawList* draw, const char* id, const char* label, float* value,
    float minValue, float maxValue, const char* format, const char* tip, float step = 0.f)
{
    if (!AuroraSettingsMatches({ label, tip }))
        return;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    AuroraCrosshairSliderRow(draw, id, label, value, minValue, maxValue, format,
        start.x, start.y, width, tip, step);
    draw->AddLine(ImVec2(start.x, start.y + 51.5f), ImVec2(start.x + width, start.y + 51.5f),
        AuroraToneU32(0.12f), 1.f);
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + 52.f));
    AuroraSettingsRowDone();
}

static void AuroraSettingsSectionTabs(ImDrawList* draw, const ImRect& content)
{
    const ImRect outer(ImVec2(content.Max.x - 344.f, content.Min.y + 2.f), ImVec2(content.Max.x, content.Min.y + 40.f));
    draw->AddRectFilled(outer.Min, outer.Max, ImGui::GetColorU32(AuroraControlSurface(0.30f)), 10.f);
    draw->AddRect(outer.Min, outer.Max, AuroraToneU32(0.10f), 10.f, 0, 1.f);
    static const char* labels[4] = { "General", "Window", "Configs", "Updates" };
    const float segmentWidth = (outer.GetWidth() - 4.f) / 4.f;
    ImGui::PushID("##AuroraSettingsTabs");
    const float selection = AuroraAnimatedValue(ImGui::GetID("##selection"), static_cast<float>(g_settingsSection), 14.f);
    const float thumbX = outer.Min.x + 2.f + selection * segmentWidth;
    draw->AddRectFilled(ImVec2(thumbX, outer.Min.y + 2.f),
        ImVec2(thumbX + segmentWidth - 1.f, outer.Max.y - 2.f), AuroraAccentColorU32(0.09f), aurora_radius_control);
    draw->AddRect(ImVec2(thumbX, outer.Min.y + 2.f),
        ImVec2(thumbX + segmentWidth - 1.f, outer.Max.y - 2.f), AuroraAccentColorU32(0.20f), aurora_radius_control, 0, 1.f);
    for (int i = 0; i < 4; ++i)
    {
        const ImRect segment(ImVec2(outer.Min.x + 2.f + i * segmentWidth, outer.Min.y + 2.f),
            ImVec2(outer.Min.x + 2.f + (i + 1) * segmentWidth - 1.f, outer.Max.y - 2.f));
        ImGui::SetCursorScreenPos(segment.Min);
        ImGui::PushID(i);
        ImGui::InvisibleButton("##SettingsTab", segment.GetSize());
        ImGui::PopID();
        const bool hovered = ImGui::IsItemHovered();
        const float closeness = ImClamp(1.f - std::fabs(selection - static_cast<float>(i)), 0.f, 1.f);
        if (hovered && closeness < 0.5f)
            draw->AddRectFilled(segment.Min, segment.Max, AuroraToneU32(0.045f), 8.f);
        const float width = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, labels[i]);
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(segment.GetCenter().x - width * 0.5f, segment.GetCenter().y - 8.f),
            AuroraToneU32(0.80f + closeness * 0.20f + (hovered ? 0.04f : 0.f)), labels[i]);
        if (ImGui::IsItemClicked())
        {
            if (g_settingsSection != i)
                AuroraCancelAllPageCaptures();
            g_settingsSection = i;
        }
    }
    ImGui::PopID();
}

static void AuroraSettingsChoiceRow(const char* id, const char* label, int* value,
    const char* const* options, int count, const ImRect& row, float labelWidth)
{
    (void)labelWidth;
    ImGui::PushID(id);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(row.Min.x, row.Min.y + 2.f),
        AuroraToneU32(0.82f), label);
    const ImRect control(ImVec2(row.Min.x, row.Min.y + 26.f), row.Max);
    draw->AddRectFilled(control.Min, control.Max, ImGui::GetColorU32(AuroraControlSurface(0.34f)), aurora_radius_control);
    draw->AddRect(control.Min, control.Max, AuroraToneU32(0.10f), aurora_radius_control, 0, 1.f);
    const float inner = 3.f;
    const float gap = 3.f;
    const float segmentWidth = (control.GetWidth() - inner * 2.f - gap * (count - 1)) / static_cast<float>(count);
    const float selection = AuroraAnimatedValue(ImGui::GetID("##choiceSelection"), static_cast<float>(*value), 16.f);
    const float thumbX = control.Min.x + inner + selection * (segmentWidth + gap);
    const ImRect thumb(ImVec2(thumbX, control.Min.y + inner),
        ImVec2(thumbX + segmentWidth, control.Max.y - inner));
    const ImVec4 thumbFill = ImLerp(AuroraControlSurface(0.50f), AuroraAccentTone(), 0.18f);
    draw->AddRectFilled(thumb.Min, thumb.Max, ImGui::GetColorU32(thumbFill), aurora_radius_control);
    draw->AddRect(thumb.Min, thumb.Max, AuroraAccentColorU32(0.55f), aurora_radius_control, 0, 1.f);
    for (int i = 0; i < count; ++i)
    {
        const ImRect segment(ImVec2(control.Min.x + inner + i * (segmentWidth + gap), control.Min.y + inner),
            ImVec2(control.Min.x + inner + i * (segmentWidth + gap) + segmentWidth, control.Max.y - inner));
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(segment.Min);
        ImGui::InvisibleButton("##option", segment.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float closeness = ImClamp(1.f - std::fabs(selection - static_cast<float>(i)), 0.f, 1.f);
        if (hovered && closeness < 0.5f)
            draw->AddRectFilled(segment.Min, segment.Max, AuroraToneU32(0.05f), aurora_radius_control);
        const char* text = options[i];
        const float textWidth = AuroraTextWidth(AuroraFont(small_font), 15.f, text);
        draw->AddText(AuroraFont(small_font), 15.f,
            ImVec2(segment.GetCenter().x - textWidth * 0.5f, segment.GetCenter().y - 10.f),
            AuroraToneU32(0.80f + closeness * 0.20f + (hovered ? 0.03f : 0.f)), text);
        if (ImGui::IsItemClicked())
            *value = i;
        ImGui::PopID();
    }
    ImGui::PopID();
}

static void AuroraHotkeyRow(ImDrawList* draw, const ImRect& row, float labelWidth)
{
    ImGui::PushID("##AuroraHotkeyRow");
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(row.Min.x, row.GetCenter().y - 8.5f),
        AuroraToneU32(0.82f), "Toggle hotkey");

    const ImRect button(ImVec2(row.Min.x + labelWidth, row.GetCenter().y - 17.f), ImVec2(row.Max.x, row.GetCenter().y + 17.f));
    ImGui::SetCursorScreenPos(button.Min);
    ImGui::InvisibleButton("##HotkeyButton", button.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        AuroraSetTip("The menu shortcut. Click the field and press a new combination; it is saved automatically.");
    if (ImGui::IsItemClicked())
    {
        if (aurora_hotkey_recording)
            AuroraCancelHotkeyRecording();
        else
            AuroraBeginHotkeyRecording();
    }

    char label[96] = {};
    AuroraHotkeyLabel(label, sizeof(label));
    const char* text = aurora_hotkey_recording ? "Press a key..." : (aurora_hotkey_conflict ? "Combo unavailable" : label);
    const float hover = AuroraHoverBlend("##hotkeyHover", hovered);
    ImVec4 fill = AuroraControlSurface(0.56f);
    if (aurora_hotkey_recording)
        fill = ImLerp(fill, AuroraAccentTone(), 0.18f);
    else if (hover > 0.f)
        fill = ImLerp(fill, ImVec4(1.f, 1.f, 1.f, fill.w), 0.05f * hover);
    fill.w = aurora_hotkey_recording ? 0.98f : 0.72f;
    draw->AddRectFilled(button.Min, button.Max, ImGui::GetColorU32(fill), aurora_radius_control);
    const ImU32 border = aurora_hotkey_recording ? AuroraAccentColorU32(0.46f)
        : aurora_hotkey_conflict ? ImGui::GetColorU32(ImVec4(0.6f, 0.6f, 0.6f, 0.30f))
        : AuroraToneU32(0.12f + hover * 0.14f);
    draw->AddRect(button.Min, button.Max, border, aurora_radius_control, 0, 1.f);
    AuroraDrawIcon(draw, "keyboard", button.Min + ImVec2(12.f, 8.f), button.Min + ImVec2(30.f, 26.f),
        AuroraAccentColorU32(aurora_hotkey_recording ? 1.f : 0.72f));
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(button.Min.x + 38.f, button.GetCenter().y - 8.f),
        AuroraToneU32(aurora_hotkey_conflict ? 0.78f : 0.90f), text);
    ImGui::PopID();
}

static bool g_suspend_hotkey_capture = false;

static void AuroraSuspendHotkeyTick()
{
    if (!g_suspend_hotkey_capture)
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        g_suspend_hotkey_capture = false;
        return;
    }
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
    {
        const ImGuiKey imguiKey = static_cast<ImGuiKey>(key);
        if (imguiKey == ImGuiKey_Escape || imguiKey == ImGuiKey_Enter
            || imguiKey == ImGuiKey_KeypadEnter || imguiKey == ImGuiKey_Tab)
            continue;
        if (!ImGui::IsKeyPressed(imguiKey, false))
            continue;
        const int vk = AuroraVirtualKeyFromImGuiKey(key);
        if (vk > 0)
        {
            AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindSuspend, 0);
            aurora_suspend_hotkey_vk = vk;
            g_suspend_hotkey_capture = false;
            AuroraRequestConfigSave();
        }
        return;
    }
}

static void AuroraSuspendHotkeyRow(ImDrawList* draw, const ImRect& row, float labelWidth)
{
    ImGui::PushID("##AuroraSuspendHotkey");
    const bool suspended = AuroraHotkeysSuspended();
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(row.Min.x, row.GetCenter().y - 8.5f), AuroraToneU32(0.82f),
        "Disable all hotkeys");

    const ImRect button(ImVec2(row.Min.x + labelWidth, row.GetCenter().y - 17.f), ImVec2(row.Max.x, row.GetCenter().y + 17.f));
    ImGui::SetCursorScreenPos(button.Min);
    ImGui::InvisibleButton("##SuspendHotkeyButton", button.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        AuroraSetTip("Suspends every Aurora shortcut. The suspension key keeps working so you can turn the rest back on.");
    if (ImGui::IsItemClicked())
        g_suspend_hotkey_capture = !g_suspend_hotkey_capture;

    char label[96] = {};
    AuroraHotkeyLabelFor(label, sizeof(label), aurora_suspend_hotkey_vk, 0);
    const char* text = g_suspend_hotkey_capture ? "Press a key..."
        : aurora_suspend_hotkey_vk <= 0 ? "Unbound" : label;
    const float hover = AuroraHoverBlend("##suspendHover", hovered);
    ImVec4 fill = AuroraControlSurface(0.56f);
    if (g_suspend_hotkey_capture)
        fill = ImLerp(fill, AuroraAccentTone(), 0.18f);
    else if (suspended)
        fill = ImLerp(fill, ImVec4(0.56f, 0.56f, 0.56f, 1.f), 0.22f);
    fill.w = 0.72f;
    draw->AddRectFilled(button.Min, button.Max, ImGui::GetColorU32(fill), aurora_radius_control);
    draw->AddRect(button.Min, button.Max,
        suspended ? ImGui::GetColorU32(ImVec4(0.63f, 0.63f, 0.63f, 0.55f))
            : AuroraToneU32(0.12f + hover * 0.14f),
        aurora_radius_control, 0, 1.f);
    AuroraDrawIcon(draw, "keyboard", button.Min + ImVec2(12.f, 8.f),
        button.Min + ImVec2(30.f, 26.f), AuroraAccentColorU32(0.72f));
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(button.Min.x + 38.f, button.GetCenter().y - 8.f),
        AuroraToneU32(suspended ? 0.96f : 0.90f), text);
    if (suspended)
    {
        const char* state = "Suspended";
        const float width = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, state);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(button.Max.x - width - 12.f, button.GetCenter().y - 7.f),
            ImGui::GetColorU32(ImVec4(0.63f, 0.63f, 0.63f, 0.95f)), state);
    }
    ImGui::PopID();
}

static char g_profileNameInput[48] = {};
static bool g_profileFocusName = false;
static char g_profileRenameInput[48] = {};
static std::string g_profileRenamingPath;
static char g_profileImportCode[8192] = {};
static char g_profileMessage[128] = {};
static double g_profileMessageUntil = 0.0;
static std::string g_profilePendingText;
static bool g_profileConfirmOpen = false;
static bool g_profileImportCodeOpen = false;
static bool g_profileExportOpen = false;
static std::string g_profileExportText;
static char g_profileExportCode[8192] = {};
static char g_profileExportName[64] = {};
static std::string g_profileUndoText;
static double g_profileUndoUntil = 0.0;
static bool g_profileDeleteOpen = false;
static std::string g_profileDeletePath;
static std::string g_profileDeleteName;

static bool AuroraCodeIsSpace(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static std::string AuroraCompactCode(const std::string& code)
{
    std::string compact;
    compact.reserve(code.size());
    for (char ch : code)
        if (!AuroraCodeIsSpace(ch))
            compact.push_back(ch);
    return compact;
}

static std::string AuroraWrapCodeLines(const std::string& code, std::size_t lineLength)
{
    const std::string compact = AuroraCompactCode(code);
    std::string wrapped;
    wrapped.reserve(compact.size() + compact.size() / lineLength + 2);
    for (std::size_t index = 0; index < compact.size(); ++index)
    {
        wrapped.push_back(compact[index]);
        if (lineLength > 0 && (index + 1) % lineLength == 0 && index + 1 < compact.size())
            wrapped.push_back('\n');
    }
    return wrapped;
}

static void AuroraWrapCodeBuffer(char* buffer, std::size_t capacity, std::size_t lineLength)
{
    if (!buffer || !buffer[0])
        return;
    const std::string compact = AuroraCompactCode(buffer);
    if (compact.size() + 1 >= capacity)
        return;
    const std::string wrapped = AuroraWrapCodeLines(compact, lineLength);
    if (wrapped != buffer)
        std::snprintf(buffer, capacity, "%s", wrapped.c_str());
}

struct AuroraProfileUndoState
{
    bool active = false;
    std::string path;
    std::string name;
    std::string text;
    double until = 0.0;
};
static AuroraProfileUndoState g_profileDeleteUndo;

static void AuroraProfileNotify(const char* text)
{
    std::snprintf(g_profileMessage, sizeof(g_profileMessage), "%s", text ? text : "");
    g_profileMessageUntil = ImGui::GetTime() + 3.0;
}

static bool AuroraProfileButton(const char* label, float width = 0.f, bool accent = false, bool enabled = true,
    bool danger = false)
{
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    const float w = width > 0.f ? width : textSize.x + 24.f;
    const float h = ImGui::GetFrameHeight();
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 size(w, h);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImGui::PushID(label);
    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton(label, size);
    const bool hovered = enabled && ImGui::IsItemHovered();
    const bool held = enabled && ImGui::IsItemActive();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const bool pressed = enabled && ImGui::IsItemClicked();
    ImGui::PopID();
    if (danger)
    {
        // Round 22: destructive action uses a muted red fill and border so
        // it cannot be mistaken for a normal button such as Cancel.
        const float dangerA = !enabled ? 0.10f : held ? 0.52f : hovered ? 0.44f : 0.30f;
        draw->AddRectFilled(min, min + size, ImGui::GetColorU32(ImVec4(0.38f, 0.38f, 0.38f, dangerA)), 8.f);
        const float dangerBorderA = !enabled ? 0.20f : hovered ? 0.78f : 0.52f;
        draw->AddRect(min, min + size, ImGui::GetColorU32(ImVec4(0.54f, 0.54f, 0.54f, dangerBorderA)), 8.f, 0, 1.f);
    }
    else
    {
        const float fillA = !enabled ? 0.05f
            : held ? (accent ? 0.34f : 0.22f)
            : hovered ? (accent ? 0.30f : 0.18f)
            : (accent ? 0.24f : 0.12f);
        draw->AddRectFilled(min, min + size, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, fillA)), 8.f);
        const float borderA = !enabled ? 0.14f : accent ? 0.45f : 0.24f;
        draw->AddRect(min, min + size, AuroraToneU32(borderA), 8.f, 0, 1.f);
    }
    draw->AddText(ImVec2(min.x + (w - textSize.x) * 0.5f, min.y + (h - textSize.y) * 0.5f),
        AuroraToneU32(enabled ? 0.98f : 0.74f), label);
    return pressed;
}

// Square icon action used on profile cards. The button scales down while
// held, and a hover tooltip names the action.
static bool AuroraProfileIconButton(const char* id, const char* icon, const char* tip, bool danger = false)
{
    const float size = 28.f;
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(size, size));
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float half = size * 0.5f * (held ? 0.93f : 1.f);
    const ImVec2 center = min + ImVec2(size * 0.5f, size * 0.5f);
    const ImVec2 boxMin = center - ImVec2(half, half);
    const ImVec2 boxMax = center + ImVec2(half, half);
    draw->AddRectFilled(boxMin, boxMax, ImGui::GetColorU32(AuroraControlSurface(hovered ? 0.48f : 0.26f)), 8.f);
    if (hovered)
        draw->AddRect(boxMin, boxMax,
            danger ? ImGui::GetColorU32(ImVec4(0.43f, 0.43f, 0.43f, 0.55f)) : AuroraAccentColorU32(0.32f), 8.f, 0, 1.f);
    if (danger)
    {
        // Destructive action: muted grey-red X, drawn directly so it never
        // picks up the accent blue from the theme.
        const ImU32 tint = ImGui::GetColorU32(ImVec4(0.47f, 0.47f, 0.47f, hovered ? 0.98f : 0.84f));
        const float r = 9.f;
        draw->AddLine(center - ImVec2(r, r), center + ImVec2(r, r), tint, 1.8f);
        draw->AddLine(center + ImVec2(-r, r), center + ImVec2(r, -r), tint, 1.8f);
    }
    else
    {
        const ImU32 tint = AuroraToneU32(hovered ? 0.95f : 0.66f);
        AuroraDrawIcon(draw, icon, center - ImVec2(10.f, 10.f), center + ImVec2(10.f, 10.f), tint);
    }
    if (hovered)
        ImGui::SetTooltip("%s", tip);
    return ImGui::IsItemClicked();
}

static bool AuroraProfileInput(const char* id, char* buffer, int size, const char* hint, float width)
{
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(11.f, 7.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.34f)));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::GetColorU32(AuroraControlSurface(0.42f)));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::GetColorU32(AuroraControlSurface(0.48f)));
    ImGui::PushStyleColor(ImGuiCol_Text, AuroraTone(0.92f));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, AuroraTone(0.54f));
    ImGui::PushStyleColor(ImGuiCol_Border, AuroraTone(0.22f));
    const bool changed = ImGui::InputTextWithHint(id, hint, buffer, size);
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(3);
    return changed;
}

static std::string AuroraWideToUtf8(const wchar_t* text)
{
    if (!text || !*text)
        return std::string();
    const int length = ::WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1)
        return std::string();
    std::string result(static_cast<std::size_t>(length - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), length, nullptr, nullptr);
    return result;
}

static bool AuroraPickProfileFile(std::string& path, bool save)
{
    wchar_t buffer[MAX_PATH] = {};
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"Aurora profile (*.aurora)\0*.aurora\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrDefExt = L"aurora";
    dialog.Flags = save
        ? (OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST)
        : (OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST);
    const BOOL ok = save ? ::GetSaveFileNameW(&dialog) : ::GetOpenFileNameW(&dialog);
    if (!ok)
        return false;
    path = AuroraWideToUtf8(buffer);
    return !path.empty();
}

struct AuroraProfileEntry
{
    std::string path;
    std::string name;
};

static std::vector<AuroraProfileEntry> AuroraListProfiles()
{
    std::vector<AuroraProfileEntry> entries;
    std::error_code error;
    const std::string directory = AuroraProfileDirectory();
    if (!std::filesystem::exists(directory, error))
        return entries;
    for (const auto& item : std::filesystem::directory_iterator(directory, error))
    {
        if (error || !item.is_regular_file(error))
            continue;
        if (item.path().extension().string() != ".aurora")
            continue;
        AuroraProfileEntry entry;
        entry.path = item.path().string();
        entry.name = item.path().stem().string();
        entries.push_back(entry);
    }
    std::sort(entries.begin(), entries.end(),
        [](const AuroraProfileEntry& a, const AuroraProfileEntry& b) { return a.name < b.name; });
    return entries;
}

static void AuroraRequestProfileApply(const std::string& text)
{
    g_profilePendingText = text;
    g_profileConfirmOpen = true;
}

static void AuroraPushDialogStyle()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.f, 18.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f, 8.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.f, 7.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
    ImGui::PushStyleColor(ImGuiCol_Border, AuroraAccentColorU32(0.20f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.f, 1.f, 1.f, 0.12f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.f, 1.f, 1.f, 0.18f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.f, 1.f, 1.f, 0.24f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.32f)));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::GetColorU32(AuroraControlSurface(0.40f)));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::GetColorU32(AuroraControlSurface(0.44f)));
    ImGui::PushStyleColor(ImGuiCol_Text, AuroraTone(0.92f));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, AuroraTone(0.54f));
}

static void AuroraPopDialogStyle()
{
    ImGui::PopStyleColor(10);
    ImGui::PopStyleVar(6);
}

static void AuroraDrawProfilePopups()
{
    if (g_profileConfirmOpen || g_profileImportCodeOpen || g_profileDeleteOpen || g_profileExportOpen)
        AuroraDrawPopupBackdrop();
    if (g_profileConfirmOpen)
    {
        AuroraPushDialogStyle();
        ImGui::SetNextWindowSize(ImVec2(420.f, 0.f), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Apply imported settings##AuroraProfileConfirm", &g_profileConfirmOpen,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextWrapped("Apply the imported settings? Keybinds and hotkeys stay as they are.");
            ImGui::Dummy(ImVec2(0.f, 4.f));
            if (AuroraProfileButton("Apply", 180.f, true))
            {
                const std::string previous = AuroraProfileFileText();
                if (AuroraApplyProfileText(g_profilePendingText))
                {
                    g_profileUndoText = previous;
                    g_profileUndoUntil = ImGui::GetTime() + 30.0;
                    AuroraProfileNotify("Settings imported");
                }
                else
                {
                    AuroraProfileNotify("That profile has no readable settings");
                }
                g_profileConfirmOpen = false;
                g_profilePendingText.clear();
            }
            ImGui::SameLine();
            if (AuroraProfileButton("Cancel", 180.f))
            {
                g_profileConfirmOpen = false;
                g_profilePendingText.clear();
            }
        }
        ImGui::End();
        AuroraPopDialogStyle();
    }

    if (g_profileImportCodeOpen)
    {
        AuroraPushDialogStyle();
        ImGui::SetNextWindowSize(ImVec2(720.f, 0.f), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Import by code##AuroraProfileCode", &g_profileImportCodeOpen,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputTextMultiline("##importCode", g_profileImportCode, sizeof(g_profileImportCode),
                ImVec2(-1.f, 160.f));
            if (!ImGui::IsItemActive())
                AuroraWrapCodeBuffer(g_profileImportCode, sizeof(g_profileImportCode), 72);
            ImGui::Dummy(ImVec2(0.f, 4.f));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImMax(0.f, (ImGui::GetContentRegionAvail().x - 368.f) * 0.5f));
            if (AuroraProfileButton("Check code", 180.f, true))
            {
                std::string decoded;
                std::string error;
                if (!AuroraDecodeShareCode(g_profileImportCode, decoded, error))
                {
                    AuroraProfileNotify(error.c_str());
                }
                else
                {
                    g_profilePendingText = decoded;
                    g_profileConfirmOpen = true;
                    g_profileImportCodeOpen = false;
                    g_profileImportCode[0] = 0;
                }
            }
            ImGui::SameLine();
            if (AuroraProfileButton("Cancel", 180.f))
                g_profileImportCodeOpen = false;
        }
        ImGui::End();
        AuroraPopDialogStyle();
    }

    if (g_profileDeleteOpen)
    {
        AuroraPushDialogStyle();
        ImGui::SetNextWindowSize(ImVec2(420.f, 0.f), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Delete profile##AuroraProfileDelete", &g_profileDeleteOpen,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextWrapped("Delete \"%s\"?", g_profileDeleteName.c_str());
            ImGui::Dummy(ImVec2(0.f, 4.f));
            if (AuroraProfileButton("Delete", 180.f, false, true, true))
            {
                std::string text;
                std::error_code error;
                AuroraReadTextFile(g_profileDeletePath, text);
                std::filesystem::remove(g_profileDeletePath, error);
                if (error)
                {
                    AuroraProfileNotify("Could not delete the profile");
                }
                else
                {
                    g_profileDeleteUndo.active = true;
                    g_profileDeleteUndo.path = g_profileDeletePath;
                    g_profileDeleteUndo.name = g_profileDeleteName;
                    g_profileDeleteUndo.text = text;
                    g_profileDeleteUndo.until = ImGui::GetTime() + 8.0;
                    AuroraProfileNotify("Profile deleted");
                }
                g_profileDeleteOpen = false;
            }
            ImGui::SameLine();
            if (AuroraProfileButton("Cancel", 180.f))
                g_profileDeleteOpen = false;
        }
        ImGui::End();
        AuroraPopDialogStyle();
    }

    if (g_profileExportOpen)
    {
        AuroraPushDialogStyle();
        ImGui::SetNextWindowSize(ImVec2(720.f, 0.f), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Export profile##AuroraProfileExport", &g_profileExportOpen,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        {
            AuroraWrapCodeBuffer(g_profileExportCode, sizeof(g_profileExportCode), 72);
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputTextMultiline("##exportCode", g_profileExportCode, sizeof(g_profileExportCode),
                ImVec2(-1.f, 160.f), ImGuiInputTextFlags_ReadOnly);
            ImGui::Dummy(ImVec2(0.f, 4.f));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImMax(0.f, (ImGui::GetContentRegionAvail().x - 556.f) * 0.5f));
            if (AuroraProfileButton("Copy code", 180.f, true))
            {
                const std::string compact = AuroraCompactCode(g_profileExportCode);
                ImGui::SetClipboardText(compact.c_str());
                AuroraProfileNotify("Profile code copied");
            }
            ImGui::SameLine();
            if (AuroraProfileButton("Save file", 180.f))
            {
                std::string path;
                if (AuroraPickProfileFile(path, true))
                {
                    if (AuroraWriteTextFile(path, g_profileExportText))
                        AuroraProfileNotify("Profile file saved");
                    else
                        AuroraProfileNotify("Could not write that file");
                }
            }
            ImGui::SameLine();
            if (AuroraProfileButton("Close", 180.f))
                g_profileExportOpen = false;
        }
        ImGui::End();
        AuroraPopDialogStyle();
    }
}

static void AuroraDrawConfigsSection(ImDrawList* draw, const ImRect& content)
{
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f, 8.f));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImMax(240.f, ImGui::GetContentRegionAvail().x - 2.f);

    ImGui::PushFont(AuroraFont(aurora_semibold_font));
    ImGui::TextColored(AuroraTone(0.94f), "Profiles");
    ImGui::PopFont();
    if (ImGui::GetTime() < g_profileMessageUntil && g_profileMessage[0])
    {
        const float messageWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, g_profileMessage);
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(origin.x + width - messageWidth, origin.y + 4.f),
            AuroraToneU32(0.88f), g_profileMessage);
    }
    ImGui::Dummy(ImVec2(0.f, 2.f));

    // Top row: New profile, a 320 px name field, Save 8 px after it, then
    // Import. Narrow widths shrink the field so the row never overflows.
    const float newWidth = 126.f;
    const float saveWidth = 104.f;
    const float importWidth = 104.f;
    const float fixedRowWidth = newWidth + 8.f + saveWidth + 8.f + importWidth;
    const float inputWidth = ImMax(120.f, width - fixedRowWidth - 16.f);
    if (AuroraProfileButton("New profile", newWidth, false))
    {
        g_profileNameInput[0] = 0;
        g_profileFocusName = true;
        AuroraProfileNotify("Type a name, then press Save");
    }
    ImGui::SameLine();
    if (g_profileFocusName)
    {
        ImGui::SetKeyboardFocusHere();
        g_profileFocusName = false;
    }
    AuroraProfileInput("##profileName", g_profileNameInput, sizeof(g_profileNameInput), "Profile name", inputWidth);
    const bool canSave = g_profileNameInput[0] != 0 && !AuroraSanitizeProfileName(g_profileNameInput).empty();
    ImGui::SameLine(0.f, 8.f);
    if (AuroraProfileButton("Save", saveWidth, true, canSave))
    {
        const std::string raw = g_profileNameInput[0] ? g_profileNameInput : "";
        if (AuroraSanitizeProfileName(raw).empty())
        {
            AuroraProfileNotify("Enter a profile name");
        }
        else if (AuroraWriteProfileFile(raw, AuroraProfileFileText()))
        {
            char message[128];
            std::snprintf(message, sizeof(message), "Saved profile \\\"%s\\\"", raw.c_str());
            AuroraProfileNotify(message);
            g_profileNameInput[0] = 0;
        }
        else
        {
            AuroraProfileNotify("Could not save the profile");
        }
    }
    ImGui::SameLine();
    if (AuroraProfileButton("Import", importWidth, false))
        ImGui::OpenPopup("##AuroraImportPopup");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.f, 8.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.f, 4.f));
    if (ImGui::BeginPopup("##AuroraImportPopup"))
    {
        AuroraDrawPopupBackdrop();
        if (ImGui::Selectable("Import by code"))
            g_profileImportCodeOpen = true;
        if (ImGui::Selectable("Import from file"))
        {
            std::string path;
            if (AuroraPickProfileFile(path, false))
            {
                std::string text;
                if (AuroraReadTextFile(path, text) && !text.empty())
                    AuroraRequestProfileApply(text);
                else
                    AuroraProfileNotify("Could not read that file");
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);

    if (!g_profileUndoText.empty() && ImGui::GetTime() < g_profileUndoUntil)
    {
        ImGui::Dummy(ImVec2(0.f, 2.f));
        const int secondsLeft = ImMax(0, static_cast<int>(std::ceil(g_profileUndoUntil - ImGui::GetTime())));
        char undoText[96];
        std::snprintf(undoText, sizeof(undoText), "Settings imported. Undo is available for %d s.", secondsLeft);
        ImGui::TextColored(AuroraTone(0.66f), "%s", undoText);
        ImGui::SameLine();
        if (AuroraProfileButton("Undo", 92.f, true))
        {
            if (AuroraApplyProfileText(g_profileUndoText))
                AuroraProfileNotify("Import undone");
            g_profileUndoText.clear();
        }
    }

    ImGui::Dummy(ImVec2(0.f, 4.f));
    const std::vector<AuroraProfileEntry> profiles = AuroraListProfiles();
    if (profiles.empty())
        ImGui::TextColored(AuroraTone(0.96f), "No saved profiles.");
    for (const AuroraProfileEntry& entry : profiles)
    {
        ImGui::PushID(entry.path.c_str());
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetColorU32(AuroraSurface(0.24f)));
        ImGui::PushStyleColor(ImGuiCol_Border, AuroraTone(0.10f));
        if (ImGui::BeginChild("##profileCard", ImVec2(0.f, 60.f), true,
                ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar))
        {
            const ImVec2 cardMin = ImGui::GetWindowPos();
            const float cardWidth = ImGui::GetWindowSize().x;
            if (g_profileRenamingPath == entry.path)
            {
                AuroraProfileInput("##renameProfile", g_profileRenameInput, sizeof(g_profileRenameInput),
                    "New name", ImMax(120.f, cardWidth - 214.f));
                ImGui::SameLine();
                if (AuroraProfileButton("OK", 66.f, true))
                {
                    const std::string sanitized = AuroraSanitizeProfileName(g_profileRenameInput);
                    std::error_code error;
                    if (!sanitized.empty())
                    {
                        const std::filesystem::path target =
                            std::filesystem::path(AuroraProfileDirectory()) / (sanitized + ".aurora");
                        if (target != std::filesystem::path(entry.path))
                        {
                            if (std::filesystem::exists(target, error))
                            {
                                AuroraProfileNotify("That name is already in use");
                            }
                            else
                            {
                                std::filesystem::rename(entry.path, target, error);
                                AuroraProfileNotify(error ? "That name is already in use" : "Profile renamed");
                            }
                        }
                    }
                    else
                    {
                        AuroraProfileNotify("Enter a profile name");
                    }
                    g_profileRenamingPath.clear();
                }
                ImGui::SameLine();
                if (AuroraProfileButton("Cancel", 74.f))
                    g_profileRenamingPath.clear();
            }
            else
            {
                draw->AddText(AuroraFont(aurora_semibold_font), 18.f,
                    ImVec2(cardMin.x + 14.f, cardMin.y + 19.f), AuroraToneU32(0.92f), entry.name.c_str());
                const float iconSize = 28.f;
                const float gap = 16.f;
                const float buttonsWidth = iconSize * 4.f + gap * 3.f + 1.f + gap;
                const float iconTop = cardMin.y + (60.f - iconSize) * 0.5f;
                ImGui::SetCursorScreenPos(ImVec2(cardMin.x + cardWidth - 14.f - buttonsWidth, iconTop));
                if (AuroraProfileIconButton("##rename", "square-pen", "Rename profile"))
                {
                    g_profileRenamingPath = entry.path;
                    std::snprintf(g_profileRenameInput, sizeof(g_profileRenameInput), "%s", entry.name.c_str());
                }
                ImGui::SameLine(0.f, gap);
                if (AuroraProfileIconButton("##overwrite", "save", "Overwrite with current setup"))
                {
                    if (AuroraWriteProfileFile(entry.name, AuroraProfileFileText()))
                        AuroraProfileNotify("Profile overwritten with the current setup");
                    else
                        AuroraProfileNotify("Could not overwrite the profile");
                }
                ImGui::SameLine(0.f, gap);
                if (AuroraProfileIconButton("##export", "square-arrow-up-right-exit", "Export share code"))
                {
                    std::string text;
                    if (AuroraReadTextFile(entry.path, text))
                    {
                        g_profileExportText = text;
                        std::snprintf(g_profileExportCode, sizeof(g_profileExportCode), "%s",
                            AuroraBuildShareCode(text).c_str());
                        std::snprintf(g_profileExportName, sizeof(g_profileExportName), "%s", entry.name.c_str());
                        g_profileExportOpen = true;
                    }
                    else
                    {
                        AuroraProfileNotify("Could not read that profile");
                    }
                }
                ImGui::SameLine(0.f, gap);
                const float dividerX = cardMin.x + cardWidth - 14.f - iconSize - gap - 1.f;
                draw->AddLine(ImVec2(dividerX, cardMin.y + 16.f), ImVec2(dividerX, cardMin.y + 44.f),
                    AuroraToneU32(0.12f), 1.f);
                ImGui::SetCursorScreenPos(ImVec2(dividerX + 1.f + gap, iconTop));
                if (AuroraProfileIconButton("##delete", "x", "Delete profile", true))
                {
                    g_profileDeletePath = entry.path;
                    g_profileDeleteName = entry.name;
                    g_profileDeleteOpen = true;
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
        ImGui::PopID();
    }

    // Profile summary: what the active setup holds, sized to fill the page.
    {
        int bound = 0;
        const int totalSlots = kAuroraKeybindCount * 2;
        for (int row = 0; row < kAuroraKeybindCount; ++row)
            for (int slot = 0; slot < 2; ++slot)
                if (aurora_keybind_codes[row][slot] != 0)
                    ++bound;
        int slotsOn = 0;
        for (int slot = 0; slot < kAuroraCrosshairSlotCount; ++slot)
            if (aurora_crosshair_presets[slot].enabled)
                ++slotsOn;
        const AuroraPrefireSettings prefire = AuroraPrefireGetSettings();
        const int profileCount = static_cast<int>(profiles.size());
        const float summaryTop = ImGui::GetCursorScreenPos().y + 8.f;
        const float summaryLimit = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y - 16.f;
        const float baseSummaryH = 44.f + 3.f * 64.f + 2.f * 8.f + 16.f;
        const float summaryH = baseSummaryH; (void)summaryLimit;
        const ImRect summaryRect(ImVec2(origin.x, summaryTop), ImVec2(origin.x + width, summaryTop + summaryH));
        ImGui::Dummy(ImVec2(width, summaryH));
        draw->AddRectFilled(summaryRect.Min, summaryRect.Max, ImGui::GetColorU32(AuroraSurface(0.26f)), 12.f);
        draw->AddRect(summaryRect.Min, summaryRect.Max, AuroraToneU32(0.11f), 12.f, 0, 1.f);
        draw->AddText(AuroraFont(aurora_semibold_font), 14.f, ImVec2(summaryRect.Min.x + 16.f, summaryRect.Min.y + 13.f),
            AuroraToneU32(0.94f), "Current setup");
        char values[6][40] = {};
        const char* labels[6] = { "Keybinds bound", "Crosshair slots on", "Saved crosshairs", "Prefire", "Profiles saved", "Sound volume" };
        std::snprintf(values[0], sizeof(values[0]), "%d / %d", bound, totalSlots);
        std::snprintf(values[1], sizeof(values[1]), "%d / %d", slotsOn, kAuroraCrosshairSlotCount);
        std::snprintf(values[2], sizeof(values[2]), "%d / %d", aurora_crosshair_saved_count, kAuroraCrosshairSavedMax);
        std::snprintf(values[3], sizeof(values[3]), "%s, %d ms", AuroraPrefireEnabled() ? "On" : "Off", prefire.delayMs);
        std::snprintf(values[4], sizeof(values[4]), "%d", profileCount);
        std::snprintf(values[5], sizeof(values[5]), "%d%%", static_cast<int>(std::lround(aurora_sound_volume * 100.f)));
        const float tileGap = 10.f;
        const float tileW = (summaryRect.GetWidth() - 32.f - tileGap) * 0.5f;
        const float tileArea = ImMax(180.f, summaryH - 44.f - 16.f);
        const float tileRowGap = 8.f;
        const float tileH = ImClamp((tileArea - 2.f * tileRowGap) / 3.f, 64.f, 96.f);
        const float tileGridTop = summaryRect.Min.y + 44.f + ImMax(0.f, (tileArea - (3.f * tileH + 2.f * tileRowGap)) * 0.5f);
        for (int tile = 0; tile < 6; ++tile)
        {
            const int col = tile % 2;
            const int row = tile / 2;
            const ImRect tr(ImVec2(summaryRect.Min.x + 16.f + col * (tileW + tileGap),
                tileGridTop + row * (tileH + tileRowGap)),
                ImVec2(summaryRect.Min.x + 16.f + col * (tileW + tileGap) + tileW,
                tileGridTop + row * (tileH + tileRowGap) + tileH));
            draw->AddRectFilled(tr.Min, tr.Max, ImGui::GetColorU32(AuroraSurface(0.24f)), 8.f);
            draw->AddRect(tr.Min, tr.Max, AuroraToneU32(0.12f), 8.f, 0, 1.f);
            draw->AddText(AuroraFont(aurora_semibold_font), 14.f, ImVec2(tr.Min.x + 12.f, tr.Min.y + 12.f),
                AuroraToneU32(0.94f), labels[tile]);
            draw->AddText(AuroraFont(aurora_semibold_font), 20.f, ImVec2(tr.Min.x + 12.f, tr.Max.y - 34.f),
                AuroraToneU32(0.96f), values[tile]);
        }
    }

    AuroraDrawProfilePopups();
    ImGui::PopStyleVar();
}

void AuroraDrawSettingsPage(ImDrawList* draw, const ImRect& content)
{
    AuroraPageHeader(draw, content, "Settings");
    AuroraSuspendHotkeyTick();
    AuroraSettingsSectionTabs(draw, content);
    const ImVec2 previousFrameSize = frame_size;
    // Reserve a 16 px gutter on the right so the scrollbar sits outside the
    // card edge and never shares a line with the rows.
    const float windowCardH = 58.f + 16.f + 20.f + 70.f + 10.f + 70.f + 10.f + 44.f + 10.f + 44.f + 16.f
        + 3.f * 37.f + 3.f + 16.f + 12.f;
    ImRect card(ImVec2(content.Min.x, content.Min.y + 44.f),
        ImVec2(content.Max.x - 16.f, content.Max.y));
    if (g_settingsSection == 3)
    {
        // Round 29: the Updates card fits its rows and sits centred in the
        // free page space, so the page no longer trails off below it.
        const float updatesCardH = 292.f;
        const float updatesFree = ImMax(0.f, (content.Max.y - (content.Min.y + 44.f)) - updatesCardH);
        card.Min.y += updatesFree * 0.5f;
        card.Max.y = card.Min.y + updatesCardH;
    }
    if (g_settingsSection == 1 || g_settingsSection == 2)
    {
        // Round 30: Window and Configs cards fit their content, so no empty
        // card band shows below the last row on the full-size window.
        const float avail = content.Max.y - (content.Min.y + 44.f);
        const float fitH = g_settingsSection == 1 ? windowCardH + 20.f : 448.f;
        card.Max.y = card.Min.y + ImMin(avail, fitH);
    }
    AuroraCard(draw, card);

    const float padding = 16.f;
    const float controlWidth = card.GetWidth() - 8.f - padding * 2.f;
    frame_size = ImVec2(controlWidth, 42.f);
    // Round 20: fill the taller Window settings card by spreading its rows
    // evenly instead of leaving one quiet strip at the bottom.
    const float windowSpread = g_settingsSection == 1
        ? ImClamp((card.GetHeight() - windowCardH) / 8.f, 0.f, 34.f) : 0.f;

    // Search stays outside the scrolling child, so it remains fixed at the
    // top of the card while the settings list moves underneath it.
    if (g_settingsSection != 2 && g_settingsSection != 3)
    {
    const ImRect searchRect(ImVec2(card.Min.x + 20.f, card.Min.y + 14.f),
        ImVec2(card.Max.x - 20.f, card.Min.y + 50.f));
    ImGui::PushID("##AuroraSettingsSearch");
    ImGui::SetCursorScreenPos(searchRect.Min);
    ImGui::SetNextItemWidth(searchRect.GetWidth());
    draw->AddRectFilled(searchRect.Min, searchRect.Max, AuroraControlU32(0.34f), aurora_radius_control);
    draw->AddRect(searchRect.Min, searchRect.Max, AuroraToneU32(0.10f), aurora_radius_control, 0, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(26.f, 9.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Text, AuroraTone(0.90f));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, AuroraTone(0.54f));
    if (ImGui::InputTextWithHint("##query", "Search settings", g_settingsSearch,
            IM_ARRAYSIZE(g_settingsSearch)))
        AuroraRequestConfigSave();
    const bool searchActive = ImGui::IsItemActive();
    const bool searchHovered = ImGui::IsItemHovered();
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(2);
    const float searchIconSize = 15.f;
    const float searchIconY = searchRect.Min.y + (searchRect.GetHeight() - searchIconSize) * 0.5f;
    AuroraDrawIcon(draw, "search", ImVec2(searchRect.Min.x + 4.f, searchIconY),
        ImVec2(searchRect.Min.x + 4.f + searchIconSize, searchIconY + searchIconSize),
        AuroraToneU32(searchActive ? 0.86f : searchHovered ? 0.66f : 0.46f));
    if (g_settingsSearch[0])
    {
        const ImRect clearRect(ImVec2(searchRect.Max.x - 28.f, searchRect.Min.y + 8.f),
            ImVec2(searchRect.Max.x - 6.f, searchRect.Max.y - 8.f));
        ImGui::SetCursorScreenPos(clearRect.Min);
        ImGui::InvisibleButton("##clearSearch", clearRect.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            g_settingsSearch[0] = 0;
        const ImVec2 center = clearRect.GetCenter();
        draw->AddCircleFilled(center, 8.5f, ImGui::GetColorU32(AuroraControlSurface(hovered ? 0.55f : 0.26f)), 16);
        draw->AddLine(center - ImVec2(3.5f, 3.5f), center + ImVec2(3.5f, 3.5f),
            AuroraToneU32(hovered ? 0.88f : 0.56f), 1.2f);
        draw->AddLine(center + ImVec2(-3.5f, 3.5f), center + ImVec2(3.5f, -3.5f),
            AuroraToneU32(hovered ? 0.88f : 0.56f), 1.2f);
    }
    ImGui::PopID();
    }

    const float childTop = (g_settingsSection == 2 || g_settingsSection == 3) ? 18.f : 58.f;
    const ImRect childRect(ImVec2(card.Min.x + 4.f, card.Min.y + childTop),
        ImVec2(card.Max.x - 4.f, card.Max.y - 12.f));
    ImGui::SetCursorScreenPos(childRect.Min);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padding, padding));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6.f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(1.f, 1.f, 1.f, 0.035f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(1.f, 1.f, 1.f, 0.26f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(1.f, 1.f, 1.f, 0.44f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(1.f, 1.f, 1.f, 0.58f));
    const char* settingsChildId = g_settingsSection == 0 ? "##AuroraSettingsGeneral"
        : g_settingsSection == 1 ? "##AuroraSettingsWindow"
        : g_settingsSection == 2 ? "##AuroraSettingsConfigs" : "##AuroraSettingsUpdates";
    // The built-in child scrollbar is hidden; the custom bar is drawn outside
    // the card edge on the parent draw list below.
    g_settingsRowLimit = childRect.Max.y - 0.5f;
    g_settingsLastFullRow = 0.f;
    ImGui::BeginChild(settingsChildId,
        childRect.GetSize(), true, ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar);
    // Custom rows draw themselves, so they must use the child's clipped draw list.
    // Drawing them on the page list lets scrolled content spill over the header.
    draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(childRect.Min, childRect.Max, true);

    auto section = [&](const char* title)
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        draw->AddText(AuroraFont(aurora_semibold_font), 15.f, ImVec2(pos.x, pos.y),
            AuroraToneU32(0.96f), title);
        ImGui::Dummy(ImVec2(0.f, 16.f + windowSpread * 0.5f));
        AuroraSettingsRowDone();
    };
    auto rowGap = [&]() { ImGui::Dummy(ImVec2(0.f, 3.f)); AuroraSettingsRowDone(); };

    const bool showBackgroundSection = AuroraSettingsMatches({ "background", "starfield", "star", "particles", "god rays", "density", "speed", "brightness", "size" });
    const bool showMotionSection = AuroraSettingsMatches({ "motion", "tab", "sweep", "shine", "sheen", "reduced" });
    const bool showInterfaceSection = AuroraSettingsMatches({ "interface", "tips", "hover", "pause", "menu" });
    const bool showAppearanceSection = AuroraSettingsMatches({ "appearance", "color", "accent", "opacity" });
    const bool showSoundSection = AuroraSettingsMatches({ "sound", "volume", "audio", "beep", "preview", "cue", "macro", "feature" });
    const bool showWindowSection = AuroraSettingsMatches({ "window", "close", "minimize", "hotkey", "suspend", "disable", "taskbar", "capture", "animation" });

    if (g_settingsSection == 0)
    {
        if (showBackgroundSection)
            section("Background");
        AuroraSettingsToggleRow(draw, "##StarfieldEnabled", "Starfield particles", &aurora_starfield_enabled,
            "Draws the animated background stars. Turn it off for the plain glass background.");
        const float reveal = AuroraAnimatedValue(ImGui::GetID("##StarOptionsReveal"),
            aurora_starfield_enabled ? 1.f : 0.f, 11.f);
        if (aurora_starfield_enabled || reveal > 0.01f)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImClamp(reveal, 0.15f, 1.f));
            ImDrawList* starDraw = draw;
            float density = static_cast<float>(aurora_star_density);
            AuroraSettingsSliderRow(starDraw, "##StarDensity", "Density", &density, 0.f, 200.f, "%.0f%%",
                "How many stars are drawn. 0% is empty; 200% is dense.", 1.f);
            aurora_star_density = ImClamp(static_cast<int>(std::lround(density)), 0, 200);

            float speed = aurora_star_speed;
            AuroraSettingsSliderRow(starDraw, "##StarSpeed", "Star speed", &speed, 0.05f, 12.f, "%.2fx",
                "Animation speed of the starfield. Low is calm; high is fast.", 0.05f);
            aurora_star_speed = speed;

            float brightness = static_cast<float>(aurora_star_brightness);
            AuroraSettingsSliderRow(starDraw, "##StarBrightness", "Star brightness", &brightness, 25.f, 200.f, "%.0f%%",
                "Peak brightness of each star. Higher values stand out more against the background.", 1.f);
            aurora_star_brightness = ImClamp(static_cast<int>(std::lround(brightness)), 25, 200);

            float starSize = static_cast<float>(aurora_star_size);
            AuroraSettingsSliderRow(starDraw, "##StarSize", "Star size", &starSize, 50.f, 200.f, "%.0f%%",
                "Pixel size of the stars. Larger values read as soft dust instead of tiny points.", 1.f);
            aurora_star_size = ImClamp(static_cast<int>(std::lround(starSize)), 50, 200);
            ImGui::PopStyleVar();
        }
        AuroraSettingsToggleRow(draw, "##GodRays", "God rays", &aurora_sunrays_enabled,
            "Soft light streaks from the top of the window.");

        if (showMotionSection)
            section("Motion");
        AuroraSettingsToggleRow(draw, "##TabSweep", "Tab light sweep", &aurora_tab_shine_enabled,
            "A slow highlight that crosses the selected page tab.");
        AuroraSettingsToggleRow(draw, "##PanelSheen", "Panel hover sheen", &aurora_panel_shine_enabled,
            "A soft sheen that follows the pointer across cards.");
        AuroraSettingsToggleRow(draw, "##ReducedMotion", "Reduced motion", &aurora_reduced_motion,
            "Shortens most transitions while keeping the interface responsive.");

        if (showInterfaceSection)
            section("Interface");
        AuroraSettingsToggleRow(draw, "##HoverTips", "Show hover tips", &aurora_tips_enabled,
            "Hover a control to see a short explanation of what it changes.");
        AuroraSettingsToggleRow(draw, "##HomeHighlight", "Highlight active macros", &aurora_home_highlight,
            "Tint the Home macro tiles and pulse their status dot while the macro is running.");
        const bool pauseBefore = aurora_pause_when_menu_open;
        AuroraSettingsToggleRow(draw, "##PauseMenu", "Pause macros while menu is open", &aurora_pause_when_menu_open,
            "Turn this off to keep the crosshair and macros running while the Aurora menu is visible.");
        if (pauseBefore != aurora_pause_when_menu_open)
        {
            AuroraDragMacroSetPauseWhenMenuOpen(aurora_pause_when_menu_open);
            AuroraPrefireSetPauseWhenMenuOpen(aurora_pause_when_menu_open);
            AuroraUtilitySetPauseWhenMenuOpen(aurora_pause_when_menu_open);
        }

        if (showAppearanceSection)
            section("Appearance");
        if (AuroraSettingsMatches({ "main color" }))
        {
            AuroraColorRow(draw, "##MainColorRow", "Main color", main_color, 0);
            AuroraSettingsRowDone();
        }
        if (AuroraSettingsMatches({ "accent", "accent color" }))
        {
            const ImVec2 accentPos = ImGui::GetCursorScreenPos();
            AuroraAccentEditor(draw, accentPos.x, accentPos.y + 4.f, controlWidth);
            draw->AddLine(ImVec2(accentPos.x, accentPos.y + 62.f), ImVec2(accentPos.x + controlWidth, accentPos.y + 62.f),
                AuroraToneU32(0.12f), 1.f);
            // Leave a small gap so the row below the accent swatches starts
            // past the bottom of the visible list instead of being cut.
            ImGui::SetCursorScreenPos(ImVec2(accentPos.x, accentPos.y + 84.f));
            AuroraSettingsRowDone();
        }
        float opacity = static_cast<float>(aurora_background_opacity);
        AuroraSettingsSliderRow(draw, "##BackgroundOpacity", "Background opacity", &opacity, 0.f, 100.f, "%.0f%%",
            "Opacity of the menu surface. Lower values let more of the game show through.", 1.f);
        aurora_background_opacity = ImClamp(static_cast<int>(std::lround(opacity)), 0, 100);

        if (showSoundSection)
            section("Sound");
        AuroraSettingsToggleRow(draw, "##HoverSounds", "Hover sounds", &aurora_hover_sounds_enabled,
            "Play a quiet tick when the pointer moves onto a control.");
        if (AuroraSettingsMatches({ "hover sound", "sound" }))
        {
            const ImVec2 rowStart = ImGui::GetCursorScreenPos();
            draw->AddText(AuroraFont(small_font), aurora_font_body, rowStart + ImVec2(0.f, 11.f),
                AuroraToneU32(0.84f), "Hover sound");
            const std::vector<std::string>& sounds = AuroraSoundNames();
            const float fieldWidth = ImMin(220.f, controlWidth * 0.52f);
            const ImVec2 fieldMin(rowStart.x + controlWidth - fieldWidth, rowStart.y + 4.f);
            ImGui::SetCursorScreenPos(fieldMin);
            AuroraSoundDropdown("##HoverSound", aurora_hover_sound_index, sounds, ImVec2(fieldWidth, 32.f));
            ImGui::SetCursorScreenPos(ImVec2(rowStart.x, rowStart.y + 43.f));
            AuroraSettingsRowDone();
        }
        if (AuroraSettingsMatches({ "volume", "sound" }))
        {
            const float volumeY = ImGui::GetCursorScreenPos().y;
            float volumePct = aurora_sound_volume * 100.f;
            const float previousVolume = volumePct;
            AuroraCrosshairSliderRow(draw, "##SoundVolume", "Volume", &volumePct, 0.f, 100.f, "%.0f%%",
                childRect.Min.x + padding, volumeY, controlWidth, "Master volume for all Aurora sounds.", 1.f);
            if (volumePct != previousVolume)
            {
                aurora_sound_volume = ImClamp(volumePct / 100.f, 0.f, 1.f);
                AuroraAudioSetVolume(aurora_sound_volume);
            }
            draw->AddLine(ImVec2(childRect.Min.x + padding, volumeY + 50.f),
                ImVec2(childRect.Min.x + padding + controlWidth, volumeY + 50.f), AuroraToneU32(0.12f), 1.f);
            ImGui::SetCursorScreenPos(ImVec2(childRect.Min.x + padding, volumeY + 51.f));
            AuroraSettingsRowDone();
        }
        if (showSoundSection && AuroraSettingsMatches({ "macro", "feature", "on", "off", "beep", "preview", "sound", "cue", "tone" }))
        {
            if (g_settingsSearch[0] == 0)
                section("Macro sounds");
            static int soundFeature = 0;
            const char* featureNames[AuroraSoundFeatureCount] = { "Drag Edit", "Edit Style", "Rapid Edit", "Pickup", "Auto Build", "Wall Retake", "Prefire" };
            {
                const ImVec2 rowStart = ImGui::GetCursorScreenPos();
                const float chipGap = 4.f;
                const float chipWidth = ImMax(64.f, (controlWidth - chipGap * (AuroraSoundFeatureCount - 1)) / AuroraSoundFeatureCount);
                const float chipHeight = 30.f;
                for (int f = 0; f < AuroraSoundFeatureCount; ++f)
                {
                    const ImRect chip(ImVec2(rowStart.x + f * (chipWidth + chipGap), rowStart.y),
                        ImVec2(rowStart.x + f * (chipWidth + chipGap) + chipWidth, rowStart.y + chipHeight));
                    ImGui::PushID(9100 + f);
                    ImGui::SetCursorScreenPos(chip.Min);
                    ImGui::InvisibleButton("##featureTab", chip.GetSize());
                    const bool hovered = ImGui::IsItemHovered();
                    const float selected = AuroraAnimatedValue(ImGui::GetID("##featureSel"), soundFeature == f ? 1.f : 0.f, 16.f);
                    const float hover = AuroraAnimatedValue(ImGui::GetID("##featureHover"), hovered ? 1.f : 0.f, 18.f);
                    if (hovered)
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsItemClicked())
                    {
                        soundFeature = f;
                        AuroraAudioCue(f, true);
                    }
                    ImGui::PopID();
                    const ImVec4 fill = ImLerp(AuroraControlSurface(0.26f + hover * 0.12f), AuroraControlSurface(0.62f), selected);
                    draw->AddRectFilled(chip.Min, chip.Max, ImGui::GetColorU32(fill), 8.f);
                    draw->AddRect(chip.Min, chip.Max, AuroraAccentColorU32(0.08f + selected * 0.26f), 8.f, 0, 1.f);
                    const std::string name = featureNames[f];
                    float fontSize = 15.f;
                    while (fontSize > 10.f && AuroraTextWidth(AuroraFont(small_font), fontSize, name.c_str()) > chip.GetWidth() - 10.f)
                        fontSize -= 0.5f;
                    const float textWidth = AuroraTextWidth(AuroraFont(small_font), fontSize, name.c_str());
                    draw->AddText(AuroraFont(small_font), fontSize,
                        ImVec2(chip.GetCenter().x - textWidth * 0.5f, chip.GetCenter().y - fontSize * 0.66f),
                        AuroraToneU32(0.80f + selected * 0.16f), name.c_str());
                }
                ImGui::SetCursorScreenPos(ImVec2(rowStart.x, rowStart.y + chipHeight + 12.f));
                AuroraSettingsRowDone();
            }
            AuroraFeatureSoundSettings fs = AuroraAudioGetFeatureSound(soundFeature);
            if (AuroraSettingsMatches({ "cue", "sound", "tone", "sample", "select" }))
            {
                const std::vector<std::string>& sounds = AuroraSoundNames();
                const int count = static_cast<int>(sounds.size()) + 1;
                const ImVec2 rowStart = ImGui::GetCursorScreenPos();
                const float fieldWidth = ImMin(300.f, controlWidth * 0.56f);
                draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(rowStart.x, rowStart.y + 9.f),
                    AuroraToneU32(0.84f), "Cue sound");
                const ImRect field(ImVec2(rowStart.x + controlWidth - fieldWidth, rowStart.y + 2.f),
                    ImVec2(rowStart.x + controlWidth, rowStart.y + 34.f));
                const ImRect prevRect(field.Min, ImVec2(field.Min.x + 32.f, field.Max.y));
                const ImRect nextRect(ImVec2(field.Max.x - 32.f, field.Min.y), field.Max);
                const ImRect nameRect(ImVec2(prevRect.Max.x, field.Min.y), ImVec2(nextRect.Min.x, field.Max.y));
                const int current = ImClamp(fs.onSoundIndex, -1, static_cast<int>(sounds.size()) - 1);
                const std::string label = current >= 0 ? sounds[static_cast<size_t>(current)] : std::string("Default sample");
                ImGui::PushID("##FeatureCueSound");
                ImGui::SetCursorScreenPos(nameRect.Min);
                ImGui::InvisibleButton("##name", nameRect.GetSize());
                const bool nameHovered = ImGui::IsItemHovered();
                if (nameHovered)
                {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    AuroraSetTip("Click to preview the On cue. Use the arrows to pick another sample.");
                }
                if (ImGui::IsItemClicked())
                    AuroraAudioCue(soundFeature, true);
                draw->AddRectFilled(nameRect.Min, nameRect.Max, ImGui::GetColorU32(nameHovered ? AuroraControlSurface(0.50f) : AuroraControlSurface(0.42f)), 8.f);
                draw->AddRect(nameRect.Min, nameRect.Max, AuroraToneU32(0.10f), 8.f, 0, 1.f);
                {
                    float fontSize = 15.f;
                    while (fontSize > 10.f && AuroraTextWidth(AuroraFont(small_font), fontSize, label.c_str()) > nameRect.GetWidth() - 14.f)
                        fontSize -= 0.5f;
                    const float textWidth = AuroraTextWidth(AuroraFont(small_font), fontSize, label.c_str());
                    draw->AddText(AuroraFont(small_font), fontSize,
                        ImVec2(nameRect.GetCenter().x - textWidth * 0.5f, nameRect.GetCenter().y - fontSize * 0.66f),
                        AuroraToneU32(0.90f), label.c_str());
                }
                auto stepButton = [&](const ImRect& rect, const char* arrow, int delta)
                {
                    ImGui::SetCursorScreenPos(rect.Min);
                    ImGui::InvisibleButton("##step", rect.GetSize());
                    const bool hovered = ImGui::IsItemHovered();
                    if (hovered)
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsItemClicked())
                    {
                        int index = fs.onSoundIndex + 1;
                        index = (index + delta + count) % count;
                        fs.onSoundIndex = index - 1;
                        fs.offSoundIndex = index - 1;
                        fs.soundIndex = index - 1;
                        AuroraAudioSetFeatureSound(soundFeature, fs);
                        AuroraRequestConfigSave();
                        AuroraAudioCue(soundFeature, true);
                    }
                    draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(hovered ? AuroraControlSurface(0.50f) : AuroraControlSurface(0.38f)), 8.f);
                    draw->AddRect(rect.Min, rect.Max, AuroraToneU32(0.10f), 8.f, 0, 1.f);
                    const float arrowWidth = AuroraTextWidth(AuroraFont(small_font), 17.f, arrow);
                    draw->AddText(AuroraFont(small_font), 17.f,
                        ImVec2(rect.GetCenter().x - arrowWidth * 0.5f, rect.GetCenter().y - 11.f),
                        AuroraToneU32(hovered ? 0.94f : 0.72f), arrow);
                };
                stepButton(prevRect, "<", -1);
                stepButton(nextRect, ">", 1);
                ImGui::PopID();
                ImGui::SetCursorScreenPos(ImVec2(rowStart.x, rowStart.y + 46.f));
                AuroraSettingsRowDone();
            }
            bool onEnabled = fs.onEnabled;
            bool offEnabled = fs.offEnabled;
            bool useBeep = fs.useBeep;
            AuroraSettingsToggleRow(draw, "##FSOnSound", "On sound", &onEnabled, "Play a cue when this macro switches on.");
            AuroraSettingsToggleRow(draw, "##FSOffSound", "Off sound", &offEnabled, "Play a cue when this macro switches off.");
            AuroraSettingsToggleRow(draw, "##FSBeep", "Classic beep", &useBeep, "Use a high beep for On and a low beep for Off.");
            if (onEnabled != fs.onEnabled || offEnabled != fs.offEnabled || useBeep != fs.useBeep)
            {
                fs.onEnabled = onEnabled;
                fs.offEnabled = offEnabled;
                fs.useBeep = useBeep;
                AuroraAudioSetFeatureSound(soundFeature, fs);
                AuroraRequestConfigSave();
            }
            if (AuroraSettingsMatches({ "preview", "test", "sound", "cue" }))
            {
                const ImVec2 rowStart = ImGui::GetCursorScreenPos();
                const char* labels[2] = { "Preview on", "Preview off" };
                for (int b = 0; b < 2; ++b)
                {
                    const ImRect rect(ImVec2(rowStart.x + b * 130.f, rowStart.y), ImVec2(rowStart.x + b * 130.f + 122.f, rowStart.y + 30.f));
                    ImGui::PushID(9200 + b);
                    ImGui::SetCursorScreenPos(rect.Min);
                    ImGui::InvisibleButton("##preview", rect.GetSize());
                    const bool hovered = ImGui::IsItemHovered();
                    const float hover = AuroraAnimatedValue(ImGui::GetID("##previewHover"), hovered ? 1.f : 0.f, 18.f);
                    if (hovered)
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsItemClicked())
                        AuroraAudioCue(soundFeature, b == 0);
                    ImGui::PopID();
                    draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(AuroraControlSurface(0.40f + hover * 0.14f)), 8.f);
                    draw->AddRect(rect.Min, rect.Max, AuroraToneU32(0.10f + hover * 0.08f), 8.f, 0, 1.f);
                    const float labelWidth = AuroraTextWidth(AuroraFont(small_font), 15.f, labels[b]);
                    draw->AddText(AuroraFont(small_font), 15.f,
                        ImVec2(rect.GetCenter().x - labelWidth * 0.5f, rect.GetCenter().y - 10.f),
                        AuroraToneU32(0.90f), labels[b]);
                }
                ImGui::SetCursorScreenPos(ImVec2(rowStart.x, rowStart.y + 42.f));
                AuroraSettingsRowDone();
            }
        }
        rowGap();
        if (!showBackgroundSection && !showMotionSection && !showInterfaceSection
            && !showAppearanceSection && !showSoundSection)
        {
            const char* empty = "No settings match your search.";
            const float emptyWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, empty);
            draw->AddText(AuroraFont(small_font), aurora_font_body,
                ImVec2(childRect.GetCenter().x - emptyWidth * 0.5f, childRect.Min.y + 54.f),
                AuroraToneU32(0.72f), empty);
        }
    }
    else if (g_settingsSection == 2)
    {
        AuroraDrawConfigsSection(draw, childRect);
    }
    else if (g_settingsSection == 3)
    {
        // Round 24: Updates section. Shows the current version, the newest
        // release seen, the silent updater status and one manual check button.
        section("Updates");
        const ImVec2 start = ImGui::GetCursorScreenPos();
        auto infoRow = [&](float y, const char* label, const std::string& value)
        {
            draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(start.x, y + 2.f),
                AuroraToneU32(0.96f), label);
            float fontSize = aurora_font_body;
            const float maxWidth = ImMax(60.f, controlWidth - 170.f);
            while (fontSize > aurora_font_caption
                && AuroraTextWidth(AuroraFont(aurora_semibold_font), fontSize, value.c_str()) > maxWidth)
                fontSize -= 0.5f;
            const float valueWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), fontSize, value.c_str());
            draw->AddText(AuroraFont(aurora_semibold_font), fontSize,
                ImVec2(start.x + controlWidth - valueWidth, y), AuroraToneU32(0.96f), value.c_str());
            draw->AddLine(ImVec2(start.x, y + 36.f), ImVec2(start.x + controlWidth, y + 36.f),
                AuroraToneU32(0.12f), 1.f);
        };
        const AuroraUpdateState updateState = AuroraUpdaterGetState();
        const std::string latest = AuroraUpdaterLatestLabel();
        infoRow(start.y, "Current version", AuroraVersionString());
        infoRow(start.y + 44.f, "Latest version", latest.empty() ? "--" : latest);
        infoRow(start.y + 88.f, "Status", AuroraUpdaterStatusText());

        const float buttonY = start.y + 88.f + 56.f;
        const bool busy = updateState == AuroraUpdateChecking || updateState == AuroraUpdateDownloading
            || updateState == AuroraUpdateInstalling;
        const char* buttonLabel = updateState == AuroraUpdateChecking ? "Checking..."
            : updateState == AuroraUpdateDownloading ? "Downloading..."
            : updateState == AuroraUpdateInstalling ? "Installing..."
            : updateState == AuroraUpdateAvailable ? "Update now" : "Check for updates";
        const float updateButtonW = controlWidth;
        const ImRect button(ImVec2(start.x, buttonY), ImVec2(start.x + updateButtonW, buttonY + 44.f));
        ImGui::PushID("##AuroraUpdateCheck");
        ImGui::SetCursorScreenPos(button.Min);
        ImGui::InvisibleButton("##updateCheck", button.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        if (hovered && !busy)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float hover = AuroraHoverBlend("##updateCheckHover", hovered && !busy);
        if (ImGui::IsItemClicked() && !busy)
            AuroraUpdaterCheckNow();
        ImGui::PopID();
        const ImVec4 buttonFill = busy ? AuroraControlSurface(0.26f)
            : ImLerp(AuroraControlSurface(0.46f), AuroraControlSurface(0.62f),
                ImClamp(hover + (held ? 0.2f : 0.f), 0.f, 1.f));
        draw->AddRectFilled(button.Min, button.Max, ImGui::GetColorU32(buttonFill), aurora_radius_control);
        draw->AddRect(button.Min, button.Max, AuroraToneU32(busy ? 0.08f : 0.16f + hover * 0.10f),
            aurora_radius_control, 0, 1.f);
        const float labelW = AuroraTextWidth(AuroraFont(small_font), 15.f, buttonLabel);
        draw->AddText(AuroraFont(small_font), 15.f,
            ImVec2(button.GetCenter().x - labelW * 0.5f, button.GetCenter().y - 10.f),
            AuroraToneU32(busy ? 0.62f : 0.94f), buttonLabel);
        ImGui::SetCursorScreenPos(ImVec2(start.x, buttonY + 44.f));
    }
    else if (!showWindowSection)
    {
        const char* empty = "No settings match your search.";
        const float emptyWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, empty);
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(childRect.GetCenter().x - emptyWidth * 0.5f, childRect.Min.y + 54.f),
            AuroraToneU32(0.72f), empty);
    }
    else
    {
        if (showWindowSection)
            section("Window");
        const float rowWidth = controlWidth;
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const ImRect closeRow(start, start + ImVec2(rowWidth, 70.f));
        const ImRect minimizeRow(ImVec2(start.x, closeRow.Max.y + 10.f + windowSpread),
            ImVec2(closeRow.Max.x, closeRow.Max.y + 80.f + windowSpread));
        const ImRect hotkeyRow(ImVec2(start.x, minimizeRow.Max.y + 10.f + windowSpread),
            ImVec2(closeRow.Max.x, minimizeRow.Max.y + 54.f + windowSpread));
        static const char* closeOptions[4] = { "Exit app", "Minimize", "Hide to tray", "Hide all" };
        static const char* minimizeOptions[2] = { "Taskbar", "Tray" };
        AuroraSettingsChoiceRow("##CloseBehavior", "Close button", &aurora_close_action, closeOptions, 4, closeRow, 168.f);
        AuroraSettingsChoiceRow("##MinimizeBehavior", "Minimize button", &aurora_minimize_action, minimizeOptions, 2, minimizeRow, 168.f);
        AuroraHotkeyRow(draw, hotkeyRow, 168.f);
        const ImRect suspendRow(ImVec2(start.x, hotkeyRow.Max.y + 10.f + windowSpread),
            ImVec2(closeRow.Max.x, hotkeyRow.Max.y + 54.f + windowSpread));
        AuroraSuspendHotkeyRow(draw, suspendRow, 168.f);

        ImGui::SetCursorScreenPos(ImVec2(start.x, suspendRow.Max.y + 16.f + windowSpread));
        AuroraSettingsToggleRow(draw, "##HideTaskbar", "Hide from taskbar", &aurora_hide_from_taskbar,
            "Removes the Aurora button from the taskbar. The tray icon and hotkey still work.");
        ImGui::Dummy(ImVec2(0.f, windowSpread));
        AuroraSettingsToggleRow(draw, "##HideCapture", "Hide from screen capture", &aurora_hide_from_capture,
            "Excludes the menu from desktop capture while still leaving the overlays visible.");
        ImGui::Dummy(ImVec2(0.f, windowSpread));
        AuroraSettingsToggleRow(draw, "##WindowAnimation", "Open and close animation", &aurora_window_anim_enabled,
            "Fades and scales the window in and out. Turn off to show and hide it instantly.");
        ImGui::Dummy(ImVec2(0.f, 3.f + windowSpread));
    }

    // Round 30: only General (section 0) really scrolls, so only it needs
    // trailing space. Configs and Updates end exactly at their content.
    if (g_settingsSection == 0)
        ImGui::Dummy(ImVec2(0.f, 26.f));
    const float scrollMax = ImGui::GetScrollMaxY();
    const float scrollY = ImGui::GetScrollY();
    const float scrollViewHeight = ImGui::GetWindowHeight();
    if (g_settingsSection == 0 && g_settingsLastFullRow > 0.f)
    {
        // Round 29: end the list on the last full row. Hide any part of the
        // next row with the solid card surface instead of a soft fade, and
        // catch clicks in that blank strip so no hidden row reacts.
        if (g_settingsLastFullRow < childRect.Max.y - 0.5f)
        {
            const ImRect maskRect(ImVec2(card.Min.x + 4.f, g_settingsLastFullRow),
                ImVec2(card.Max.x - 10.f, childRect.Max.y));
            // Round 30: the round 29 mask used one 0.80 surface pass, which
            // left the next row 20% visible. Three passes give the card fill
            // at 0.992 opacity, so nothing ghosts through at any size.
            const ImU32 solid = ImGui::GetColorU32(AuroraSurface(0.80f));
            for (int pass = 0; pass < 3; ++pass)
                draw->AddRectFilled(maskRect.Min, maskRect.Max, solid);
            ImGui::SetCursorScreenPos(maskRect.Min);
            ImGui::InvisibleButton("##SettingsEndMask", maskRect.GetSize());
        }
    }
    else if (g_settingsSection != 1 && scrollMax > 1.f)
    {
        const ImVec4 fadeBottom = AuroraSurface(0.80f);
        const ImU32 transparent = ImGui::GetColorU32(ImVec4(fadeBottom.x, fadeBottom.y, fadeBottom.z, 0.f));
        const ImU32 opaque = ImGui::GetColorU32(fadeBottom);
        draw->AddRectFilledMultiColor(
            ImVec2(card.Min.x + 4.f, childRect.Max.y - 22.f),
            ImVec2(card.Max.x - 12.f, childRect.Max.y - 6.f), transparent, transparent, opaque, opaque);
        draw->AddRectFilled(ImVec2(card.Min.x + 4.f, childRect.Max.y - 6.f),
            ImVec2(card.Max.x - 12.f, card.Max.y - 4.f), opaque);
    }
    draw->PopClipRect();
    ImGui::EndChild();
    if (scrollMax > 1.f)
    {
        const float trackTop = childRect.Min.y + 12.f;
        const float trackBottom = card.Max.y - 18.f;
        const float trackHeight = ImMax(24.f, trackBottom - trackTop);
        const float viewHeight = ImMax(40.f, scrollViewHeight);
        const float thumbHeight = ImClamp(trackHeight * (viewHeight / (viewHeight + scrollMax)), 34.f, trackHeight);
        const float thumbTop = trackTop + (trackHeight - thumbHeight) * ImClamp(scrollY / scrollMax, 0.f, 1.f);
        const float barX = card.Max.x + 6.f;
        ImDrawList* parentDraw = ImGui::GetWindowDrawList();
        parentDraw->AddRectFilled(ImVec2(barX, trackTop), ImVec2(barX + 3.f, trackBottom),
            AuroraToneU32(0.09f), 2.f);
        parentDraw->AddRectFilled(ImVec2(barX - 1.f, thumbTop), ImVec2(barX + 4.f, thumbTop + thumbHeight),
            AuroraToneU32(0.44f), 3.f);
    }
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(4);
    frame_size = previousFrameSize;
}

namespace
{
    enum AuroraBindCode : int
    {
        AuroraBindNone = 0,
        AuroraBindMouseLeft = 1001,
        AuroraBindMouseRight,
        AuroraBindMouseMiddle,
        AuroraBindMouse4,
        AuroraBindMouse5,
        AuroraBindWheelUp,
        AuroraBindWheelDown
    };

    struct AuroraKeybindRow
    {
        const char* label;
        int group;
    };

    const AuroraKeybindRow kAuroraKeybindRows[kAuroraKeybindCount] = {
        { "Wall", 0 },
        { "Stair", 0 },
        { "Cone", 0 },
        { "Floor", 0 },
        { "Place Building", 0 },
        { "Select Building Edit", 1 },
        { "Building Edit", 1 },
        { "Reset Building Edit", 1 },
        { "Jump", 2 },
        { "Sprint", 2 },
        { "Crouch", 2 },
        { "Reload", 2 },
        { "Interact", 2 },
        { "Pickaxe", 3 },
        { "Weapon Slot 1", 3 },
        { "Weapon Slot 2", 3 },
        { "Weapon Slot 3", 3 },
        { "Weapon Slot 4", 3 },
        { "Weapon Slot 5", 3 }
    };

    const char* kAuroraKeybindGroups[] = { "Building", "Editing", "Movement", "Weapons" };
    int g_bindCaptureRow = -1;
    int g_bindCaptureSlot = -1;
    int g_bindCaptureFrame = 0;
    int g_bindIgnoreClickFrame = -1;
    int g_bindEscapeRow = -1;
    int g_bindEscapeSlot = -1;
    double g_bindEscapeUntil = 0.0;

    bool AuroraKeybindUnbindPending()
    {
        return g_bindEscapeRow >= 0 && ImGui::GetTime() <= g_bindEscapeUntil;
    }
    ImRect g_bindCaptureRect(ImVec2(0.f, 0.f), ImVec2(0.f, 0.f));

    void AuroraCancelBindCapture()
    {
        g_bindCaptureRow = -1;
        g_bindCaptureSlot = -1;
        g_bindCaptureRect = ImRect(ImVec2(0.f, 0.f), ImVec2(0.f, 0.f));
    }

    void AuroraStartBindCapture(int row, int slot)
    {
        g_bindEscapeRow = -1;
        g_bindEscapeSlot = -1;
        g_bindCaptureRow = row;
        g_bindCaptureSlot = slot;
        g_bindCaptureFrame = ImGui::GetFrameCount();
        g_bindCaptureRect = ImRect(ImVec2(0.f, 0.f), ImVec2(0.f, 0.f));
    }

    void AuroraStoreBind(int code)
    {
        const int virtualKey = AuroraVirtualKeyFromImGuiKey(code);
        if (virtualKey > 0)
            AuroraClearHotkeyConflicts(virtualKey, AuroraHotkeyKindNone, -1);
        if (g_bindCaptureRow >= 0 && g_bindCaptureRow < kAuroraKeybindCount
            && g_bindCaptureSlot >= 0 && g_bindCaptureSlot < 2)
            aurora_keybind_codes[g_bindCaptureRow][g_bindCaptureSlot] = code;
        g_bindIgnoreClickFrame = ImGui::GetFrameCount();
        AuroraCancelBindCapture();
    }

    int AuroraBindEscapeStep(bool, double, int, int, int&, int&, double&);
    void AuroraKeybindCaptureTick()
    {
        // A second Escape within the window clears the slot that was being
        // recorded. Clicking elsewhere or letting the window expire keeps it.
        if (g_bindEscapeRow >= 0)
        {
            const int hadRow = g_bindEscapeRow;
            const int hadSlot = g_bindEscapeSlot;
            const int escStep = AuroraBindEscapeStep(ImGui::IsKeyPressed(ImGuiKey_Escape, false),
                ImGui::GetTime(), -1, -1, g_bindEscapeRow, g_bindEscapeSlot, g_bindEscapeUntil);
            if (escStep == 2)
            {
                if (hadRow < kAuroraKeybindCount && hadSlot >= 0 && hadSlot < 2)
                {
                    aurora_keybind_codes[hadRow][hadSlot] = AuroraBindNone;
                    AuroraRequestConfigSave();
                    AuroraShowToast("Binding unbound");
                }
                return;
            }
            if (g_bindEscapeRow >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                g_bindEscapeRow = -1;
        }

        if (g_bindCaptureRow < 0)
            return;
        if (g_bindCaptureFrame == ImGui::GetFrameCount())
            return;

        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            g_bindEscapeRow = g_bindCaptureRow;
            g_bindEscapeSlot = g_bindCaptureSlot;
            g_bindEscapeUntil = ImGui::GetTime() + 0.5;
            AuroraShowToast("Press Esc again to unbind", 1.2);
            AuroraCancelBindCapture();
            return;
        }

        ImGuiIO& io = ImGui::GetIO();
        const bool inside = g_bindCaptureRect.GetWidth() > 0.f && g_bindCaptureRect.Contains(io.MousePos);

        if (inside && io.MouseWheel != 0.f)
        {
            AuroraStoreBind(io.MouseWheel > 0.f ? AuroraBindWheelUp : AuroraBindWheelDown);
            return;
        }

        for (int button = 0; button < 5; ++button)
        {
            if (!ImGui::IsMouseClicked(button))
                continue;
            if (inside)
                AuroraStoreBind(AuroraBindMouseLeft + button);
            else
                AuroraCancelBindCapture();
            return;
        }

        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
        {
            if (key == ImGuiKey_Escape)
                continue;
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
            {
                AuroraStoreBind(key);
                return;
            }
        }
    }

    std::string AuroraBindText(int code)
    {
        switch (code)
        {
        case AuroraBindMouseLeft: return "LMB";
        case AuroraBindMouseRight: return "RMB";
        case AuroraBindMouseMiddle: return "MMB";
        case AuroraBindMouse4: return "M4";
        case AuroraBindMouse5: return "M5";
        case AuroraBindWheelUp: return "Wheel Up";
        case AuroraBindWheelDown: return "Wheel Down";
        default: break;
        }
        if (code >= ImGuiKey_0 && code <= ImGuiKey_9)
            return std::string("Key ") + static_cast<char>('0' + (code - ImGuiKey_0));
        if (code >= ImGuiKey_NamedKey_BEGIN && code < ImGuiKey_GamepadStart)
        {
            const char* name = ImGui::GetKeyName(static_cast<ImGuiKey>(code));
            return name ? name : "";
        }
        return "";
    }

    std::string AuroraBindSlotMenuLabelInternal(int row, int slot, int option)
    {
        if (row < 0 || row >= kAuroraKeybindCount)
            return "Unbound";
        if (option < 0)
            return "Unbound";
        const int code = aurora_keybind_codes[row][slot == 1 ? 1 : 0];
        const std::string key = code == 0 ? "Unbound" : AuroraBindText(code);
        return std::string(option == 0 ? "Bind 1  " : "Bind 2  ") + key;
    }

    // Shared by the real keybind capture tick and the self-test so both use
    // exactly the same two-Esc rule.
    // Returns: 0 nothing, 1 capture cancelled (prompt armed), 2 second Esc
    // confirms unbind, 3 pending window expired.
    int AuroraBindEscapeStep(bool escapePressed, double now, int captureRow, int captureSlot,
        int& pendingRow, int& pendingSlot, double& pendingUntil)
    {
        if (pendingRow >= 0 && now > pendingUntil)
        {
            pendingRow = -1;
            pendingSlot = -1;
            return 3;
        }
        if (pendingRow >= 0 && escapePressed)
        {
            const int row = pendingRow;
            const int slot = pendingSlot;
            pendingRow = -1;
            pendingSlot = -1;
            return row >= 0 && slot >= 0 ? 2 : 0;
        }
        if (captureRow >= 0 && escapePressed)
        {
            pendingRow = captureRow;
            pendingSlot = captureSlot;
            pendingUntil = now + 0.5;
            return 1;
        }
        return 0;
    }

    bool AuroraBindEscapeSelfTestInternal()
    {
        int pendingRow = -1, pendingSlot = -1;
        double until = 0.0;
        const int first = AuroraBindEscapeStep(true, 10.0, 2, 1, pendingRow, pendingSlot, until);
        const bool armed = first == 1 && pendingRow == 2 && pendingSlot == 1 && until > 10.49 && until <= 10.51;
        const int second = AuroraBindEscapeStep(true, 10.2, -1, -1, pendingRow, pendingSlot, until);
        const bool unbound = second == 2 && pendingRow == -1;
        // Late second Esc must not unbind: window expired first.
        const int firstAgain = AuroraBindEscapeStep(true, 20.0, 2, 1, pendingRow, pendingSlot, until);
        const int late = AuroraBindEscapeStep(true, 20.6, -1, -1, pendingRow, pendingSlot, until);
        const bool expired = firstAgain == 1 && late == 3 && pendingRow == -1;
        return armed && unbound && expired;
    }

    struct AuroraKeyUse
    {
        int row = -1;
        int slot = -1;
        int virtualKey = 0;
        std::string label;
    };

    // Convert a Keybinds slot into the same virtual-key space the macro engines
    // use, so a slot can be compared with a custom trigger recorded on a
    // feature page.
    int AuroraBindVirtualKey(int code)
    {
        switch (code)
        {
        case AuroraBindMouseLeft: return VK_LBUTTON;
        case AuroraBindMouseRight: return VK_RBUTTON;
        case AuroraBindMouseMiddle: return VK_MBUTTON;
        case AuroraBindMouse4: return VK_XBUTTON1;
        case AuroraBindMouse5: return VK_XBUTTON2;
        case AuroraBindWheelUp: return kAuroraUtilityWheelUp;
        case AuroraBindWheelDown: return kAuroraUtilityWheelDown;
        default: break;
        }
        return AuroraVirtualKeyFromImGuiKey(code);
    }

    int AuroraEffectiveBindSlot(int row, int slot, bool fallbackOther)
    {
        slot = slot == 1 ? 1 : 0;
        if (fallbackOther && aurora_keybind_codes[row][slot] == 0)
            slot ^= 1;
        return slot;
    }

    int AuroraPickupBindSlot()
    {
        const int first = aurora_keybind_codes[12][0];
        const bool wheel = first == AuroraBindWheelUp || first == AuroraBindWheelDown;
        if ((first == 0 || wheel) && aurora_keybind_codes[12][1] != 0)
            return 1;
        return 0;
    }

    void AuroraAddBindUse(std::vector<AuroraKeyUse>& uses, int row, int slot, const char* label)
    {
        const int virtualKey = AuroraBindVirtualKey(aurora_keybind_codes[row][slot]);
        if (virtualKey <= 0)
            return;
        for (const AuroraKeyUse& use : uses)
        {
            if (use.row == row && use.slot == slot && use.virtualKey == virtualKey
                && use.label == label)
                return;
        }
        uses.push_back({ row, slot, virtualKey, label });
    }

    void AuroraAddVirtualUse(std::vector<AuroraKeyUse>& uses, int id, int virtualKey,
        const char* label)
    {
        if (virtualKey <= 0)
            return;
        for (const AuroraKeyUse& use : uses)
        {
            if (use.row == id && use.virtualKey == virtualKey && use.label == label)
                return;
        }
        uses.push_back({ id, -1, virtualKey, label });
    }

    // Only keys that an enabled feature will actually read count as "in use".
    // A duplicate between two unused Keybinds rows is not a macro conflict, and
    // it used to light up the whole page as if it were one.
    std::vector<AuroraKeyUse> AuroraCollectActiveKeyUses()
    {
        std::vector<AuroraKeyUse> uses;

        if (AuroraDragMacroEnabled())
        {
            AuroraAddBindUse(uses, 6, AuroraEffectiveBindSlot(6, AuroraDragMacroTriggerSlot(), true),
                "Drag Edit (trigger)");
            AuroraAddBindUse(uses, 5, AuroraEffectiveBindSlot(5, AuroraDragMacroConfirmSlot(), true),
                "Drag Edit (select hold)");
            const int mode = AuroraDragMacroMode();
            if (mode == 2)
                AuroraAddBindUse(uses, 13, AuroraEffectiveBindSlot(13, 0, true), "Drag Edit (Pickaxe prefix)");
            else if (mode == 3)
                AuroraAddBindUse(uses, 15, AuroraEffectiveBindSlot(15, 0, true), "Drag Edit (Shotgun prefix)");
        }

        if (AuroraUtilityRapidEnabled())
        {
            AuroraAddBindUse(uses, 6, AuroraUtilityRapidEditSlot(), "Rapid Edit (trigger)");
            AuroraAddBindUse(uses, 5, AuroraUtilityRapidSelectSlot(), "Rapid Edit (select)");
        }

        if (AuroraUtilityRapidResetEnabled())
        {
            AuroraAddBindUse(uses, 7, 0, "Rapid Reset (trigger)");
            AuroraAddBindUse(uses, 6, AuroraUtilityRapidResetEditSlot(), "Rapid Reset (edit)");
            AuroraAddBindUse(uses, 5, AuroraUtilityRapidResetSelectSlot(), "Rapid Reset (select)");
        }

        if (AuroraUtilityPickupEnabled())
        {
            AuroraAddBindUse(uses, 12, AuroraPickupBindSlot(), "Pickup (Interact)");
            AuroraAddVirtualUse(uses, -1, AuroraUtilityPickupTrigger(), "Pickup (trigger)");
        }

        if (AuroraUtilityAutoBuildEnabled())
        {
            if (AuroraUtilityAutoBuildSlot() >= 0)
                AuroraAddBindUse(uses, 4, AuroraUtilityAutoBuildSlot(), "Auto Build (Place Building)");
            AuroraAddVirtualUse(uses, -2, AuroraUtilityAutoBuildTrigger(), "Auto Build (trigger)");
        }

        if (AuroraPrefireEnabled())
        {
            const AuroraPrefireSettings settings = AuroraPrefireGetSettings();
            AuroraAddVirtualUse(uses, -3, settings.clickKey, "Prefire (Shoot)");
            if (settings.comboKey != settings.clickKey)
                AuroraAddVirtualUse(uses, -4, settings.comboKey, "Prefire (Shoot + Wall)");
            AuroraAddBindUse(uses, 4, AuroraEffectiveBindSlot(4, 1, true), "Prefire (build hold)");
            AuroraAddBindUse(uses, 0, AuroraEffectiveBindSlot(0, 0, true), "Prefire (Wall)");
            const std::string pumpLabel = std::string("Prefire (") + AuroraWeaponTypeName(aurora_weapon_types[1]) + ")";
            AuroraAddBindUse(uses, 15, AuroraEffectiveBindSlot(15, 0, true), pumpLabel.c_str());
        }

        if (AuroraUtilityWallRetakeEnabled())
        {
            AuroraAddBindUse(uses, 4, AuroraUtilityWallRetakeBuildSlot(), "Wall Retake (Place Building)");
            AuroraAddBindUse(uses, 0, AuroraUtilityWallRetakeWallSlot(), "Wall Retake (Wall)");
        }

        return uses;
    }

    std::vector<std::string> AuroraKeyUseLabels(const std::vector<AuroraKeyUse>& uses, int virtualKey)
    {
        std::vector<std::string> labels;
        if (virtualKey <= 0)
            return labels;
        for (const AuroraKeyUse& use : uses)
        {
            if (use.virtualKey != virtualKey)
                continue;
            if (std::find(labels.begin(), labels.end(), use.label) == labels.end())
                labels.push_back(use.label);
        }
        return labels;
    }

    bool AuroraKeyHasConflict(const std::vector<AuroraKeyUse>& uses, int virtualKey)
    {
        return AuroraKeyUseLabels(uses, virtualKey).size() > 1;
    }

    std::string AuroraKeyConflictTip(const std::vector<AuroraKeyUse>& uses, int virtualKey)
    {
        const std::vector<std::string> labels = AuroraKeyUseLabels(uses, virtualKey);
        if (labels.size() < 2)
            return {};
        std::string text = "Key conflict - used by ";
        for (size_t i = 0; i < labels.size(); ++i)
        {
            if (i)
                text += i + 1 == labels.size() ? " and " : ", ";
            text += labels[i];
        }
        text += ".";
        return text;
    }

    // Shared warning used by every trigger widget and bind selector.
    bool AuroraBindCodeConflict(int code)
    {
        if (code <= 0)
            return false;
        const int virtualKey = AuroraBindVirtualKey(code);
        if (virtualKey <= 0)
            return false;
        const std::vector<AuroraKeyUse> uses = AuroraCollectActiveKeyUses();
        return AuroraKeyHasConflict(uses, virtualKey);
    }
}

// ---------------------------------------------------------------------------
// Hotkeys view: a 75% keyboard map of the macro activation hotkeys. Unused
// keys stay grey, a key used by one macro turns green, and a key shared by two
// or more macros turns red. Hovering a used key names the macros; clicking a
// key opens a searchable list of every macro to bind it to that key.
// ---------------------------------------------------------------------------

static std::string AuroraDragKeyLabel(int virtualKey);
static std::string AuroraCrosshairFitText(ImFont* font, float size, const std::string& text, float maxWidth);

namespace
{
constexpr int kHotkeyKindWallActivation = 100;

struct AuroraHotkeySlotDef
{
    const char* label;
    int kind;
    int index;
};

const AuroraHotkeySlotDef kAuroraHotkeySlots[] = {
    { "Drag Edit: Toggle", AuroraHotkeyKindDrag, 0 },
    { "Drag Edit: Normal mode", AuroraHotkeyKindDrag, 1 },
    { "Drag Edit: Pickaxe mode", AuroraHotkeyKindDrag, 2 },
    { "Drag Edit: Shotgun mode", AuroraHotkeyKindDrag, 3 },
    { "Drag Edit: Edit Style", AuroraHotkeyKindDrag, 4 },
    { "Drag Edit: Sprint mode", AuroraHotkeyKindDrag, 5 },
    { "Drag Edit: Cycle count", AuroraHotkeyKindDrag, 6 },
    { "Rapid Edit: Toggle", AuroraHotkeyKindUtility, AuroraUtilityHotkeyRapidEdit },
    { "Rapid Reset: Toggle", AuroraHotkeyKindUtility, AuroraUtilityHotkeyRapidReset },
    { "Pickup: Trigger", AuroraHotkeyKindUtility, AuroraUtilityHotkeyPickup },
    { "Auto Build: Trigger", AuroraHotkeyKindUtility, AuroraUtilityHotkeyAutoBuild },
    { "Wall Retake: Activation", kHotkeyKindWallActivation, 0 },
    { "Wall Analyzer: Scan", AuroraHotkeyKindWall, 0 },
    { "Prefire: Toggle", AuroraHotkeyKindPrefire, 0 },
    { "Prefire: Scan box", AuroraHotkeyKindPrefireBox, 0 },
    { "Prefire: Status overlay", AuroraHotkeyKindPrefireOverlay, 0 },
    { "Crosshair: Overlay", AuroraHotkeyKindCrosshair, 0 },
    { "Menu: Open / close", AuroraHotkeyKindMenu, 0 },
    { "Suspend hotkeys", AuroraHotkeyKindSuspend, 0 },
};
constexpr int kAuroraHotkeySlotCount = IM_ARRAYSIZE(kAuroraHotkeySlots);

int AuroraHotkeySlotGet(const AuroraHotkeySlotDef& slot)
{
    if (slot.kind == AuroraHotkeyKindDrag)
        return AuroraDragMacroHotkey(slot.index);
    if (slot.kind == AuroraHotkeyKindUtility)
        return AuroraUtilityHotkey(slot.index);
    if (slot.kind == kHotkeyKindWallActivation)
        return AuroraUtilityWallRetakeActivation();
    return AuroraGlobalHotkeyGet(slot.kind);
}

void AuroraHotkeySlotAssign(const AuroraHotkeySlotDef& slot, int vk)
{
    if (slot.kind == AuroraHotkeyKindDrag)
        AuroraDragMacroSetHotkey(slot.index, vk);
    else if (slot.kind == AuroraHotkeyKindUtility)
        AuroraUtilitySetHotkey(slot.index, vk);
    else if (slot.kind == kHotkeyKindWallActivation)
        AuroraUtilitySetWallRetakeActivation(vk);
    else
        AuroraGlobalHotkeyAssign(slot.kind, vk);
    AuroraRequestConfigSave();
}

struct AuroraKeyDef
{
    int vk;
    const char* label;
    float width;
};

const AuroraKeyDef kKbRow1[] = {
    { VK_ESCAPE, "Esc", 1.f }, { VK_F1, "F1", 1.f }, { VK_F2, "F2", 1.f }, { VK_F3, "F3", 1.f },
    { VK_F4, "F4", 1.f }, { VK_F5, "F5", 1.f }, { VK_F6, "F6", 1.f }, { VK_F7, "F7", 1.f },
    { VK_F8, "F8", 1.f }, { VK_F9, "F9", 1.f }, { VK_F10, "F10", 1.f }, { VK_F11, "F11", 1.f },
    { VK_F12, "F12", 1.f }, { VK_SNAPSHOT, "PrtSc", 1.f }, { VK_DELETE, "Del", 1.f },
};
const AuroraKeyDef kKbRow2[] = {
    { VK_OEM_3, "`", 1.f }, { '1', "1", 1.f }, { '2', "2", 1.f }, { '3', "3", 1.f }, { '4', "4", 1.f },
    { '5', "5", 1.f }, { '6', "6", 1.f }, { '7', "7", 1.f }, { '8', "8", 1.f }, { '9', "9", 1.f },
    { '0', "0", 1.f }, { VK_OEM_MINUS, "-", 1.f }, { VK_OEM_PLUS, "=", 1.f }, { VK_BACK, "Backspace", 2.f },
};
const AuroraKeyDef kKbRow3[] = {
    { VK_TAB, "Tab", 1.5f }, { 'Q', "Q", 1.f }, { 'W', "W", 1.f }, { 'E', "E", 1.f }, { 'R', "R", 1.f },
    { 'T', "T", 1.f }, { 'Y', "Y", 1.f }, { 'U', "U", 1.f }, { 'I', "I", 1.f }, { 'O', "O", 1.f },
    { 'P', "P", 1.f }, { VK_OEM_4, "[", 1.f }, { VK_OEM_6, "]", 1.f }, { VK_OEM_5, "\\", 1.5f },
};
const AuroraKeyDef kKbRow4[] = {
    { VK_CAPITAL, "Caps", 1.75f }, { 'A', "A", 1.f }, { 'S', "S", 1.f }, { 'D', "D", 1.f }, { 'F', "F", 1.f },
    { 'G', "G", 1.f }, { 'H', "H", 1.f }, { 'J', "J", 1.f }, { 'K', "K", 1.f }, { 'L', "L", 1.f },
    { VK_OEM_1, ";", 1.f }, { VK_OEM_7, "'", 1.f }, { VK_RETURN, "Enter", 2.25f },
};
const AuroraKeyDef kKbRow5[] = {
    { VK_LSHIFT, "Shift", 2.f }, { 'Z', "Z", 1.f }, { 'X', "X", 1.f }, { 'C', "C", 1.f }, { 'V', "V", 1.f },
    { 'B', "B", 1.f }, { 'N', "N", 1.f }, { 'M', "M", 1.f }, { VK_OEM_COMMA, ",", 1.f },
    { VK_OEM_PERIOD, ".", 1.f }, { VK_OEM_2, "/", 1.f }, { VK_RSHIFT, "Shift", 2.f }, { VK_UP, "Up", 1.f },
};
const AuroraKeyDef kKbRow6[] = {
    { VK_LCONTROL, "Ctrl", 1.25f }, { VK_LWIN, "Win", 1.25f }, { VK_LMENU, "Alt", 1.25f },
    { VK_SPACE, "", 5.25f }, { VK_RMENU, "Alt", 1.f }, { VK_APPS, "Menu", 1.f },
    { VK_RCONTROL, "Ctrl", 1.f }, { VK_LEFT, "Left", 1.f }, { VK_DOWN, "Down", 1.f }, { VK_RIGHT, "Right", 1.f },
};

struct AuroraKeyRowDef
{
    const AuroraKeyDef* keys;
    int count;
};

const AuroraKeyRowDef kKbRows[] = {
    { kKbRow1, IM_ARRAYSIZE(kKbRow1) },
    { kKbRow2, IM_ARRAYSIZE(kKbRow2) },
    { kKbRow3, IM_ARRAYSIZE(kKbRow3) },
    { kKbRow4, IM_ARRAYSIZE(kKbRow4) },
    { kKbRow5, IM_ARRAYSIZE(kKbRow5) },
    { kKbRow6, IM_ARRAYSIZE(kKbRow6) },
};
constexpr int kKbRowCount = IM_ARRAYSIZE(kKbRows);
constexpr float kKbUnitsPerRow = 15.f;
} // namespace

static bool g_hotkeyPickerOpen = false;
static int g_hotkeyPickerVk = 0;
static char g_hotkeyPickerSearch[48] = {};
static double g_hotkeyPickerOpened = 0.0;

static std::string AuroraLowerText(std::string text)
{
    for (char& c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return text;
}

static void AuroraDrawHotkeyPicker(ImDrawList* draw)
{
    if (!g_hotkeyPickerOpen)
        return;
    const ImGuiIO& io = ImGui::GetIO();
    const float t = static_cast<float>(ImClamp((ImGui::GetTime() - g_hotkeyPickerOpened) / 0.14, 0.0, 1.0));
    const float ease = 1.f - std::pow(1.f - t, 3.f);
    // Popups scale from 0.97, never from zero.
    const float scale = 0.97f + 0.03f * ease;
    const ImVec2 size(448.f, 500.f);
    const ImVec2 scaled = size * scale;
    const ImVec2 pos(io.DisplaySize.x * 0.5f - scaled.x * 0.5f, io.DisplaySize.y * 0.5f - scaled.y * 0.5f);
    draw->AddRectFilled(ImVec2(0.f, 0.f), io.DisplaySize, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.50f * ease)));

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(scaled, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.f, 16.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f, 8.f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
    ImGui::PushStyleColor(ImGuiCol_Border, AuroraAccentColorU32(0.20f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoFocusOnAppearing;
    bool close = false;
    const std::string keyName = AuroraDragKeyLabel(g_hotkeyPickerVk);
    if (ImGui::Begin("##AuroraHotkeyPicker", nullptr, flags))
    {
        ImDrawList* pd = ImGui::GetWindowDrawList();
        const ImVec2 start = ImGui::GetCursorScreenPos();
        pd->AddText(AuroraFont(small_font), 14.f, start, AuroraToneU32(0.92f), "Bind macros to");
        pd->AddText(AuroraFont(aurora_semibold_font), 24.f, ImVec2(start.x, start.y + 18.f),
            AuroraToneU32(0.96f), keyName.c_str());
        ImGui::Dummy(ImVec2(0.f, 52.f));

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.f, 8.f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9.f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.36f)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::GetColorU32(AuroraControlSurface(0.44f)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::GetColorU32(AuroraControlSurface(0.48f)));
        ImGui::PushStyleColor(ImGuiCol_Text, AuroraTone(0.94f));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, AuroraTone(0.54f));
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##hotkeySearch", "Search macros", g_hotkeyPickerSearch, sizeof(g_hotkeyPickerSearch));
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar(2);

        const std::string query = AuroraLowerText(g_hotkeyPickerSearch);
        const float listTop = start.y + 52.f + 44.f;
        const float listHeight = ImMax(60.f, (pos.y + scaled.y - 16.f) - listTop);
        ImGui::SetCursorScreenPos(ImVec2(start.x, listTop));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::BeginChild("##hotkeyList", ImVec2(scaled.x - 36.f, listHeight), true);
        ImDrawList* ld = ImGui::GetWindowDrawList();
        const float rowWidth = ImGui::GetContentRegionAvail().x;
        for (int i = 0; i < kAuroraHotkeySlotCount; ++i)
        {
            const AuroraHotkeySlotDef& slot = kAuroraHotkeySlots[i];
            if (!query.empty() && AuroraLowerText(slot.label).find(query) == std::string::npos)
                continue;
            const int current = AuroraHotkeySlotGet(slot);
            ImGui::PushID(i);
            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            const float rowHeight = 36.f;
            ImGui::InvisibleButton("##slot", ImVec2(rowWidth, rowHeight));
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const float hover = AuroraHoverBlend("##slotHover", hovered);
            const bool same = current == g_hotkeyPickerVk && g_hotkeyPickerVk > 0;
            if (hover > 0.01f)
                ld->AddRectFilled(rowMin, ImVec2(rowMin.x + rowWidth, rowMin.y + rowHeight - 2.f),
                    ImGui::GetColorU32(AuroraControlSurface(0.30f + hover * 0.22f)), 8.f);
            ld->AddText(AuroraFont(small_font), 16.f, ImVec2(rowMin.x + 10.f, rowMin.y + 8.f),
                AuroraToneU32(0.88f + hover * 0.06f), slot.label);
            const std::string bound = current > 0 ? AuroraDragKeyLabel(current) : "Not set";
            const float boundWidth = AuroraTextWidth(AuroraFont(small_font), 15.f, bound.c_str());
            ld->AddText(AuroraFont(small_font), 15.f,
                ImVec2(rowMin.x + rowWidth - boundWidth - 10.f, rowMin.y + 9.f),
                same ? AuroraToneU32(0.98f) : AuroraToneU32(current > 0 ? 0.88f : 0.80f), bound.c_str());
            if (hovered && ImGui::IsItemClicked())
            {
                AuroraHotkeySlotAssign(slot, g_hotkeyPickerVk);
                char message[160];
                std::snprintf(message, sizeof(message), "%s: %s", slot.label, keyName.c_str());
                AuroraShowToast(message, 1.8);
                close = true;
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(5);

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        close = true;
    if (t >= 1.f && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseHoveringRect(pos, pos + scaled, false))
        close = true;
    if (close)
    {
        g_hotkeyPickerOpen = false;
        g_hotkeyPickerSearch[0] = 0;
    }
}

static void AuroraDrawHotkeysView(ImDrawList* draw, const ImRect& panel)
{
    const ImRect inner = panel;
    const float pad = 22.f;
    const float gap = 5.f;
    const float rowGap = 5.f;
    const float innerW = inner.GetWidth() - pad * 2.f;
    const float innerH = inner.GetHeight() - pad * 2.f;
    const float unit = (innerW - (kKbUnitsPerRow - 1.f) * gap) / kKbUnitsPerRow;
    const float keyH = ImClamp((innerH - (kKbRowCount - 1) * rowGap) / kKbRowCount, 28.f, 80.f);
    const float totalH = kKbRowCount * keyH + (kKbRowCount - 1) * rowGap;
    const float startY = inner.Min.y + (inner.GetHeight() - totalH) * 0.5f;
    const float startX = inner.Min.x + (inner.GetWidth() - (kKbUnitsPerRow * unit + (kKbUnitsPerRow - 1.f) * gap)) * 0.5f;
    const bool pickerOpen = g_hotkeyPickerOpen;

    for (int rowIndex = 0; rowIndex < kKbRowCount; ++rowIndex)
    {
        const AuroraKeyRowDef& row = kKbRows[rowIndex];
        float column = 0.f;
        const float y = startY + rowIndex * (keyH + rowGap);
        for (int k = 0; k < row.count; ++k)
        {
            const AuroraKeyDef& key = row.keys[k];
            const float x0 = startX + column * (unit + gap);
            const float x1 = x0 + key.width * unit + (key.width - 1.f) * gap;
            const ImRect rect(ImVec2(x0, y), ImVec2(x1, y + keyH));
            column += key.width;

            ImGui::PushID(key.vk);
            ImGui::SetCursorScreenPos(rect.Min);
            ImGui::InvisibleButton("##key", rect.GetSize());
            const bool hovered = ImGui::IsItemHovered() && !pickerOpen;
            const bool held = ImGui::IsItemActive() && !pickerOpen;
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

            std::string uses;
            int useCount = 0;
            for (int i = 0; i < kAuroraHotkeySlotCount; ++i)
            {
                if (AuroraHotkeySlotGet(kAuroraHotkeySlots[i]) != key.vk)
                    continue;
                if (useCount > 0)
                    uses += "  |  ";
                uses += kAuroraHotkeySlots[i].label;
                ++useCount;
            }
            const int state = useCount == 0 ? 0 : (useCount == 1 ? 1 : 2);
            const float anim = AuroraAnimatedValue(ImGui::GetID("##keyState"), static_cast<float>(state), 12.f);
            const float hover = AuroraHoverBlend("##keyHover", hovered);
            const ImVec4 green(0.93f, 0.93f, 0.93f, 1.f);
            const ImVec4 red(0.95f, 0.40f, 0.40f, 1.f);
            ImVec4 fill = AuroraControlSurface(0.24f + hover * 0.16f);
            ImVec4 border = AuroraTone(0.09f + hover * 0.10f);
            ImVec4 text = AuroraTone(0.80f + hover * 0.16f);
            if (anim > 0.001f)
            {
                const float g = ImClamp(anim, 0.f, 1.f);
                fill = ImLerp(fill, green, 0.22f * g);
                border = ImLerp(border, ImVec4(green.x, green.y, green.z, 0.62f), g);
                text = ImLerp(text, AuroraTone(0.96f), g);
            }
            if (anim > 1.001f)
            {
                // Duplicates are allowed and never shown red (design rule 15).
                // Only the neutral shared-use state is shown.
                const float r = ImClamp(anim - 1.f, 0.f, 1.f);
                fill = ImLerp(fill, green, 0.12f * r);
                border = ImLerp(border, ImVec4(green.x, green.y, green.z, 0.62f), r);
            }
            const float halfScale = held ? 0.96f : 1.f;
            const ImVec2 center = rect.GetCenter();
            const ImVec2 half(rect.GetWidth() * 0.5f * halfScale, rect.GetHeight() * 0.5f * halfScale);
            draw->AddRectFilled(center - half, center + half, ImGui::GetColorU32(fill), 7.f);
            draw->AddRect(center - half, center + half, ImGui::GetColorU32(border), 7.f, 0, 1.f);

            if (key.label[0])
            {
                float fontSize = ImClamp(keyH * 0.36f, 11.f, 15.f);
                if (key.width < 1.f)
                    fontSize -= 1.f;
                std::string label = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), fontSize,
                    key.label, rect.GetWidth() - 6.f);
                while (fontSize > 9.5f && label.size() >= 2 && label.compare(label.size() - 2, 2, "..") == 0)
                {
                    fontSize -= 1.f;
                    label = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), fontSize,
                        key.label, rect.GetWidth() - 6.f);
                }
                const float labelWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), fontSize, label.c_str());
                draw->AddText(AuroraFont(aurora_semibold_font), fontSize,
                    ImVec2(center.x - labelWidth * 0.5f, center.y - fontSize * 0.62f),
                    ImGui::GetColorU32(text), label.c_str());
            }

            if (hovered && useCount > 0)
            {
                std::string tip = useCount > 1 ? "Conflict: " + uses : uses;
                AuroraSetTip(tip.c_str());
            }
            if (hovered && ImGui::IsItemClicked())
            {
                g_hotkeyPickerOpen = true;
                g_hotkeyPickerVk = key.vk;
                g_hotkeyPickerSearch[0] = 0;
                g_hotkeyPickerOpened = ImGui::GetTime();
            }
            ImGui::PopID();
        }
    }

}

void AuroraDrawHotkeyPopupOverlay()
{
    // Drawn after the main window closes so the modal never nests inside it.
    AuroraDrawHotkeyPicker(ImGui::GetBackgroundDrawList());
}

void AuroraDrawKeybindsPage(ImDrawList* draw, const ImRect& content)
{
    AuroraPageHeader(draw, content, "Keybinds");
    AuroraKeybindCaptureTick();

    const float pad = 16.f;
    // The Hotkeys view uses a fixed-height card that ends 22 px under the
    // keyboard rows (22 pad + 6 rows * 52 + 5 gaps * 7 + 22 pad = 391).
    const ImRect panel(ImVec2(content.Min.x, content.Min.y + 50.f),
        ImVec2(content.Max.x, content.Max.y));
    AuroraCard(draw, panel, 0.74f, 16.f);

    // View switch: Bindings list / Hotkeys keyboard map.
    {
        const float pillWidth = 196.f;
        const float pillHeight = 32.f;
        const ImRect pill(ImVec2(content.Max.x - pillWidth, content.Min.y + 8.f),
            ImVec2(content.Max.x, content.Min.y + 8.f + pillHeight));
        const float inset = 3.f;
        const float segWidth = (pillWidth - inset * 2.f) * 0.5f;
        const float target = aurora_keybinds_view == 1 ? 1.f : 0.f;
        const float sel = AuroraAnimatedValue(ImGui::GetID("##kbViewSel"), target, 16.f);
        draw->AddRectFilled(pill.Min, pill.Max, ImGui::GetColorU32(AuroraControlSurface(0.40f)), pillHeight * 0.5f);
        draw->AddRect(pill.Min, pill.Max, AuroraToneU32(0.08f), pillHeight * 0.5f, 0, 1.f);
        const float segX = pill.Min.x + inset + sel * segWidth;
        const ImVec2 segMin(segX, pill.Min.y + inset);
        const ImVec2 segMax(segX + segWidth, pill.Max.y - inset);
        draw->AddRectFilled(segMin, segMax, ImGui::GetColorU32(AuroraControlSurface(0.66f)), (pillHeight - inset * 2.f) * 0.5f);
        draw->AddRect(segMin, segMax, AuroraAccentColorU32(0.22f), (pillHeight - inset * 2.f) * 0.5f, 0, 1.f);
        static const char* names[2] = { "Bindings", "Hotkeys" };
        for (int i = 0; i < 2; ++i)
        {
            const ImRect seg(ImVec2(pill.Min.x + inset + i * segWidth, pill.Min.y + inset),
                ImVec2(pill.Min.x + inset + (i + 1) * segWidth, pill.Max.y - inset));
            ImGui::PushID(900 + i);
            ImGui::SetCursorScreenPos(seg.Min);
            ImGui::InvisibleButton("##kbViewTab", seg.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked() && aurora_keybinds_view != i)
            {
                aurora_keybinds_view = i;
                AuroraCancelBindCapture();
                AuroraCancelHotkeyRecording();
                AuroraCancelDragHotkeyRecording();
                AuroraCancelPrefireHotkeyRecording();
                g_hotkeyPickerOpen = false;
            }
            ImGui::PopID();
            const float emphasis = i == 0 ? (1.f - sel) : sel;
            const float textWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), 15.f, names[i]);
            draw->AddText(AuroraFont(aurora_semibold_font), 15.f,
                ImVec2(seg.GetCenter().x - textWidth * 0.5f, seg.GetCenter().y - 9.f),
                AuroraToneU32(0.80f + emphasis * 0.20f + (hovered ? 0.04f : 0.f)), names[i]);
        }
    }

    if (aurora_keybinds_view == 1)
    {
        AuroraDrawHotkeysView(draw, panel);
        return;
    }

    const float listTop = panel.Min.y + pad + 18.f;
    const float hintY = panel.Min.y + pad + 1.f;
    const bool unbindPending = AuroraKeybindUnbindPending();
    if (g_bindCaptureRow >= 0 || unbindPending)
    {
        const char* status = unbindPending ? "Press Esc again to unbind"
            : "Listening - Esc cancels";
        const float statusWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, status);
        const float statusX = panel.Max.x - pad - statusWidth;
        draw->AddCircleFilled(ImVec2(statusX - 13.f, hintY + 8.f), 3.f, AuroraAccentColorU32(0.92f), 12);
        draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(statusX, hintY),
            AuroraToneU32(0.96f), status);
    }

    const float listAvail = panel.Max.y - pad - 8.f - listTop;
    const int kbGroupRows[4] = { 5, 3, 5, 5 };
    const float kbGroupH = 42.f;
    // Grow the rows a little so the last full row lands on the card bottom:
    // no clipped row and no empty strip under it.
    float rowHeight = 44.f;
    float bestSnap = 0.f;
    int visibleRows = 0;
    int visibleGroups = 0;
    for (float candidate = 44.f; candidate <= 64.f; candidate += 0.5f)
    {
        float height = 0.f;
        int rowsSoFar = 0;
        for (int group = 0; group < 4; ++group)
        {
            height += kbGroupH;
            for (int row = 0; row < kbGroupRows[group]; ++row)
            {
                height += candidate;
                ++rowsSoFar;
                if (height <= listAvail && height > bestSnap)
                {
                    bestSnap = height;
                    rowHeight = candidate;
                    visibleRows = rowsSoFar;
                    visibleGroups = group + 1;
                }
            }
        }
    }
    if (bestSnap > 0.f && visibleRows > 0)
        rowHeight = (listAvail - visibleGroups * kbGroupH) / static_cast<float>(visibleRows);
    const float listHeight = listAvail;
    const ImRect listRect(ImVec2(panel.Min.x + pad, listTop),
        ImVec2(panel.Max.x - pad, listTop + listHeight));
    ImGui::SetCursorScreenPos(listRect.Min);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 7.f);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(1.f, 1.f, 1.f, 0.055f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(1.f, 1.f, 1.f, 0.52f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(1.f, 1.f, 1.f, 0.70f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(1.f, 1.f, 1.f, 0.84f));

    ImGuiWindowFlags listFlags = ImGuiWindowFlags_NoBackground;
    if (g_bindCaptureRow >= 0)
        listFlags |= ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::BeginChild("##AuroraKeybindList", listRect.GetSize(), true, listFlags);
    ImDrawList* listDraw = ImGui::GetWindowDrawList();
    const float rowWidth = ImGui::GetContentRegionAvail().x - 8.f;
    const float boxHeight = 30.f;
    const float boxGap = 8.f;
    const float clearWidth = 32.f;
    int lastGroup = -1;

    // Duplicates stay assignable here. Conflicts are reported on the
    // activation triggers inside the feature tabs instead.

    for (int row = 0; row < kAuroraKeybindCount; ++row)
    {
        const AuroraKeybindRow& definition = kAuroraKeybindRows[row];
        if (definition.group != lastGroup)
        {
            lastGroup = definition.group;
            const ImVec2 groupPos = ImGui::GetCursorScreenPos();
            listDraw->AddRectFilled(ImVec2(groupPos.x, groupPos.y + 18.f), ImVec2(groupPos.x + 2.f, groupPos.y + 34.f),
                AuroraAccentColorU32(0.88f), 1.f);
            listDraw->AddText(AuroraFont(aurora_semibold_font), 15.f, ImVec2(groupPos.x + 12.f, groupPos.y + 17.f),
                AuroraToneU32(0.96f), kAuroraKeybindGroups[definition.group]);
            ImGui::Dummy(ImVec2(rowWidth, kbGroupH));
        }

        const ImVec2 rowMin = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(rowWidth, rowHeight));
        const ImVec2 nextRow = ImGui::GetCursorScreenPos();
        const bool activeRow = g_bindCaptureRow == row;
        const float boxTop = rowMin.y + (rowHeight - boxHeight) * 0.5f;
        const float right = rowMin.x + rowWidth;
        const ImRect clearRect(ImVec2(right - clearWidth, boxTop), ImVec2(right, boxTop + boxHeight));
        const bool weaponRow = row >= 14 && row <= 18;
        std::string weaponLabel = weaponRow ? AuroraWeaponTypeName(aurora_weapon_types[row - 14]) : definition.label;
        const float labelMax = ImMax(40.f, ImMin(240.f, rowWidth * 0.40f));
        const std::string rowLabel = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font),
            16.f, weaponLabel.c_str(), labelMax);
        // Round 29: start the key chips 16 px after the label, the same
        // label-to-control gap the slider rows use, and share the rest of
        // the row between the two slots and the clear button.
        const float labelUsed = AuroraTextWidth(AuroraFont(aurora_semibold_font), 16.f, rowLabel.c_str());
        const float chipsLeft = rowMin.x + 12.f + labelUsed + 16.f;
        const float chipsAvail = ImMax(140.f, clearRect.Min.x - boxGap - chipsLeft);
        const float slotWidth = ImMax(66.f, (chipsAvail - boxGap) * 0.5f);
        const ImRect slot1Rect(ImVec2(chipsLeft, boxTop), ImVec2(chipsLeft + slotWidth, boxTop + boxHeight));
        const ImRect slot2Rect(ImVec2(slot1Rect.Max.x + boxGap, boxTop),
            ImVec2(slot1Rect.Max.x + boxGap + slotWidth, boxTop + boxHeight));

        if (activeRow)
        {
            listDraw->AddRectFilled(rowMin, ImVec2(rowMin.x + rowWidth, rowMin.y + rowHeight),
                AuroraAccentColorU32(0.055f), 8.f);
            listDraw->AddRect(rowMin, ImVec2(rowMin.x + rowWidth, rowMin.y + rowHeight),
                AuroraAccentColorU32(0.48f), 8.f, 0, 1.2f);
        }
        else
        {
            listDraw->AddRectFilled(rowMin, ImVec2(rowMin.x + rowWidth, rowMin.y + rowHeight),
                AuroraToneU32(0.018f), 8.f);
        }
        listDraw->AddLine(ImVec2(rowMin.x, rowMin.y + rowHeight - 0.5f),
            ImVec2(rowMin.x + rowWidth, rowMin.y + rowHeight - 0.5f), AuroraToneU32(0.10f), 1.f);

        const float kbLabelH = AuroraFont(aurora_semibold_font)->CalcTextSizeA(16.f, FLT_MAX, 0.f, rowLabel.c_str()).y;
        listDraw->AddText(AuroraFont(aurora_semibold_font), 16.f,
            ImVec2(rowMin.x + 12.f, rowMin.y + (rowHeight - kbLabelH) * 0.5f),
            AuroraToneU32(0.94f), rowLabel.c_str());

        if (weaponRow)
        {
            ImGui::SetCursorScreenPos(ImVec2(rowMin.x + 6.f, rowMin.y + 2.f));
            ImGui::InvisibleButton("##weaponType", ImVec2(labelUsed + 8.f, rowHeight - 4.f));
            if (ImGui::IsItemHovered())
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                AuroraSetTip("Click to choose which weapon this slot holds. The key binding is not changed.");
            }
            if (ImGui::IsItemClicked())
                ImGui::OpenPopup("##WeaponTypePopup");
            if (ImGui::BeginPopup("##WeaponTypePopup"))
            {
                AuroraDrawPopupBackdrop();
                static double popupOpened = 0.0;
                if (ImGui::IsWindowAppearing())
                    popupOpened = ImGui::GetTime();
                const float t = static_cast<float>(ImClamp((ImGui::GetTime() - popupOpened) / 0.12, 0.0, 1.0));
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.f, 0.f));
                for (int type = 0; type < kAuroraWeaponSlotCount; ++type)
                {
                    if (type > 0)
                        ImGui::SameLine();
                    ImGui::PushID(type);
                    const ImVec2 pos = ImGui::GetCursorScreenPos();
                    const ImVec2 cardSize(74.f, 40.f);
                    ImGui::InvisibleButton("##weaponCard", cardSize);
                    const bool hovered = ImGui::IsItemHovered();
                    const bool active = aurora_weapon_types[row - 14] == type;
                    ImGui::GetWindowDrawList()->AddRectFilled(pos, pos + cardSize,
                        ImGui::GetColorU32(active ? AuroraAccentText(0.10f)
                            : AuroraControlSurface(0.30f + (hovered ? 0.16f : 0.f))), 9.f);
                    ImGui::GetWindowDrawList()->AddRect(pos, pos + cardSize,
                        active ? AuroraAccentColorU32(0.34f) : AuroraToneU32(0.08f + (hovered ? 0.10f : 0.f)),
                        9.f, 0, 1.f);
                    const std::string name = AuroraWeaponTypeName(type);
                    const float nameWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), 14.f, name.c_str());
                    ImGui::GetWindowDrawList()->AddText(AuroraFont(aurora_semibold_font), 14.f,
                        ImVec2(pos.x + (cardSize.x - nameWidth) * 0.5f, pos.y + 12.f),
                        AuroraToneU32(active ? 0.95f : 0.82f), name.c_str());
                    if (hovered && ImGui::IsItemClicked())
                    {
                        aurora_weapon_types[row - 14] = type;
                        aurora_weapon_named[row - 14] = 1;
                        AuroraRequestConfigSave();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::PopID();
                }
                ImGui::PopStyleVar(2);
                ImGui::EndPopup();
            }
            ImGui::SetCursorScreenPos(nextRow);
        }

        auto drawBindSlot = [&](int slot, const ImRect& rect)
        {
            ImGui::PushID(slot);
            ImGui::SetCursorScreenPos(rect.Min);
            ImGui::InvisibleButton("##bind", rect.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked();
            const bool capturing = g_bindCaptureRow == row && g_bindCaptureSlot == slot;
            if (!capturing && clicked && ImGui::GetFrameCount() != g_bindIgnoreClickFrame
                && g_bindCaptureRow < 0)
                AuroraStartBindCapture(row, slot);
            const float hover = AuroraHoverBlend("##bindHover", hovered);

            std::string label = AuroraBindText(aurora_keybind_codes[row][slot]);
            const bool bound = !label.empty();
            ImVec4 fill = bound
                ? AuroraControlSurface(0.34f + hover * 0.18f)
                : AuroraControlSurface(0.34f + hover * 0.18f);
            if (capturing)
                fill = ImLerp(AuroraControlSurface(0.38f), AuroraAccentTone(), 0.18f);
            listDraw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(fill), 8.f);
            listDraw->AddRect(rect.Min, rect.Max,
                capturing ? AuroraAccentColorU32(0.92f)
                : bound ? AuroraAccentColorU32(0.42f + hover * 0.22f)
                : AuroraToneU32(0.26f + hover * 0.16f),
                8.f, 0, capturing ? 1.6f : 1.f);
            if (bound && !capturing)
                listDraw->AddRectFilled(ImVec2(rect.Min.x + 1.f, rect.Min.y + 5.f),
                    ImVec2(rect.Min.x + 3.f, rect.Max.y - 5.f), AuroraAccentColorU32(0.92f), 1.f);

            if (capturing)
                label = "...";
            else if (!bound)
                label = "Unbound";
            if (!label.empty())
            {
                ImFont* font = AuroraFont(aurora_semibold_font);
                float fontSize = 17.f;
                while (fontSize > aurora_font_caption
                    && AuroraTextWidth(font, fontSize, label.c_str()) > rect.GetWidth() - 12.f)
                    fontSize -= 0.5f;
                const float textWidth = AuroraTextWidth(font, fontSize, label.c_str());
                const ImU32 textColor = capturing ? AuroraAccentColorU32(0.96f)
                    : bound ? AuroraToneU32(0.96f)
                    : AuroraToneU32(0.90f + hover * 0.08f);
                listDraw->AddText(font, fontSize,
                    ImVec2(rect.GetCenter().x - textWidth * 0.5f, rect.GetCenter().y - fontSize * 0.55f),
                    textColor, label.c_str());
            }
            if (capturing)
                g_bindCaptureRect = rect;
            ImGui::PopID();
        };

        ImGui::PushID(row);
        drawBindSlot(0, slot1Rect);
        drawBindSlot(1, slot2Rect);

        ImGui::PushID(100);
        const bool rowHasBind = aurora_keybind_codes[row][0] != AuroraBindNone
            || aurora_keybind_codes[row][1] != AuroraBindNone;
        bool clearHovered = false;
        float clearHover = 0.f;
        if (rowHasBind)
        {
            ImGui::SetCursorScreenPos(clearRect.Min);
            ImGui::InvisibleButton("##clear", clearRect.GetSize());
            clearHovered = ImGui::IsItemHovered();
            if (clearHovered)
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                AuroraSetTip("Clear both slots for this action.");
            }
            if (ImGui::IsItemClicked())
            {
                aurora_keybind_codes[row][0] = AuroraBindNone;
                aurora_keybind_codes[row][1] = AuroraBindNone;
                if (g_bindCaptureRow == row)
                    AuroraCancelBindCapture();
            }
            clearHover = AuroraHoverBlend("##clearHover", clearHovered);
        }
        // Round 30: no live-looking clear button on a row with nothing to clear.
        const ImVec4 clearFill = rowHasBind ? AuroraControlSurface(0.26f + clearHover * 0.16f)
            : AuroraControlSurface(0.14f);
        listDraw->AddRectFilled(clearRect.Min, clearRect.Max, ImGui::GetColorU32(clearFill), 8.f);
        listDraw->AddRect(clearRect.Min, clearRect.Max,
            rowHasBind ? AuroraToneU32(0.10f + clearHover * 0.10f) : AuroraToneU32(0.045f), 8.f, 0, 1.f);
        const float clearIcon = 15.f;
        const ImVec2 clearIconMin = clearRect.GetCenter() - ImVec2(clearIcon * 0.5f, clearIcon * 0.5f);
        const ImU32 clearIconColor = rowHasBind ? AuroraToneU32(0.62f + clearHover * 0.30f)
            : AuroraToneU32(0.22f);
        AuroraDrawIcon(listDraw, "x", clearIconMin, clearIconMin + ImVec2(clearIcon, clearIcon),
            clearIconColor);
        ImGui::PopID();
        ImGui::PopID();

        ImGui::SetCursorScreenPos(nextRow);
    }
    ImGui::Dummy(ImVec2(rowWidth, 16.f));
    ImGui::EndChild();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(3);
}

bool AuroraKeybindIsCapturing()
{
    return g_bindCaptureRow >= 0;
}

static int AuroraCrosshairBindRow(int slot)
{
    return 13 + ImClamp(slot, 0, kAuroraCrosshairSlotCount - 1);
}

static std::string AuroraCrosshairBindLabel(int slot)
{
    const int row = AuroraCrosshairBindRow(slot);
    std::string label;
    for (int bind = 0; bind < 2; ++bind)
    {
        const int code = aurora_keybind_codes[row][bind];
        if (code == 0)
            continue;
        const std::string part = AuroraBindText(code);
        if (part.empty())
            continue;
        if (!label.empty())
            label += " / ";
        label += part;
    }
    return label;
}

static std::string AuroraCrosshairFitText(ImFont* font, float size, const std::string& text, float maxWidth)
{
    if (text.empty() || AuroraTextWidth(font, size, text.c_str()) <= maxWidth)
        return text;
    std::string fitted = text;
    while (fitted.size() > 3 && AuroraTextWidth(font, size, (fitted + "..").c_str()) > maxWidth)
        fitted.pop_back();
    return fitted + "..";
}

static void AuroraCrosshairStrokeShape(ImDrawList* draw, const ImVec2& center,
    const AuroraCrosshairPreset& preset, const ImVec4& color, float extra)
{
    AuroraCrosshairShape shape;
    AuroraCrosshairBuildShape(preset, shape);
    const float thickness = ImMax(1.f, preset.thickness + extra * 2.f);
    // Roundness 0 keeps sharp, square ends so thin game-style reticles do not
    // look like rounded blobs; 1 matches the old fully round pen caps.
    const bool round = preset.roundness > 0.5f;
    const ImU32 stroke = ImGui::GetColorU32(color);
    for (int i = 0; i < shape.lineCount; ++i)
    {
        const ImVec2 a(center.x + shape.lines[i].x1, center.y + shape.lines[i].y1);
        const ImVec2 b(center.x + shape.lines[i].x2, center.y + shape.lines[i].y2);
        draw->AddLine(a, b, stroke, thickness);
        if (round)
        {
            draw->AddCircleFilled(a, thickness * 0.5f, stroke, 12);
            draw->AddCircleFilled(b, thickness * 0.5f, stroke, 12);
        }
    }
    for (int i = 0; i < shape.dotCount; ++i)
        draw->AddCircleFilled(ImVec2(center.x + shape.dots[i].x, center.y + shape.dots[i].y),
            shape.dots[i].radius + extra, stroke, 24);
    for (int i = 0; i < shape.circleCount; ++i)
        draw->AddCircle(ImVec2(center.x + shape.circles[i].x, center.y + shape.circles[i].y),
            shape.circles[i].radius, stroke, 64, thickness);
}

static void AuroraCrosshairDraw(ImDrawList* draw, const ImVec2& center, const AuroraCrosshairPreset& rawPreset)
{
    AuroraCrosshairPreset preset = rawPreset;
    AuroraCrosshairSanitize(preset);
    const float alpha = preset.opacity;
    if (preset.outline)
    {
        ImVec4 c = preset.outlineColor;
        c.w = alpha;
        AuroraCrosshairStrokeShape(draw, center, preset, c, preset.outlineThickness);
    }
    ImVec4 c = AuroraResolveCrosshairColor(preset.color);
    c.w = alpha;
    AuroraCrosshairStrokeShape(draw, center, preset, c, 0.f);
}

static void AuroraCrosshairSwitch(ImDrawList* draw, const char* id, const ImRect& rect, bool* value)
{
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(rect.Min);
    ImGui::InvisibleButton("##switch", rect.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
    {
        *value = !*value;
        AuroraRequestConfigSave();
    }

    // One toggle style for every page: pill track with an accent fill when on.
    const float h = ImMax(14.f, rect.GetHeight());
    const ImRect track(ImVec2(rect.Min.x, rect.GetCenter().y - h * 0.5f),
        ImVec2(rect.Max.x, rect.GetCenter().y + h * 0.5f));
    const float knobSize = ImMax(8.f, h - 4.f);
    const float on = AuroraAnimatedValue(ImGui::GetID("##switchAnim"), *value ? 1.f : 0.f, 20.f);
    const float hover = AuroraHoverBlend("##switchHover", hovered);
    const float knobX = ImLerp(track.Min.x + 2.f, track.Max.x - knobSize - 2.f, on);
    const ImVec2 knobMin(knobX, track.Min.y + 2.f);
    const ImVec4 trackOff = ImLerp(AuroraControlSurface(0.62f), AuroraControlSurface(0.70f), hover * 0.5f);
    const ImVec4 trackOn = ImLerp(AuroraControlSurface(0.54f), AuroraAccentTone(), 0.42f + hover * 0.08f);
    const ImVec4 trackColor = ImLerp(trackOff, trackOn, on);
    draw->AddRectFilled(track.Min, track.Max, ImGui::GetColorU32(trackColor), h * 0.5f);
    draw->AddRect(track.Min, track.Max,
        AuroraAccentColorU32(0.50f * on + 0.30f + hover * 0.14f), h * 0.5f, 0, 1.f);
    draw->AddRectFilled(knobMin, knobMin + ImVec2(knobSize, knobSize),
        AuroraToneU32(0.80f + on * 0.18f), knobSize * 0.5f);
    ImGui::PopID();
}

static void AuroraDrawPageControlRow(ImDrawList* draw, const ImRect& rect, const char* label,
    bool* enabled, const char* hotkeyText, bool recording, bool* hotkeyClicked,
    const char* stateText = nullptr, const char* tip = nullptr)
{
    AuroraCard(draw, rect, 0.60f, aurora_radius_card);
    const float padX = 16.f;
    const float centerY = rect.GetCenter().y;
    const float chipWidth = 168.f;
    const float chipHeight = 30.f;
    const ImRect chip(ImVec2(rect.Max.x - padX - chipWidth, centerY - chipHeight * 0.5f),
        ImVec2(rect.Max.x - padX, centerY + chipHeight * 0.5f));
    const ImRect master(ImVec2(rect.Min.x, rect.Min.y), ImVec2(chip.Min.x - 14.f, rect.Max.y));

    ImGui::PushID("##PageControlMaster");
    ImGui::SetCursorScreenPos(master.Min);
    ImGui::InvisibleButton("##master", master.GetSize());
    const bool masterHovered = ImGui::IsItemHovered();
    if (masterHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
        *enabled = !*enabled;
    const float hover = AuroraHoverBlend("##masterHover", masterHovered);
    const float live = AuroraAnimatedValue(ImGui::GetID("##masterLive"), *enabled ? 1.f : 0.f, 12.f);
    if (hover > 0.001f || live > 0.001f)
    {
        ImVec4 glow = ImLerp(AuroraAccentTone(), ImVec4(1.f, 1.f, 1.f, 1.f), 0.35f);
        glow.w = hover * 0.035f + live * 0.025f;
        draw->AddRectFilled(master.Min, master.Max, ImGui::GetColorU32(glow), 10.f);
    }
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(rect.Min.x + padX, centerY - 9.5f),
        AuroraToneU32(*enabled ? 0.94f : 0.82f), label);
    const float labelWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, label);
    const std::string state = stateText && *stateText ? stateText : (*enabled ? "ACTIVE" : "OFF");
    const bool paused = state.find("PAUSED") != std::string::npos || state.find("Paused") != std::string::npos;
    const bool warning = state.find("NO BIND") != std::string::npos || state.find("MISSING") != std::string::npos;
    const ImVec4 stateTone = *enabled && !paused && !warning ? AuroraRunningTone()
        : warning ? ImVec4(0.66f, 0.66f, 0.66f, 1.f)
        : paused ? AuroraPausedTone() : AuroraTone(0.45f);
    const float pulse = (*enabled && !paused && !warning) ? AuroraPulse(2.4f) : 0.f;
    const ImVec2 dot(rect.Min.x + padX + labelWidth + 18.f, centerY);
    draw->AddCircleFilled(dot, 3.6f + pulse * 0.8f, ImGui::GetColorU32(stateTone), 16);
    draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_body,
        ImVec2(dot.x + 10.f, centerY - 8.f), ImGui::GetColorU32(stateTone), state.c_str());
    if (*enabled)
    {
        const float lineWidth = (master.GetWidth() - padX * 2.f) * live;
        draw->AddRectFilled(ImVec2(rect.Min.x + padX, rect.Max.y - 1.5f),
            ImVec2(rect.Min.x + padX + lineWidth, rect.Max.y - 0.5f),
            ImGui::GetColorU32(ImVec4(stateTone.x, stateTone.y, stateTone.z, 0.55f)), 1.f);
    }
    if (tip && ImGui::IsMouseHoveringRect(master.Min, master.Max, false))
        AuroraSetTip(tip);
    ImGui::PopID();

    ImGui::PushID("##PageControlHotkey");
    ImGui::SetCursorScreenPos(chip.Min);
    ImGui::InvisibleButton("##hotkey", chip.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        AuroraSetTip("Click, then press the hotkey you want to use. It works while this menu is open.");
    }
    if (ImGui::IsItemClicked())
        *hotkeyClicked = true;
    const float chipHover = AuroraHoverBlend("##hotkeyHover", hovered);
    ImVec4 fill = AuroraControlSurface(0.50f);
    if (recording)
        fill = ImLerp(fill, AuroraAccentTone(), 0.22f);
    else if (chipHover > 0.f)
        fill = ImLerp(fill, ImVec4(1.f, 1.f, 1.f, fill.w), 0.055f * chipHover);
    draw->AddRectFilled(chip.Min, chip.Max, ImGui::GetColorU32(fill), 8.f);
    draw->AddRect(chip.Min, chip.Max,
        recording ? AuroraAccentColorU32(0.55f) : AuroraToneU32(0.13f + chipHover * 0.13f),
        8.f, 0, 1.f);
    const std::string text = recording ? "Press a key..."
        : (hotkeyText && *hotkeyText ? hotkeyText : "Not set");
    const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_body,
        text, chip.GetWidth() - 24.f);
    const float textWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, fitted.c_str());
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(chip.GetCenter().x - textWidth * 0.5f, chip.GetCenter().y - 8.5f),
        AuroraToneU32(recording ? 0.94f : 0.88f), fitted.c_str());
    ImGui::PopID();
}

static void AuroraCrosshairSliderRow(ImDrawList* draw, const char* id, const char* label,
    float* value, float minValue, float maxValue, const char* valueFormat,
    float x, float y, float width, const char* tip, float step)
{
    ImGui::PushID(id);
    const float beforeValue = *value;
    // One row, one centre line: label left, track middle, then minus, a 72 px
    // value box and plus on the right. Everything is centred on the same line.
    const float rowH = 36.f;
    const float centerY = y + 20.f;
    const float controlH = 34.f;
    const float controlTop = centerY - controlH * 0.5f;

    ImFont* labelFont = AuroraFont(small_font);
    const bool compactRow = width < 380.f;
    const float labelSize = compactRow ? 15.f : aurora_font_label;
    const float valueWidth = compactRow ? 56.f : 72.f;
    const float stepWidth = compactRow ? 24.f : 28.f;
    const float gap = compactRow ? 4.f : 6.f;
    auto labelWidthOf = [&](const char* text) { return AuroraTextWidth(labelFont, labelSize, text); };
    const char* arrowToken = std::strstr(label, " -> ");
    const bool labelHasArrow = arrowToken != nullptr && arrowToken[4] != 0;
    std::string labelLeft;
    std::string labelRight;
    float labelBlockW = 0.f;
    if (labelHasArrow)
    {
        labelLeft.assign(label, arrowToken);
        labelRight.assign(arrowToken + 4);
        labelBlockW = labelWidthOf(labelLeft.c_str()) + 8.f + 16.f + 8.f + labelWidthOf(labelRight.c_str());
    }
    else
    {
        labelBlockW = labelWidthOf(label);
    }
    const float labelH = labelFont->CalcTextSizeA(labelSize, FLT_MAX, 0.f,
        labelHasArrow ? labelLeft.c_str() : label).y;
    const float labelY = centerY - labelH * 0.5f;
    const float controlsLeft = x + width - 2.f * stepWidth - 2.f * gap - valueWidth;
    const float maxLabelW = ImMax(40.f, controlsLeft - x - (compactRow ? 34.f : 46.f));
    if (labelBlockW > maxLabelW)
    {
        const std::string labelFit = AuroraCrosshairFitText(labelFont, labelSize, label, maxLabelW);
        draw->AddText(labelFont, labelSize, ImVec2(x, labelY), AuroraToneU32(0.84f), labelFit.c_str());
    }
    else if (labelHasArrow)
    {
        draw->AddText(labelFont, labelSize, ImVec2(x, labelY), AuroraToneU32(0.84f), labelLeft.c_str());
        const float arrowX = x + labelWidthOf(labelLeft.c_str()) + 8.f;
        AuroraDrawLucideArrowRight(draw, ImVec2(arrowX, centerY - 8.f), ImVec2(arrowX + 16.f, centerY + 8.f),
            AuroraToneU32(0.58f));
        draw->AddText(labelFont, labelSize, ImVec2(arrowX + 16.f + 8.f, labelY),
            AuroraToneU32(0.84f), labelRight.c_str());
    }
    else
    {
        draw->AddText(labelFont, labelSize, ImVec2(x, labelY), AuroraToneU32(0.84f), label);
    }

    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), valueFormat, *value);
    const float increment = step > 0.f ? step : ((maxValue - minValue) > 50.f ? 1.f : 0.5f);
    const ImRect plus(ImVec2(x + width - stepWidth, controlTop),
        ImVec2(x + width, controlTop + controlH));
    const ImRect valueChip(ImVec2(plus.Min.x - gap - valueWidth, controlTop),
        ImVec2(plus.Min.x - gap, controlTop + controlH));
    const ImRect minus(ImVec2(valueChip.Min.x - gap - stepWidth, controlTop),
        ImVec2(valueChip.Min.x - gap, controlTop + controlH));

    const float labelShownW = ImMin(labelBlockW, maxLabelW);
    const float trackLeft = x + labelShownW + (compactRow ? 10.f : 16.f);
    const float trackRight = ImMax(trackLeft + 24.f, minus.Min.x - (compactRow ? 10.f : 16.f));

    ImGui::SetCursorScreenPos(valueChip.Min);
    ImGui::InvisibleButton("##value", valueChip.GetSize());
    draw->AddRectFilled(valueChip.Min, valueChip.Max, ImGui::GetColorU32(AuroraControlSurface(0.34f)), aurora_radius_control);
    draw->AddRect(valueChip.Min, valueChip.Max, AuroraToneU32(0.10f), aurora_radius_control, 0, 1.f);
    ImFont* valueFont = AuroraFont(aurora_semibold_font);
    const ImVec2 valueExtent = valueFont->CalcTextSizeA(aurora_font_body, FLT_MAX, 0.f, buffer);
    draw->AddText(valueFont, aurora_font_body,
        ImVec2(valueChip.GetCenter().x - valueExtent.x * 0.5f, centerY - valueExtent.y * 0.5f),
        AuroraToneU32(0.94f), buffer);

    auto stepButton = [&](const ImRect& rect, const char* symbol, float delta)
    {
        ImGui::SetCursorScreenPos(rect.Min);
        ImGui::InvisibleButton(symbol, rect.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            *value = ImClamp(*value + delta, minValue, maxValue);
        const float hover = AuroraHoverBlend(symbol, hovered);
        draw->AddRectFilled(rect.Min, rect.Max,
            ImGui::GetColorU32(AuroraControlSurface(0.34f + hover * 0.22f)), 8.f);
        draw->AddRect(rect.Min, rect.Max, AuroraToneU32(0.08f + hover * 0.08f), 8.f, 0, 1.f);
        ImFont* stepFont = AuroraFont(small_font);
        const ImVec2 symbolExtent = stepFont->CalcTextSizeA(aurora_font_body, FLT_MAX, 0.f, symbol);
        draw->AddText(stepFont, aurora_font_body,
            ImVec2(rect.GetCenter().x - symbolExtent.x * 0.5f, centerY - symbolExtent.y * 0.5f),
            AuroraToneU32(0.84f + hover * 0.12f), symbol);
    };
    stepButton(minus, "-", -increment);
    stepButton(plus, "+", increment);

    const ImRect trackRect(ImVec2(trackLeft, controlTop), ImVec2(trackRight, controlTop + controlH));
    ImGui::SetCursorScreenPos(trackRect.Min);
    ImGui::InvisibleButton("##track", trackRect.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    const float trackL = trackLeft + 2.f;
    const float trackR = ImMax(trackL + 8.f, trackRight - 2.f);
    if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        const float next = ImClamp((ImGui::GetIO().MousePos.x - trackL) / ImMax(1.f, trackR - trackL),
            0.f, 1.f);
        *value = ImClamp(minValue + next * (maxValue - minValue), minValue, maxValue);
        *value = std::round(*value / increment) * increment;
    }
    const float wheel = ImGui::GetIO().MouseWheel;
    if (hovered && wheel != 0.f)
        *value = ImClamp(*value + wheel * increment, minValue, maxValue);
    if (*value != beforeValue)
        AuroraRequestConfigSave();
    const float ratio = ImClamp((*value - minValue) / ImMax(0.0001f, maxValue - minValue), 0.f, 1.f);
    const float trackHover = AuroraHoverBlend("##trackHover", hovered || active);
    const float trackY = centerY;
    draw->AddRectFilled(ImVec2(trackL, trackY - 2.f), ImVec2(trackR, trackY + 2.f),
        ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.14f + trackHover * 0.05f)), 2.f);
    draw->AddRect(ImVec2(trackL, trackY - 2.f), ImVec2(trackR, trackY + 2.f),
        AuroraToneU32(0.10f + trackHover * 0.06f), 2.f, 0, 1.f);
    const float fillRight = trackL + (trackR - trackL) * ratio;
    draw->AddRectFilled(ImVec2(trackL, trackY - 2.f), ImVec2(fillRight, trackY + 2.f),
        AuroraAccentColorU32(0.55f + trackHover * 0.15f), 2.f);
    const float knobX = fillRight;
    draw->AddRectFilled(ImVec2(knobX - 3.f, trackY - 6.f - trackHover), ImVec2(knobX + 3.f, trackY + 6.f + trackHover),
        AuroraAccentColorU32(active || hovered ? 0.99f : 0.84f), 3.f);
    if (tip && ImGui::IsMouseHoveringRect(ImVec2(x, y), ImVec2(x + width, y + 40.f), false))
        AuroraSetTip(tip);
    ImGui::PopID();
}

static int AuroraCrosshairResolutionMode(int width, int height)
{
    if (width == 1920 && height == 1080) return 0;
    if (width == 1920 && height == 1200) return 1;
    if (width == 2560 && height == 1440) return 2;
    if (width == 3840 && height == 2160) return 3;
    return 4;
}

static bool g_crosshairColorOpen = false;
static int g_crosshairColorFrame = 0;
static int g_crosshairColorSlot = -1;
static int g_crosshairColorTarget = 0; // 0 = stroke color, 1 = outline color
static ImVec2 g_crosshairColorAnchor(0.f, 0.f);
static float g_crosshairPickerHue = 0.f;
static float g_crosshairPickerSaturation = 0.f;
static float g_crosshairPickerValue = 1.f;
static double g_crosshairApplyTime = -10.0;

static bool g_crosshairPresetsOpen = false;
static bool g_crosshairSaveOpen = false;
static bool g_crosshairExportOpen = false;
static bool g_crosshairImportPrompt = false;
static char g_crosshairPresetName[40] = {};
static char g_crosshairRenameBuffer[40] = {};
static int g_crosshairRenaming = -1;
static char g_crosshairExportCode[512] = {};
static char g_crosshairImportCode[1024] = {};
static char g_crosshairImportError[96] = {};

struct AuroraCrosshairUndoState
{
    bool active = false;
    AuroraSavedCrosshair entry;
    int index = -1;
    double until = 0.0;
};
static AuroraCrosshairUndoState g_crosshairUndo;

static void AuroraCrosshairPushUndo(const AuroraSavedCrosshair& entry, int index)
{
    g_crosshairUndo.active = true;
    g_crosshairUndo.entry = entry;
    g_crosshairUndo.index = index;
    g_crosshairUndo.until = ImGui::GetTime() + 8.0;
}

static void AuroraCrosshairDeleteSaved(int index)
{
    if (index < 0 || index >= aurora_crosshair_saved_count)
        return;
    AuroraCrosshairPushUndo(aurora_crosshair_saved[index], index);
    for (int i = index; i < aurora_crosshair_saved_count - 1; ++i)
        aurora_crosshair_saved[i] = aurora_crosshair_saved[i + 1];
    --aurora_crosshair_saved_count;
    AuroraRequestConfigSave();
}

static void AuroraCrosshairAddSaved(const char* name, const AuroraCrosshairPreset& preset)
{
    if (aurora_crosshair_saved_count >= kAuroraCrosshairSavedMax)
    {
        AuroraShowToast("Crosshair list is full. Delete one first.", 2.4);
        return;
    }
    AuroraSavedCrosshair& entry = aurora_crosshair_saved[aurora_crosshair_saved_count++];
    std::snprintf(entry.name, sizeof(entry.name), "%s",
        (name && *name) ? name : "Crosshair");
    entry.preset = preset;
    AuroraRequestConfigSave();
}

static bool AuroraSmallButton(ImDrawList* draw, const char* id, const ImRect& rect, const char* label,
    bool accent = false, bool subtle = false)
{
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(rect.Min);
    ImGui::InvisibleButton("##button", rect.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float hover = AuroraHoverBlend("##buttonHover", hovered);
    ImVec4 fill = AuroraControlSurface(subtle ? 0.18f : 0.30f + hover * 0.16f);
    if (accent)
        fill = ImLerp(AuroraControlSurface(0.34f + hover * 0.14f), AuroraAccentTone(), 0.10f);
    draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(fill), 8.f);
    draw->AddRect(rect.Min, rect.Max,
        accent ? AuroraAccentColorU32(0.22f + hover * 0.14f) : AuroraToneU32(0.08f + hover * 0.08f), 8.f, 0, 1.f);
    const float labelWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, label);
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(rect.GetCenter().x - labelWidth * 0.5f, rect.GetCenter().y - 6.5f),
        AuroraToneU32(hovered ? 0.94f : 0.86f), label);
    ImGui::PopID();
    return clicked;
}

static void AuroraClampCrosshairPreset(AuroraCrosshairPreset& preset)
{
    AuroraCrosshairSanitize(preset);
}

static void AuroraDrawCrosshairColorPopup()
{
    if (!g_crosshairColorOpen)
        return;
    const int active = ImClamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1);
    if (g_crosshairColorSlot != active)
    {
        g_crosshairColorOpen = false;
        return;
    }
    AuroraCrosshairPreset& preset = aurora_crosshair_presets[active];
    ImVec4& targetColor = g_crosshairColorTarget == 1 ? preset.outlineColor : preset.color;

    AuroraDrawPopupBackdrop();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(236.f, 0.f), ImVec2(236.f, 600.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.f, 10.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetColorU32(AuroraMainBorderTone(0.34f).Value));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
    bool pickerHovered = false;
    if (ImGui::Begin("##AuroraCrosshairColor", nullptr, flags))
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        pickerHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        const ImVec2 colorPos = ImGui::GetWindowPos();
        const ImVec2 colorSize = ImGui::GetWindowSize();
        const ImVec2 colorContent = ImGui::GetCursorScreenPos();
        draw->AddText(AuroraFont(aurora_section_font), aurora_font_body, colorContent,
            AuroraToneU32(0.86f), g_crosshairColorTarget == 1 ? "Outline color" : "Crosshair color");
        // Round 22: visible close X in the top-right corner, same style as
        // the other dialogs.
        const ImRect colorClose(ImVec2(colorPos.x + colorSize.x - 42.f, colorPos.y + 7.f),
            ImVec2(colorPos.x + colorSize.x - 10.f, colorPos.y + 39.f));
        ImGui::SetCursorScreenPos(colorClose.Min);
        ImGui::InvisibleButton("##closeCrosshairColor", colorClose.GetSize());
        const bool colorCloseHovered = ImGui::IsItemHovered();
        if (colorCloseHovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            g_crosshairColorOpen = false;
        draw->AddRectFilled(colorClose.Min, colorClose.Max,
            ImGui::GetColorU32(AuroraControlTone(colorCloseHovered ? 0.46f : 0.26f).Value), 8.f);
        const ImVec2 colorCloseCenter = colorClose.GetCenter();
        draw->AddLine(colorCloseCenter - ImVec2(4.f, 4.f), colorCloseCenter + ImVec2(4.f, 4.f),
            AuroraToneU32(colorCloseHovered ? 0.94f : 0.74f), 1.4f);
        draw->AddLine(colorCloseCenter + ImVec2(-4.f, 4.f), colorCloseCenter + ImVec2(4.f, -4.f),
            AuroraToneU32(colorCloseHovered ? 0.94f : 0.74f), 1.4f);
        ImGui::SetCursorScreenPos(colorContent);
        ImGui::Dummy(ImVec2(0.f, 18.f));

        const ImVec2 svMin = ImGui::GetCursorScreenPos();
        const ImVec2 svSize(204.f, 88.f);
        ImGui::InvisibleButton("##SV", svSize);
        if (ImGui::IsItemActive())
        {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            g_crosshairPickerSaturation = ImClamp((mouse.x - svMin.x) / svSize.x, 0.f, 1.f);
            g_crosshairPickerValue = 1.f - ImClamp((mouse.y - svMin.y) / svSize.y, 0.f, 1.f);
        }
        float r = 1.f, g = 1.f, b = 1.f;
        ImGui::ColorConvertHSVtoRGB(g_crosshairPickerHue, 1.f, 1.f, r, g, b);
        const ImU32 hueColor = IM_COL32(static_cast<int>(r * 255.f), static_cast<int>(g * 255.f),
            static_cast<int>(b * 255.f), 255);
        draw->AddRectFilledMultiColor(svMin, svMin + svSize, IM_COL32_WHITE, hueColor, hueColor, IM_COL32_WHITE);
        draw->AddRectFilledMultiColor(svMin, svMin + svSize, 0, 0, IM_COL32_BLACK, IM_COL32_BLACK);
        draw->AddRect(svMin, svMin + svSize, AuroraToneU32(0.35f), 4.f, 0, 1.f);
        const ImVec2 marker(svMin.x + g_crosshairPickerSaturation * svSize.x,
            svMin.y + (1.f - g_crosshairPickerValue) * svSize.y);
        draw->AddCircleFilled(marker, 5.f, IM_COL32(255, 255, 255, 250), 20);
        draw->AddCircle(marker, 6.2f, IM_COL32(12, 10, 20, 200), 20, 1.f);

        ImGui::Dummy(ImVec2(0.f, 6.f));
        const ImVec2 hueMin = ImGui::GetCursorScreenPos();
        const ImVec2 hueSize(204.f, 12.f);
        ImGui::InvisibleButton("##Hue", hueSize);
        if (ImGui::IsItemActive())
            g_crosshairPickerHue = ImClamp((ImGui::GetIO().MousePos.x - hueMin.x) / hueSize.x, 0.f, 0.999f);
        for (int i = 0; i < 32; ++i)
        {
            float r0, g0, b0, r1, g1, b1;
            ImGui::ColorConvertHSVtoRGB(i / 32.f, 1.f, 1.f, r0, g0, b0);
            ImGui::ColorConvertHSVtoRGB((i + 1) / 32.f, 1.f, 1.f, r1, g1, b1);
            draw->AddRectFilledMultiColor(
                ImVec2(hueMin.x + hueSize.x * i / 32.f, hueMin.y),
                ImVec2(hueMin.x + hueSize.x * (i + 1) / 32.f, hueMin.y + hueSize.y),
                IM_COL32(static_cast<int>(r0 * 255.f), static_cast<int>(g0 * 255.f), static_cast<int>(b0 * 255.f), 255),
                IM_COL32(static_cast<int>(r1 * 255.f), static_cast<int>(g1 * 255.f), static_cast<int>(b1 * 255.f), 255),
                IM_COL32(static_cast<int>(r1 * 255.f), static_cast<int>(g1 * 255.f), static_cast<int>(b1 * 255.f), 255),
                IM_COL32(static_cast<int>(r0 * 255.f), static_cast<int>(g0 * 255.f), static_cast<int>(b0 * 255.f), 255));
        }
        const float hueX = hueMin.x + g_crosshairPickerHue * hueSize.x;
        draw->AddRectFilled(ImVec2(hueX - 1.5f, hueMin.y - 2.f),
            ImVec2(hueX + 1.5f, hueMin.y + hueSize.y + 2.f), IM_COL32(255, 255, 255, 255), 2.f);

        // Round 23: apply live while dragging, and save the picked colour so
        // it stays after restart and profile reload.
        {
            ImVec4 nextColor(1.f, 1.f, 1.f, 1.f);
            ImGui::ColorConvertHSVtoRGB(g_crosshairPickerHue, g_crosshairPickerSaturation,
                g_crosshairPickerValue, nextColor.x, nextColor.y, nextColor.z);
            if (std::fabs(nextColor.x - targetColor.x) > 0.002f
                || std::fabs(nextColor.y - targetColor.y) > 0.002f
                || std::fabs(nextColor.z - targetColor.z) > 0.002f)
            {
                targetColor = nextColor;
                targetColor.w = 1.f;
                AuroraRequestConfigSave();
            }
            targetColor.w = 1.f;
        }
        ImGui::Dummy(ImVec2(0.f, 8.f));
        const ImVec2 swatchMin = ImGui::GetCursorScreenPos();
        draw->AddRectFilled(swatchMin, swatchMin + ImVec2(18.f, 18.f),
            ImGui::GetColorU32(targetColor), 4.f);
        draw->AddRect(swatchMin, swatchMin + ImVec2(18.f, 18.f),
            AuroraToneU32(0.28f), 4.f, 0, 1.f);
        char hex[16];
        std::snprintf(hex, sizeof(hex), "#%02X%02X%02X",
            static_cast<int>(targetColor.x * 255.f + 0.5f),
            static_cast<int>(targetColor.y * 255.f + 0.5f),
            static_cast<int>(targetColor.z * 255.f + 0.5f));
        draw->AddText(AuroraFont(small_font), 14.f, swatchMin + ImVec2(24.f, -1.f),
            AuroraToneU32(0.82f), hex);
        ImGui::Dummy(ImVec2(0.f, 24.f));
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);

    const bool clickedOutside = g_crosshairColorOpen && !pickerHovered
        && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
        && ImGui::GetFrameCount() > g_crosshairColorFrame + 2;
    if (clickedOutside || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        g_crosshairColorOpen = false;
}

static void AuroraDrawCrosshairPopups()
{
    if (g_crosshairPresetsOpen || g_crosshairSaveOpen || g_crosshairExportOpen)
        AuroraDrawPopupBackdrop();
    if (g_crosshairPresetsOpen)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.f, 18.f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.f, 8.f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.f, 7.f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
        ImGui::PushStyleColor(ImGuiCol_Border, AuroraAccentColorU32(0.20f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetColorU32(AuroraControlSurface(0.34f)));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetColorU32(AuroraControlSurface(0.44f)));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetColorU32(AuroraControlSurface(0.52f)));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.32f)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::GetColorU32(AuroraControlSurface(0.40f)));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::GetColorU32(AuroraControlSurface(0.44f)));
        ImGui::PushStyleColor(ImGuiCol_Text, AuroraTone(0.92f));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, AuroraTone(0.54f));
        ImGui::SetNextWindowSize(ImVec2(460.f, aurora_crosshair_saved_count == 0 ? 212.f : 470.f), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Saved crosshairs##AuroraPresets", &g_crosshairPresetsOpen,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
        {
            char countText[32];
            std::snprintf(countText, sizeof(countText), "%d / %d saved", aurora_crosshair_saved_count, kAuroraCrosshairSavedMax);
            ImGui::TextColored(AuroraTone(0.88f), "%s", countText);
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputTextWithHint("##importCode", "crosshair_... code", g_crosshairImportCode, sizeof(g_crosshairImportCode));
            if (AuroraProfileButton("Import", ImGui::GetContentRegionAvail().x, true))
            {
                AuroraCrosshairPreset imported;
                if (AuroraCrosshairFromCode(g_crosshairImportCode, imported))
                {
                    char name[40];
                    std::snprintf(name, sizeof(name), "Imported %d", aurora_crosshair_saved_count + 1);
                    AuroraCrosshairAddSaved(name, imported);
                    g_crosshairImportError[0] = 0;
                    g_crosshairImportCode[0] = 0;
                }
                else
                {
                    std::snprintf(g_crosshairImportError, sizeof(g_crosshairImportError),
                        "That is not a valid crosshair code.");
                }
            }
            if (g_crosshairImportError[0])
                ImGui::TextColored(ImVec4(0.64f, 0.64f, 0.64f, 1.f), "%s", g_crosshairImportError);

            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.f);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.f, 0.f, 0.f, 0.f));
            ImGui::BeginChild("##savedList", ImVec2(0.f, -6.f), true);
            for (int i = 0; i < aurora_crosshair_saved_count; ++i)
            {
                AuroraSavedCrosshair& entry = aurora_crosshair_saved[i];
                ImGui::PushID(i);
                ImGui::BeginGroup();
                const ImVec2 rowStart = ImGui::GetCursorScreenPos();
                ImDrawList* draw = ImGui::GetWindowDrawList();
                const ImRect iconRect(rowStart + ImVec2(0.f, 6.f), rowStart + ImVec2(38.f, 44.f));
                draw->AddRectFilled(iconRect.Min, iconRect.Max, ImGui::GetColorU32(AuroraControlSurface(0.28f)), 8.f);
                AuroraCrosshairPreset mini = entry.preset;
                mini.outline = false;
                mini.opacity = 1.f;
                mini.size = ImMin(26.f, mini.size);
                mini.width = mini.width > 0.f ? ImMin(mini.width, 26.f) : 0.f;
                mini.height = mini.height > 0.f ? ImMin(mini.height, 26.f) : 0.f;
                mini.thickness = ImMin(mini.thickness, 1.6f);
                AuroraCrosshairDraw(draw, iconRect.GetCenter(), mini);

                if (g_crosshairRenaming == i)
                {
                    ImGui::SetCursorScreenPos(ImVec2(rowStart.x + 46.f, rowStart.y + 4.f));
                    ImGui::SetNextItemWidth(180.f);
                    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                    if (ImGui::InputText("##rename", g_crosshairRenameBuffer, sizeof(g_crosshairRenameBuffer),
                            ImGuiInputTextFlags_EnterReturnsTrue))
                    {
                        std::snprintf(entry.name, sizeof(entry.name), "%s", g_crosshairRenameBuffer);
                        g_crosshairRenaming = -1;
                        AuroraRequestConfigSave();
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("OK"))
                    {
                        std::snprintf(entry.name, sizeof(entry.name), "%s", g_crosshairRenameBuffer);
                        g_crosshairRenaming = -1;
                        AuroraRequestConfigSave();
                    }
                }
                else
                {
                    draw->AddText(AuroraFont(small_font), aurora_font_body,
                        ImVec2(rowStart.x + 46.f, rowStart.y + 7.f), AuroraToneU32(0.90f), entry.name);
                    const float buttonY = rowStart.y + 28.f;
                    if (AuroraSmallButton(draw, "use", ImRect(ImVec2(rowStart.x + 46.f, buttonY),
                            ImVec2(rowStart.x + 100.f, buttonY + 20.f)), "Use", true))
                    {
                        aurora_crosshair_presets[ImClamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1)] = entry.preset;
                        AuroraRequestConfigSave();
                        AuroraShowToast("Crosshair applied to the active weapon", 1.8);
                    }
                    if (AuroraSmallButton(draw, "rename", ImRect(ImVec2(rowStart.x + 104.f, buttonY),
                            ImVec2(rowStart.x + 168.f, buttonY + 20.f)), "Rename"))
                    {
                        g_crosshairRenaming = i;
                        std::snprintf(g_crosshairRenameBuffer, sizeof(g_crosshairRenameBuffer), "%s", entry.name);
                    }
                    if (AuroraSmallButton(draw, "save", ImRect(ImVec2(rowStart.x + 172.f, buttonY),
                            ImVec2(rowStart.x + 236.f, buttonY + 20.f)), "Replace"))
                    {
                        entry.preset = aurora_crosshair_presets[ImClamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1)];
                        AuroraRequestConfigSave();
                        AuroraShowToast("Preset updated from the active crosshair", 1.8);
                    }
                    if (AuroraSmallButton(draw, "export", ImRect(ImVec2(rowStart.x + 240.f, buttonY),
                            ImVec2(rowStart.x + 300.f, buttonY + 20.f)), "Export"))
                    {
                        std::snprintf(g_crosshairExportCode, sizeof(g_crosshairExportCode), "%s",
                            AuroraCrosshairCode(entry.preset).c_str());
                        g_crosshairExportOpen = true;
                    }
                    if (AuroraSmallButton(draw, "delete", ImRect(ImVec2(rowStart.x + 304.f, buttonY),
                            ImVec2(rowStart.x + 348.f, buttonY + 20.f)), "Delete"))
                    {
                        AuroraCrosshairDeleteSaved(i);
                        ImGui::PopID();
                        ImGui::EndGroup();
                        break;
                    }
                }
                ImGui::Dummy(ImVec2(0.f, 56.f));
                ImGui::EndGroup();
                draw->AddLine(ImVec2(rowStart.x, rowStart.y + 52.f),
                    ImVec2(rowStart.x + ImGui::GetContentRegionAvail().x, rowStart.y + 52.f),
                    AuroraToneU32(0.05f), 1.f);
                ImGui::PopID();
            }
            if (aurora_crosshair_saved_count == 0)
                ImGui::TextColored(AuroraTone(0.95f), "No saved crosshairs yet");
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
        }
        ImGui::End();
        ImGui::PopStyleColor(10);
        ImGui::PopStyleVar(6);
    }

    if (g_crosshairSaveOpen)
    {
        AuroraPushDialogStyle();
        ImGui::SetNextWindowSize(ImVec2(360.f, 0.f), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Save crosshair##AuroraSaveCrosshair", &g_crosshairSaveOpen,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Preset name");
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputTextWithHint("##presetName", "Crosshair name", g_crosshairPresetName, sizeof(g_crosshairPresetName));
            ImGui::Dummy(ImVec2(0.f, 4.f));
            if (AuroraProfileButton("Save", 150.f, true))
            {
                const int active = ImClamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1);
                AuroraCrosshairAddSaved(g_crosshairPresetName, aurora_crosshair_presets[active]);
                AuroraShowToast("Crosshair saved", 1.8);
                g_crosshairSaveOpen = false;
            }
            ImGui::SameLine();
            if (AuroraProfileButton("Cancel", 150.f))
                g_crosshairSaveOpen = false;
        }
        ImGui::End();
        AuroraPopDialogStyle();
    }

    if (g_crosshairExportOpen)
    {
        AuroraPushDialogStyle();
        ImGui::SetNextWindowSize(ImVec2(600.f, 0.f), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Crosshair code##AuroraExportCrosshair", &g_crosshairExportOpen,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
            ImGui::TextUnformatted("Share this code. It adds the crosshair to another Aurora list without changing their settings.");
            ImGui::PopTextWrapPos();
            const std::string compactExport = AuroraCompactCode(g_crosshairExportCode);
            std::snprintf(g_crosshairExportCode, sizeof(g_crosshairExportCode), "%s", compactExport.c_str());
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputText("##code", g_crosshairExportCode, sizeof(g_crosshairExportCode),
                ImGuiInputTextFlags_ReadOnly);
            ImGui::Dummy(ImVec2(0.f, 4.f));
            if (AuroraProfileButton("Copy", 150.f, true))
            {
                const std::string compact = AuroraCompactCode(g_crosshairExportCode);
                ImGui::SetClipboardText(compact.c_str());
                AuroraShowToast("Crosshair code copied", 1.6);
            }
            ImGui::SameLine();
            if (AuroraProfileButton("Close", 150.f))
                g_crosshairExportOpen = false;
        }
        ImGui::End();
        AuroraPopDialogStyle();
    }
}

void AuroraDrawCrosshairsPage(ImDrawList* draw, const ImRect& content)
{
    bool overlayEnabled = aurora_crosshair_overlay_enabled;
    bool hotkeyClicked = false;
    bool hotkeyCleared = false;
    bool stateClicked = false;
    char hotkeyText[96] = {};
    AuroraCrosshairHotkeyLabel(hotkeyText, sizeof(hotkeyText));
    AuroraPageStatusHeader(draw, content, "Crosshairs", overlayEnabled ? "On" : "Off",
        overlayEnabled ? 1 : 0, hotkeyText, aurora_crosshair_hotkey_recording,
        &hotkeyClicked, &hotkeyCleared,
        "Draws the selected crosshair over the game. It stays visible while this menu is open.",
        &stateClicked);
    if (stateClicked)
    {
        aurora_crosshair_overlay_enabled = !aurora_crosshair_overlay_enabled;
        AuroraRequestConfigSave();
    }
    if (hotkeyClicked)
    {
        if (aurora_crosshair_hotkey_recording)
            AuroraCancelCrosshairHotkeyRecording();
        else
            AuroraBeginCrosshairHotkeyRecording();
    }
    if (hotkeyCleared)
        AuroraCrosshairHotkeyClear();

    const bool narrowCrosshair = content.GetWidth() < 760.f;
    const float pad = narrowCrosshair ? 14.f : 20.f;
    const ImRect panel(ImVec2(content.Min.x, content.Min.y + kAuroraStatusHeaderHeight + 14.f), content.Max);
    AuroraCard(draw, panel, 0.74f, 16.f);

    const int active = ImClamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1);
    if (g_crosshairColorOpen && g_crosshairColorSlot != active)
        g_crosshairColorOpen = false;
    AuroraCrosshairPreset& preset = aurora_crosshair_presets[active];
    AuroraClampCrosshairPreset(preset);

    if (aurora_crosshair_screen_width <= 0 || aurora_crosshair_screen_height <= 0)
    {
        aurora_crosshair_screen_width = 1920;
        aurora_crosshair_screen_height = 1080;
    }
    const int screenWidth = ImMax(320, aurora_crosshair_screen_width);
    const int screenHeight = ImMax(200, aurora_crosshair_screen_height);

    const char* slotLabels[kAuroraCrosshairSlotCount] = {
        "Pickaxe",
        AuroraWeaponTypeName(aurora_weapon_types[0]),
        AuroraWeaponTypeName(aurora_weapon_types[1]),
        AuroraWeaponTypeName(aurora_weapon_types[2]),
        AuroraWeaponTypeName(aurora_weapon_types[3]),
        AuroraWeaponTypeName(aurora_weapon_types[4])
    };

    const float innerWidth = panel.GetWidth() - pad * 2.f;
    const float slotTop = panel.Min.y + pad;
    const float slotHeight = 44.f;
    const float slotGap = 8.f;
    const float slotWidth = (innerWidth - slotGap * (kAuroraCrosshairSlotCount - 1))
        / kAuroraCrosshairSlotCount;
    for (int slot = 0; slot < kAuroraCrosshairSlotCount; ++slot)
    {
        ImGui::PushID(slot);
        const ImRect chip(ImVec2(panel.Min.x + pad + slot * (slotWidth + slotGap), slotTop),
            ImVec2(panel.Min.x + pad + slot * (slotWidth + slotGap) + slotWidth, slotTop + slotHeight));
        ImGui::SetCursorScreenPos(chip.Min);
        ImGui::InvisibleButton("##CrosshairSlot", chip.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        const bool selected = slot == active;
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
        {
            aurora_crosshair_active_slot = slot;
            g_crosshairColorOpen = false;
        }

        const float slotHover = AuroraHoverBlend("##CrosshairSlotHover", hovered);
        const ImVec4 fill = selected ? ImLerp(AuroraControlSurface(0.72f), AuroraAccentTone(), 0.10f)
            : AuroraControlSurface(0.40f + slotHover * 0.22f);
        draw->AddRectFilled(chip.Min, chip.Max, ImGui::GetColorU32(fill), 9.f);
        draw->AddRect(chip.Min, chip.Max,
            selected ? AuroraAccentColorU32(0.42f) : AuroraToneU32(0.09f + slotHover * 0.09f),
            9.f, 0, selected ? 1.4f : 1.f);
        const bool slotEnabled = aurora_crosshair_presets[slot].enabled;
        std::string key = AuroraCrosshairBindLabel(slot);
        std::string oneLine = slotLabels[slot];
        if (!key.empty())
            oneLine += "  |  " + key;
        oneLine = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), 14.f, oneLine, slotWidth - 14.f);
        const float labelX = chip.GetCenter().x
            - AuroraTextWidth(AuroraFont(aurora_semibold_font), 14.f, oneLine.c_str()) * 0.5f;
        draw->AddText(AuroraFont(aurora_semibold_font), 14.f, ImVec2(labelX, chip.GetCenter().y - 8.5f),
            AuroraToneU32(selected ? 0.96f : slotEnabled ? 0.88f : 0.80f), oneLine.c_str());
        ImGui::PopID();
    }

    const float mainTop = slotTop + slotHeight + 12.f;
    const float mainBottom = panel.Max.y - pad;
    const float gap = narrowCrosshair ? 10.f : 12.f;
    const float previewWidth = narrowCrosshair
        ? ImClamp(innerWidth * 0.36f, 224.f, 260.f)
        : ImClamp(innerWidth * 0.40f, 260.f, 360.f);
    const ImRect preview(ImVec2(panel.Min.x + pad, mainTop),
        ImVec2(panel.Min.x + pad + previewWidth, mainBottom));
    const ImRect controls(ImVec2(preview.Max.x + gap, mainTop),
        ImVec2(panel.Max.x - pad, mainBottom));
    AuroraCard(draw, preview, 0.58f, kCardRounding);
    AuroraCard(draw, controls, 0.66f, kCardRounding);

    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, preview.Min + ImVec2(14.f, 9.f),
        AuroraToneU32(0.94f), "Live preview");
    const float effectiveWidth = preset.width > 0.f ? preset.width : preset.size;
    const float effectiveHeight = preset.height > 0.f ? preset.height : preset.size;
    char sizeText[48];
    std::snprintf(sizeText, sizeof(sizeText), "%.0f x %.0f px",
        effectiveWidth, effectiveHeight);
    const float sizeTextWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, sizeText);
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(preview.Max.x - 14.f - sizeTextWidth, preview.Min.y + 13.f),
        AuroraToneU32(0.86f), sizeText);

    const float footerTop = preview.Max.y - 88.f;
    const ImRect previewGrid(ImVec2(preview.Min.x + 12.f, preview.Min.y + 38.f),
        ImVec2(preview.Max.x - 12.f, footerTop - 10.f));
    const float cellGap = 8.f;
    const float cellW = (previewGrid.GetWidth() - cellGap) * 0.5f;
    const float cellH = (previewGrid.GetHeight() - cellGap) * 0.5f;
    static const float kPreviewZoom[4] = { 1.f, 2.f, 4.f, 8.f };
    static const char* kPreviewZoomLabel[4] = { "Actual size", "2x zoom", "4x zoom", "8x zoom" };
    for (int cell = 0; cell < 4; ++cell)
    {
        const int col = cell % 2;
        const int row = cell / 2;
        const ImRect cellRect(
            ImVec2(previewGrid.Min.x + col * (cellW + cellGap), previewGrid.Min.y + row * (cellH + cellGap)),
            ImVec2(previewGrid.Min.x + col * (cellW + cellGap) + cellW, previewGrid.Min.y + row * (cellH + cellGap) + cellH));
        draw->AddRectFilled(cellRect.Min, cellRect.Max, ImGui::GetColorU32(AuroraControlSurface(0.34f)), 8.f);
        draw->AddRect(cellRect.Min, cellRect.Max, AuroraToneU32(0.09f), 8.f, 0, 1.f);
        const ImVec2 cc = cellRect.GetCenter();
        draw->AddLine(ImVec2(cc.x - 11.f, cc.y), ImVec2(cc.x + 11.f, cc.y), AuroraToneU32(0.05f), 1.f);
        draw->AddLine(ImVec2(cc.x, cc.y - 11.f), ImVec2(cc.x, cc.y + 11.f), AuroraToneU32(0.05f), 1.f);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(cellRect.Min.x + 8.f, cellRect.Min.y + 6.f), AuroraToneU32(0.86f), kPreviewZoomLabel[cell]);
        const float zoom = kPreviewZoom[cell];
        AuroraCrosshairPreset zoomed = preset;
        zoomed.size = preset.size * zoom;
        zoomed.width = (preset.width > 0.f ? preset.width : preset.size) * zoom;
        zoomed.height = (preset.height > 0.f ? preset.height : preset.size) * zoom;
        zoomed.thickness = preset.thickness * zoom;
        zoomed.gap = preset.gap * zoom;
        zoomed.dotSize = preset.dotSize > 0.f ? preset.dotSize * zoom : 0.f;
        zoomed.outlineThickness = preset.outlineThickness * zoom;
        const float maxHalf = ImMin(cellRect.GetWidth(), cellRect.GetHeight()) * 0.44f;
        const float halfFootprint = ImMax(zoomed.width, zoomed.height) * 0.5f;
        if (halfFootprint > maxHalf)
        {
            const float fit = maxHalf / halfFootprint;
            zoomed.size *= fit;
            zoomed.width *= fit;
            zoomed.height *= fit;
            zoomed.thickness *= fit;
            zoomed.gap *= fit;
            zoomed.dotSize *= fit;
            zoomed.outlineThickness *= fit;
        }
        ImVec2 crosshairCenter(cc.x + aurora_crosshair_offset_x * zoom,
            cc.y + aurora_crosshair_offset_y * zoom);
        crosshairCenter.x = ImClamp(crosshairCenter.x, cellRect.Min.x + 10.f, cellRect.Max.x - 10.f);
        crosshairCenter.y = ImClamp(crosshairCenter.y, cellRect.Min.y + 10.f, cellRect.Max.y - 10.f);
        draw->PushClipRect(cellRect.Min + ImVec2(2.f, 2.f), cellRect.Max - ImVec2(2.f, 2.f), true);
        AuroraCrosshairDraw(draw, crosshairCenter, zoomed);
        draw->PopClipRect();
    }
    draw->AddLine(ImVec2(preview.Min.x + 14.f, footerTop),
        ImVec2(preview.Max.x - 14.f, footerTop), AuroraToneU32(0.07f), 1.f);
    std::string previewLine = slotLabels[active];
    std::string previewKey = AuroraCrosshairBindLabel(active);
    if (previewKey.empty())
        previewKey = "Unbound";
    previewLine += "  |  " + previewKey;
    const float previewLineMax = ImMax(60.f, preview.GetWidth() - 124.f);
    previewLine = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), 14.f, previewLine, previewLineMax);
    draw->AddText(AuroraFont(aurora_semibold_font), 14.f,
        ImVec2(preview.Min.x + 14.f, footerTop + 11.f),
        AuroraToneU32(preset.enabled ? 0.92f : 0.80f), previewLine.c_str());

    const char* enabledText = preset.enabled ? "Enabled" : "Off";
    const float enabledWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, enabledText);
    const ImRect weaponSwitch(ImVec2(preview.Max.x - 14.f - 34.f, footerTop + 9.f),
        ImVec2(preview.Max.x - 14.f, footerTop + 27.f));
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(weaponSwitch.Min.x - 6.f - enabledWidth, footerTop + 12.f),
        AuroraToneU32(preset.enabled ? 0.88f : 0.74f), enabledText);
    AuroraCrosshairSwitch(draw, "##WeaponCrosshair", weaponSwitch, &preset.enabled);

    const float actionTop = preview.Max.y - 44.f;
    const float actionGap = 8.f;
    const float actionWidth = (preview.GetWidth() - 28.f - actionGap * 1.f) * 0.5f;
    if (AuroraSmallButton(draw, "##OpenPresets", ImRect(ImVec2(preview.Min.x + 14.f, actionTop),
            ImVec2(preview.Min.x + 14.f + actionWidth, actionTop + 32.f)), "Presets", true))
        g_crosshairPresetsOpen = true;
    if (AuroraSmallButton(draw, "##SavePreset", ImRect(ImVec2(preview.Min.x + 14.f + actionWidth + actionGap, actionTop),
            ImVec2(preview.Max.x - 14.f, actionTop + 32.f)), "Save", true))
    {
        std::snprintf(g_crosshairPresetName, sizeof(g_crosshairPresetName), "%s %d", slotLabels[active], aurora_crosshair_saved_count + 1);
        g_crosshairSaveOpen = true;
    }

    // ---- Editor column -----------------------------------------------------
    const ImRect controlsInner(controls.Min + ImVec2(20.f, 16.f), controls.Max - ImVec2(20.f, 16.f));
    // Snap the scrolling viewport to a row boundary so the editor never shows
    // half a row at rest. Row bottoms below the style grid sit at 221, 271,
    // 321, 371, 421 and 471 px from the top of the editor.
    const float editorRawH = controlsInner.GetHeight();
    // Round 29: snap the editor to the bottom of the Color/Outline row (371)
    // or, when there is room, to the bottom of the monitor row (431). Every
    // visible row is complete and the scrolled rows start below them.
    float editorH = editorRawH >= 431.f ? 431.f : ImMin(editorRawH, 371.f);
    const ImRect editorRect(controlsInner.Min, ImVec2(controlsInner.Max.x, controlsInner.Min.y + editorH));
    ImGui::SetCursorScreenPos(editorRect.Min);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 8.f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(1.f, 1.f, 1.f, 0.06f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(1.f, 1.f, 1.f, 0.44f));
    ImGui::BeginChild("##CrosshairEditor", editorRect.GetSize(), true, 0);
    draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(editorRect.Min, editorRect.Max, true);

    const float x = controlsInner.Min.x;
    const float width = controlsInner.GetWidth() - 8.f;
    float y = controlsInner.Min.y - ImGui::GetScrollY();

    draw->AddText(AuroraFont(aurora_semibold_font), 14.f, ImVec2(x, y),
        AuroraToneU32(0.94f), "Crosshair style");
    y += 20.f;
    const float tileGap = 4.f;
    const float tileWidth4 = (width - tileGap * 3.f) / 4.f;
    const float tileHeight = 34.f;
    // Round 24: all 12 styles show in a 4 x 3 grid; Plus dot (style 2) was
    // skipped before, so one style could not be picked.
    for (int style = 0; style < kAuroraCrosshairStyleCount; ++style)
    {
        const int row = style / 4;
        const int column = style - row * 4;
        const float tileWidth = tileWidth4;
        const ImRect tile(
            ImVec2(x + column * (tileWidth + tileGap), y + row * (tileHeight + tileGap)),
            ImVec2(x + column * (tileWidth + tileGap) + tileWidth,
                y + row * (tileHeight + tileGap) + tileHeight));
        ImGui::PushID(style);
        ImGui::SetCursorScreenPos(tile.Min);
        ImGui::InvisibleButton("##CrosshairStyle", tile.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        const bool selected = preset.style == style;
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
        {
            preset.style = style;
            AuroraRequestConfigSave();
        }
        const float tileHover = AuroraHoverBlend("##CrosshairStyleHover", hovered);
        const ImVec4 fill = selected ? ImLerp(AuroraControlSurface(0.42f), AuroraAccentTone(), 0.14f)
            : AuroraControlSurface(0.30f + tileHover * 0.20f);
        draw->AddRectFilled(tile.Min, tile.Max, ImGui::GetColorU32(fill), 8.f);
        draw->AddRect(tile.Min, tile.Max,
            selected ? AuroraAccentColorU32(0.78f) : AuroraToneU32(0.13f + tileHover * 0.09f),
            8.f, 0, selected ? 1.6f : 1.f);
        AuroraCrosshairPreset mini = preset;
        mini.style = style;
        mini.size = 14.f;
        mini.width = 14.f;
        mini.height = 14.f;
        mini.thickness = 1.5f;
        mini.gap = 2.5f;
        mini.roundness = 0.f;
        mini.outline = false;
        mini.opacity = selected ? 1.f : 0.72f;
        if (style == 1)
            mini.dotSize = 5.5f;
        else if (style == 2)
            mini.dotSize = 3.f;
        else if (style == 4)
            mini.dotSize = 2.4f;
        else
            mini.dotSize = 0.f;
        AuroraCrosshairDraw(draw, ImVec2(tile.GetCenter().x, tile.Min.y + 10.5f), mini);
        const char* label = AuroraCrosshairStyleName(style);
        const float labelWidth = AuroraTextWidth(AuroraFont(small_font), 13.f, label);
        draw->AddText(AuroraFont(small_font), 13.f,
            ImVec2(tile.GetCenter().x - labelWidth * 0.5f, tile.Min.y + 18.5f),
            AuroraToneU32(selected ? 1.f : 0.90f), label);
        ImGui::PopID();
    }
    y += (tileHeight + tileGap) * 3.f + 4.f;

    auto slider = [&](const char* id, const char* label, float* value, float minValue, float maxValue,
        const char* format, const char* tip, float step)
    {
        AuroraCrosshairSliderRow(draw, id, label, value, minValue, maxValue, format, x, y, width, tip, step);
        y += 27.f;
    };

    slider("##Thickness", "Thickness", &preset.thickness, 0.5f, 16.f, "%.1f px",
        "Stroke width. Low values stay crisp; high values read like a solid reticle.", 0.5f);
    if (preset.width <= 0.f)
        preset.width = preset.size;
    if (preset.height <= 0.f)
        preset.height = preset.size;
    preset.width = ImClamp(preset.width, 4.f, 160.f);
    preset.height = ImClamp(preset.height, 4.f, 160.f);
    slider("##Width", "Horizontal size", &preset.width, 4.f, 160.f, "%.0f px",
        "Width of the crosshair footprint in screen pixels.", 1.f);
    slider("##Height", "Vertical size", &preset.height, 4.f, 160.f, "%.0f px",
        "Height of the crosshair footprint. Unlink it for wide or tall reticles.", 1.f);
    slider("##Gap", "Center gap", &preset.gap, 0.f, 60.f, "%.0f px",
        "Space left open at the center. Zero uses the automatic proportion.", 1.f);
    slider("##Dot", "Dot size", &preset.dotSize, 0.f, 20.f, "%.1f px",
        "Size of the center dot. Zero uses the automatic size.", 0.5f);
    float roundPercent = preset.roundness * 100.f;
    slider("##Round", "Corner roundness", &roundPercent, 0.f, 100.f, "%.0f%%",
        "Zero keeps sharp, square stroke ends. One gives fully round caps.", 1.f);
    preset.roundness = roundPercent / 100.f;
    float opacityPercent = preset.opacity * 100.f;
    slider("##Opacity", "Opacity", &opacityPercent, 5.f, 100.f, "%.0f%%",
        "Transparency of the drawn crosshair.", 1.f);
    preset.opacity = opacityPercent / 100.f;

    // Round 29: give Color and Outline one compact row of their own, clear
    // of the Opacity stepper above and with the swatch beside its label.
    y += 12.f;
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(x, y + 6.f),
        AuroraToneU32(0.94f), "Color");
    const float colorLabelW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, "Color");
    const ImRect colorSwatch(ImVec2(x + colorLabelW + 14.f, y + 2.f),
        ImVec2(x + colorLabelW + 14.f + 54.f, y + 30.f));
    ImGui::PushID("##CrosshairColor");
    ImGui::SetCursorScreenPos(colorSwatch.Min);
    ImGui::InvisibleButton("##Swatch", colorSwatch.GetSize());
    const bool colorHovered = ImGui::IsItemHovered();
    if (colorHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
    {
        g_crosshairColorOpen = !g_crosshairColorOpen;
        g_crosshairColorTarget = 0;
        g_crosshairColorFrame = ImGui::GetFrameCount();
        g_crosshairColorSlot = active;
        const ImVec4 resolvedColor = AuroraResolveCrosshairColor(preset.color);
        ImGui::ColorConvertRGBtoHSV(resolvedColor.x, resolvedColor.y, resolvedColor.z,
            g_crosshairPickerHue, g_crosshairPickerSaturation, g_crosshairPickerValue);
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        g_crosshairColorAnchor = ImVec2(colorSwatch.Max.x - 224.f, colorSwatch.Max.y + 7.f);
        if (g_crosshairColorAnchor.y + 190.f > display.y - 8.f)
            g_crosshairColorAnchor.y = colorSwatch.Min.y - 190.f;
        g_crosshairColorAnchor.x = ImClamp(g_crosshairColorAnchor.x, 8.f, ImMax(8.f, display.x - 232.f));
        g_crosshairColorAnchor.y = ImClamp(g_crosshairColorAnchor.y, 8.f, ImMax(8.f, display.y - 198.f));
    }
    const float swatchHover = AuroraHoverBlend("##CrosshairSwatchHover", colorHovered);
    ImVec4 visibleColor = AuroraResolveCrosshairColor(preset.color);
    visibleColor.w = preset.opacity;
    draw->AddRectFilled(colorSwatch.Min, colorSwatch.Max, ImGui::GetColorU32(visibleColor), 8.f);
    draw->AddRect(colorSwatch.Min, colorSwatch.Max,
        ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.36f + swatchHover * 0.28f)), 8.f, 0, 1.f);
    ImGui::PopID();
    // Outline sits on the same row, right aligned.
    const ImRect outlineSwitch(ImVec2(x + width - 34.f, y + 7.f),
        ImVec2(x + width, y + 25.f));
    const float outlineLabelW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, "Outline");
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(outlineSwitch.Min.x - 10.f - outlineLabelW, y + 6.f),
        AuroraToneU32(0.94f), "Outline");
    AuroraCrosshairSwitch(draw, "##OutlineSwitch", outlineSwitch, &preset.outline);
    y += 32.f;
    if (preset.outline)
    {
        slider("##OutlineThickness", "Outline thickness", &preset.outlineThickness, 0.5f, 6.f, "%.1f px",
            "Thickness of the dark edge drawn around every stroke.", 0.5f);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_body, ImVec2(x, y + 2.f),
            AuroraToneU32(0.88f), "Outline color");
        const ImRect outlineSwatch(ImVec2(x + width - 54.f, y), ImVec2(x + width, y + 28.f));
        ImGui::PushID("##OutlineColor");
        ImGui::SetCursorScreenPos(outlineSwatch.Min);
        ImGui::InvisibleButton("##Swatch", outlineSwatch.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
        {
            g_crosshairColorOpen = !g_crosshairColorOpen;
            g_crosshairColorTarget = 1;
            g_crosshairColorFrame = ImGui::GetFrameCount();
            g_crosshairColorSlot = active;
            ImGui::ColorConvertRGBtoHSV(preset.outlineColor.x, preset.outlineColor.y, preset.outlineColor.z,
                g_crosshairPickerHue, g_crosshairPickerSaturation, g_crosshairPickerValue);
            const ImVec2 display = ImGui::GetIO().DisplaySize;
            g_crosshairColorAnchor = ImVec2(outlineSwatch.Max.x - 224.f, outlineSwatch.Max.y + 7.f);
            if (g_crosshairColorAnchor.y + 190.f > display.y - 8.f)
                g_crosshairColorAnchor.y = outlineSwatch.Min.y - 190.f;
            g_crosshairColorAnchor.x = ImClamp(g_crosshairColorAnchor.x, 8.f, ImMax(8.f, display.x - 232.f));
            g_crosshairColorAnchor.y = ImClamp(g_crosshairColorAnchor.y, 8.f, ImMax(8.f, display.y - 198.f));
        }
        const float hover = AuroraHoverBlend("##OutlineSwatchHover", hovered);
        draw->AddRectFilled(outlineSwatch.Min, outlineSwatch.Max, ImGui::GetColorU32(preset.outlineColor), 8.f);
        draw->AddRect(outlineSwatch.Min, outlineSwatch.Max,
            ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.36f + hover * 0.28f)), 8.f, 0, 1.f);
        ImGui::PopID();
        y += 38.f;
    }

    draw->AddRectFilled(ImVec2(x, y + 2.f), ImVec2(x + width, y + 3.f), AuroraToneU32(0.06f), 1.f);
    y += 12.f;
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_body, ImVec2(x, y),
        AuroraToneU32(0.86f), "MONITOR");
    y += 20.f;
    const int resolutionMode = AuroraCrosshairResolutionMode(screenWidth, screenHeight);
    static bool customResolutionMode = false;
    const bool useCustomResolution = customResolutionMode || resolutionMode >= 3;
    const float segmentGap = 4.f;
    const float segmentWidth = (width - segmentGap * 3.f) / 4.f;
    const char* segmentLabels[4] = { "1080p", "1200p", "1440p", "Custom" };
    ImGui::PushID("##ResolutionSegments");
    for (int i = 0; i < 4; ++i)
    {
        ImGui::PushID(i);
        const ImRect segment(ImVec2(x + i * (segmentWidth + segmentGap), y),
            ImVec2(x + i * (segmentWidth + segmentGap) + segmentWidth, y + 24.f));
        ImGui::SetCursorScreenPos(segment.Min);
        ImGui::InvisibleButton("##res", segment.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        const bool selected = useCustomResolution ? i == 3 : i == ImClamp(resolutionMode, 0, 2);
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
        {
            if (i == 0) { aurora_crosshair_screen_width = 1920; aurora_crosshair_screen_height = 1080; customResolutionMode = false; }
            else if (i == 1) { aurora_crosshair_screen_width = 1920; aurora_crosshair_screen_height = 1200; customResolutionMode = false; }
            else if (i == 2) { aurora_crosshair_screen_width = 2560; aurora_crosshair_screen_height = 1440; customResolutionMode = false; }
            else { customResolutionMode = true; }
            AuroraRequestConfigSave();
        }
        const float segmentHover = AuroraHoverBlend("##ResolutionHover", hovered);
        draw->AddRectFilled(segment.Min, segment.Max,
            ImGui::GetColorU32(selected ? ImLerp(AuroraControlSurface(0.62f), AuroraAccentTone(), 0.10f)
                : AuroraControlSurface(0.32f + segmentHover * 0.20f)), 6.f);
        draw->AddRect(segment.Min, segment.Max,
            selected ? AuroraAccentColorU32(0.32f) : AuroraToneU32(0.08f + segmentHover * 0.10f),
            6.f, 0, 1.f);
        const float labelWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, segmentLabels[i]);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(segment.GetCenter().x - labelWidth * 0.5f, segment.Min.y + 5.f),
            AuroraToneU32(selected ? 0.90f : 0.80f + segmentHover * 0.12f), segmentLabels[i]);
        ImGui::PopID();
    }
    ImGui::PopID();
    y += 32.f;

    if (useCustomResolution)
    {
        int dimensions[2] = { screenWidth, screenHeight };
        ImGui::PushID("##CustomResolution");
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::SetNextItemWidth(width);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f, 4.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.40f)));
        if (ImGui::InputInt2("", dimensions))
        {
            aurora_crosshair_screen_width = ImClamp(dimensions[0], 320, 7680);
            aurora_crosshair_screen_height = ImClamp(dimensions[1], 200, 4320);
            AuroraRequestConfigSave();
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::PopID();
        y += 30.f;
    }

    if (AuroraSmallButton(draw, "##DetectMonitor", ImRect(ImVec2(x, y), ImVec2(x + 132.f, y + 22.f)),
            "Use my screen size", true, true))
    {
        aurora_crosshair_screen_width = ImMax(320, ::GetSystemMetrics(SM_CXSCREEN));
        aurora_crosshair_screen_height = ImMax(200, ::GetSystemMetrics(SM_CYSCREEN));
        customResolutionMode = false;
        AuroraRequestConfigSave();
        AuroraShowToast("Screen size updated", 1.6);
    }
    y += 32.f;

    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, ImVec2(x, y),
        AuroraToneU32(0.86f), "Center offset X / Y");
    const ImRect resetCenter(ImVec2(x + width - 50.f, y - 4.f), ImVec2(x + width, y + 14.f));
    ImGui::PushID("##ResetCenter");
    ImGui::SetCursorScreenPos(resetCenter.Min);
    ImGui::InvisibleButton("##reset", resetCenter.GetSize());
    const bool resetHovered = ImGui::IsItemHovered();
    if (resetHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
    {
        aurora_crosshair_offset_x = 0;
        aurora_crosshair_offset_y = 0;
        AuroraRequestConfigSave();
    }
    const float resetHover = AuroraHoverBlend("##ResetCenterHover", resetHovered);
    draw->AddRectFilled(resetCenter.Min, resetCenter.Max,
        ImGui::GetColorU32(AuroraControlSurface(0.24f + resetHover * 0.24f)), 6.f);
    draw->AddRect(resetCenter.Min, resetCenter.Max, AuroraToneU32(0.09f + resetHover * 0.11f), 6.f, 0, 1.f);
    const float resetWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, "Reset");
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(resetCenter.GetCenter().x - resetWidth * 0.5f, resetCenter.GetCenter().y - 6.5f),
        AuroraToneU32(0.84f + resetHover * 0.12f), "Reset");
    ImGui::PopID();
    int offsets[2] = { aurora_crosshair_offset_x, aurora_crosshair_offset_y };
    ImGui::PushID("##CrosshairOffset");
    ImGui::SetCursorScreenPos(ImVec2(x, y + 13.f));
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f, 4.f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.40f)));
    if (ImGui::DragInt2("", offsets, 1.f, -2048, 2048, "%d px"))
    {
        aurora_crosshair_offset_x = offsets[0];
        aurora_crosshair_offset_y = offsets[1];
        AuroraRequestConfigSave();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopID();
    y += 44.f;

    const ImRect applyButton(ImVec2(x, y), ImVec2(x + width, y + 30.f));
    if (AuroraSmallButton(draw, "##ApplyToAll", applyButton, "Apply to all weapons", true))
    {
        const AuroraCrosshairPreset source = preset;
        for (int slot = 0; slot < kAuroraCrosshairSlotCount; ++slot)
        {
            if (slot == active)
                continue;
            AuroraCrosshairPreset target = source;
            target.enabled = aurora_crosshair_presets[slot].enabled;
            aurora_crosshair_presets[slot] = target;
        }
        g_crosshairApplyTime = ImGui::GetTime();
        AuroraRequestConfigSave();
    }
    if (ImGui::GetTime() - g_crosshairApplyTime < 1.8)
    {
        const char* applied = "Applied to all weapons";
        const float appliedWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, applied);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(applyButton.GetCenter().x - appliedWidth * 0.5f, applyButton.Min.y - 14.f),
            AuroraToneU32(0.86f), applied);
    }
    y += 64.f;

    ImGui::SetCursorScreenPos(ImVec2(editorRect.Min.x, y + 8.f));
    ImGui::Dummy(ImVec2(1.f, 44.f));

    {
        // Soft cover in the card colour at the viewport edge, drawn several
        // times so it matches the card fill and no scrolled row peeks out.
        const ImU32 cover = ImGui::GetColorU32(AuroraSurface(0.66f));
        for (int pass = 0; pass < 6; ++pass)
            draw->AddRectFilled(ImVec2(editorRect.Min.x, editorRect.Max.y - 6.f),
                ImVec2(editorRect.Max.x - 8.f, editorRect.Max.y + 1.f), cover);
    }
    draw->PopClipRect();
    ImGui::EndChild();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
    draw = ImGui::GetWindowDrawList();

    AuroraDrawCrosshairColorPopup();
    AuroraDrawCrosshairPopups();
}

void AuroraDrawUndoToast()
{
    const double now = ImGui::GetTime();
    if (g_crosshairUndo.active && now >= g_crosshairUndo.until)
        g_crosshairUndo.active = false;
    if (g_profileDeleteUndo.active && now >= g_profileDeleteUndo.until)
    {
        g_profileDeleteUndo.active = false;
        g_profileDeleteUndo.text.clear();
    }
    if (!g_crosshairUndo.active && !g_profileDeleteUndo.active)
        return;

    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    float bottom = display.y - 22.f;

    auto drawBar = [&](const char* label, int secondsLeft, float width, bool hovered, const ImRect& button)
    {
        const ImVec2 size(width, 44.f);
        const ImVec2 min(display.x * 0.5f - size.x * 0.5f, bottom - size.y);
        const ImRect bar(min, min + size);
        draw->AddRectFilled(bar.Min, bar.Max, ImGui::GetColorU32(AuroraControlSurface(0.92f)), 10.f);
        draw->AddRect(bar.Min, bar.Max, AuroraAccentColorU32(0.22f), 10.f, 0, 1.f);
        char text[96];
        std::snprintf(text, sizeof(text), "%s  %ds", label, secondsLeft);
        draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(bar.Min.x + 14.f, bar.Min.y + 12.f),
            AuroraToneU32(0.88f), text);
        draw->AddRectFilled(button.Min, button.Max,
            ImGui::GetColorU32(AuroraControlSurface(hovered ? 0.62f : 0.40f)), 8.f);
        draw->AddRect(button.Min, button.Max, AuroraAccentColorU32(hovered ? 0.42f : 0.18f), 8.f, 0, 1.f);
        const float undoWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, "Undo");
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(button.GetCenter().x - undoWidth * 0.5f, button.GetCenter().y - 9.f),
            AuroraToneU32(0.94f), "Undo");
        bottom = bar.Min.y - 10.f;
    };

    if (g_profileDeleteUndo.active)
    {
        const int secondsLeft = ImMax(0, static_cast<int>(std::ceil(g_profileDeleteUndo.until - now)));
        const float textWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body,
            "Profile deleted");
        const float width = ImMax(320.f, textWidth + 150.f);
        const ImRect bar(ImVec2(display.x * 0.5f - width * 0.5f, bottom - 44.f),
            ImVec2(display.x * 0.5f + width * 0.5f, bottom));
        const ImRect undoButton(ImVec2(bar.Max.x - 84.f, bar.Min.y + 8.f), ImVec2(bar.Max.x - 10.f, bar.Max.y - 8.f));
        const bool hovered = ImGui::IsMouseHoveringRect(undoButton.Min, undoButton.Max, false);
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !g_profileDeleteUndo.text.empty())
        {
            if (AuroraWriteTextFile(g_profileDeleteUndo.path, g_profileDeleteUndo.text))
                AuroraProfileNotify("Profile restored");
            else
                AuroraProfileNotify("Could not restore the profile");
            g_profileDeleteUndo.active = false;
            g_profileDeleteUndo.text.clear();
        }
        drawBar("Profile deleted", secondsLeft, width, hovered, undoButton);
    }

    if (g_crosshairUndo.active)
    {
        const int secondsLeft = ImMax(0, static_cast<int>(std::ceil(g_crosshairUndo.until - now)));
        const float width = 320.f;
        const ImRect bar(ImVec2(display.x * 0.5f - width * 0.5f, bottom - 44.f),
            ImVec2(display.x * 0.5f + width * 0.5f, bottom));
        const ImRect undoButton(ImVec2(bar.Max.x - 84.f, bar.Min.y + 8.f), ImVec2(bar.Max.x - 10.f, bar.Max.y - 8.f));
        const bool hovered = ImGui::IsMouseHoveringRect(undoButton.Min, undoButton.Max, false);
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && aurora_crosshair_saved_count < kAuroraCrosshairSavedMax)
        {
            const int insertAt = ImClamp(g_crosshairUndo.index, 0, aurora_crosshair_saved_count);
            for (int i = aurora_crosshair_saved_count; i > insertAt; --i)
                aurora_crosshair_saved[i] = aurora_crosshair_saved[i - 1];
            aurora_crosshair_saved[insertAt] = g_crosshairUndo.entry;
            ++aurora_crosshair_saved_count;
            g_crosshairUndo.active = false;
            AuroraRequestConfigSave();
            AuroraShowToast("Crosshair restored", 1.6);
        }
        drawBar("Crosshair deleted", secondsLeft, width, hovered, undoButton);
    }
}

static std::string AuroraDragKeyLabel(int virtualKey)
{
    switch (virtualKey)
    {
    case 0: return "Not set";
    case VK_LSHIFT: return "Left Shift";
    case VK_RSHIFT: return "Right Shift";
    case VK_LCONTROL: return "Left Ctrl";
    case VK_RCONTROL: return "Right Ctrl";
    case VK_LMENU: return "Left Alt";
    case VK_RMENU: return "Right Alt";
    case VK_PAUSE: return "Pause";
    case VK_SNAPSHOT: return "Print Screen";
    case VK_SCROLL: return "Scroll Lock";
    case VK_CAPITAL: return "Caps Lock";
    case VK_NUMLOCK: return "Num Lock";
    case VK_INSERT: return "Insert";
    case VK_DELETE: return "Delete";
    case VK_HOME: return "Home";
    case VK_END: return "End";
    case VK_PRIOR: return "Page Up";
    case VK_NEXT: return "Page Down";
    case VK_LEFT: return "Left";
    case VK_RIGHT: return "Right";
    case VK_UP: return "Up";
    case VK_DOWN: return "Down";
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
    const UINT scan = ::MapVirtualKeyW(static_cast<UINT>(virtualKey), MAPVK_VK_TO_VSC_EX);
    LONG keyData = static_cast<LONG>((scan & 0xFFu) << 16);
    if (scan & 0xE000u)
        keyData |= 1 << 24;
    wchar_t name[64] = {};
    if (scan != 0 && ::GetKeyNameTextW(keyData, name, 64) > 0)
    {
        char utf8[128] = {};
        if (::WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, sizeof(utf8), nullptr, nullptr) > 0)
            return utf8;
    }
    char fallback[24] = {};
    std::snprintf(fallback, sizeof(fallback), "Key %d", virtualKey);
    return fallback;
}

static int AuroraDragBindRow(int action)
{
    return action == 0 ? 6 : 5; // Building Edit, Select Building Edit
}

// Engine bind codes (virtual keys or 1001..1007) need a label function that
// knows about mouse buttons and wheel notches; the keyboard label helper shows
// those as bogus keys.
static std::string AuroraDragBindDisplay(int code)
{
    if (code <= 0)
        return "Unbound";
    switch (code)
    {
    case kAuroraDragMouseLeft: return "LMB";
    case kAuroraDragMouseRight: return "RMB";
    case kAuroraDragMouseMiddle: return "MMB";
    case kAuroraDragMouse4: return "M4";
    case kAuroraDragMouse5: return "M5";
    case kAuroraDragMouseWheelUp: return "Wheel Up";
    case kAuroraDragMouseWheelDown: return "Wheel Down";
    default: break;
    }
    return AuroraDragKeyLabel(code);
}

static std::string AuroraDragBindLabel(int code, bool confirmFallback)
{
    // A cleared Keybinds slot is really Unbound. Showing F or P here made the
    // macro look bound even when the engine had no key to press.
    (void)confirmFallback;
    if (code == 0)
        return "Unbound";
    const std::string label = AuroraBindText(code);
    return label.empty() ? "Not set" : label;
}

static int g_dragBindMenu = -1;
static int g_dragBindMenuFrame = 0;
static double g_dragBindMenuOpened = 0.0;
static ImVec2 g_dragBindMenuAnchor(0.f, 0.f);

void AuroraCloseDragBindMenu()
{
    g_dragBindMenu = -1;
}

static void AuroraDrawDragBindMenu(const ImRect& content)
{
    if (g_dragBindMenu < 0)
        return;

    const int action = g_dragBindMenu;
    const int row = AuroraDragBindRow(action);
    const int selected = action == 0 ? AuroraDragMacroTriggerSlot() : AuroraDragMacroConfirmSlot();
    const float width = 246.f;
    const float height = 118.f;
    const ImVec2 bindDisplay = ImGui::GetIO().DisplaySize;
    float x = ImFloor((bindDisplay.x - width) * 0.5f);
    float y = ImFloor((bindDisplay.y - height) * 0.5f - 18.f);
    const float t = static_cast<float>(ImClamp((ImGui::GetTime() - g_dragBindMenuOpened) / 0.12, 0.0, 1.0));
    y += (1.f - t) * 5.f;

    AuroraDrawPopupBackdrop();
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
    ImGui::PushStyleColor(ImGuiCol_Border, AuroraAccentColorU32(0.20f + 0.12f * t));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;

    bool windowHovered = false;
    if (ImGui::Begin("##AuroraDragBindMenu", nullptr, flags))
    {
        windowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        ImDrawList* menuDraw = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetWindowPos();
        menuDraw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, origin + ImVec2(14.f, 11.f),
            AuroraToneU32(0.84f), action == 0 ? "Edit key" : "Confirm key");

        for (int slot = 0; slot < 2; ++slot)
        {
            const int code = aurora_keybind_codes[row][slot];
            const ImRect rowRect(origin + ImVec2(8.f, 32.f + slot * 38.f),
                origin + ImVec2(width - 8.f, 66.f + slot * 38.f));
            ImGui::PushID(slot);
            ImGui::SetCursorScreenPos(rowRect.Min);
            ImGui::InvisibleButton("##bind", rowRect.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (hovered && ImGui::IsItemClicked())
            {
                if (action == 0)
                    AuroraDragMacroSetTriggerSlot(slot);
                else
                    AuroraDragMacroSetConfirmSlot(slot);
                AuroraRequestConfigSave();
                g_dragBindMenu = -1;
            }
            const bool active = selected == slot;
            if (active)
                menuDraw->AddRectFilled(rowRect.Min, rowRect.Max, AuroraAccentColorU32(0.08f), aurora_radius_control);
            else if (hovered)
                menuDraw->AddRectFilled(rowRect.Min, rowRect.Max, AuroraToneU32(0.045f), aurora_radius_control);
            if (active)
                menuDraw->AddRect(rowRect.Min, rowRect.Max, AuroraAccentColorU32(0.26f), aurora_radius_control, 0, 1.f);
            if (active)
                menuDraw->AddCircleFilled(ImVec2(rowRect.Min.x + 12.f, rowRect.GetCenter().y),
                    2.6f, AuroraAccentColorU32(0.82f), 10);

            menuDraw->AddText(AuroraFont(small_font), aurora_font_body,
                ImVec2(rowRect.Min.x + 21.f, rowRect.GetCenter().y - 8.f),
                AuroraToneU32(code == 0 ? 0.86f : 0.90f), slot == 0 ? "Bind 1" : "Bind 2");

            const ImRect cap(ImVec2(rowRect.Max.x - 106.f, rowRect.Min.y + 4.f),
                ImVec2(rowRect.Max.x - 8.f, rowRect.Max.y - 4.f));
            menuDraw->AddRectFilled(cap.Min, cap.Max, ImGui::GetColorU32(AuroraControlSurface(0.46f)), 8.f);
            menuDraw->AddRect(cap.Min, cap.Max, AuroraToneU32(0.10f), 8.f, 0, 1.f);
            const std::string label = code == 0 ? "Unbound" : AuroraDragBindLabel(code, action == 1);
            const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                label, cap.GetWidth() - 12.f);
            const float labelWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, fitted.c_str());
            menuDraw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                ImVec2(cap.GetCenter().x - labelWidth * 0.5f, cap.GetCenter().y - 7.f),
                AuroraToneU32(code == 0 ? 0.86f : 0.92f), fitted.c_str());
            ImGui::PopID();
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            g_dragBindMenu = -1;
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);

    if (g_dragBindMenu >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
        && ImGui::GetFrameCount() > g_dragBindMenuFrame + 1 && !windowHovered)
        g_dragBindMenu = -1;
}

static std::string AuroraUtilityBindName(int code);
static void AuroraDrawUtilityChip(ImDrawList* draw, const ImRect& chip, const std::string& label,
    bool warning, bool accent);


void AuroraEditStyleApplyPendingToggle()
{
    if (!AuroraDragMacroConsumeEditStyleToggle())
        return;
    if (g_editStyleActive)
    {
        g_editStyleActive = false; AuroraDragMacroSetEditStyleMode(false);
        AuroraAudioSetCuesSuppressed(true);
        AuroraDragMacroSetEnabled(false);
        AuroraAudioSetCuesSuppressed(false);
        AuroraAudioCue(AuroraSoundFeatureEditStyle, false);
    }
    else
    {
        g_editStyleActive = true; AuroraDragMacroSetEditStyleMode(true);
        AuroraAudioSetCuesSuppressed(true);
        AuroraDragMacroSetEnabled(true);
        AuroraAudioSetCuesSuppressed(false);
        AuroraAudioCue(AuroraSoundFeatureEditStyle, true);
    }
    AuroraRequestConfigSave();
}

static ImVec4 AuroraSoftGreen()
{
    // Round 27: white/grey status tone, no green fill.
    return ImVec4(0.93f, 0.93f, 0.95f, 1.f);
}

static void AuroraDrawEditStylePageBody(ImDrawList* draw, const ImRect& content)
{
    AuroraEditStyleApplyPendingToggle();

    const bool enabled = AuroraDragMacroEnabled() && g_editStyleActive;
    const int mode = AuroraDragMacroMode();
    const std::string hotkey = AuroraDragKeyLabel(AuroraDragMacroHotkey(kAuroraDragHotkeyEditStyle));
    const bool triggerMissing = AuroraDragMacroTriggerCode() <= 0;
    const bool confirmMissing = AuroraDragMacroConfirmCode() <= 0;
    const int prefixCode = mode == 2 ? AuroraDragMacroPickaxeCode()
        : mode == 3 ? AuroraDragMacroShotgunCode()
        : mode == 4 ? AuroraDragMacroSprintCode() : 0;
    const bool prefixMissing = mode >= 2 && prefixCode <= 0;
    const bool blocked = triggerMissing || prefixMissing;
    bool hotkeyClicked = false;
    bool hotkeyCleared = false;
    bool stateClicked = false;
    AuroraPageStatusHeader(draw, content, "Edit Style",
        !enabled ? "Off" : blocked ? "No bind" : "On", !enabled ? 0 : blocked ? 3 : 1,
        hotkey.c_str(), aurora_drag_hotkey_recording == kAuroraDragHotkeyEditStyle,
        &hotkeyClicked, &hotkeyCleared, "", &stateClicked);
    if (stateClicked)
    {
        if (enabled)
        {
            g_editStyleActive = false; AuroraDragMacroSetEditStyleMode(false);
            AuroraAudioSetCuesSuppressed(true);
            AuroraDragMacroSetEnabled(false);
            AuroraAudioSetCuesSuppressed(false);
            AuroraAudioCue(AuroraSoundFeatureEditStyle, false);
        }
        else
        {
            g_editStyleActive = true; AuroraDragMacroSetEditStyleMode(true);
            if (AuroraDragMacroMode() < 2)
                AuroraDragMacroSetMode(2);
            AuroraAudioSetCuesSuppressed(true);
            AuroraDragMacroSetEnabled(true);
            AuroraAudioSetCuesSuppressed(false);
            AuroraAudioCue(AuroraSoundFeatureEditStyle, true);
        }
        AuroraRequestConfigSave();
    }
    if (hotkeyClicked)
    {
        if (aurora_drag_hotkey_recording == kAuroraDragHotkeyEditStyle)
            AuroraCancelDragHotkeyRecording();
        else
            AuroraBeginDragHotkeyRecording(kAuroraDragHotkeyEditStyle);
    }
    if (hotkeyCleared)
    {
        AuroraDragMacroSetHotkey(kAuroraDragHotkeyEditStyle, 0);
        AuroraRequestConfigSave();
    }

    // Round 30: compact padding at 900x680, fixed top, and a Sequence card
    // that grows with the spare height, so no dead band sits above or below.
    const float bodyBottom = content.Max.y;
    const float stackTop = content.Min.y + kAuroraStatusHeaderHeight + 16.f;
    const bool compactStyle = (bodyBottom - stackTop) < 500.f;
    const float pad = compactStyle ? 14.f : 20.f;
    const float gap = compactStyle ? 12.f : 16.f;
    const float top = stackTop;
    const std::string buildName = triggerMissing ? "Unbound" : AuroraUtilityBindName(AuroraDragMacroTriggerCode());

    const float blockAHeight = 70.f;
    const float blockBHeight = 150.f;
    const float styleHeight = 56.f;
    const float blockGap = 16.f;

    auto drawBuildingBlock = [&](float bx, float by, float bw)
    {
        draw->AddText(AuroraFont(small_font), 14.f, ImVec2(bx, by),
            AuroraToneU32(0.94f), "Building edit");
        const float boxW = ImClamp(bw * 0.30f, 220.f, 340.f);
        const ImRect keyBox(ImVec2(bx, by + 26.f), ImVec2(bx + boxW, by + 26.f + 44.f));
        const bool hasKey = !triggerMissing;
        draw->AddRectFilled(keyBox.Min, keyBox.Max,
            AuroraControlU32(0.40f), aurora_radius_control);
        draw->AddRect(keyBox.Min, keyBox.Max,
            hasKey ? AuroraAccentColorU32(0.62f) : AuroraToneU32(0.22f),
            aurora_radius_control, 0, hasKey ? 1.4f : 1.f);
        if (hasKey)
        {
            const float nameW = AuroraTextWidth(AuroraFont(aurora_semibold_font), 18.f,
                buildName.c_str());
            draw->AddText(AuroraFont(aurora_semibold_font), 18.f,
                ImVec2(keyBox.GetCenter().x - nameW * 0.5f, keyBox.GetCenter().y - 11.f),
                AuroraToneU32(0.96f), buildName.c_str());
        }
        else
        {
            const char* hint = "Unbound";
            const float hintW = AuroraTextWidth(AuroraFont(small_font), 14.f, hint);
            draw->AddText(AuroraFont(small_font), 14.f,
                ImVec2(keyBox.GetCenter().x - hintW * 0.5f, keyBox.GetCenter().y - 9.5f),
                AuroraToneU32(0.90f), hint);
        }
    };

    static const char* styleNames[4] = { "Normal", "Pickaxe Pullout", "Shotgun Pullout", "Sprint Edit" };
    auto drawStyleBlock = [&](float bx, float by, float bw)
    {
        draw->AddText(AuroraFont(small_font), 14.f, ImVec2(bx, by),
            AuroraToneU32(0.94f), "Style");
        const float styleGapX = 10.f;
        const float styleGapY = 10.f;
        const float styleWidth = (bw - styleGapX) * 0.5f;
        for (int index = 0; index < 4; ++index)
        {
            const int styleCol = index % 2;
            const int styleRow = index / 2;
            const float styleX = bx + styleCol * (styleWidth + styleGapX);
            const float styleY = by + 28.f + styleRow * (styleHeight + styleGapY);
            const ImRect box(ImVec2(styleX, styleY), ImVec2(styleX + styleWidth, styleY + styleHeight));
            const bool selected = mode == index + 1;
            ImGui::PushID(910 + index);
            ImGui::SetCursorScreenPos(box.Min);
            ImGui::InvisibleButton("##style", box.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            const float sel = AuroraAnimatedValue(ImGui::GetID("##styleSel"), selected ? 1.f : 0.f, 16.f);
            const float hov = AuroraHoverBlend("##styleHover", hovered);
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
            {
                AuroraDragMacroSetMode(index + 1);
                AuroraRequestConfigSave();
            }
            ImVec4 fill = AuroraControlSurface(0.34f + hov * 0.10f);
            fill = ImLerp(fill, AuroraAccentTone(), 0.10f * sel);
            draw->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(fill), aurora_radius_control);
            draw->AddRect(box.Min, box.Max,
                selected ? AuroraAccentColorU32(0.70f)
                    : AuroraToneU32(0.16f + hov * 0.10f),
                aurora_radius_control, 0, 1.f);
            const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), 15.f,
                styleNames[index], box.GetWidth() - 12.f);
            const float labelWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), 15.f, fitted.c_str());
            const ImVec2 labelExtent = AuroraFont(aurora_semibold_font)->CalcTextSizeA(15.f, FLT_MAX, 0.f, fitted.c_str());
            draw->AddText(AuroraFont(aurora_semibold_font), 15.f,
                ImVec2(box.GetCenter().x - labelWidth * 0.5f, box.GetCenter().y - labelExtent.y * 0.5f),
                selected ? AuroraToneU32(0.98f) : AuroraToneU32(0.90f + hov * 0.08f), fitted.c_str());
            if (selected)
            {
                const ImVec2 checkCenter(box.Max.x - 16.f, box.Min.y + 16.f);
                draw->AddCircleFilled(checkCenter, 8.f, AuroraAccentColorU32(0.92f), 16);
                const ImVec2 c = checkCenter;
                draw->AddLine(ImVec2(c.x - 3.6f, c.y + 0.2f), ImVec2(c.x - 1.0f, c.y + 2.8f),
                    IM_COL32(10, 10, 12, 235), 1.7f);
                draw->AddLine(ImVec2(c.x - 1.0f, c.y + 2.8f), ImVec2(c.x + 3.8f, c.y - 2.8f),
                    IM_COL32(10, 10, 12, 235), 1.7f);
            }
            ImGui::PopID();
        }
    };

    const int triggerCode = AuroraDragMacroTriggerCode();
    const int confirmCode = AuroraDragMacroConfirmCode();
    const std::string prefixName = prefixCode > 0
        ? AuroraUtilityBindName(prefixCode) : "Click to set key";
    const std::string triggerName = triggerMissing ? "Click to set key" : AuroraUtilityBindName(triggerCode);
    const std::string confirmName = confirmMissing ? "Click to set key" : AuroraUtilityBindName(confirmCode);
    struct StyleStep { std::string name; bool missing; int action; };
    std::vector<StyleStep> steps;
    if (mode >= 2)
        steps.push_back({ prefixName, mode >= 2 && prefixCode <= 0, 0 });
    steps.push_back({ triggerName, triggerMissing, 1 });
    const int styleIndex = ImClamp(mode - 1, 0, 3);

    const float seqChipH = 64.f;
    const float seqTitleH = AuroraFont(aurora_tiny_font)->CalcTextSizeA(13.f, FLT_MAX, 0.f, "Sequence").y;
    auto drawSequenceCard = [&](const ImRect& seqCard)
    {
        AuroraCard(draw, seqCard, 0.86f, kCardRounding);
        const float sx = seqCard.Min.x + pad;
        const float sw = seqCard.GetWidth() - pad * 2.f;
        draw->AddText(AuroraFont(aurora_tiny_font), 14.f, ImVec2(sx, seqCard.Min.y + pad),
            AuroraToneU32(0.97f), "Sequence");
        char stepCountLabel[24] = {};
        std::snprintf(stepCountLabel, sizeof(stepCountLabel), static_cast<int>(steps.size()) == 1 ? "1 step" : "%d steps", static_cast<int>(steps.size()));
        const float titleW = AuroraTextWidth(AuroraFont(aurora_tiny_font), 14.f, "Sequence");
        draw->AddText(AuroraFont(aurora_tiny_font), 14.f,
            ImVec2(sx + titleW + 8.f, seqCard.Min.y + pad),
            AuroraToneU32(0.97f), stepCountLabel);
        char styleBadge[64] = {};
        std::snprintf(styleBadge, sizeof(styleBadge), "Style: %s", styleNames[styleIndex]);
        const float badgeW = AuroraTextWidth(AuroraFont(aurora_tiny_font), 14.f, styleBadge);
        draw->AddText(AuroraFont(aurora_tiny_font), 14.f,
            ImVec2(seqCard.Max.x - pad - badgeW, seqCard.Min.y + pad),
            AuroraToneU32(0.97f), styleBadge);

        const float chipGap = 56.f;
        const int stepCount = static_cast<int>(steps.size());
        float chipWidth = (sw - chipGap * (stepCount - 1)) / ImMax(1, stepCount);
        if (stepCount == 1)
            chipWidth = ImMin(chipWidth, 340.f);
        const float nodesTop = seqCard.Min.y + pad + seqTitleH + 12.f;
        const float nodesAvail = ImMax(seqChipH, (seqCard.Max.y - pad) - nodesTop);
        // Round 23: the sequence chips grow with the card, so the tall wide
        // card at 1280x760 has no large dead band above or below the row.
        const float chipH = seqChipH;
        const float nodesY = nodesTop + ImMax(0.f, (nodesAvail - chipH) * 0.5f);
        float cursorX = sx + (stepCount == 1 ? (sw - chipWidth) * 0.5f : 0.f);
        ImRect previous;
        for (int index = 0; index < stepCount; ++index)
        {
            const ImRect chip(ImVec2(cursorX, nodesY), ImVec2(cursorX + chipWidth, nodesY + chipH));
            if (index > 0)
            {
                const float midY = nodesY + chipH * 0.5f;
                const float midX = previous.Max.x + chipGap * 0.5f;
                draw->AddLine(ImVec2(previous.Max.x + 6.f, midY), ImVec2(chip.Min.x - 9.f, midY),
                    AuroraToneU32(0.30f), 1.f);
                draw->AddTriangleFilled(ImVec2(chip.Min.x - 10.f, midY - 4.f),
                    ImVec2(chip.Min.x - 10.f, midY + 4.f), ImVec2(chip.Min.x - 3.f, midY),
                    AuroraToneU32(0.44f));
                AuroraDrawSequenceTransition(draw, AuroraSeqEditStyle, index - 1,
                    ImVec2(midX, midY), chipGap);
            }
            ImGui::PushID(950 + index);
            ImGui::SetCursorScreenPos(chip.Min);
            ImGui::InvisibleButton("##styleStep", chip.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
                ImGui::OpenPopup("##styleSlot");
            const float hover = AuroraHoverBlend("##styleStepHover", hovered);
            const int action = steps[index].action;
            const int stepCode = action == 0 ? prefixCode : action == 1 ? triggerCode : confirmCode;
            const bool stepConflict = !steps[index].missing && stepCode > 0 && AuroraBindCodeConflict(stepCode);
            draw->AddRectFilled(chip.Min, chip.Max,
                stepConflict ? ImGui::GetColorU32(ImVec4(0.27f, 0.27f, 0.27f, 0.62f))
                    : AuroraControlU32(0.34f + hover * 0.12f), aurora_radius_control);
            draw->AddRect(chip.Min, chip.Max,
                stepConflict ? ImGui::GetColorU32(ImVec4(0.6f, 0.6f, 0.6f, 0.60f + 0.26f * AuroraPulse(3.6f)))
                    : steps[index].missing ? AuroraToneU32(0.20f + hover * 0.12f)
                    : AuroraToneU32(0.10f + hover * 0.12f),
                aurora_radius_control, 0, stepConflict ? 1.4f : 1.f);
            const float fittedSize = steps[index].missing ? 14.f : 18.f;
            ImFont* fittedFont = steps[index].missing ? AuroraFont(small_font) : AuroraFont(small_font);
            const std::string fitted = AuroraCrosshairFitText(fittedFont, fittedSize,
                steps[index].name, chip.GetWidth() - 16.f);
            const float labelWidth = AuroraTextWidth(fittedFont, fittedSize, fitted.c_str());
            const float labelY = steps[index].missing ? chip.GetCenter().y - 9.5f : chip.GetCenter().y - 11.f;
            draw->AddText(fittedFont, fittedSize,
                ImVec2(chip.GetCenter().x - labelWidth * 0.5f, labelY),
                steps[index].missing ? AuroraToneU32(0.86f)
                    : stepConflict ? ImGui::GetColorU32(ImVec4(0.78f, 0.78f, 0.78f, 0.96f))
                    : AuroraToneU32(0.86f), fitted.c_str());
            {
                const int current = action == 0 ? AuroraDragMacroPrefixSlot()
                    : action == 1 ? AuroraDragMacroTriggerSlot() : AuroraDragMacroConfirmSlot();
                const int row = action == 0
                    ? (mode == 2 ? 13 : mode == 3 ? AuroraWeaponRowForType(1) : 9)
                    : action == 1 ? 6 : 5;
                std::vector<std::string> slotLabels;
                std::vector<bool> slotConflicts;
                for (int slot = 0; slot < 2; ++slot)
                {
                    const int code = aurora_keybind_codes[row][slot];
                    const std::string key = code != 0 ? AuroraBindText(code) : "Unbound";
                    slotLabels.push_back(std::string("Bind ") + (slot == 0 ? "1" : "2") + "   " + key);
                    slotConflicts.push_back(AuroraBindCodeConflict(code));
                }
                int chosen = -1;
                if (AuroraDrawBindSlotSelector("##styleSlot", slotLabels, slotConflicts, current, &chosen))
                {
                    if (action == 0)
                        AuroraDragMacroSetPrefixSlot(chosen);
                    else if (action == 1)
                        AuroraDragMacroSetTriggerSlot(chosen);
                    else
                        AuroraDragMacroSetConfirmSlot(chosen);
                    AuroraRequestConfigSave();
                }
            }
            ImGui::PopID();
            previous = chip;
            cursorX = chip.Max.x + chipGap;
        }
    };

    const float leftH = pad + blockAHeight + blockGap + blockBHeight + pad;
    const float baseSeqH = pad + seqTitleH + 12.f + seqChipH + pad;
    const float styleFree = ImMax(0.f, (bodyBottom - 8.f) - (top + leftH + gap + baseSeqH));
    const float seqCardH = baseSeqH + ImMin(styleFree, 72.f);
    {
        const ImRect leftCard(ImVec2(content.Min.x, top),
            ImVec2(content.Max.x, top + leftH));
        AuroraCard(draw, leftCard, 0.86f, kCardRounding);
        const float lx = leftCard.Min.x + pad;
        const float lw = leftCard.GetWidth() - pad * 2.f;
        float y = leftCard.Min.y + pad;
        drawBuildingBlock(lx, y, lw);
        y += blockAHeight + blockGap;
        drawStyleBlock(lx, y, lw);
        const float seqTop = leftCard.Max.y + gap;
        if (bodyBottom - seqTop < seqCardH)
            return;
        const ImRect seqCard(ImVec2(content.Min.x, seqTop), ImVec2(content.Max.x, seqTop + seqCardH));
        drawSequenceCard(seqCard);
    }
}

void AuroraDrawEditStylePage(ImDrawList* draw, const ImRect& content)
{
    constexpr float kSoundBarSpace = 58.f;
    ImRect body = content;
    body.Max.y = ImMax(body.Min.y + 140.f, body.Max.y - kSoundBarSpace);
    AuroraDrawEditStylePageBody(draw, body);
    const ImRect soundBar(ImVec2(content.Min.x, content.Max.y - 50.f), content.Max);
    AuroraDrawFeatureSoundBar(draw, soundBar, AuroraSeqEditStyle);
}

static float g_aurora_drag_edit_scroll = 0.f;

static void AuroraDrawDragEditPageBody(ImDrawList* draw, const ImRect& content)
{
    const bool macroEnabled = AuroraDragMacroEnabled();
    const bool enabled = macroEnabled && !g_editStyleActive;
    const std::string toggleKey = AuroraDragKeyLabel(AuroraDragMacroHotkey(kAuroraDragHotkeyToggle));
    const bool paused = AuroraDragMacroPausedByMenu();
    const bool holding = AuroraDragMacroTriggerHeld();
    const int mode = AuroraDragMacroMode();
    const bool missingModeBind = mode == 2 ? AuroraDragMacroPickaxeCode() <= 0
        : mode == 3 ? AuroraDragMacroShotgunCode() <= 0
        : mode == 4 ? AuroraDragMacroSprintCode() <= 0 : false;
    const bool missingTriggerBind = AuroraDragMacroTriggerCode() <= 0;
    const bool missingConfirmBind = AuroraDragMacroConfirmCode() <= 0;
    const bool missingBind = missingTriggerBind || missingConfirmBind;
    const bool blocked = missingBind || missingModeBind;
    const bool keyboardHookOk = AuroraDragMacroKeyboardHookActive();
    const bool mouseHookOk = AuroraDragMacroMouseHookActive();
    const char* stateText = !enabled ? "Off"
        : blocked ? "No bind"
        : paused ? "Paused" : "On";
    const int stateKind = !enabled ? 0 : blocked ? 3 : paused ? 2 : 1;
    bool hotkeyClicked = false;
    bool hotkeyCleared = false;
    bool stateClicked = false;
    AuroraPageStatusHeader(draw, content, "Drag Edit", stateText, stateKind, toggleKey.c_str(),
        aurora_drag_hotkey_recording == kAuroraDragHotkeyToggle, &hotkeyClicked, &hotkeyCleared,
        missingBind
            ? (missingTriggerBind
                ? "Building Edit is unbound on the Keybinds page, so Drag Edit cannot run."
                : "Select Building Edit is unbound on the Keybinds page, so Drag Edit cannot run.")
            : missingModeBind
                ? "This mode needs its Pickaxe or Shotgun bind on the Keybinds page before it can run."
                : "Drag Edit watches the trigger bind and plays the sequence. Click here or use the hotkey to enable it.",
        &stateClicked);
    if (stateClicked)
    {
        if (enabled)
        {
            if (g_editStyleActive)
            {
                g_editStyleActive = false; AuroraDragMacroSetEditStyleMode(false);
                AuroraAudioCue(AuroraSoundFeatureEditStyle, false);
            }
            AuroraDragMacroSetEnabled(false);
        }
        else
        {
            g_editStyleActive = false; AuroraDragMacroSetEditStyleMode(false);
            AuroraDragMacroSetEnabled(true);
        }
        AuroraRequestConfigSave();
    }
    if (hotkeyClicked)
    {
        if (aurora_drag_hotkey_recording == kAuroraDragHotkeyToggle)
            AuroraCancelDragHotkeyRecording();
        else
            AuroraBeginDragHotkeyRecording(kAuroraDragHotkeyToggle);
    }
    if (hotkeyCleared)
    {
        AuroraDragMacroSetHotkey(kAuroraDragHotkeyToggle, 0);
        AuroraRequestConfigSave();
    }

    // Round 30: compact card padding at 900x680 so the Sequence card and its
    // badges clear the footer by the same 16 px inset as other tabs. Spare
    // height at full and mid grows the Sequence card instead of leaving a
    // dead band under it.
    const bool compactDrag = content.GetHeight() < 610.f;
    const float pad = compactDrag ? 12.f : 20.f;
    const float gap = compactDrag ? 10.f : 16.f;
    const float seqChipHgt = compactDrag ? 40.f : 44.f;
    const float seqInset = compactDrag ? 10.f : 12.f;
    const float seqMidGap = compactDrag ? 6.f : 8.f;
    const float seqTitleHeight = AuroraFont(aurora_section_font)->CalcTextSizeA(aurora_font_label, FLT_MAX, 0.f, "Sequence").y;
    const float dragSeqH = seqInset + seqTitleHeight + seqMidGap + seqChipHgt + seqInset;
    const float dragModeH = pad + 28.f + 44.f + 8.f + 68.f + 10.f + 40.f + 14.f + 12.f + 40.f + 40.f + pad;
    const float dragBaseTop = content.Min.y + kAuroraStatusHeaderHeight + 4.f - g_aurora_drag_edit_scroll;
    const float dragTargetBottom = content.Max.y - 8.f;
    const float dragFree = ImMax(0.f, dragTargetBottom - dragBaseTop - (dragModeH + gap + dragSeqH));
    const float dragTopOffset = ImMin(14.f, dragFree * 0.5f);
    const float top = dragBaseTop + dragTopOffset;
    const float dragSeqExtra = ImClamp(dragFree - dragTopOffset, 0.f, 44.f);
    const float modeCardH = dragModeH;
    const float topCardH = modeCardH;
    float leftWidth = ImClamp(content.GetWidth() * 0.50f, 286.f, 520.f);
    leftWidth = ImMin(leftWidth, ImMax(286.f, content.GetWidth() - gap - 318.f));
    const ImRect leftCard(ImVec2(content.Min.x, top), ImVec2(content.Min.x + leftWidth, top + modeCardH));
    const ImRect hotkeyCard(ImVec2(leftCard.Max.x + gap, top), ImVec2(content.Max.x, top + topCardH));
    AuroraCard(draw, leftCard);
    AuroraCard(draw, hotkeyCard);

    const float x = leftCard.Min.x + pad;
    const float w = leftCard.GetWidth() - pad * 2.f;

    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(x, leftCard.Min.y + pad - 2.f),
        AuroraToneU32(0.94f), "Mode");
    const float modeTop = leftCard.Min.y + pad + 28.f;
    const ImRect modeRect(ImVec2(x, modeTop), ImVec2(x + w, modeTop + 44.f));
    draw->AddRectFilled(modeRect.Min, modeRect.Max, ImGui::GetColorU32(AuroraControlSurface(0.40f)), 10.f);
    draw->AddRect(modeRect.Min, modeRect.Max, AuroraToneU32(0.09f), 10.f, 0, 1.f);
    static const char* modeLabels[4] = { "Normal", "Pickaxe", "Shotgun", "Sprint" };
    const float segmentWidth = (modeRect.GetWidth() - 4.f) / 4.f;
    ImGui::PushID("##DragMode");
    const float selection = AuroraAnimatedValue(ImGui::GetID("##selection"), static_cast<float>(mode - 1), 15.f);
    const float thumbX = modeRect.Min.x + 2.f + selection * segmentWidth;
    const ImRect thumb(ImVec2(thumbX, modeRect.Min.y + 2.f),
        ImVec2(thumbX + segmentWidth - 2.f, modeRect.Max.y - 2.f));
    draw->AddRectFilled(thumb.Min, thumb.Max, AuroraAccentColorU32(0.10f), aurora_radius_control);
    draw->AddRect(thumb.Min, thumb.Max, AuroraAccentColorU32(0.30f), aurora_radius_control, 0, 1.f);
    for (int index = 0; index < 4; ++index)
    {
        ImGui::PushID(index);
        const ImRect segment(ImVec2(modeRect.Min.x + 2.f + index * segmentWidth, modeRect.Min.y + 2.f),
            ImVec2(modeRect.Min.x + 2.f + (index + 1) * segmentWidth - 2.f, modeRect.Max.y - 2.f));
        ImGui::SetCursorScreenPos(segment.Min);
        ImGui::InvisibleButton("##mode", segment.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        const float closeness = ImClamp(1.f - std::fabs(selection - static_cast<float>(index)), 0.f, 1.f);
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const char* tips[4] = {
                "Normal: the edit key behaves like a normal drag.",
                "Pickaxe: taps the Pickaxe bind from Keybinds before the drag.",
                "Shotgun: taps the slot marked Shotgun in Keybinds before the drag.",
                "Sprint: taps the Sprint bind from Keybinds before the drag."
            };
            AuroraSetTip(tips[index]);
        }
        if (ImGui::IsItemClicked())
            AuroraDragMacroSetMode(index + 1);
        if (hovered && closeness < 0.5f)
            draw->AddRectFilled(segment.Min, segment.Max, AuroraToneU32(0.05f), 8.f);
        const float labelWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, modeLabels[index]);
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(segment.GetCenter().x - labelWidth * 0.5f, segment.GetCenter().y - 8.5f),
            AuroraToneU32(0.80f + closeness * 0.18f + (hovered ? 0.03f : 0.f)), modeLabels[index]);
        ImGui::PopID();
    }
    ImGui::PopID();

    // Cycle picker: 2 or 3 ordered styles. Each click on the cycle key steps
    // forward and wraps; the mode switch above always shows the active style.
    {
        const float cy = modeRect.Max.y + 8.f;
        const bool cycleOn = AuroraDragMacroCycleEnabled();
        const int cycleCount = AuroraDragMacroCycleCount();
        const char* cycleModes[4] = { "Normal", "Pickaxe", "Shotgun", "Sprint" };
        draw->AddText(AuroraFont(small_font), aurora_font_label, ImVec2(x, cy + 8.f),
            AuroraToneU32(0.80f), "Cycle");
        const ImRect toggleRect(ImVec2(x + w - 172.f, cy), ImVec2(x + w - 88.f, cy + 32.f));
        ImGui::PushID("##DragCycleToggle");
        ImGui::SetCursorScreenPos(toggleRect.Min);
        ImGui::InvisibleButton("##cycleToggle", toggleRect.GetSize());
        const bool toggleHover = ImGui::IsItemHovered();
        if (toggleHover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
        {
            AuroraDragMacroSetCycleEnabled(!cycleOn);
            AuroraRequestConfigSave();
        }
        draw->AddRectFilled(toggleRect.Min, toggleRect.Max,
            ImGui::GetColorU32(cycleOn ? ImLerp(AuroraControlSurface(0.46f), AuroraAccentTone(), 0.16f)
                : AuroraControlSurface(0.34f + (toggleHover ? 0.10f : 0.f))), 8.f);
        draw->AddRect(toggleRect.Min, toggleRect.Max,
            cycleOn ? AuroraAccentColorU32(0.50f) : AuroraToneU32(0.10f), 8.f, 0, 1.f);
        const char* toggleLabel = cycleOn ? "On" : "Off";
        const float toggleLabelW = AuroraTextWidth(AuroraFont(small_font), aurora_font_label, toggleLabel);
        draw->AddText(AuroraFont(small_font), aurora_font_label,
            ImVec2(toggleRect.GetCenter().x - toggleLabelW * 0.5f, toggleRect.GetCenter().y - 9.f),
            AuroraToneU32(cycleOn ? 0.96f : 0.82f), toggleLabel);
        ImGui::PopID();
        const ImRect countRect(ImVec2(x + w - 80.f, cy), ImVec2(x + w, cy + 32.f));
        ImGui::PushID("##DragCycleCount");
        ImGui::SetCursorScreenPos(countRect.Min);
        ImGui::InvisibleButton("##cycleCount", countRect.GetSize());
        const bool countHover = ImGui::IsItemHovered();
        if (countHover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
        {
            AuroraDragMacroSetCycleCount(cycleCount == 2 ? 3 : 2);
            AuroraRequestConfigSave();
        }
        draw->AddRectFilled(countRect.Min, countRect.Max,
            ImGui::GetColorU32(AuroraControlSurface(0.34f + (countHover ? 0.10f : 0.f))), 8.f);
        draw->AddRect(countRect.Min, countRect.Max, AuroraToneU32(0.10f), 8.f, 0, 1.f);
        char countLabel[16] = {};
        std::snprintf(countLabel, sizeof(countLabel), "%d styles", cycleCount);
        const float countW = AuroraTextWidth(AuroraFont(small_font), aurora_font_label, countLabel);
        draw->AddText(AuroraFont(small_font), aurora_font_label,
            ImVec2(countRect.GetCenter().x - countW * 0.5f, countRect.GetCenter().y - 9.f),
            AuroraToneU32(0.84f), countLabel);
        ImGui::PopID();
        const float chipGap = 8.f;
        const float chipW = (w - chipGap * 2.f) / 3.f;
        for (int ci = 0; ci < 3; ++ci)
        {
            const bool inCycle = ci < cycleCount;
            const ImRect chip(ImVec2(x + ci * (chipW + chipGap), cy + 36.f),
                ImVec2(x + ci * (chipW + chipGap) + chipW, cy + 68.f));
            ImGui::PushID(780 + ci);
            ImGui::SetCursorScreenPos(chip.Min);
            ImGui::InvisibleButton("##cycleChip", chip.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
            {
                if (ci >= cycleCount)
                    AuroraDragMacroSetCycleCount(ci + 1);
                const int next = AuroraDragMacroCycleMode(ci) % 4 + 1;
                AuroraDragMacroSetCycleMode(ci, next);
                AuroraRequestConfigSave();
            }
            draw->AddRectFilled(chip.Min, chip.Max,
                ImGui::GetColorU32(AuroraControlSurface(inCycle ? 0.40f + (hovered ? 0.12f : 0.f) : 0.22f)), 7.f);
            draw->AddRect(chip.Min, chip.Max,
                inCycle && cycleOn ? AuroraAccentColorU32(0.34f) : AuroraToneU32(0.09f), 7.f, 0, 1.f);
            const std::string label = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_label,
                cycleModes[ImClamp(AuroraDragMacroCycleMode(ci) - 1, 0, 3)], chip.GetWidth() - 10.f);
            const float lw = AuroraTextWidth(AuroraFont(small_font), aurora_font_label, label.c_str());
            draw->AddText(AuroraFont(small_font), aurora_font_label,
                ImVec2(chip.GetCenter().x - lw * 0.5f, chip.GetCenter().y - 9.f),
                AuroraToneU32(inCycle ? 0.88f : 0.80f), label.c_str());
            ImGui::PopID();
        }
    }
    const char* dragWarning = nullptr;
    if (missingTriggerBind)
        dragWarning = "No Building Edit bind in Keybinds";
    else if (missingConfirmBind)
        dragWarning = "No Select Building Edit bind in Keybinds";
    else if (missingModeBind)
        dragWarning = mode == 2 ? "No Pickaxe bind in Keybinds"
            : mode == 4 ? "No Sprint bind in Keybinds" : "No Shotgun bind in Keybinds";
    else if (!keyboardHookOk)
        dragWarning = "Keyboard hook failed; Drag Edit cannot see the trigger";
    else if (!mouseHookOk)
        dragWarning = "Mouse hook failed; mouse triggers will not work";
    else if (AuroraDragMacroInputFailures() > 0)
        dragWarning = "The game window rejected some key presses";
    if (dragWarning)
    {
        const std::string warnFit = AuroraCrosshairFitText(
            AuroraFont(small_font), 14.f, dragWarning, w - 78.f);
        const float warnW = AuroraTextWidth(AuroraFont(small_font), 14.f, warnFit.c_str());
        draw->AddText(AuroraFont(small_font), 14.f,
            ImVec2(x + w - warnW, leftCard.Min.y + pad + 2.f),
            AuroraToneU32(0.92f), warnFit.c_str());
    }

    // Fill the empty middle of the Mode card with the selected mode's steps
    // and delays, using the same labels the Sequence card shows.
    {
        std::vector<std::string> modeSteps;
        if (mode == 2)
        {
            const int prefix = AuroraDragMacroPickaxeCode();
            modeSteps.push_back(prefix > 0 ? AuroraDragBindDisplay(prefix) : "Click to set key");
        }
        else if (mode == 3)
        {
            const int prefix = AuroraDragMacroShotgunCode();
            modeSteps.push_back(prefix > 0 ? AuroraDragBindDisplay(prefix) : "Click to set key");
        }
        else if (mode == 4)
        {
            const int prefix = AuroraDragMacroSprintCode();
            modeSteps.push_back(prefix > 0 ? AuroraDragBindDisplay(prefix) : "Click to set key");
        }
        modeSteps.push_back(missingTriggerBind ? "Click to set key" : AuroraDragBindDisplay(AuroraDragMacroTriggerCode()));
        modeSteps.push_back(missingConfirmBind ? "Click to set key" : AuroraDragBindDisplay(AuroraDragMacroConfirmCode()));
        const float stepH = 40.f;
        float arrowGap = 56.f;
        const float chainTop = modeRect.Max.y + 8.f + 68.f + 10.f;
        const float chainMidY = chainTop + stepH * 0.5f;
        const float dividerY = chainTop + stepH + 14.f;
        const float stepTop = chainTop;
        const int stepCount = static_cast<int>(modeSteps.size());
        std::vector<float> stepWidths(stepCount);
        float totalStepW = 0.f;
        for (int index = 0; index < stepCount; ++index)
        {
            const float textW = AuroraTextWidth(AuroraFont(small_font), aurora_font_label, modeSteps[index].c_str());
            stepWidths[index] = ImClamp(textW + 32.f, 84.f, 160.f);
            totalStepW += stepWidths[index];
        }
        totalStepW += arrowGap * (stepCount - 1);
        if (totalStepW > w && stepCount > 1)
        {
            // Round 24: a three-step chain must stay inside the card at 900 px.
            const float widthsOnly = ImMax(1.f, totalStepW - arrowGap * (stepCount - 1));
            arrowGap = ImClamp((w - widthsOnly) / static_cast<float>(stepCount - 1), 24.f, arrowGap);
            const float fit = ImClamp((w - arrowGap * (stepCount - 1)) / widthsOnly, 0.4f, 1.f);
            totalStepW = 0.f;
            for (int index = 0; index < stepCount; ++index)
            {
                stepWidths[index] *= fit;
                totalStepW += stepWidths[index];
            }
            totalStepW += arrowGap * (stepCount - 1);
        }
        float stepX = x + ImMax(0.f, (w - totalStepW) * 0.5f);
        ImRect prevStep;
        for (int index = 0; index < stepCount; ++index)
        {
            const ImRect step(ImVec2(stepX, stepTop), ImVec2(stepX + stepWidths[index], stepTop + stepH));
            if (index > 0)
            {
                const float lineY = chainMidY + 2.f;
                draw->AddLine(ImVec2(prevStep.Max.x + 6.f, lineY), ImVec2(step.Min.x - 9.f, lineY),
                    AuroraToneU32(0.52f), 1.f);
                draw->AddTriangleFilled(ImVec2(step.Min.x - 10.f, lineY - 4.f),
                    ImVec2(step.Min.x - 10.f, lineY + 4.f), ImVec2(step.Min.x - 3.f, lineY),
                    AuroraToneU32(0.62f));
                const int arrowDelay = (mode >= 2 && index == 1)
                    ? AuroraDragMacroPrefixDelayMs() : AuroraDragMacroDelayMs();
                char delayText[24] = {};
                std::snprintf(delayText, sizeof(delayText), "%d ms", arrowDelay);
                const float delayW = AuroraTextWidth(AuroraFont(small_font), 13.f, delayText);
                draw->AddText(AuroraFont(small_font), 13.f,
                    ImVec2((prevStep.Max.x + step.Min.x) * 0.5f - delayW * 0.5f, lineY - 23.f),
                    AuroraToneU32(0.94f), delayText);
            }
            draw->AddRectFilled(step.Min, step.Max, ImGui::GetColorU32(AuroraControlSurface(0.32f)), 8.f);
            draw->AddRect(step.Min, step.Max, AuroraToneU32(0.09f), 8.f, 0, 1.f);
            const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_label,
                modeSteps[index], step.GetWidth() - 14.f);
            const float labelW = AuroraTextWidth(AuroraFont(small_font), aurora_font_label, fitted.c_str());
            const ImVec2 labelExtent = AuroraFont(small_font)->CalcTextSizeA(aurora_font_label, FLT_MAX, 0.f, fitted.c_str());
            draw->AddText(AuroraFont(small_font), aurora_font_label,
                ImVec2(step.GetCenter().x - labelW * 0.5f, step.GetCenter().y - labelExtent.y * 0.5f),
                AuroraToneU32(0.90f), fitted.c_str());
            prevStep = step;
            stepX = step.Max.x + arrowGap;
        }
    }

    float prefixDelay = static_cast<float>(AuroraDragMacroPrefixDelayMs());
    const float previousPrefixDelay = prefixDelay;
    const float prefixSliderY = leftCard.Max.y - pad - 80.f;
    draw->AddLine(ImVec2(x, prefixSliderY - 12.f), ImVec2(x + w, prefixSliderY - 12.f), AuroraToneU32(0.10f), 1.f);
    AuroraCrosshairSliderRow(draw, "##DragPrefixDelay", "Prefix delay", &prefixDelay,
        0.f, 250.f, "%.0f ms", x, prefixSliderY, w,
        "Wait between the prefix key and Building Edit. Pickaxe, Shotgun and Sprint use this arrow.");
    if (prefixDelay != previousPrefixDelay)
    {
        AuroraDragMacroSetPrefixDelayMs(static_cast<int>(std::lround(prefixDelay)));
        AuroraRequestConfigSave();
    }
    float delay = static_cast<float>(AuroraDragMacroDelayMs());
    const float previousDelay = delay;
    const float sliderY = leftCard.Max.y - pad - 40.f;
    AuroraCrosshairSliderRow(draw, "##DragDelay", "Select delay", &delay,
        0.f, 250.f, "%.0f ms", x, sliderY, w,
        "How long Building Edit is held before Select is pressed. Keep it low.");
    if (delay != previousDelay)
    {
        const int value = static_cast<int>(std::lround(delay));
        AuroraSequenceSetDelay(AuroraSeqDragEdit, 0, value);
        AuroraRequestConfigSave();
    }

    const float hx = hotkeyCard.Min.x + pad;
    const float hw = hotkeyCard.GetWidth() - pad * 2.f;
    float hy = hotkeyCard.Min.y + pad;
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(hx, hy - 2.f),
        AuroraToneU32(0.94f), "Hotkeys");
    hy += 24.f;

    static const char* hotkeyNames[kAuroraDragHotkeyCount] = { "Toggle", "Normal", "Pickaxe", "Shotgun", "Edit Style", "Sprint", "Cycle" };
    for (int index = 0; index < kAuroraDragHotkeyCount; ++index)
    {
        const ImRect row(ImVec2(hx, hy), ImVec2(hx + hw, hy + 34.f));
        const float clearSize = 28.f;
        const ImRect clearHotkey(ImVec2(row.Max.x - clearSize, row.Min.y + 3.f),
            ImVec2(row.Max.x, row.Min.y + 3.f + clearSize));
        const float capWidth = 160.f;
        const ImRect cap(ImVec2(clearHotkey.Min.x - 8.f - capWidth, row.Min.y + 3.f),
            ImVec2(clearHotkey.Min.x - 8.f, row.Min.y + 3.f + clearSize));
        const bool recording = aurora_drag_hotkey_recording == index;
        const bool warning = aurora_drag_hotkey_warning_index == index
            && ImGui::GetTime() < aurora_drag_hotkey_warning_until;
        const bool rowHovered = ImGui::IsMouseHoveringRect(row.Min, row.Max);
        const bool showClear = rowHovered || recording;

        ImGui::PushID(200 + index);
        ImGui::SetCursorScreenPos(cap.Min);
        ImGui::InvisibleButton("##hotkey", cap.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            AuroraSetTip("Click, then press a key combination. Hotkeys work even while this menu is open.");
        }
        if (ImGui::IsItemClicked())
        {
            if (recording)
                AuroraCancelDragHotkeyRecording();
            else
                AuroraBeginDragHotkeyRecording(index);
        }
        const float rowHover = AuroraHoverBlend("##hotkeyRowHover", rowHovered || recording);
        if (rowHover > 0.001f)
            draw->AddRectFilled(row.Min, row.Max, AuroraToneU32(0.030f + rowHover * 0.025f), aurora_radius_control);

        const std::string hotkeyLabel = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_body,
            hotkeyNames[index], cap.Min.x - row.Min.x - 12.f);
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(row.Min.x + 4.f, row.GetCenter().y - 8.5f),
            AuroraToneU32(recording ? 0.94f : 0.86f), hotkeyLabel.c_str());

        const ImVec4 capFill = recording ? ImLerp(AuroraControlSurface(0.56f), AuroraAccentTone(), 0.22f)
            : AuroraControlSurface(0.44f + rowHover * 0.14f);
        draw->AddRectFilled(cap.Min, cap.Max, ImGui::GetColorU32(capFill), aurora_radius_control);
        draw->AddRect(cap.Min, cap.Max,
            warning ? ImGui::GetColorU32(ImVec4(0.61f, 0.61f, 0.61f, 0.42f))
                : recording ? AuroraAccentColorU32(0.52f) : AuroraToneU32(0.10f + rowHover * 0.12f),
            aurora_radius_control, 0, 1.f);

        const int boundKey = AuroraDragMacroHotkey(index);
        std::string text;
        ImU32 textColor = AuroraToneU32(0.88f);
        if (recording)
        {
            text = "...";
            textColor = AuroraToneU32(0.96f);
        }
        else if (warning)
        {
            text = "In use";
            textColor = ImGui::GetColorU32(ImVec4(0.66f, 0.66f, 0.66f, 0.90f));
        }
        else
        {
            text = AuroraDragKeyLabel(boundKey);
            if (boundKey <= 0)
                textColor = AuroraToneU32(0.84f);
        }
        const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_body,
            text, cap.GetWidth() - 16.f);
        const float textWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, fitted.c_str());
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(cap.GetCenter().x - textWidth * 0.5f, cap.GetCenter().y - 8.f), textColor,
            fitted.c_str());

        if (showClear)
        {
            ImGui::SetCursorScreenPos(clearHotkey.Min);
            ImGui::InvisibleButton("##clearHotkey", clearHotkey.GetSize());
            const bool clearHotkeyHovered = ImGui::IsItemHovered();
            if (clearHotkeyHovered)
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                AuroraSetTip("Remove this hotkey.");
            }
            if (ImGui::IsItemClicked())
            {
                AuroraDragMacroSetHotkey(index, 0);
                AuroraRequestConfigSave();
            }
            const float clearHover = AuroraHoverBlend("##clearHotkeyHover", clearHotkeyHovered);
            draw->AddRectFilled(clearHotkey.Min, clearHotkey.Max,
                ImGui::GetColorU32(AuroraControlSurface(0.30f + clearHover * 0.22f)), aurora_radius_control);
            draw->AddRect(clearHotkey.Min, clearHotkey.Max, AuroraToneU32(0.10f + clearHover * 0.10f),
                aurora_radius_control, 0, 1.f);
            const ImVec2 clearCenter = clearHotkey.GetCenter();
            draw->AddLine(clearCenter - ImVec2(4.f, 4.f), clearCenter + ImVec2(4.f, 4.f),
                AuroraToneU32(0.56f + clearHover * 0.32f), 1.2f);
            draw->AddLine(clearCenter + ImVec2(-4.f, 4.f), clearCenter + ImVec2(4.f, -4.f),
                AuroraToneU32(0.56f + clearHover * 0.32f), 1.2f);
        }
        ImGui::PopID();
        hy += 34.f + ImMax(4.f, (hotkeyCard.GetHeight() - pad * 2.f - 24.f - static_cast<float>(kAuroraDragHotkeyCount) * 34.f)
            / ImMax(1.f, static_cast<float>(kAuroraDragHotkeyCount - 1)));
    }

    const bool triggerHeld = AuroraDragMacroTriggerHeld();
    const bool confirmHeld = AuroraDragMacroConfirmHeld();
    const std::string triggerLabel = AuroraDragBindDisplay(AuroraDragMacroTriggerCode());
    const std::string confirmLabel = AuroraDragBindDisplay(AuroraDragMacroConfirmCode());

    std::vector<std::string> sequence;
    bool prefixMissing = false;
    int prefixCode = 0;
    if (mode == 2)
    {
        prefixCode = AuroraDragMacroPickaxeCode();
        prefixMissing = prefixCode <= 0;
        sequence.push_back(prefixCode > 0 ? AuroraDragBindDisplay(prefixCode) : "Click to set key");
    }
    else if (mode == 3)
    {
        prefixCode = AuroraDragMacroShotgunCode();
        prefixMissing = prefixCode <= 0;
        sequence.push_back(prefixCode > 0 ? AuroraDragBindDisplay(prefixCode) : "Click to set key");
    }
    else if (mode == 4)
    {
        prefixCode = AuroraDragMacroSprintCode();
        prefixMissing = prefixCode <= 0;
        sequence.push_back(prefixCode > 0 ? AuroraDragBindDisplay(prefixCode) : "Click to set key");
    }
    const int triggerIndex = static_cast<int>(sequence.size());
    sequence.push_back(missingTriggerBind ? "Click to set key" : triggerLabel);
    sequence.push_back(missingConfirmBind ? "Click to set key" : confirmLabel);

    const float sequenceHeight = seqChipHgt;
    const float arrowGap = 56.f;
    const float seqTitleH = seqTitleHeight;
    const float sequenceCardH = dragSeqH + dragSeqExtra;
    const ImRect sequenceCard(ImVec2(content.Min.x, top + topCardH + gap),
        ImVec2(content.Max.x, top + topCardH + gap + sequenceCardH));
    AuroraCard(draw, sequenceCard);
    const float sx = sequenceCard.Min.x + pad;
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(sx, sequenceCard.Min.y + seqInset - 2.f),
        AuroraToneU32(0.96f), "Sequence");
    const float seqBodyTop = sequenceCard.Min.y + seqInset + seqTitleH + seqMidGap;
    const float seqBodyBottom = sequenceCard.Max.y - seqInset;
    const float sequenceTop = seqBodyTop + ImMax(0.f, (seqBodyBottom - seqBodyTop - sequenceHeight) * 0.5f);
    const int seqCount = static_cast<int>(sequence.size());
    const float seqInnerW = sequenceCard.GetWidth() - pad * 2.f;
    const float seqChipW = ImClamp((seqInnerW - arrowGap * (seqCount - 1)) / ImMax(1, seqCount), 84.f, 280.f);
    const float seqRowW = seqChipW * seqCount + arrowGap * (seqCount - 1);
    std::vector<float> sequenceWidths(sequence.size(), seqChipW);
    float cursorX = sx + ImMax(0.f, (seqInnerW - seqRowW) * 0.5f);
    ImRect previous;
    for (int index = 0; index < static_cast<int>(sequence.size()); ++index)
    {
        const float chipWidth = sequenceWidths[index];
        const ImRect chip(ImVec2(cursorX, sequenceTop),
            ImVec2(cursorX + chipWidth, sequenceTop + sequenceHeight));
        const bool clickable = index >= triggerIndex;
        const bool held = index == triggerIndex ? triggerHeld
            : index == triggerIndex + 1 ? confirmHeld : false;

        if (index > 0)
        {
            const float lineY = sequenceTop + sequenceHeight * 0.5f;
            const float arrowCenterX = previous.Max.x + (chip.Min.x - previous.Max.x) * 0.5f;
            if (index - 1 < AuroraSequenceStepCount(AuroraSeqDragEdit) - 1)
                AuroraDrawSequenceTransition(draw, AuroraSeqDragEdit, index - 1,
                    ImVec2(arrowCenterX, lineY), chip.Min.x - previous.Max.x);
        }

        ImGui::PushID(100 + index);
        ImGui::SetCursorScreenPos(chip.Min);
        ImGui::InvisibleButton("##sequence", chip.GetSize());
        const bool hovered = clickable && ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hovered && ImGui::IsItemClicked())
        {
            const int action = index == triggerIndex ? 0 : 1;
            if (g_dragBindMenu == action)
            {
                g_dragBindMenu = -1;
            }
            else
            {
                g_dragBindMenu = action;
                g_dragBindMenuFrame = ImGui::GetFrameCount();
                g_dragBindMenuOpened = ImGui::GetTime();
                g_dragBindMenuAnchor = chip.Min;
            }
        }

        const bool menuOpen = clickable
            && g_dragBindMenu == (index == triggerIndex ? 0 : 1);
        const int chipBindCode = index == triggerIndex ? AuroraDragMacroTriggerCode()
            : index == triggerIndex + 1 ? AuroraDragMacroConfirmCode()
            : prefixMissing ? 0 : prefixCode;
        const bool chipConflict = chipBindCode > 0 && AuroraBindCodeConflict(chipBindCode);
        const bool missingChip = (prefixMissing && index == 0)
            || (index == triggerIndex && missingTriggerBind)
            || (index == triggerIndex + 1 && missingConfirmBind);
        const float chipHover = AuroraHoverBlend("##sequenceHover", hovered);
        ImVec4 fill = held ? ImLerp(AuroraControlSurface(0.40f), AuroraAccentTone(), 0.12f)
            : AuroraControlSurface((missingChip && clickable ? 0.38f : 0.34f) + chipHover * 0.18f);
        if (chipConflict)
            fill = ImLerp(fill, ImVec4(0.27f, 0.27f, 0.27f, fill.w), 0.58f);
        draw->AddRectFilled(chip.Min, chip.Max, ImGui::GetColorU32(fill), aurora_radius_control);
        draw->AddRect(chip.Min, chip.Max,
            menuOpen ? AuroraAccentColorU32(0.34f)
                : held && !chipConflict ? AuroraAccentColorU32(0.30f)
                : chipConflict ? ImGui::GetColorU32(ImVec4(0.6f, 0.6f, 0.6f, 0.60f + 0.26f * AuroraPulse(3.6f)))
                : missingChip && clickable ? AuroraToneU32(0.20f + chipHover * 0.14f)
                : AuroraToneU32(0.10f + chipHover * 0.14f),
            aurora_radius_control, 0, menuOpen || chipConflict ? 1.4f : 1.f);

        const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_label,
            sequence[index], chip.GetWidth() - 16.f);
        const float labelWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_label, fitted.c_str());
        const ImVec2 labelExtent = AuroraFont(small_font)->CalcTextSizeA(aurora_font_label, FLT_MAX, 0.f, fitted.c_str());
        draw->AddText(AuroraFont(small_font), aurora_font_label,
            ImVec2(chip.GetCenter().x - labelWidth * 0.5f, chip.GetCenter().y - labelExtent.y * 0.5f),
            missingChip && clickable ? AuroraToneU32(0.86f)
                : missingChip ? AuroraToneU32(0.90f)
                : chipConflict ? ImGui::GetColorU32(ImVec4(0.79f, 0.79f, 0.79f, 0.96f))
                : AuroraToneU32(held ? 0.96f : clickable ? 0.90f : 0.88f), fitted.c_str());
        if (clickable && hovered)
        {
            draw->AddTriangleFilled(ImVec2(chip.GetCenter().x - 4.f, chip.Max.y - 9.f),
                ImVec2(chip.GetCenter().x + 4.f, chip.Max.y - 9.f),
                ImVec2(chip.GetCenter().x, chip.Max.y - 5.f),
                AuroraToneU32(0.44f));
        }
        ImGui::PopID();

        previous = chip;
        cursorX = chip.Max.x + arrowGap;
    }

    AuroraDrawDragBindMenu(content);

}


void AuroraDrawDragEditPage(ImDrawList* draw, const ImRect& content)
{
    constexpr float kSoundBarSpace = 58.f;
    const bool compactOuter = content.GetHeight() < 610.f;
    const float outerPad = compactOuter ? 12.f : 20.f;
    const float outerGap = compactOuter ? 10.f : 16.f;
    const float outerTitleH = AuroraFont(aurora_section_font)->CalcTextSizeA(aurora_font_label, FLT_MAX, 0.f, "Sequence").y;
    const float topCardH = outerPad + 28.f + 44.f + 8.f + 68.f + 10.f + 40.f + 14.f + 12.f + 40.f + 40.f + outerPad;
    const float outerSeqH = (compactOuter ? 10.f : 12.f) + outerTitleH + (compactOuter ? 6.f : 8.f)
        + (compactOuter ? 40.f : 44.f) + (compactOuter ? 10.f : 12.f);
    const float contentNeed = kAuroraStatusHeaderHeight + 4.f + 14.f + topCardH + outerGap + outerSeqH;
    const float viewH = content.GetHeight() - kSoundBarSpace;
    const float maxScroll = ImMax(0.f, contentNeed - viewH);
    ImRect view = content;
    view.Min.y = content.Min.y;
    view.Max.y = ImMax(view.Min.y + 80.f, content.Max.y - kSoundBarSpace);
    ImGuiIO& io = ImGui::GetIO();
    if (maxScroll > 0.f && io.MousePos.x >= view.Min.x && io.MousePos.x <= view.Max.x
        && io.MousePos.y >= view.Min.y && io.MousePos.y <= view.Max.y && io.MouseWheel != 0.f)
        g_aurora_drag_edit_scroll -= io.MouseWheel * 48.f;
    g_aurora_drag_edit_scroll = ImClamp(g_aurora_drag_edit_scroll, 0.f, maxScroll);
    draw->PushClipRect(view.Min, view.Max, true);
    ImRect body = content;
    body.Max.y = ImMax(body.Min.y + 140.f, content.Max.y - kSoundBarSpace);
    AuroraDrawDragEditPageBody(draw, body);
    draw->PopClipRect();
    if (maxScroll > 1.f)
    {
        const float totalH = viewH;
        const float thumbH = ImMax(32.f, view.GetHeight() * view.GetHeight() / totalH);
        const float trackY = view.Min.y + 4.f;
        const float trackH = ImMax(8.f, view.GetHeight() - 8.f - thumbH);
        const float thumbY = trackY + (g_aurora_drag_edit_scroll / maxScroll) * trackH;
        const float x = view.Max.x - 5.f;
        draw->AddRectFilled(ImVec2(x - 4.f, trackY), ImVec2(x + 4.f, trackY + trackH + thumbH),
            AuroraToneU32(0.08f), 4.f);
        draw->AddRectFilled(ImVec2(x - 4.f, thumbY), ImVec2(x + 4.f, thumbY + thumbH),
            AuroraToneU32(0.40f), 4.f);
        if (g_aurora_drag_edit_scroll < maxScroll - 1.f)
        {
            const char* hint = "Scroll for Sequence";
            const float hintW = AuroraTextWidth(AuroraFont(aurora_tiny_font), 13.f, hint);
            const float hx = view.GetCenter().x - hintW * 0.5f;
            const float hy = content.Min.y + 6.f;
            draw->AddRectFilled(ImVec2(hx - 12.f, hy - 4.f), ImVec2(hx + hintW + 12.f, hy + 20.f),
                ImGui::GetColorU32(AuroraSurface(0.96f)), 8.f);
            draw->AddRect(ImVec2(hx - 12.f, hy - 4.f), ImVec2(hx + hintW + 12.f, hy + 20.f),
                AuroraAccentColorU32(0.24f), 8.f, 0, 1.f);
            draw->AddText(AuroraFont(aurora_tiny_font), 13.f, ImVec2(hx, hy),
                AuroraToneU32(0.82f), hint);
        }
    }
    const ImRect soundBar(ImVec2(content.Min.x, content.Max.y - 50.f), content.Max);
    AuroraDrawFeatureSoundBar(draw, soundBar, AuroraSeqDragEdit);
}

static std::string AuroraUtilityBindName(int code)
{
    if (code == VK_LBUTTON) return "Left Mouse";
    if (code == VK_RBUTTON) return "Right Mouse";
    if (code == VK_MBUTTON) return "Middle Mouse";
    if (code == VK_XBUTTON1) return "Mouse 4";
    if (code == VK_XBUTTON2) return "Mouse 5";
    if (code == kAuroraUtilityWheelUp)
        return "Wheel Up";
    if (code == kAuroraUtilityWheelDown)
        return "Wheel Down";
    if (code == 1001) return "Left Mouse";
    if (code == 1002) return "Right Mouse";
    if (code == 1003) return "Middle Mouse";
    if (code == 1004) return "Mouse 4";
    if (code == 1005) return "Mouse 5";
    return AuroraDragKeyLabel(code);
}

static int g_utilityHotkeyRecording = -1;
static int g_utilityTriggerRecording = -1;
static bool g_prefireBoxHotkeyRecording = false;
static bool g_prefireOverlayHotkeyRecording = false;
static bool g_wallHotkeyCapture = false;
static bool g_wallAdvancedOpen = false;
static bool g_wallManualPick = false;

bool AuroraPageHotkeyCaptureActive()
{
    return g_utilityHotkeyRecording >= 0 || g_utilityTriggerRecording >= 0
        || g_prefireBoxHotkeyRecording || g_prefireOverlayHotkeyRecording
        || g_wallHotkeyCapture || g_suspend_hotkey_capture;
}

// AuroraCancelAllPageCaptures is defined after all capture states below.

static int g_utilityEscapeTarget = -1;
static double g_utilityEscapeUntil = 0.0;

static void AuroraUtilityHotkeyCaptureTick()
{
    if (g_utilityHotkeyRecording >= 0)
    {
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
        {
            if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
                continue;
            if (key == ImGuiKey_Escape)
            {
                if (g_utilityEscapeTarget == g_utilityHotkeyRecording
                    && ImGui::GetTime() <= g_utilityEscapeUntil)
                {
                    AuroraUtilitySetHotkey(g_utilityHotkeyRecording, 0);
                    AuroraRequestConfigSave();
                    AuroraShowToast("Hotkey unbound");
                    g_utilityEscapeTarget = -1;
                    g_utilityHotkeyRecording = -1;
                }
                else
                {
                    g_utilityEscapeTarget = g_utilityHotkeyRecording;
                    g_utilityEscapeUntil = ImGui::GetTime() + 0.5;
                    AuroraShowToast("Press Esc again to unbind");
                }
                break;
            }
            g_utilityEscapeTarget = -1;
            const int vk = AuroraVirtualKeyFromImGuiKey(key);
            if (vk > 0)
            {
                AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindUtility, g_utilityHotkeyRecording);
                AuroraUtilitySetHotkey(g_utilityHotkeyRecording, vk);
                AuroraRequestConfigSave();
            }
            g_utilityHotkeyRecording = -1;
            break;
        }
    }
    if (g_utilityTriggerRecording >= 0)
    {
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
        {
            if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
                continue;
            if (key == ImGuiKey_Escape)
            {
                if (g_utilityEscapeTarget == 100 + g_utilityTriggerRecording
                    && ImGui::GetTime() <= g_utilityEscapeUntil)
                {
                    if (g_utilityTriggerRecording == 0)
                        AuroraUtilitySetPickupTrigger(0);
                    else
                        AuroraUtilitySetAutoBuildTrigger(0);
                    AuroraRequestConfigSave();
                    AuroraShowToast("Trigger unbound");
                    g_utilityEscapeTarget = -1;
                    g_utilityTriggerRecording = -1;
                }
                else
                {
                    g_utilityEscapeTarget = 100 + g_utilityTriggerRecording;
                    g_utilityEscapeUntil = ImGui::GetTime() + 0.5;
                    AuroraShowToast("Press Esc again to unbind");
                }
                break;
            }
            g_utilityEscapeTarget = -1;
            const int vk = AuroraVirtualKeyFromImGuiKey(key);
            if (vk > 0)
            {
                AuroraClearHotkeyConflicts(vk, AuroraHotkeyKindNone, -1);
                if (g_utilityTriggerRecording == 0)
                    AuroraUtilitySetPickupTrigger(vk);
                else
                    AuroraUtilitySetAutoBuildTrigger(vk);
                AuroraRequestConfigSave();
            }
            g_utilityTriggerRecording = -1;
            break;
        }
    }
    AuroraUtilitySetHotkeyCapture(g_utilityHotkeyRecording >= 0 || g_utilityTriggerRecording >= 0
        || AuroraHotkeyCaptureActive());
}

static void AuroraDrawUtilityHotkeyChip(ImDrawList* draw, const ImRect& rect, int index)
{
    ImGui::PushID(index);
    const ImRect keyRect(rect.Min, ImVec2(rect.Max.x - 18.f, rect.Max.y));
    const ImRect clearRect(ImVec2(rect.Max.x - 18.f, rect.Min.y), rect.Max);
    ImGui::SetCursorScreenPos(keyRect.Min);
    ImGui::InvisibleButton("##utilityHotkey", keyRect.GetSize());
    if (ImGui::IsItemClicked())
        g_utilityHotkeyRecording = g_utilityHotkeyRecording == index ? -1 : index;
    const bool recording = g_utilityHotkeyRecording == index;
    const int vk = AuroraUtilityHotkey(index);
    const std::string label = recording ? "Press a key..." : vk > 0 ? AuroraDragKeyLabel(vk) : "Not set";
    draw->AddRectFilled(rect.Min, rect.Max,
        ImGui::GetColorU32(AuroraControlSurface(recording ? 0.52f : 0.38f)), 7.f);
    draw->AddRect(rect.Min, rect.Max, recording ? AuroraAccentColorU32(0.52f) : AuroraToneU32(0.10f), 7.f, 0, 1.f);
    const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        label, rect.GetWidth() - 20.f);
    const float textWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, fitted.c_str());
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(rect.GetCenter().x - textWidth * 0.5f, rect.GetCenter().y - 7.f),
        AuroraToneU32(recording ? 0.96f : 0.86f), fitted.c_str());
    ImGui::SetCursorScreenPos(clearRect.Min);
    ImGui::InvisibleButton("##clearUtilityHotkey", clearRect.GetSize());
    if (ImGui::IsItemClicked())
    {
        AuroraUtilitySetHotkey(index, 0);
        AuroraRequestConfigSave();
    }
    const ImVec2 clearCenter = clearRect.GetCenter();
    draw->AddLine(clearCenter - ImVec2(3.f, 3.f), clearCenter + ImVec2(3.f, 3.f), AuroraToneU32(0.48f), 1.f);
    draw->AddLine(clearCenter + ImVec2(-3.f, 3.f), clearCenter + ImVec2(3.f, -3.f), AuroraToneU32(0.48f), 1.f);
    ImGui::PopID();
}

static void AuroraDrawUtilityTriggerChip(ImDrawList* draw, const ImRect& rect, int which, int fallback)
{
    ImGui::PushID(600 + which);
    const float clearSize = 24.f;
    const ImRect clearRect(ImVec2(rect.Max.x - clearSize, rect.GetCenter().y - clearSize * 0.5f),
        ImVec2(rect.Max.x, rect.GetCenter().y + clearSize * 0.5f));
    const ImRect keyRect(rect.Min, ImVec2(clearRect.Min.x - 4.f, rect.Max.y));
    ImGui::SetCursorScreenPos(keyRect.Min);
    ImGui::InvisibleButton("##utilityTrigger", keyRect.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
        g_utilityTriggerRecording = g_utilityTriggerRecording == which ? -1 : which;
    const bool recording = g_utilityTriggerRecording == which;
    const int custom = which == 0 ? AuroraUtilityPickupTrigger() : AuroraUtilityAutoBuildTrigger();
    const int triggerVk = custom > 0 ? custom : fallback;
    const std::vector<AuroraKeyUse> activeUses = AuroraCollectActiveKeyUses();
    const bool conflict = !recording && AuroraKeyHasConflict(activeUses, triggerVk);
    if (hovered && !recording)
    {
        const std::string conflictTip = AuroraKeyConflictTip(activeUses, triggerVk);
        AuroraSetTip(conflictTip.empty()
            ? "Click to rebind this trigger."
            : conflictTip.c_str());
    }
    const std::string label = recording ? "Press a key..."
        : custom > 0 ? AuroraDragKeyLabel(custom)
        : fallback > 0 ? AuroraUtilityBindName(fallback) + " (bind)" : "No bind";
    const float hover = AuroraHoverBlend("##utilityTriggerHover", hovered);
    ImVec4 fill = AuroraControlSurface(recording ? 0.52f : 0.38f + hover * 0.08f);
    if (conflict)
        fill = ImLerp(fill, ImVec4(0.3f, 0.3f, 0.3f, fill.w), 0.52f);
    draw->AddRectFilled(keyRect.Min, keyRect.Max, ImGui::GetColorU32(fill), aurora_radius_control);
    const float conflictGlow = 0.60f + 0.26f * AuroraPulse(3.6f);
    draw->AddRect(keyRect.Min, keyRect.Max,
        recording ? AuroraAccentColorU32(0.52f)
            : conflict ? ImGui::GetColorU32(ImVec4(0.57f, 0.57f, 0.57f, conflictGlow))
            : AuroraToneU32(0.10f + hover * 0.10f), aurora_radius_control, 0, conflict ? 1.4f : 1.f);
    const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), 14.f,
        label, keyRect.GetWidth() - 14.f);
    const float textWidth = AuroraTextWidth(AuroraFont(small_font), 14.f, fitted.c_str());
    const ImVec2 textExtent = AuroraFont(small_font)->CalcTextSizeA(14.f, FLT_MAX, 0.f, fitted.c_str());
    draw->AddText(AuroraFont(small_font), 14.f,
        ImVec2(keyRect.GetCenter().x - textWidth * 0.5f, keyRect.GetCenter().y - textExtent.y * 0.5f),
        conflict ? ImGui::GetColorU32(ImVec4(0.74f, 0.74f, 0.74f, 0.96f))
            : AuroraToneU32(recording ? 0.96f : 0.86f), fitted.c_str());

    // Clear control: its own small button next to the field so it never
    // reads as part of the key name. Hover brightens it and shows a tooltip.
    ImGui::SetCursorScreenPos(clearRect.Min);
    ImGui::InvisibleButton("##clearUtilityTrigger", clearRect.GetSize());
    const bool clearHovered = ImGui::IsItemHovered();
    const float clearHover = AuroraHoverBlend("##utilityTriggerClearHover", clearHovered);
    if (clearHovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        AuroraSetTip("Clear the custom trigger and use the Keybinds value.");
    }
    if (ImGui::IsItemClicked())
    {
        if (which == 0)
            AuroraUtilitySetPickupTrigger(0);
        else
            AuroraUtilitySetAutoBuildTrigger(0);
        AuroraRequestConfigSave();
    }
    draw->AddRectFilled(clearRect.Min, clearRect.Max,
        AuroraControlU32(0.24f + clearHover * 0.24f), aurora_radius_control);
    draw->AddRect(clearRect.Min, clearRect.Max,
        AuroraToneU32(0.10f + clearHover * 0.12f), aurora_radius_control, 0, 1.f);
    const ImVec2 clearCenter = clearRect.GetCenter();
    const ImU32 clearTone = AuroraToneU32(0.62f + clearHover * 0.32f);
    draw->AddLine(clearCenter - ImVec2(4.f, 4.f), clearCenter + ImVec2(4.f, 4.f), clearTone, 1.3f);
    draw->AddLine(clearCenter + ImVec2(-4.f, 4.f), clearCenter + ImVec2(4.f, -4.f), clearTone, 1.3f);
    ImGui::PopID();
}

static void AuroraDrawUtilityState(ImDrawList* draw, float x, float y, bool enabled,
    bool missing, bool active, const char* activeText)
{
    const char* state = !enabled ? "OFF" : missing ? "NO BIND" : active ? activeText : "READY";
    const ImVec4 tone = !enabled ? AuroraTone(0.42f)
        : missing ? ImVec4(0.66f, 0.66f, 0.66f, 1.f)
        : active ? AuroraRunningTone() : AuroraTone(0.62f);
    const float pulse = enabled && !missing && active ? AuroraPulse(3.0f) : 0.f;
    draw->AddCircleFilled(ImVec2(x + 3.f, y + 8.f), 3.2f + pulse * 0.7f,
        ImGui::GetColorU32(tone), 16);
    draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_body, ImVec2(x + 13.f, y),
        ImGui::GetColorU32(tone), state);
}

static void AuroraDrawUtilityToggle(ImDrawList* draw, const ImRect& rect, const char* id,
    bool* value, const char* tip)
{
    AuroraCrosshairSwitch(draw, id, rect, value);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (tip)
            AuroraSetTip(tip);
    }
}

static void AuroraDrawUtilityChip(ImDrawList* draw, const ImRect& chip, const std::string& label,
    bool warning, bool accent)
{
    const ImVec4 fill = warning ? ImVec4(0.30f, 0.15f, 0.12f, 0.45f)
        : accent ? ImLerp(AuroraControlSurface(0.42f), AuroraAccentTone(), 0.08f)
        : AuroraControlSurface(0.38f);
    const ImU32 border = warning ? ImGui::GetColorU32(ImVec4(0.61f, 0.61f, 0.61f, 0.42f))
        : accent ? AuroraAccentColorU32(0.26f) : AuroraToneU32(0.11f);
    draw->AddRectFilled(chip.Min, chip.Max, ImGui::GetColorU32(fill), aurora_radius_control);
    draw->AddRect(chip.Min, chip.Max, border, aurora_radius_control, 0, 1.f);
    const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_body,
        label, chip.GetWidth() - 14.f);
    const float textWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, fitted.c_str());
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(chip.GetCenter().x - textWidth * 0.5f, chip.GetCenter().y - 8.f),
        warning ? ImGui::GetColorU32(ImVec4(0.73f, 0.73f, 0.73f, 0.94f))
            : AuroraToneU32(accent ? 0.92f : 0.78f), fitted.c_str());
}

static void AuroraDrawUtilityArrow(ImDrawList* draw, float startX, float endX, float y)
{
    const float size = 16.f;
    const float centerX = (startX + endX) * 0.5f;
    AuroraDrawLucideArrowRight(draw, ImVec2(centerX - size * 0.5f, y - size * 0.5f),
        ImVec2(centerX + size * 0.5f, y + size * 0.5f), AuroraToneU32(0.30f));
}

static int AuroraDrawUtilitySlotToggle(ImDrawList* draw, const char* id, float x, float y,
    float width, int slot)
{
    ImGui::PushID(id);
    const ImRect outer(ImVec2(x, y), ImVec2(x + width, y + 28.f));
    draw->AddRectFilled(outer.Min, outer.Max, ImGui::GetColorU32(AuroraControlSurface(0.34f)), 9.f);
    draw->AddRect(outer.Min, outer.Max, AuroraToneU32(0.09f), 9.f, 0, 1.f);
    const float segmentWidth = (outer.GetWidth() - 4.f) * 0.5f;
    for (int index = 0; index < 2; ++index)
    {
        const ImRect segment(ImVec2(outer.Min.x + 2.f + index * segmentWidth, outer.Min.y + 2.f),
            ImVec2(outer.Min.x + 2.f + (index + 1) * segmentWidth - 1.f, outer.Max.y - 2.f));
        ImGui::PushID(index);
        ImGui::SetCursorScreenPos(segment.Min);
        ImGui::InvisibleButton("##slot", segment.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            slot = index;
        const bool selected = slot == index;
        const float segmentHover = AuroraHoverBlend("##bindSlotHover", hovered);
        if (selected)
        {
            draw->AddRectFilled(segment.Min, segment.Max, AuroraAccentColorU32(0.10f), 7.f);
            draw->AddRect(segment.Min, segment.Max, AuroraAccentColorU32(0.25f), 7.f, 0, 1.f);
        }
        else
        {
            draw->AddRectFilled(segment.Min, segment.Max, AuroraToneU32(0.045f * segmentHover), 7.f);
        }
        const char* label = index == 0 ? "Bind 1" : "Bind 2";
        const float textWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, label);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(segment.GetCenter().x - textWidth * 0.5f, segment.GetCenter().y - 6.5f),
            AuroraToneU32(selected ? 0.92f : 0.80f + segmentHover * 0.12f), label);
        ImGui::PopID();
    }
    ImGui::PopID();
    return slot;
}

static void AuroraDrawRapidEditPageBody(ImDrawList* draw, const ImRect& content)
{
    AuroraUtilityHotkeyCaptureTick();
    const int selectedMode = AuroraUtilityRapidSelectedMode();
    const bool editEnabled = AuroraUtilityRapidEnabled();
    const bool resetEnabled = AuroraUtilityRapidResetEnabled();
    const bool active = selectedMode == 0 ? editEnabled : resetEnabled;

    bool hotkeyClicked = false;
    bool hotkeyCleared = false;
    bool stateClicked = false;
    char hotkeyText[96] = {};
    {
        const int vk = AuroraUtilityHotkey(AuroraUtilityHotkeyRapidEdit);
        std::snprintf(hotkeyText, sizeof(hotkeyText), "%s",
            vk > 0 ? AuroraDragKeyLabel(vk).c_str() : "Not set");
    }
    AuroraPageStatusHeader(draw, content, "Rapid Edit",
        active ? "On" : "Off", active ? 1 : 0, hotkeyText,
        g_utilityHotkeyRecording == AuroraUtilityHotkeyRapidEdit,
        &hotkeyClicked, &hotkeyCleared, "", &stateClicked);
    if (stateClicked)
    {
        if (active)
        {
            AuroraUtilitySetRapidEnabled(false);
            AuroraUtilitySetRapidResetEnabled(false);
        }
        else if (selectedMode == 0)
            AuroraUtilitySetRapidEnabled(true);
        else
            AuroraUtilitySetRapidResetEnabled(true);
        AuroraRequestConfigSave();
    }
    if (hotkeyClicked)
        g_utilityHotkeyRecording = g_utilityHotkeyRecording == AuroraUtilityHotkeyRapidEdit
            ? -1 : AuroraUtilityHotkeyRapidEdit;
    if (hotkeyCleared)
    {
        AuroraUtilitySetHotkey(AuroraUtilityHotkeyRapidEdit, 0);
        AuroraRequestConfigSave();
    }

    const AuroraUtilityBindings b = AuroraUtilityGetBindings();
    const float pad = 20.f;
    const float gap = 16.f;
    const float cardWidth = ImFloor((content.GetWidth() - gap) * 0.5f);
    const float cardHeight = pad * 2.f + 24.f + 44.f;
    // Round 30: stack starts under the header and the bottom cards take the
    // spare height, so full and mid pages have no dead bands.
    const float rapidSeqH = pad + 30.f + 96.f + 16.f + 46.f + pad;
    const float rapidSumH = pad + 30.f + 4.f * 46.f + pad;
    const float top = content.Min.y + kAuroraStatusHeaderHeight + 16.f;
    const float rapidBottomH = ImMax(ImMax(rapidSeqH, rapidSumH), content.Max.y - 8.f - top - cardHeight - gap);
    const ImRect editCard(ImVec2(content.Min.x, top), ImVec2(content.Min.x + cardWidth, top + cardHeight));
    const ImRect resetCard(ImVec2(editCard.Max.x + gap, top),
        ImVec2(editCard.Max.x + gap + cardWidth, top + cardHeight));
    const float bottomTop = top + cardHeight + gap;
    const float bottomBottom = bottomTop + rapidBottomH;
    const float seqWidth = ImFloor((content.GetWidth() - gap) * 0.62f);
    const ImRect settingsCard(ImVec2(content.Min.x, bottomTop),
        ImVec2(content.Min.x + seqWidth, bottomBottom));
    const ImRect summaryCard(ImVec2(settingsCard.Min.x + seqWidth + gap, bottomTop),
        ImVec2(content.Max.x, bottomBottom));

    auto modeCard = [&](const ImRect& card, int mode, const char* title, int selectCode, bool enabledForMode)
    {
        const int modeEdit = mode == 1 ? b.rapidResetEdit : b.rapidEdit;
        AuroraCard(draw, card, 0.74f, 16.f);
        ImGui::PushID(mode);
        ImGui::SetCursorScreenPos(card.Min);
        ImGui::InvisibleButton("##modeCard", card.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (ImGui::IsItemClicked())
        {
            AuroraUtilitySetRapidSelectedMode(mode);
            if (AuroraUtilityRapidEnabled() || AuroraUtilityRapidResetEnabled())
            {
                AuroraUtilitySetRapidEnabled(mode == 0);
                AuroraUtilitySetRapidResetEnabled(mode == 1);
            }
        }
        ImGui::PopID();

        const bool selected = selectedMode == mode;
        ImGui::PushID(mode + 40);
        const float sel = AuroraAnimatedValue(ImGui::GetID("##rapidCardSel"), selected ? 1.f : 0.f, 16.f);
        const float hov = AuroraHoverBlend("##rapidCardHover", hovered);
        ImGui::PopID();
        if (sel > 0.01f)
        {
            ImVec4 green = AuroraSoftGreen();
            green.w = 0.05f * sel;
            draw->AddRectFilled(card.Min, card.Max, ImGui::GetColorU32(green), 16.f);
            green.w = 0.48f * sel;
            draw->AddRect(card.Min, card.Max, ImGui::GetColorU32(green), 16.f, 0, 1.2f);
        }
        else
        {
            draw->AddRect(card.Min, card.Max, AuroraToneU32(0.07f + hov * 0.09f), 16.f, 0, 1.f);
        }

        draw->AddText(AuroraFont(aurora_section_font), aurora_font_label,
            card.Min + ImVec2(pad, pad - 2.f), selected ? AuroraToneU32(0.96f) : AuroraToneU32(0.82f), title);
        const std::string selectName = selectCode > 0 ? AuroraUtilityBindName(selectCode) : "Click to set key";
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            card.Min + ImVec2(pad, pad + 28.f), AuroraToneU32(0.88f), "Building Edit");
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            card.Min + ImVec2(pad + 118.f, pad + 28.f),
            modeEdit > 0 ? AuroraToneU32(0.88f) : AuroraToneU32(0.80f),
            modeEdit > 0 ? AuroraUtilityBindName(modeEdit).c_str() : "Click to set key");
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            card.Min + ImVec2(pad, pad + 52.f), AuroraToneU32(0.88f), "Select");
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            card.Min + ImVec2(pad + 118.f, pad + 52.f),
            selectCode > 0 ? AuroraToneU32(0.88f) : AuroraToneU32(0.80f),
            selectName.c_str());
        if (enabledForMode)
            draw->AddCircleFilled(card.Min + ImVec2(card.GetWidth() - pad - 6.f, pad + 8.f),
                3.2f, ImGui::GetColorU32(AuroraSoftGreen()), 12);
    };

    modeCard(editCard, 0, "Rapid Edit", b.rapidSelect, editEnabled);
    modeCard(resetCard, 1, "Rapid Reset", b.rapidSelectFirst, resetEnabled);

    AuroraCard(draw, settingsCard, 0.74f, 16.f);
    const float x = settingsCard.Min.x + pad;
    const float w = settingsCard.GetWidth() - pad * 2.f;
    float y = settingsCard.Min.y + pad;

    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(x, y - 2.f),
        AuroraToneU32(0.88f), "Sequence");
    y += 30.f;

    const int selectSlot = selectedMode == 0 ? AuroraUtilityRapidSelectSlot()
        : AuroraUtilityRapidResetSelectSlot();
    const int editSlot = selectedMode == 0 ? AuroraUtilityRapidEditSlot()
        : AuroraUtilityRapidResetEditSlot();
    const int selectCode = selectedMode == 0 ? b.rapidSelect : b.rapidSelectFirst;
    const int editCode = selectedMode == 0 ? b.rapidEdit : b.rapidResetEdit;
    const std::string firstLabel = editCode > 0 ? AuroraUtilityBindName(editCode) : "Click to set key";
    const std::string secondLabel = selectCode > 0 ? AuroraUtilityBindName(selectCode) : "Click to set key";
    const float arrowGap = 62.f;
    const float chipAreaTop = y;
    const float chipAreaBottom = settingsCard.Max.y - pad - 36.f - 16.f;
    const float chipAreaH = ImMax(52.f, chipAreaBottom - chipAreaTop);
    const float chipHeight = ImClamp(chipAreaH - 80.f, 52.f, 72.f);
    const float chipMax = ImMax(84.f, (w - arrowGap) * 0.5f);
    y = chipAreaTop + ImMax(0.f, (chipAreaH - chipHeight) * 0.5f);
    float cursorX = x;
    ImRect previous;

    auto sequenceChip = [&](int action, const char* id, const std::string& label, bool missing)
    {
        const float chipWidth = chipMax;
        const ImRect chip(ImVec2(cursorX, y), ImVec2(cursorX + chipWidth, y + chipHeight));
        if (action > 0)
        {
            const float midY = y + chipHeight * 0.5f;
            AuroraDrawSequenceTransition(draw, AuroraSeqRapidEdit, 0,
                ImVec2(previous.Max.x + (chip.Min.x - previous.Max.x) * 0.5f, midY), chip.Min.x - previous.Max.x);
        }
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos(chip.Min);
        ImGui::InvisibleButton("##rapidStep", chip.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            AuroraSetTip("Click to choose Bind 1 or Bind 2 for this step.");
        }
        if (ImGui::IsItemClicked())
            ImGui::OpenPopup("##rapidSlot");
        const float hover = AuroraHoverBlend("##rapidStepHover", hovered);
        const int chipCode = action == 0 ? editCode : (selectedMode == 0 ? b.rapidSelect : b.rapidSelectFirst);
        const bool chipConflict = !missing && AuroraBindCodeConflict(chipCode);
        draw->AddRectFilled(chip.Min, chip.Max,
            chipConflict ? ImGui::GetColorU32(ImVec4(0.27f, 0.27f, 0.27f, 0.62f))
                : ImGui::GetColorU32(AuroraControlSurface(0.34f + hover * 0.18f)), aurora_radius_control);
        draw->AddRect(chip.Min, chip.Max,
            chipConflict ? ImGui::GetColorU32(ImVec4(0.6f, 0.6f, 0.6f, 0.60f + 0.26f * AuroraPulse(3.6f)))
                : AuroraToneU32(0.10f + hover * 0.12f),
            aurora_radius_control, 0, chipConflict ? 1.4f : 1.f);
        const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_label,
            label, chip.GetWidth() - 14.f);
        const float labelWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_label, fitted.c_str());
        draw->AddText(AuroraFont(small_font), aurora_font_label,
            ImVec2(chip.GetCenter().x - labelWidth * 0.5f, chip.GetCenter().y - 9.f),
            missing ? AuroraToneU32(0.80f)
                : chipConflict ? ImGui::GetColorU32(ImVec4(0.78f, 0.78f, 0.78f, 0.96f))
                : AuroraToneU32(0.84f), fitted.c_str());
        {
            const int row = action == 0 ? 6 : 5;
            const int current = action == 0 ? editSlot : selectSlot;
            std::vector<std::string> slotLabels;
            std::vector<bool> slotConflicts;
            for (int slot = 0; slot < 2; ++slot)
            {
                const int code = aurora_keybind_codes[row][slot];
                const std::string key = code != 0 ? AuroraBindText(code) : "Unbound";
                slotLabels.push_back(std::string("Bind ") + (slot == 0 ? "1" : "2") + "   " + key);
                slotConflicts.push_back(AuroraBindCodeConflict(code));
            }
            int chosen = -1;
            if (AuroraDrawBindSlotSelector("##rapidSlot", slotLabels, slotConflicts, current, &chosen))
            {
                if (action == 0)
                {
                    if (selectedMode == 0)
                        AuroraUtilitySetRapidEditSlot(chosen);
                    else
                        AuroraUtilitySetRapidResetEditSlot(chosen);
                }
                else if (selectedMode == 0)
                    AuroraUtilitySetRapidSelectSlot(chosen);
                else
                    AuroraUtilitySetRapidResetSelectSlot(chosen);
                AuroraRequestConfigSave();
            }
        }
        ImGui::PopID();
        previous = chip;
        cursorX = chip.Max.x + arrowGap;
    };

    sequenceChip(0, "##rapidFirst", firstLabel, b.rapidEdit <= 0);
    sequenceChip(1, "##rapidSecond", secondLabel, selectCode <= 0);

    float delay = static_cast<float>(selectedMode == 0 ? AuroraUtilityRapidDelayMs()
        : AuroraUtilityRapidResetDelayMs());
    const float previousDelay = delay;
    const float delayY = settingsCard.Max.y - pad - 36.f;
    draw->AddLine(ImVec2(x, delayY - 16.f), ImVec2(x + w, delayY - 16.f), AuroraToneU32(0.10f), 1.f);
    AuroraCrosshairSliderRow(draw, "##rapidSharedDelay", "Between edits", &delay,
        0.f, 250.f, "%.0f ms", x, delayY, w, "");
    if (delay != previousDelay)
    {
        AuroraSequenceSetDelay(AuroraSeqRapidEdit, 0, static_cast<int>(std::lround(delay)));
        AuroraRequestConfigSave();
    }

    AuroraCard(draw, summaryCard, 0.74f, 16.f);
    const float sx = summaryCard.Min.x + pad;
    const float sw = summaryCard.GetWidth() - pad * 2.f;
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(sx, summaryCard.Min.y + pad - 2.f),
        AuroraToneU32(0.88f), "Summary");
    auto summaryRow = [&](float rowY, const char* label, const std::string& value)
    {
        draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(sx, rowY - 1.f),
            AuroraToneU32(0.96f), label);
        const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), aurora_font_body,
            value.c_str(), sw * 0.56f);
        const float valueW = AuroraTextWidth(AuroraFont(aurora_semibold_font), aurora_font_body, fitted.c_str());
        draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_body,
            ImVec2(sx + sw - valueW, rowY - 1.f), AuroraToneU32(0.98f), fitted.c_str());
    };
    const float summaryTopRow = summaryCard.Min.y + pad + 30.f;
    const float summaryRowH = ImClamp((summaryCard.GetHeight() - pad * 2.f - 30.f) / 4.f, 40.f, 80.f);
    const char* summaryLabels[4] = { "Trigger", "Action", "Edit key", "Select key" };
    const std::string summaryValues[4] = {
        selectedMode == 0 ? "Building Edit" : "Reset Building Edit", selectedMode == 0 ? "Select" : "Select First", firstLabel, secondLabel };
    for (int row = 0; row < 4; ++row)
    {
        const float rowY = summaryTopRow + summaryRowH * static_cast<float>(row);
        summaryRow(rowY, summaryLabels[row], summaryValues[row]);
        if (row < 3)
        {
            const float lineY = rowY + summaryRowH * 0.5f + 8.f;
            draw->AddLine(ImVec2(sx, lineY), ImVec2(sx + sw, lineY), AuroraToneU32(0.10f), 1.f);
        }
    }
}


void AuroraDrawRapidEditPage(ImDrawList* draw, const ImRect& content)
{
    constexpr float kSoundBarSpace = 58.f;
    ImRect body = content;
    body.Max.y = ImMax(body.Min.y + 140.f, body.Max.y - kSoundBarSpace);
    AuroraDrawRapidEditPageBody(draw, body);
    const ImRect soundBar(ImVec2(content.Min.x, content.Max.y - 50.f), content.Max);
    AuroraDrawFeatureSoundBar(draw, soundBar, AuroraSeqRapidEdit);
}
static void AuroraDrawPickupPageBody(ImDrawList* draw, const ImRect& content)
{
    AuroraUtilityHotkeyCaptureTick();
    const bool pickupEnabled = AuroraUtilityPickupEnabled();
    char pickupHotkey[96] = {};
    const int pickupHotkeyVk = AuroraUtilityHotkey(AuroraUtilityHotkeyPickup);
    std::snprintf(pickupHotkey, sizeof(pickupHotkey), "%s",
        pickupHotkeyVk > 0 ? AuroraDragKeyLabel(pickupHotkeyVk).c_str() : "Not set");
    bool pickupHotkeyClicked = false;
    bool pickupHotkeyCleared = false;
    bool stateClicked = false;
    AuroraPageStatusHeader(draw, content, "Pickup", pickupEnabled ? "On" : "Off",
        pickupEnabled ? 1 : 0, pickupHotkey,
        g_utilityHotkeyRecording == AuroraUtilityHotkeyPickup,
        &pickupHotkeyClicked, &pickupHotkeyCleared,
        "Repeats the Interact sequence while the trigger is held.", &stateClicked);
    if (stateClicked)
    {
        AuroraUtilitySetPickupEnabled(!pickupEnabled);
        AuroraRequestConfigSave();
    }
    if (pickupHotkeyClicked)
        g_utilityHotkeyRecording = g_utilityHotkeyRecording == AuroraUtilityHotkeyPickup
            ? -1 : AuroraUtilityHotkeyPickup;
    if (pickupHotkeyCleared)
    {
        AuroraUtilitySetHotkey(AuroraUtilityHotkeyPickup, 0);
        AuroraRequestConfigSave();
    }
    const AuroraUtilityBindings b = AuroraUtilityGetBindings();
    // Round 30: compact sizes for 900x680, no blank 22 px band under an
    // unbound trigger, and cards that fill the page at full size.
    const bool compactPickup = content.GetHeight() < 600.f;
    const float pad = compactPickup ? 16.f : 20.f;
    const float gapC = compactPickup ? 12.f : 16.f;
    const float top = content.Min.y + kAuroraStatusHeaderHeight + 16.f;
    const bool narrow = content.GetWidth() < 860.f;
    const bool missing = b.pickup <= 0;
    const int measuredTenths = AuroraUtilityPickupMeasuredTenths();
    const bool hasMeasured = measuredTenths >= 0 && pickupEnabled;
    // Both cards stretch to the footer: left card = trigger, sequence and the
    // delay slider; timing card = delay, measured interval, steps, total time.
    const float pickupChipArea = compactPickup ? 80.f : 88.f;
    const float pickupTriggerRel = pad + 32.f + 14.f + 34.f;
    const float leftBase = pickupTriggerRel + pickupChipArea + 18.f + 52.f + pad;
    const float leftW = narrow ? content.GetWidth() : ImFloor((content.GetWidth() - gapC) * 0.55f);
    float leftH = leftBase;
    float rightH = narrow ? (compactPickup ? 132.f : 144.f) : 300.f;
    float pickupTop = top;
    if (!narrow)
    {
        // Side by side: both cards fill from the header to 8 px above the body
        // edge, the same bottom clearance other tabs use.
        leftH = rightH = ImMax(leftBase, content.Max.y - 8.f - top);
    }
    else
    {
        const float stackH = leftH + gapC + rightH;
        const float freeH = ImMax(0.f, (content.Max.y - top) - stackH);
        pickupTop = top + (compactPickup ? freeH * 0.5f : 0.f);
    }
    const ImRect card(ImVec2(content.Min.x, pickupTop), ImVec2(content.Min.x + leftW, pickupTop + leftH));
    const ImRect timingCard = narrow
        ? ImRect(ImVec2(content.Min.x, card.Max.y + gapC),
            ImVec2(content.Max.x, card.Max.y + gapC + rightH))
        : ImRect(ImVec2(card.Max.x + gapC, pickupTop), ImVec2(content.Max.x, pickupTop + rightH));
    AuroraCard(draw, card, 0.84f, kCardRounding);
    AuroraCard(draw, timingCard, 0.84f, kCardRounding);

    const float x = card.Min.x + pad;
    const float w = card.GetWidth() - pad * 2.f;

    float y = card.Min.y + pad;
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(x, y - 1.f),
        AuroraToneU32(0.94f), "Trigger");
    AuroraDrawUtilityTriggerChip(draw, ImRect(ImVec2(x + w - 168.f, y), ImVec2(x + w, y + 32.f)), 0, b.pickup);
    y += 32.f + 14.f;

    const int visibleSteps = 2;
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(x, y - 1.f),
        AuroraToneU32(0.94f), "Sequence");
    y += 34.f;

    float delay = static_cast<float>(AuroraUtilityPickupDelayTenths()) / 10.f;
    const float previousDelay = delay;
    const float chipTop = y;
    const float sliderY = card.Max.y - pad - 54.f;
    const float tileAvail = ImMax(104.f, sliderY - 14.f - chipTop);
    const float chipH = ImClamp(tileAvail * 0.55f, 72.f, 88.f);
    const float tileTop = chipTop + (tileAvail - chipH) * 0.5f;
    const float chipGap = narrow ? 56.f : 64.f;
    const float chipW = ImMax(48.f, (w - chipGap * (visibleSteps - 1)) / visibleSteps);
    const std::string pickupKeyName = b.pickup > 0 ? AuroraUtilityBindName(b.pickup) : std::string();
    for (int index = 0; index < visibleSteps; ++index)
    {
        const ImRect chip(ImVec2(x + index * (chipW + chipGap), tileTop),
            ImVec2(x + index * (chipW + chipGap) + chipW, tileTop + chipH));
        draw->AddRectFilled(chip.Min, chip.Max,
            ImGui::GetColorU32(AuroraControlSurface(missing ? 0.40f : 0.44f)), aurora_radius_control);
        draw->AddRect(chip.Min, chip.Max,
            missing ? AuroraToneU32(0.22f) : AuroraAccentColorU32(0.26f), aurora_radius_control, 0, 1.f);
        if (missing)
        {
            const char* placeholder = "Unbound";
            const float hintW = AuroraTextWidth(AuroraFont(small_font), 14.f, placeholder);
            draw->AddText(AuroraFont(small_font), 14.f,
                ImVec2(chip.GetCenter().x - hintW * 0.5f, chip.GetCenter().y - 9.5f),
                AuroraToneU32(0.94f), placeholder);
        }
        else
        {
            const char* caption = "Interact";
            const float captionW = AuroraTextWidth(AuroraFont(aurora_tiny_font), 12.f, caption);
            draw->AddText(AuroraFont(aurora_tiny_font), 12.f,
                ImVec2(chip.GetCenter().x - captionW * 0.5f, chip.GetCenter().y - 28.f),
                AuroraToneU32(0.86f), caption);
            const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), 20.f,
                pickupKeyName, chip.GetWidth() - 16.f);
            const float labelWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), 20.f, fitted.c_str());
            draw->AddText(AuroraFont(aurora_semibold_font), 20.f,
                ImVec2(chip.GetCenter().x - labelWidth * 0.5f, chip.GetCenter().y - 6.f),
                AuroraToneU32(0.90f), fitted.c_str());
        }
        if (index > 0)
        {
            const float arrowMid = tileTop + chipH * 0.5f;
            const float prevRight = chip.Min.x - chipGap;
            AuroraDrawUtilityArrow(draw, prevRight + 6.f, chip.Min.x - 6.f, arrowMid);
            AuroraDrawSequenceTransition(draw, AuroraSeqPickup, index - 1,
                ImVec2(prevRight + chipGap * 0.5f, arrowMid), chipGap);
        }
    }
    AuroraCrosshairSliderRow(draw, "##pickupDelay", "Delay between taps", &delay,
        0.f, 250.f, "%.1f ms", x, sliderY, w,
        "Wait after each Interact tap in 0.1 ms steps. 0.1 ms is as fast as possible.");
    if (delay != previousDelay)
    {
        const int value = static_cast<int>(std::lround(delay * 10.f));
        AuroraUtilitySetPickupDelayTenths(value);
        AuroraRequestConfigSave();
    }

    char delayValue[24] = {};
    std::snprintf(delayValue, sizeof(delayValue), "%.1f ms", AuroraUtilityPickupDelayTenths() / 10.0);
    char measuredValue[32] = {};
    if (hasMeasured)
        std::snprintf(measuredValue, sizeof(measuredValue), "%.1f ms", measuredTenths / 10.0);
    else
        std::snprintf(measuredValue, sizeof(measuredValue), "No data yet");
    char stepsValue[16] = {};
    std::snprintf(stepsValue, sizeof(stepsValue), "%d", visibleSteps);
    char totalValue[24] = {};
    std::snprintf(totalValue, sizeof(totalValue), "%.1f ms",
        (AuroraUtilityPickupDelayTenths() / 10.0) * visibleSteps);
    const float rx = timingCard.Min.x + pad;
    const float rw = timingCard.GetWidth() - pad * 2.f;
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(rx, timingCard.Min.y + pad - 1.f),
        AuroraToneU32(0.94f), "Timing");
    const char* statLabels[3] = { "Last measured interval", "Steps", "Total time" };
    const char* statValues[3] = { measuredValue, stepsValue, totalValue };
    const bool statMuted[3] = { !hasMeasured, false, false };
    const float tilesTop = timingCard.Min.y + pad + 38.f;
    const float tilesBottom = timingCard.Max.y - pad;
    const int statCols = narrow ? 3 : 1;
    const int statRows = narrow ? 1 : 3;
    const float statGapX = 10.f;
    const float statGapY = 10.f;
    const float statW = (rw - statGapX * (statCols - 1)) / statCols;
    const float statH = ImMax(40.f, (tilesBottom - tilesTop - statGapY * (statRows - 1)) / statRows);
    for (int stat = 0; stat < 3; ++stat)
    {
        const int col = stat % statCols;
        const int row = stat / statCols;
        const ImRect tile(ImVec2(rx + col * (statW + statGapX), tilesTop + row * (statH + statGapY)),
            ImVec2(rx + col * (statW + statGapX) + statW, tilesTop + row * (statH + statGapY) + statH));
        draw->AddRectFilled(tile.Min, tile.Max, ImGui::GetColorU32(AuroraSurface(0.24f)), 8.f);
        draw->AddRect(tile.Min, tile.Max, AuroraToneU32(0.07f), 8.f, 0, 1.f);
        const bool compact = statH < 58.f;
        // Label and value sit as one centered group so tall tiles never show
        // a large empty middle or a weak value pinned to the bottom edge.
        const float groupCenterY = tile.GetCenter().y;
        draw->AddText(AuroraFont(aurora_tiny_font), 13.f,
            ImVec2(tile.Min.x + 12.f, groupCenterY - (compact ? 18.f : 24.f)),
            AuroraToneU32(0.96f), statLabels[stat]);
        if (statMuted[stat])
            draw->AddText(AuroraFont(small_font), compact ? 13.f : 15.f,
                ImVec2(tile.Min.x + 12.f, groupCenterY + (compact ? -1.f : 2.f)),
                AuroraToneU32(0.96f), statValues[stat]);
        else
            draw->AddText(AuroraFont(aurora_semibold_font), compact ? 16.f : 24.f,
                ImVec2(tile.Min.x + 12.f, groupCenterY + (compact ? -2.f : -1.f)),
                AuroraToneU32(0.94f), statValues[stat]);
    }
}


void AuroraDrawPickupPage(ImDrawList* draw, const ImRect& content)
{
    constexpr float kSoundBarSpace = 58.f;
    ImRect body = content;
    body.Max.y = ImMax(body.Min.y + 140.f, body.Max.y - kSoundBarSpace);
    AuroraDrawPickupPageBody(draw, body);
    const ImRect soundBar(ImVec2(content.Min.x, content.Max.y - 50.f), content.Max);
    AuroraDrawFeatureSoundBar(draw, soundBar, AuroraSeqPickup);
}

static void AuroraDrawAutoBuildPageBody(ImDrawList* draw, const ImRect& content)
{
    AuroraUtilityHotkeyCaptureTick();
    const AuroraUtilityBindings b = AuroraUtilityGetBindings();
    const int trigger = AuroraUtilityAutoBuildTrigger();
    const int slot = AuroraUtilityAutoBuildSlot();
    const bool holding = AuroraUtilityAutoBuildHolding();
    bool autoEnabled = AuroraUtilityAutoBuildEnabled();
    const bool outputMissing = b.autoBuild <= 0;

    char triggerLabel[96] = {};
    if (trigger > 0)
        AuroraHotkeyLabelFor(triggerLabel, sizeof(triggerLabel), trigger, 0);
    else
        std::snprintf(triggerLabel, sizeof(triggerLabel), "Not set");

    bool hotkeyClicked = false;
    bool hotkeyCleared = false;
    bool stateClicked = false;
    AuroraPageStatusHeader(draw, content, "Auto Build",
        autoEnabled ? (holding ? "Holding" : "On") : "Off",
        autoEnabled ? (holding ? 2 : 1) : 0, triggerLabel,
        g_utilityTriggerRecording == 1, &hotkeyClicked, &hotkeyCleared,
        "", &stateClicked);
    if (stateClicked)
    {
        AuroraUtilitySetAutoBuildEnabled(!autoEnabled);
        AuroraRequestConfigSave();
        autoEnabled = !autoEnabled;
    }
    if (hotkeyClicked)
        g_utilityTriggerRecording = g_utilityTriggerRecording == 1 ? -1 : 1;
    if (hotkeyCleared)
    {
        AuroraUtilitySetAutoBuildTrigger(0);
        AuroraRequestConfigSave();
    }

    const float pad = 20.f;
    const float top = content.Min.y + kAuroraStatusHeaderHeight + 16.f;
    const float gapC = 16.f;
    const bool triggerWarning = trigger <= 0;
    const bool outputWarning = !triggerWarning && outputMissing;
    const bool conflictWarning = !triggerWarning && !outputWarning
        && AuroraKeyHasConflict(AuroraCollectActiveKeyUses(), trigger);
    const bool hasWarning = triggerWarning || outputWarning || conflictWarning;
    // Round 30: no empty 24 px slot. The Output card is content sized at every
    // size (the warning band is only kept when a real line is drawn in it),
    // and the Sequence card takes the spare height so no page band remains.
    const float baseOutH = pad + 30.f + 48.f + 8.f + (hasWarning ? 26.f : 0.f) + pad;
    const float fillH = ImMax(140.f, content.Max.y - top - 8.f);
    const float outH = baseOutH;
    const float editorH = ImMax(140.f, fillH - gapC - outH);
    const float autoTop = top;
    const ImRect card(ImVec2(content.Min.x, autoTop), ImVec2(content.Max.x, autoTop + outH));
    const ImRect editorRect(ImVec2(content.Min.x, card.Max.y + gapC),
        ImVec2(content.Max.x, card.Max.y + gapC + editorH));
    AuroraCard(draw, card, 0.84f, kCardRounding);
    const float x = card.Min.x + pad;
    const float w = card.GetWidth() - pad * 2.f;
    float y = card.Min.y + pad;

    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(x, y),
        AuroraToneU32(0.90f), "Output");
    const float restTop = card.Min.y + pad + 34.f;
    const float restBlockH = 48.f + 8.f + (hasWarning ? 26.f : 0.f);
    y = restTop + ImMax(0.f, (card.Max.y - pad - restTop - restBlockH) * 0.5f);

    const float labelCol = ImClamp(w * 0.42f, 128.f, 176.f);
    const ImRect chip(ImVec2(x + labelCol, y), ImVec2(x + w, y + 48.f));
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(x, chip.GetCenter().y - 9.f), AuroraToneU32(0.96f), "Place building output");
    ImGui::PushID("##autoOutput");
    ImGui::SetCursorScreenPos(chip.Min);
    ImGui::InvisibleButton("##autoChip", chip.GetSize());
    const bool chipHovered = ImGui::IsItemHovered();
    if (chipHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
        ImGui::OpenPopup("##AutoBuildSlotPopup");
    const float chipHover = AuroraHoverBlend("##autoChipHover", chipHovered);
    draw->AddRectFilled(chip.Min, chip.Max,
        ImGui::GetColorU32(AuroraControlSurface(outputMissing ? 0.38f : 0.34f + chipHover * 0.18f)), aurora_radius_control);
    draw->AddRect(chip.Min, chip.Max,
        outputMissing ? AuroraToneU32(0.24f + chipHover * 0.14f) : AuroraToneU32(0.10f + chipHover * 0.12f),
        aurora_radius_control, 0, 1.f);
    const std::string outputLabel = slot < 0 || b.autoBuild <= 0 ? "Unbound"
        : AuroraUtilityBindName(b.autoBuild);
    const bool outputBound = slot >= 0 && !outputMissing;
    const float outputWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), 17.f, outputLabel.c_str());
    draw->AddText(AuroraFont(aurora_semibold_font), 17.f,
        ImVec2(chip.GetCenter().x - outputWidth * 0.5f, chip.GetCenter().y - 9.5f),
        outputBound ? AuroraToneU32(0.96f) : AuroraToneU32(0.92f), outputLabel.c_str());
    {
        std::vector<std::string> slotLabels;
        std::vector<bool> slotConflicts;
        for (int optionSlot = 0; optionSlot < 2; ++optionSlot)
        {
            const int code = aurora_keybind_codes[4][optionSlot];
            const std::string key = code != 0 ? AuroraBindText(code) : "Unbound";
            slotLabels.push_back(std::string("Bind ") + (optionSlot == 0 ? "1" : "2") + "   " + key);
            slotConflicts.push_back(AuroraBindCodeConflict(code));
        }
        slotLabels.push_back("Unbound");
        slotConflicts.push_back(false);
        const int current = slot < 0 ? 2 : slot;
        int chosen = -1;
        if (AuroraDrawBindSlotSelector("##AutoBuildSlotPopup", slotLabels, slotConflicts, current, &chosen))
        {
            AuroraUtilitySetAutoBuildSlot(chosen == 2 ? -1 : chosen);
            AuroraRequestConfigSave();
        }
    }
    ImGui::PopID();

    y = chip.Max.y + 16.f;
    // Round 30: every warning branch draws one clear line, and the band is
    // only reserved when a line is really shown. The unbound output state is
    // shown here once, in plain words, with no blank slot anywhere.
    if (triggerWarning)
    {
        draw->AddText(AuroraFont(small_font), 14.f, ImVec2(x, y),
            AuroraToneU32(0.92f), "Set an activation key before using Auto Build.");
    }
    else if (outputWarning)
    {
        draw->AddText(AuroraFont(small_font), 14.f, ImVec2(x, y),
            AuroraToneU32(0.94f), "Output is unbound. Pick a Place Building bind.");
    }
    else if (conflictWarning)
    {
        draw->AddText(AuroraFont(small_font), 14.f, ImVec2(x, y),
            AuroraToneU32(0.92f), "This activation key conflicts with another active macro.");
    }

    std::string autoSteps[2] = {
        trigger > 0 ? triggerLabel : "Unbound",
        b.autoBuild > 0 ? AuroraUtilityBindName(b.autoBuild) : "Unbound"
    };
    bool autoMissing[2] = { trigger <= 0, b.autoBuild <= 0 };
    AuroraDrawSequenceEditorCard(draw, editorRect, AuroraSeqAutoBuild,
        autoSteps, 2, autoMissing, nullptr);
}


void AuroraDrawAutoBuildPage(ImDrawList* draw, const ImRect& content)
{
    constexpr float kSoundBarSpace = 58.f;
    ImRect body = content;
    body.Max.y = ImMax(body.Min.y + 140.f, body.Max.y - kSoundBarSpace);
    AuroraDrawAutoBuildPageBody(draw, body);
    const ImRect soundBar(ImVec2(content.Min.x, content.Max.y - 50.f), content.Max);
    AuroraDrawFeatureSoundBar(draw, soundBar, AuroraSeqAutoBuild);
}

static int g_wallBindMenu = -1;
static int g_wallBindMenuFrame = 0;
static double g_wallBindMenuOpened = 0.0;
static ImVec2 g_wallBindMenuAnchor(0.f, 0.f);

static int g_wallCapture = 0; // 1 activation, 2 shoot

static void AuroraDrawWallBindMenu(const ImRect& content);

void AuroraCancelAllPageCaptures()
{
    AuroraCancelBindCapture();
    g_utilityHotkeyRecording = -1;
    g_utilityTriggerRecording = -1;
    g_prefireBoxHotkeyRecording = false;
    g_prefireOverlayHotkeyRecording = false;
    g_wallHotkeyCapture = false;
    g_suspend_hotkey_capture = false;
    g_wallCapture = 0;
    g_wallBindMenu = -1;
    g_dragBindMenu = -1;
    g_soundPopupOpen = false;
    g_utilityEscapeTarget = -1;
    // Round 24: leaving a tab or settings section closes every dialog and
    // clears its state, so no dark scrim is left behind without a dialog.
    g_profileConfirmOpen = false;
    g_profileImportCodeOpen = false;
    g_profileExportOpen = false;
    g_profileDeleteOpen = false;
    g_profilePendingText.clear();
    g_hotkeyPickerOpen = false;
    g_crosshairColorOpen = false;
    g_crosshairPresetsOpen = false;
    g_crosshairSaveOpen = false;
    g_crosshairExportOpen = false;
    g_crosshairImportPrompt = false;
}

bool AuroraWallCaptureActive()
{
    return g_wallCapture != 0;
}


static void AuroraDrawWallBindMenu(const ImRect& content)
{
    if (g_wallBindMenu < 0)
        return;
    const int row = g_wallBindMenu == 0 ? 4 : 0;
    const int selected = g_wallBindMenu == 0 ? AuroraUtilityWallRetakeBuildSlot()
        : AuroraUtilityWallRetakeWallSlot();
    const float width = 246.f;
    const float height = 118.f;
    const ImVec2 bindDisplay = ImGui::GetIO().DisplaySize;
    float x = ImFloor((bindDisplay.x - width) * 0.5f);
    float y = ImFloor((bindDisplay.y - height) * 0.5f - 18.f);
    const float t = static_cast<float>(ImClamp((ImGui::GetTime() - g_wallBindMenuOpened) / 0.12, 0.0, 1.0));
    y += (1.f - t) * 5.f;

    AuroraDrawPopupBackdrop();
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
    ImGui::PushStyleColor(ImGuiCol_Border, AuroraAccentColorU32(0.20f + 0.12f * t));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
    bool windowHovered = false;
    if (ImGui::Begin("##AuroraWallBindMenu", nullptr, flags))
    {
        windowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        ImDrawList* menuDraw = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetWindowPos();
        menuDraw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, origin + ImVec2(14.f, 11.f),
            AuroraToneU32(0.84f), g_wallBindMenu == 0 ? "Wall Retake build key" : "Wall Retake wall key");
        for (int slot = 0; slot < 2; ++slot)
        {
            const int code = aurora_keybind_codes[row][slot];
            const ImRect rowRect(origin + ImVec2(8.f, 32.f + slot * 38.f),
                origin + ImVec2(width - 8.f, 66.f + slot * 38.f));
            ImGui::PushID(slot);
            ImGui::SetCursorScreenPos(rowRect.Min);
            ImGui::InvisibleButton("##bind", rowRect.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (hovered && ImGui::IsItemClicked())
            {
                if (g_wallBindMenu == 0)
                    AuroraUtilitySetWallRetakeSlots(slot, AuroraUtilityWallRetakeWallSlot());
                else
                    AuroraUtilitySetWallRetakeSlots(AuroraUtilityWallRetakeBuildSlot(), slot);
                AuroraRequestConfigSave();
                g_wallBindMenu = -1;
            }
            const bool active = selected == slot;
            if (active)
                menuDraw->AddRectFilled(rowRect.Min, rowRect.Max, AuroraAccentColorU32(0.08f), aurora_radius_control);
            else if (hovered)
                menuDraw->AddRectFilled(rowRect.Min, rowRect.Max, AuroraToneU32(0.045f), aurora_radius_control);
            if (active)
            {
                menuDraw->AddRect(rowRect.Min, rowRect.Max, AuroraAccentColorU32(0.26f), aurora_radius_control, 0, 1.f);
                menuDraw->AddCircleFilled(ImVec2(rowRect.Min.x + 12.f, rowRect.GetCenter().y),
                    2.6f, AuroraAccentColorU32(0.82f), 10);
            }
            menuDraw->AddText(AuroraFont(small_font), aurora_font_body,
                ImVec2(rowRect.Min.x + 21.f, rowRect.GetCenter().y - 8.f),
                AuroraToneU32(code == 0 ? 0.86f : 0.90f), slot == 0 ? "Bind 1" : "Bind 2");
            const ImRect cap(ImVec2(rowRect.Max.x - 112.f, rowRect.Min.y + 4.f),
                ImVec2(rowRect.Max.x - 8.f, rowRect.Max.y - 4.f));
            menuDraw->AddRectFilled(cap.Min, cap.Max, ImGui::GetColorU32(AuroraControlSurface(0.46f)), 8.f);
            menuDraw->AddRect(cap.Min, cap.Max, AuroraToneU32(0.10f), 8.f, 0, 1.f);
            const std::string label = code == 0 ? "Unbound" : AuroraBindText(code);
            const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                label, cap.GetWidth() - 12.f);
            const float labelWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, fitted.c_str());
            menuDraw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                ImVec2(cap.GetCenter().x - labelWidth * 0.5f, cap.GetCenter().y - 7.f),
                AuroraToneU32(code == 0 ? 0.86f : 0.90f), fitted.c_str());
            ImGui::PopID();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            g_wallBindMenu = -1;
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    if (g_wallBindMenu >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
        && ImGui::GetFrameCount() > g_wallBindMenuFrame + 1 && !windowHovered)
        g_wallBindMenu = -1;
}

static void AuroraDrawWallRetakePageBody(ImDrawList* draw, const ImRect& content)
{
    bool enabled = AuroraUtilityWallRetakeEnabled();
    const bool holding = AuroraUtilityWallRetakeHolding();

    if (g_wallCapture != 0)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            g_wallCapture = 0;
        }
        else
        {
            int captured = 0;
            const bool mouseInsidePage = content.Contains(ImGui::GetIO().MousePos);
            for (int button = 0; button < 3 && captured == 0; ++button)
            {
                if (!ImGui::IsMouseClicked(button))
                    continue;
                if (!mouseInsidePage)
                {
                    g_wallCapture = 0;
                    break;
                }
                captured = button == 0 ? VK_LBUTTON : button == 1 ? VK_RBUTTON : VK_MBUTTON;
            }
            for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart && captured == 0; ++key)
            {
                if (key == ImGuiKey_Escape || !ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
                    continue;
                captured = AuroraVirtualKeyFromImGuiKey(key);
            }
            if (captured > 0)
            {
                if (g_wallCapture == 1)
                    AuroraUtilitySetWallRetakeActivation(captured);
                else
                    AuroraUtilitySetWallRetakeShoot(captured);
                g_wallCapture = 0;
                AuroraRequestConfigSave();
            }
        }
    }

    char activationLabel[96] = {};
    const int activation = AuroraUtilityWallRetakeActivation();
    if (activation > 0)
        AuroraHotkeyLabelFor(activationLabel, sizeof(activationLabel), activation, 0);
    else
        std::snprintf(activationLabel, sizeof(activationLabel), "Unbound");
    bool hotkeyClicked = false;
    bool hotkeyCleared = false;
    bool stateClicked = false;
    AuroraPageStatusHeader(draw, content, "Wall Retake",
        enabled ? (holding ? "Holding" : "On") : "Off",
        enabled ? (holding ? 2 : 1) : 0, activationLabel, g_wallCapture == 1,
        &hotkeyClicked, &hotkeyCleared, "", &stateClicked);
    if (stateClicked)
    {
        AuroraUtilitySetWallRetakeEnabled(!enabled);
        AuroraRequestConfigSave();
    }
    if (hotkeyClicked)
        g_wallCapture = g_wallCapture == 1 ? 0 : 1;
    if (hotkeyCleared)
    {
        AuroraUtilitySetWallRetakeActivation(0);
        AuroraRequestConfigSave();
    }

    const AuroraUtilityBindings b = AuroraUtilityGetBindings();
    const float pad = 20.f;
    const float gap = 16.f;
    const float top = content.Min.y + kAuroraStatusHeaderHeight + 16.f;
    const float topHeight = 96.f;
    const bool narrowSeq = content.GetWidth() < 880.f;
    const float bottomMinH = narrowSeq ? 304.f : 174.f;
    // Round 30: stack sits under the header and the Sequence card takes the
    // spare height, so no dead page band sits above or below the cards.
    const float wallTop = top;
    const float bottomH = ImMax(bottomMinH, content.Max.y - 8.f - (wallTop + topHeight + gap));
    const ImRect topCard(ImVec2(content.Min.x, wallTop), ImVec2(content.Max.x, wallTop + topHeight));
    const ImRect bottomCard(ImVec2(content.Min.x, wallTop + topHeight + gap),
        ImVec2(content.Max.x, wallTop + topHeight + gap + bottomH));
    AuroraCard(draw, topCard, 0.80f, kCardRounding);
    AuroraCard(draw, bottomCard, 0.80f, kCardRounding);

    const float innerW = topCard.GetWidth() - pad * 2.f;
    const float rowY = topCard.GetCenter().y;
    // Round 23: the Activation row is centered as one group and the key chip
    // grows with the card, so there is no empty right half at wide sizes.
    const char* activationTitle = "Activation";
    const float activationTitleW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, activationTitle);
    const float activationStateW = AuroraTextWidth(AuroraFont(aurora_semibold_font), aurora_font_body,
        holding ? "Holding" : (enabled ? "On" : "Off"));
    const float keyW = ImClamp(innerW * 0.42f, 190.f, 420.f);
    const float activationGroupW = activationTitleW + 28.f + keyW + 28.f + 44.f + 12.f + activationStateW;
    const float ax = topCard.Min.x + ImMax(pad, (topCard.GetWidth() - activationGroupW) * 0.5f);
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(ax, rowY - 9.f), AuroraToneU32(0.94f), activationTitle);

    const float keyX = ax + activationTitleW + 28.f;
    const ImRect activationChip(ImVec2(keyX, rowY - 22.f), ImVec2(keyX + keyW, rowY + 22.f));
    ImGui::PushID("##wallActivationBig");
    ImGui::SetCursorScreenPos(activationChip.Min);
    ImGui::InvisibleButton("##activation", activationChip.GetSize());
    const bool activationHovered = ImGui::IsItemHovered();
    if (activationHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
        g_wallCapture = g_wallCapture == 1 ? 0 : 1;
    ImGui::PopID();
    draw->AddRectFilled(activationChip.Min, activationChip.Max,
        ImGui::GetColorU32(AuroraControlSurface(0.36f + (activationHovered ? 0.14f : 0.f))), 10.f);
    draw->AddRect(activationChip.Min, activationChip.Max,
        g_wallCapture == 1 ? AuroraAccentColorU32(0.55f) : AuroraToneU32(0.20f), 10.f, 0, 1.f);
    const std::string activationText = g_wallCapture == 1 ? "Press a key..."
        : (activation > 0 ? activationLabel : "Unbound");
    const std::string fittedActivation = AuroraCrosshairFitText(AuroraFont(aurora_semibold_font), 17.f,
        activationText, activationChip.GetWidth() - 16.f);
    const float activationTextWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), 17.f, fittedActivation.c_str());
    draw->AddText(AuroraFont(aurora_semibold_font), 17.f,
        ImVec2(activationChip.GetCenter().x - activationTextWidth * 0.5f, activationChip.GetCenter().y - 9.5f),
        activation > 0 || g_wallCapture == 1 ? AuroraToneU32(0.94f) : AuroraToneU32(0.92f), fittedActivation.c_str());

    const ImRect toggleRect(ImVec2(activationChip.Max.x + 28.f, rowY - 12.f),
        ImVec2(activationChip.Max.x + 28.f + 44.f, rowY + 12.f));
    bool toggleEnabled = enabled;
    AuroraCrosshairSwitch(draw, "##wallEnabledSwitch", toggleRect, &toggleEnabled);
    if (toggleEnabled != enabled)
    {
        AuroraUtilitySetWallRetakeEnabled(toggleEnabled);
        AuroraRequestConfigSave();
        enabled = toggleEnabled;
    }
    draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_body,
        ImVec2(toggleRect.Max.x + 12.f, rowY - 9.f),
        enabled ? ImGui::GetColorU32(AuroraSoftGreen()) : AuroraToneU32(0.86f),
        enabled ? (holding ? "Holding" : "On") : "Off");

    const float sx = bottomCard.Min.x + pad;
    const float seqInner = bottomCard.GetWidth() - pad * 2.f;
    draw->AddText(AuroraFont(small_font), 14.f,
        ImVec2(sx, bottomCard.Min.y + pad), AuroraToneU32(0.94f), "Sequence");
    const int stepCount = 5;
    const float arrowGap = narrowSeq ? 60.f : 64.f;
    const float tileWidth = narrowSeq
        ? ImMax(64.f, (seqInner - arrowGap * 2.f) / 3.f)
        : ImMax(48.f, (seqInner - arrowGap * (stepCount - 1)) / stepCount);
    const float areaTop = bottomCard.Min.y + pad + 32.f;
    const float areaBottom = bottomCard.Max.y - pad;
    const float areaH = ImMax(40.f, areaBottom - areaTop);
    float tileHeight = 104.f;
    float rowStep = 0.f;
    float seqTop = areaTop;
    if (narrowSeq)
    {
        // Round 23: two rows of tiles share the card height with equal top,
        // middle and bottom breathing room.
        const float rowGap = ImClamp(areaH * 0.08f, 12.f, 24.f);
        tileHeight = ImClamp((areaH - rowGap) * 0.5f, 86.f, 112.f);
        rowStep = tileHeight + rowGap;
        const float blockH = tileHeight * 2.f + rowGap;
        seqTop = areaTop + ImMax(0.f, (areaH - blockH) * 0.5f);
    }
    else
    {
        // Round 23: one row of taller tiles centered in the card, so no big
        // dead band above or below the row.
        tileHeight = ImClamp(areaH * 0.72f, 104.f, 168.f);
        seqTop = areaTop + ImMax(0.f, (areaH - tileHeight) * 0.5f);
    }

    const int shootCode = AuroraUtilityWallRetakeShoot();
    const std::string labels[5] = {
        b.wallBuild > 0 ? AuroraUtilityBindName(b.wallBuild) : "Click to set key",
        "Gap",
        g_wallCapture == 2 ? "Press a key..." : (shootCode > 0 ? AuroraUtilityBindName(shootCode) : "Click to set key"),
        "Gap",
        b.wallWall > 0 ? AuroraUtilityBindName(b.wallWall) : "Click to set key"
    };
    const bool interactive[5] = { true, false, true, false, true };
    const bool missing[5] = { b.wallBuild <= 0, false, shootCode <= 0, false, b.wallWall <= 0 };

    for (int index = 0; index < 5; ++index)
    {
        const int row = narrowSeq && index >= 3 ? 1 : 0;
        const int col = narrowSeq ? (index < 3 ? index : index - 3) : index;
        const float rowOffset = 0.f;
        const float tileX = sx + col * (tileWidth + arrowGap) + rowOffset;
        const float tileY = seqTop + row * rowStep;
        const ImRect tile(ImVec2(tileX, tileY), ImVec2(tileX + tileWidth, tileY + tileHeight));
        const bool firstInRow = narrowSeq ? (index == 0 || index == 3) : (index == 0);
        if (narrowSeq && index == 3)
        {
            // Round 31: a clear elbow connector shows the wrap from the end of
            // row one down to the start of row two.
            const ImVec2 from(sx + 2.f * (tileWidth + arrowGap) + tileWidth * 0.5f, seqTop + tileHeight);
            const ImVec2 to(sx + tileWidth * 0.5f, seqTop + rowStep);
            const float wrapY = from.y + (rowStep - tileHeight) * 0.5f;
            const ImU32 wrapColor = AuroraToneU32(0.68f);
            draw->AddLine(from, ImVec2(from.x, wrapY), wrapColor, 1.5f);
            draw->AddLine(ImVec2(from.x, wrapY), ImVec2(to.x, wrapY), wrapColor, 1.5f);
            draw->AddLine(ImVec2(to.x, wrapY), ImVec2(to.x, to.y - 7.f), wrapColor, 1.5f);
            draw->AddLine(ImVec2(to.x, to.y - 2.f), ImVec2(to.x - 5.f, to.y - 9.f), wrapColor, 1.5f);
            draw->AddLine(ImVec2(to.x, to.y - 2.f), ImVec2(to.x + 5.f, to.y - 9.f), wrapColor, 1.5f);
        }
        if (!firstInRow)
        {
            const float midY = tile.GetCenter().y;
            const float prevRight = tile.Min.x - arrowGap;
            AuroraDrawLucideArrowRight(draw, ImVec2(prevRight + 4.f, midY - 8.f),
                ImVec2(prevRight + 18.f, midY + 8.f), AuroraToneU32(0.68f));
            if (index - 1 < stepCount - 1)
                AuroraDrawSequenceTransition(draw, AuroraSeqWallRetake, index - 1,
                    ImVec2(prevRight + arrowGap * 0.5f, midY), arrowGap);
        }

        bool hovered = false;
        if (interactive[index])
        {
            ImGui::PushID(700 + index);
            ImGui::SetCursorScreenPos(tile.Min);
            ImGui::InvisibleButton("##wallKey", tile.GetSize());
            hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (hovered && ImGui::IsItemClicked())
            {
                if (index == 0)
                    g_wallBindMenu = 0;
                else if (index == 4)
                    g_wallBindMenu = 1;
                else
                    g_wallCapture = g_wallCapture == 2 ? 0 : 2;
                g_wallBindMenuFrame = ImGui::GetFrameCount();
                g_wallBindMenuOpened = ImGui::GetTime();
                g_wallBindMenuAnchor = tile.Min;
            }
            ImGui::PopID();
        }
        const float hover = interactive[index] ? AuroraHoverBlend("##wallKeyHover", hovered) : 0.f;
        const int tileCode = index == 0 ? b.wallBuild : index == 2 ? shootCode : b.wallWall;
        const bool tileConflict = interactive[index] && !missing[index] && AuroraBindCodeConflict(tileCode);
        draw->AddRectFilled(tile.Min, tile.Max,
            !interactive[index] ? ImGui::GetColorU32(AuroraControlSurface(0.36f))
                : tileConflict ? ImGui::GetColorU32(ImVec4(0.27f, 0.27f, 0.27f, 0.62f))
                : ImGui::GetColorU32(AuroraControlSurface(0.34f + hover * 0.16f)), 12.f);
        draw->AddRect(tile.Min, tile.Max,
            tileConflict ? ImGui::GetColorU32(ImVec4(0.6f, 0.6f, 0.6f, 0.60f + 0.26f * AuroraPulse(3.6f)))
                : !interactive[index] ? AuroraToneU32(0.10f)
                : index == 2 && g_wallCapture == 2 ? AuroraAccentColorU32(0.55f)
                : missing[index] ? AuroraToneU32(0.32f + hover * 0.10f)
                : AuroraAccentColorU32(0.24f + hover * 0.14f),
            12.f, 0, tileConflict || (index == 2 && g_wallCapture == 2) ? 1.4f : 1.f);
        const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), 18.f,
            labels[index], tile.GetWidth() - 16.f);
        const float labelWidth = AuroraTextWidth(AuroraFont(small_font), 18.f, fitted.c_str());
        draw->AddText(AuroraFont(small_font), 18.f,
            ImVec2(tile.GetCenter().x - labelWidth * 0.5f, tile.GetCenter().y - 10.f),
            !interactive[index] ? AuroraToneU32(0.90f)
                : missing[index] ? AuroraToneU32(0.96f)
                : tileConflict ? ImGui::GetColorU32(ImVec4(0.79f, 0.79f, 0.79f, 0.96f))
                : AuroraToneU32(0.90f), fitted.c_str());

    }

    AuroraDrawWallBindMenu(content);

}


void AuroraDrawWallRetakePage(ImDrawList* draw, const ImRect& content)
{
    constexpr float kSoundBarSpace = 58.f;
    ImRect body = content;
    body.Max.y = ImMax(body.Min.y + 140.f, body.Max.y - kSoundBarSpace);
    AuroraDrawWallRetakePageBody(draw, body);
    const ImRect soundBar(ImVec2(content.Min.x, content.Max.y - 50.f), content.Max);
    AuroraDrawFeatureSoundBar(draw, soundBar, AuroraSeqWallRetake);
}

void AuroraDrawEmptyPage(ImDrawList* draw, const ImRect& content)
{
    const float markSize = ImClamp(content.GetWidth() * 0.22f, 120.f, 200.f);
    const ImVec2 center = content.GetCenter();
    AuroraDrawLogoMark(draw, ImVec2(center.x - markSize * 0.5f, center.y - markSize * 0.5f - 24.f),
        ImVec2(center.x + markSize * 0.5f, center.y + markSize * 0.5f - 24.f), 0.16f);
    AuroraDrawWordmark(draw, center.x, center.y + markSize * 0.5f + 4.f, "AURORA", 16.f, 8.f, 0.20f);
}

struct AuroraModulePreview
{
    const char* subtitle;
    const char* summaryA;
    const char* summaryB;
    const char* tags[3];
};

static AuroraModulePreview AuroraGetModulePreview(const char* title)
{
    if (std::strcmp(title, "Drag Edit") == 0)
        return { "Precision drag-edit controls and input tuning.",
            "Shape every drag with adjustable timing,",
            "sensitivity, and activation behavior.",
            { "TIMING", "SENSITIVITY", "PROFILES" } };
    if (std::strcmp(title, "Prefire") == 0)
        return { "Prefire timing, activation, and aim behavior.",
            "Tune prefire activation and response before",
            "the module is connected to live input.",
            { "ACTIVATION", "DELAY", "MODES" } };
    if (std::strcmp(title, "Double Edit") == 0)
        return { "Chain two edits into one timed action.",
            "Sequence two edits with repeat and timing",
            "controls in a single, readable workflow.",
            { "SEQUENCE", "REPEAT", "TIMING" } };
    if (std::strcmp(title, "Pickup") == 0)
        return { "Pickup radius, filtering, and automation rules.",
            "Define what gets picked up, when it runs,",
            "and how far Aurora will look for it.",
            { "RADIUS", "FILTERS", "RULES" } };
    if (std::strcmp(title, "Auto Build") == 0)
        return { "Queued building with placement controls.",
            "Prepare a placement queue, review each step,",
            "and keep repeat builds under control.",
            { "QUEUE", "PLACEMENT", "PRESETS" } };
    if (std::strcmp(title, "Wall Retake") == 0)
        return { "Save, restore, and repeat wall retakes.",
            "Keep retake positions ready and return to",
            "them with a single, repeatable input.",
            { "SLOTS", "RESTORE", "REPEAT" } };
    if (std::strcmp(title, "Crosshairs") == 0)
        return { "Preview and tune crosshair appearance.",
            "Compare crosshair styles, colors, and scale",
            "in one focused preview workspace.",
            { "STYLE", "COLOR", "PREVIEW" } };
    if (std::strcmp(title, "Keybinds") == 0)
        return { "Every menu shortcut in one place.",
            "Review, remap, and audit every shortcut",
            "from a single, conflict-aware index.",
            { "SHORTCUTS", "CONFLICTS", "RESET" } };
    return { "Module preview for this workspace.",
        "This interface is staged for a focused",
        "feature pass in a future build.",
        { "PREVIEW", "LAYOUT", "SHELL" } };
}

static void AuroraCenteredText(ImDrawList* draw, ImFont* font, float size, float centerX, float y,
    ImU32 color, const char* text)
{
    const float width = AuroraTextWidth(font, size, text);
    draw->AddText(font, size, ImVec2(centerX - width * 0.5f, y), color, text);
}

static void AuroraPrefireBoxPreview(ImDrawList* draw, const ImRect& rect, const AuroraPrefireSettings& settings)
{
    draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(ImVec4(0.075f, 0.075f, 0.080f, 1.f)), 8.f);
    draw->AddRect(rect.Min, rect.Max, AuroraAccentColorU32(0.62f), 8.f, 0, 1.f);

    RECT monitor = { 0, 0, 1920, 1080 };
    if (!AuroraPrefireMonitorRect(settings.monitorIndex, monitor))
        monitor = RECT{ 0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN) };
    const int vx = monitor.left;
    const int vy = monitor.top;
    const int vw = ImMax(1, static_cast<int>(monitor.right - monitor.left));
    const int vh = ImMax(1, static_cast<int>(monitor.bottom - monitor.top));
    const float padding = 8.f;
    const float scale = ImMin((rect.GetWidth() - padding * 2.f) / vw,
        (rect.GetHeight() - padding * 2.f) / vh);
    const ImVec2 screenMin(rect.GetCenter().x - vw * scale * 0.5f,
        rect.GetCenter().y - vh * scale * 0.5f);
    const ImVec2 screenMax(screenMin.x + vw * scale, screenMin.y + vh * scale);

    draw->AddRectFilled(screenMin, screenMax, ImGui::GetColorU32(ImVec4(0.11f, 0.11f, 0.12f, 1.f)), 4.f);
    draw->AddRect(screenMin, screenMax, AuroraToneU32(0.14f), 4.f, 0, 1.f);

    const float boxLeft = ImClamp(screenMin.x + (settings.boxLeft - vx) * scale, screenMin.x, screenMax.x);
    const float boxTop = ImClamp(screenMin.y + (settings.boxTop - vy) * scale, screenMin.y, screenMax.y);
    const float boxRight = ImClamp(screenMin.x + (settings.boxRight - vx) * scale, screenMin.x, screenMax.x);
    const float boxBottom = ImClamp(screenMin.y + (settings.boxBottom - vy) * scale, screenMin.y, screenMax.y);
    if (boxRight > boxLeft && boxBottom > boxTop)
    {
        const ImRect box(ImVec2(boxLeft, boxTop), ImVec2(boxRight, boxBottom));
        draw->AddRectFilled(box.Min, box.Max, AuroraAccentColorU32(settings.drawBox ? 0.18f : 0.10f), 3.f);
        draw->AddRect(box.Min, box.Max, AuroraAccentColorU32(settings.drawBox ? 0.86f : 0.62f), 3.f, 0, 1.f);
    }
}

static void AuroraPrefireTargetRow(ImDrawList* draw, const ImRect& row, int slot,
    const AuroraPrefireSettings& settings)
{
    ImGui::PushID(slot);
    const float swatchSize = ImClamp(row.GetHeight() - 12.f, 32.f, 44.f);
    const float swatchTop = row.Min.y + (row.GetHeight() - swatchSize) * 0.5f;
    const ImRect swatch(ImVec2(row.Min.x, swatchTop), ImVec2(row.Min.x + swatchSize, swatchTop + swatchSize));
    const ImRect pick(ImVec2(row.Max.x - 58.f, row.GetCenter().y - 14.f),
        ImVec2(row.Max.x, row.GetCenter().y + 14.f));

    ImGui::SetCursorScreenPos(swatch.Min);
    if (ImGui::InvisibleButton("##targetSwatch", swatch.GetSize()))
    {
        PickerState& state = g_pickers[2 + slot];
        if (state.open)
            state.open = false;
        else
            OpenPicker(2 + slot, ImVec2(swatch.Max.x + 8.f, swatch.Min.y));
    }
    const bool swatchHovered = ImGui::IsItemHovered();
    const float swatchGlow = AuroraHoverBlend("##targetSwatchGlow", swatchHovered);
    if (swatchHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImGui::SetCursorScreenPos(pick.Min);
    const bool pickClicked = ImGui::InvisibleButton("##targetPick", pick.GetSize());
    const bool pickHovered = ImGui::IsItemHovered();
    const float pickGlow = AuroraHoverBlend("##targetPickGlow", pickHovered);
    if (pickHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    if (settings.targetSet[slot])
    {
        draw->AddRectFilled(swatch.Min, swatch.Max,
            IM_COL32(settings.targetR[slot], settings.targetG[slot], settings.targetB[slot], 255), aurora_radius_control);
    }
    else
    {
        draw->AddRectFilled(swatch.Min, swatch.Max, ImGui::GetColorU32(AuroraControlSurface(0.36f)), aurora_radius_control);
        draw->AddLine(ImVec2(swatch.Min.x + 12.f, swatch.Max.y - 12.f),
            ImVec2(swatch.Max.x - 12.f, swatch.Min.y + 12.f), AuroraToneU32(0.30f), 1.2f);
    }
    draw->AddRect(swatch.Min, swatch.Max,
        ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.34f + swatchGlow * 0.30f)), aurora_radius_control, 0, 1.f);

    char label[24] = {};
    std::snprintf(label, sizeof(label), "Target %d", slot + 1);
    const float nameY = row.Min.y + 4.f;
    const float hexY = nameY + 23.f;
    draw->AddText(AuroraFont(small_font), aurora_font_label, ImVec2(swatch.Max.x + 10.f, nameY),
        AuroraToneU32(0.88f), label);
    if (settings.targetSet[slot])
    {
        char hex[16] = {};
        std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", settings.targetR[slot],
            settings.targetG[slot], settings.targetB[slot]);
        draw->AddText(AuroraFont(small_font), 13.f, ImVec2(swatch.Max.x + 10.f, hexY),
            AuroraToneU32(0.90f), hex);
    }
    else
    {
        draw->AddText(AuroraFont(small_font), 13.f, ImVec2(swatch.Max.x + 10.f, hexY),
            ImGui::GetColorU32(ImVec4(0.66f, 0.66f, 0.66f, 0.92f)), "Not set");
    }

    draw->AddRectFilled(pick.Min, pick.Max,
        ImGui::GetColorU32(AuroraControlSurface(0.36f + pickGlow * 0.16f)), 8.f);
    draw->AddRect(pick.Min, pick.Max, AuroraToneU32(0.10f + pickGlow * 0.14f), 8.f, 0, 1.f);
    const float pickWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, "Pick");
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(pick.GetCenter().x - pickWidth * 0.5f, pick.GetCenter().y - 7.f),
        AuroraToneU32(0.88f), "Pick");
    ImGui::PopID();

    if (pickClicked)
    {
        g_pickers[2 + slot].open = false;
        AuroraPrefirePickTargetColor(slot);
    }
}

static int AuroraPrefireNumberField(ImDrawList* draw, const char* id, const char* label, int value,
    int minValue, int maxValue, float x, float y, float width)
{
    draw->AddText(AuroraFont(small_font), 14.f, ImVec2(x, y),
        AuroraToneU32(0.97f), label);
    ImGui::SetCursorScreenPos(ImVec2(x, y + 18.f));
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f, 3.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.36f)));
    int result = value;
    ImGui::DragInt(id, &result, 1.f, minValue, maxValue, "%d");
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return result;
}

static int AuroraPrefireInlineNumberField(ImDrawList* draw, const char* id, const char* label, int value,
    int minValue, int maxValue, float x, float y, float width)
{
    draw->AddText(AuroraFont(small_font), 14.f, ImVec2(x + 1.f, y + 4.f),
        AuroraToneU32(0.97f), label);
    ImGui::SetCursorScreenPos(ImVec2(x + 16.f, y));
    ImGui::SetNextItemWidth(width - 16.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.f, 2.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetColorU32(AuroraControlSurface(0.36f)));
    int result = value;
    ImGui::DragInt(id, &result, 1.f, minValue, maxValue, "%d");
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return result;
}

static void AuroraPrefireTriggerRow(ImDrawList* draw, const char* label, int vk, bool held,
    bool recording, int slot, float x, float y, float width, bool stacked, float rowH)
{
    const float chipTop = stacked ? y + 24.f : y + (rowH - 36.f) * 0.5f;
    const ImRect chip = stacked
        ? ImRect(ImVec2(x, y + 24.f), ImVec2(x + ImMin(190.f, width), y + 60.f))
        : ImRect(ImVec2(x + width - 136.f, chipTop), ImVec2(x + width, chipTop + 36.f));
    ImGui::PushID("##PrefireTrigger");
    ImGui::PushID(slot);
    ImGui::SetCursorScreenPos(chip.Min);
    const bool clicked = ImGui::InvisibleButton("##key", chip.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    const std::vector<AuroraKeyUse> activeUses = AuroraCollectActiveKeyUses();
    const bool conflict = !recording && AuroraKeyHasConflict(activeUses, vk);
    if (hovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const std::string conflictTip = AuroraKeyConflictTip(activeUses, vk);
        AuroraSetTip(conflictTip.empty() ? "Click to rebind this trigger key." : conflictTip.c_str());
    }
    if (clicked)
    {
        if (recording)
            AuroraPrefireCancelKeyRecording();
        else
            AuroraPrefireBeginKeyRecording(slot);
    }

    const float hover = AuroraHoverBlend("##prefireTriggerHover", hovered);
    ImVec4 fill = AuroraControlSurface(0.44f + hover * 0.05f);
    if (recording)
        fill = ImLerp(fill, AuroraAccentTone(), 0.22f);
    else if (held)
        fill = ImLerp(fill, AuroraAccentTone(), 0.10f);
    if (conflict)
        fill = ImLerp(fill, ImVec4(0.27f, 0.27f, 0.27f, fill.w), 0.58f);
    draw->AddRectFilled(chip.Min, chip.Max, ImGui::GetColorU32(fill), 7.f);
    const float conflictGlow = 0.60f + 0.26f * AuroraPulse(3.6f);
    draw->AddRect(chip.Min, chip.Max,
        recording ? AuroraAccentColorU32(0.55f)
            : conflict ? ImGui::GetColorU32(ImVec4(0.6f, 0.6f, 0.6f, conflictGlow))
            : held ? AuroraAccentColorU32(0.34f)
            : AuroraToneU32(0.11f + hover * 0.13f), 7.f, 0, conflict ? 1.4f : 1.f);

    const std::string name = recording ? "Press a key..." : AuroraPrefireKeyName(vk);
    const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_body, name,
        chip.GetWidth() - 20.f);
    const float textWidth = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, fitted.c_str());
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(chip.GetCenter().x - textWidth * 0.5f, chip.GetCenter().y - 8.f),
        conflict ? ImGui::GetColorU32(ImVec4(0.81f, 0.81f, 0.81f, 0.96f))
            : AuroraToneU32(recording ? 0.94f : 0.88f), fitted.c_str());
    ImGui::PopID();
    ImGui::PopID();

    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(x, stacked ? y + 2.f : y + rowH * 0.5f - 8.5f),
        AuroraToneU32(held ? 0.96f : 0.90f), label);
}

static void AuroraPrefireStatusPanel(ImDrawList* draw, const ImRect& rect,
    const AuroraPrefireStatus& status, const AuroraPrefireSettings& settings, const std::string& notice)
{
    draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(AuroraSurface(0.26f)), 10.f);
    draw->AddRect(rect.Min, rect.Max, AuroraToneU32(0.10f), 10.f, 0, 1.f);

    const bool ready = settings.targetSet[0] && settings.targetSet[1];
    std::string title;
    std::string detail;
    ImVec4 tone = AuroraTone(0.58f);

    if (!status.enabled)
    {
        title = "Off";
        tone = AuroraTone(0.70f);
    }
    else if (!ready)
    {
        title = "Idle";
        detail = "Run the Wall Color Analyzer";
        tone = ImVec4(0.66f, 0.66f, 0.66f, 1.f);
    }
    else if (!status.captureError.empty())
    {
        title = "Capture error";
        detail = status.captureError;
        tone = ImVec4(0.61f, 0.61f, 0.61f, 1.f);
    }
    else if (!status.inputError.empty())
    {
        title = "Input error";
        detail = status.inputError;
        tone = ImVec4(0.61f, 0.61f, 0.61f, 1.f);
    }
    else if (status.pausedByMenu)
    {
        title = "Paused";
        detail = "Menu open";
        tone = AuroraPausedTone();
    }
    else if (status.waitingForTrigger)
    {
        title = "Ready";
        detail = "Hold a trigger key";
    }
    else if (status.scanning)
    {
        title = "Scanning";
        char hz[32] = {};
        std::snprintf(hz, sizeof(hz), "%.0f Hz", status.scanHz);
        detail = hz;
        tone = AuroraAccentTone();
    }
    else
    {
        title = "Starting";
        detail = "Capture not ready";
        tone = ImVec4(0.66f, 0.66f, 0.66f, 1.f);
    }

    if (!notice.empty())
    {
        detail = notice;
        if (title != "Capture error" && title != "Input error")
            tone = ImVec4(0.66f, 0.66f, 0.66f, 1.f);
    }

    char hz[32] = {};
    if (status.scanning)
        std::snprintf(hz, sizeof(hz), "%.0f Hz", status.scanHz);
    else
        std::snprintf(hz, sizeof(hz), "-");

    if (rect.GetHeight() < 98.f)
    {
        const float centerY = rect.GetCenter().y;
        const bool showDetail = !detail.empty() && rect.GetHeight() >= 52.f;
        const float titleY = showDetail ? rect.Min.y + 10.f : centerY - 9.f;
        draw->AddCircleFilled(ImVec2(rect.Min.x + 16.f, titleY + 9.f), 3.2f,
            ImGui::GetColorU32(tone), 12);
        draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(rect.Min.x + 28.f, titleY),
            ImGui::GetColorU32(tone), title.c_str());
        if (showDetail)
        {
            const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                detail, ImMax(80.f, rect.GetWidth() - 150.f));
            draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                ImVec2(rect.Min.x + 28.f, titleY + 22.f),
                ImGui::GetColorU32(ImVec4(tone.x, tone.y, tone.z, 0.80f)), fitted.c_str());
        }
        if (rect.GetHeight() >= 52.f)
        {
            const char* rateLabel = "Scan rate";
            const float labelWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, rateLabel);
            draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                ImVec2(rect.Max.x - 14.f - labelWidth, rect.Max.y - 34.f),
                AuroraToneU32(0.72f), rateLabel);
            const float hzWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), aurora_font_body, hz);
            draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_body,
                ImVec2(rect.Max.x - 14.f - hzWidth, rect.Max.y - 18.f),
                AuroraToneU32(status.scanning ? 0.96f : 0.86f), hz);
        }
        else
        {
            const std::string rate = std::string("Scan rate ") + hz;
            const float rateWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, rate.c_str());
            draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
                ImVec2(rect.Max.x - 14.f - rateWidth, centerY - 7.f),
                AuroraToneU32(0.86f), rate.c_str());
        }
        return;
    }

    draw->AddCircleFilled(ImVec2(rect.Min.x + 16.f, rect.Min.y + 23.f), 3.4f,
        ImGui::GetColorU32(tone), 12);
    draw->AddText(AuroraFont(small_font), aurora_font_label, ImVec2(rect.Min.x + 28.f, rect.Min.y + 11.f),
        ImGui::GetColorU32(tone), title.c_str());
    if (!detail.empty())
    {
        const std::string fitted = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_body,
            detail, rect.GetWidth() - 28.f);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_body, ImVec2(rect.Min.x + 28.f, rect.Min.y + 40.f),
            ImGui::GetColorU32(ImVec4(tone.x, tone.y, tone.z, 0.80f)), fitted.c_str());
    }

    const float dividerY = rect.Min.y + 60.f;
    draw->AddLine(ImVec2(rect.Min.x + 14.f, dividerY), ImVec2(rect.Max.x - 14.f, dividerY),
        AuroraToneU32(0.07f), 1.f);

    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_body, ImVec2(rect.Min.x + 14.f, rect.Min.y + 66.f),
        AuroraToneU32(0.86f), "Scan rate");
    draw->AddText(AuroraFont(aurora_semibold_font), aurora_font_label, ImVec2(rect.Min.x + 14.f, rect.Min.y + 80.f),
        AuroraToneU32(status.scanning ? 0.96f : 0.86f), hz);
}

static void AuroraDrawPrefirePageBody(ImDrawList* draw, const ImRect& content)
{
    AuroraPrefirePollKeyRecording();
    AuroraPrefirePollBoxEdit();

    AuroraPrefireSettings settings = AuroraPrefireGetSettings();
    const AuroraPrefireStatus status = AuroraPrefireGetStatus();
    const std::string notice = AuroraPrefireNotice();

    for (int slot = 0; slot < 2; ++slot)
    {
        if (!g_pickers[2 + slot].open && settings.targetSet[slot])
        {
            g_prefireTargetColors[slot] = ImColor(settings.targetR[slot], settings.targetG[slot],
                settings.targetB[slot], 255);
        }
    }

    bool enabled = status.enabled;
    char hotkeyText[96] = {};
    AuroraPrefireHotkeyLabel(hotkeyText, sizeof(hotkeyText));
    const char* stateText = !enabled ? "Off" : status.pausedByMenu ? "Paused" : "On";
    const int stateKind = !enabled ? 0 : status.pausedByMenu ? 2 : 1;
    bool hotkeyClicked = false;
    bool hotkeyCleared = false;
    bool stateClicked = false;
    AuroraPageStatusHeader(draw, content, "Prefire", stateText, stateKind, hotkeyText,
        aurora_prefire_hotkey_recording, &hotkeyClicked, &hotkeyCleared,
        "Prefire watches the scan box. Click here or use the hotkey to arm it.",
        &stateClicked);
    if (stateClicked)
    {
        AuroraPrefireToggleEnabled();
        AuroraRequestConfigSave();
    }
    if (hotkeyClicked)
    {
        if (aurora_prefire_hotkey_recording)
            AuroraCancelPrefireHotkeyRecording();
        else
        {
            AuroraPrefireCancelKeyRecording();
            AuroraBeginPrefireHotkeyRecording();
        }
    }
    if (hotkeyCleared)
        AuroraPrefireHotkeyClear();

    const float gap = 14.f;
    const bool compactPrefire = content.GetWidth() < 860.f;
    const float pad = compactPrefire ? 14.f : 20.f;
    // Round 21: drop the dead band under the page header so the cards start
    // right below the status row and fill the page.
    const float top = content.Min.y + kAuroraStatusHeaderHeight - 6.f;
    const float leftWidth = compactPrefire ? ImFloor(content.GetWidth() * 0.46f)
        : ImClamp(content.GetWidth() * 0.45f, 330.f, 520.f);
    const ImRect targetCard(ImVec2(content.Min.x, top), ImVec2(content.Min.x + leftWidth, content.Max.y));
    // Trigger rows use one 16 px gap between rows. The card height follows
    // the visible rows, with 20 px padding above the bottom edge.
    const float triggerTitleH = AuroraFont(aurora_section_font)->CalcTextSizeA(
        aurora_font_label, FLT_MAX, 0.f, "Trigger").y;
    const float toggleReveal = AuroraAnimatedValue(ImGui::GetID("##PrefireToggleBehavior"),
        settings.triggerToggleMode ? 1.f : 0.f, 16.f);
    const bool showToggleBehavior = settings.triggerToggleMode || toggleReveal > 0.01f;
    const bool pumpWarning = settings.pressPumpAtEnd && settings.pumpKey == 0;
    const float triggerInnerW = (content.Max.x - (content.Min.x + leftWidth + gap)) - pad * 2.f;
    const bool stackedTriggers = triggerInnerW < 290.f;
    float modeRowH = 30.f;
    float shootRowH = stackedTriggers ? 62.f : 38.f;
    float comboRowH = shootRowH;
    float pumpRowH = pumpWarning ? 46.f : 30.f;
    float pumpDelayRowH = 36.f;
    float wallDelayRowH = 36.f;
    float missToggleH = 30.f;
    float missFramesH = 36.f;
    float toggleBehaviorH = 36.f;
    float delayH = 36.f;
    const int visibleTriggerRows = 8 + (settings.pressPumpAtEnd ? 1 : 0) + (showToggleBehavior ? 1 : 0);
    float triggerRowSum = modeRowH + shootRowH + comboRowH + wallDelayRowH + pumpRowH + missToggleH + missFramesH + delayH;
    if (settings.pressPumpAtEnd) triggerRowSum += pumpDelayRowH;
    if (showToggleBehavior) triggerRowSum += toggleBehaviorH;
    float triggerCardH = pad + triggerTitleH + 16.f + triggerRowSum
        + 16.f * static_cast<float>(visibleTriggerRows - 1) + 20.f;
    const float triggerAvailableH = content.Max.y - top;
    auto trimTriggerRow = [&](float& h, float minH)
    {
        if (triggerCardH <= triggerAvailableH)
            return;
        const float cut = ImMin(triggerCardH - triggerAvailableH, h - minH);
        if (cut > 0.f)
        {
            h -= cut;
            triggerCardH -= cut;
        }
    };
    trimTriggerRow(delayH, 28.f);
    trimTriggerRow(wallDelayRowH, 32.f);
    trimTriggerRow(toggleBehaviorH, 32.f);
    trimTriggerRow(missFramesH, 32.f);
    trimTriggerRow(pumpDelayRowH, 32.f);
    trimTriggerRow(comboRowH, stackedTriggers ? 56.f : 32.f);
    trimTriggerRow(shootRowH, stackedTriggers ? 56.f : 32.f);
    trimTriggerRow(modeRowH, 26.f);
    trimTriggerRow(pumpRowH, 26.f);
    trimTriggerRow(missToggleH, 26.f);
    // Round 21: the Trigger card fills the page height and its rows spread
    // evenly, so there is no empty strip at the bottom of the page.
    const float triggerNaturalH = triggerCardH;
    triggerCardH = triggerAvailableH;
    const float triggerExtra = ImMax(0.f, triggerCardH - triggerNaturalH);
    const float triggerSpread = ImMin(triggerExtra / static_cast<float>(visibleTriggerRows + 1), 24.f);
    const float tGap = 16.f + triggerSpread;
    const ImRect triggerCard(ImVec2(targetCard.Max.x + gap, top),
        ImVec2(content.Max.x, top + triggerCardH));
    AuroraCard(draw, targetCard);
    AuroraCard(draw, triggerCard);

    const float targetX = targetCard.Min.x + pad;
    const float targetW = targetCard.GetWidth() - pad * 2.f;
    // Round 23: the left card uses the same row heights at every size and one
    // uniform gap between rows, so the rows spread evenly over the card with
    // no squashed block and no odd free space.
    const float prefirePadTop = pad;
    const float prefirePadBottom = compactPrefire ? 12.f : 16.f;
    const float prefireMapW = compactPrefire ? ImClamp(targetW * 0.34f, 96.f, 150.f)
        : ImClamp(targetW - (90.f * 2.f + 12.f) - 50.f, 140.f, 170.f);
    float prefireRowH[11];
    prefireRowH[0] = compactPrefire ? 26.f : 28.f;   // title row
    prefireRowH[1] = compactPrefire ? 34.f : 36.f;   // status box
    prefireRowH[2] = 32.f;                           // analyzer buttons
    prefireRowH[3] = 40.f;                           // match strength slider
    prefireRowH[4] = compactPrefire ? 24.f : 28.f;   // scan area
    prefireRowH[5] = compactPrefire ? 26.f : 28.f;   // monitor
    prefireRowH[6] = ImMax(prefireMapW * 0.50f, compactPrefire ? 54.f : 84.f); // preview + fields
    prefireRowH[7] = compactPrefire ? 32.f : 36.f;   // show scan box
    prefireRowH[8] = compactPrefire ? 32.f : 36.f;   // floating status
    prefireRowH[9] = compactPrefire ? 34.f : 36.f;   // cooldown
    prefireRowH[10] = compactPrefire ? 34.f : 36.f;  // scan rate
    float prefireRowsSum = 0.f;
    for (int rowIndex = 0; rowIndex < 11; ++rowIndex)
        prefireRowsSum += prefireRowH[rowIndex];
    const float prefireInnerH = (targetCard.Max.y - prefirePadBottom) - (targetCard.Min.y + prefirePadTop);
    const float prefireGap = ImClamp((prefireInnerH - prefireRowsSum) / 10.f, 2.f, 26.f);
    float prefireRowTop[11];
    {
        float cursor = targetCard.Min.y + prefirePadTop;
        for (int rowIndex = 0; rowIndex < 11; ++rowIndex)
        {
            prefireRowTop[rowIndex] = cursor;
            cursor += prefireRowH[rowIndex] + prefireGap;
        }
    }
    float y = prefireRowTop[0];

    // Round 16: Wall Color Analyzer replaces the raw swatch/hex rows in the
    // main flow. Colour values and the 3x3 detail live only in Advanced Settings.
    if (g_wallHotkeyCapture)
    {
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
        {
            if (key == ImGuiKey_Escape)
            {
                g_wallHotkeyCapture = false;
                break;
            }
            if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
                continue;
            const int vk = AuroraVirtualKeyFromImGuiKey(key);
            if (vk > 0)
                AuroraWallAnalyzerHotkeySet(vk);
            g_wallHotkeyCapture = false;
            break;
        }
    }
    const AuroraWallAnalyzerView wallView = AuroraPrefireWallGetView();
    const bool wallReady = settings.targetSet[0] && settings.targetSet[1];
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(targetX, y),
        AuroraToneU32(0.90f), "Wall Color Analyzer");
    {
        char wallKeyName[48] = {};
        if (g_wallHotkeyCapture)
            std::snprintf(wallKeyName, sizeof(wallKeyName), "Press a key...");
        else
            AuroraHotkeyLabelFor(wallKeyName, sizeof(wallKeyName), AuroraWallAnalyzerHotkey(), 0);
        const float capW = compactPrefire ? 92.f : 104.f;
        const ImRect keyCap(ImVec2(targetX + targetW - capW, y - 4.f), ImVec2(targetX + targetW, y + 24.f));
        ImGui::PushID("##wallHotkeyCap");
        ImGui::SetCursorScreenPos(keyCap.Min);
        ImGui::InvisibleButton("##wallHotkey", keyCap.GetSize());
        const bool keyHovered = ImGui::IsItemHovered();
        if (keyHovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            AuroraSetTip("Click to change the analyzer key. Esc cancels.");
        }
        if (ImGui::IsItemClicked())
            g_wallHotkeyCapture = !g_wallHotkeyCapture;
        const float keyHover = AuroraHoverBlend("##wallHotkeyHover", keyHovered);
        draw->AddRectFilled(keyCap.Min, keyCap.Max,
            ImGui::GetColorU32(AuroraControlSurface(g_wallHotkeyCapture ? 0.54f : 0.34f + keyHover * 0.14f)),
            aurora_radius_control);
        draw->AddRect(keyCap.Min, keyCap.Max,
            g_wallHotkeyCapture ? AuroraAccentColorU32(0.46f) : AuroraToneU32(0.10f + keyHover * 0.12f),
            aurora_radius_control, 0, 1.f);
        const std::string fittedKey = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            wallKeyName, keyCap.GetWidth() - 14.f);
        const float keyTextW = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, fittedKey.c_str());
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(keyCap.GetCenter().x - keyTextW * 0.5f, keyCap.GetCenter().y - 7.f),
            AuroraToneU32(0.88f), fittedKey.c_str());
        ImGui::PopID();
    }
    y = prefireRowTop[1];

    // Status / prompt line. No colour names, values or swatches here.
    {
        const float statusH = prefireRowH[1];
        const ImRect statusBox(ImVec2(targetX, y), ImVec2(targetX + targetW, y + statusH));
        draw->AddRectFilled(statusBox.Min, statusBox.Max, ImGui::GetColorU32(AuroraSurface(0.24f)), 8.f);
        draw->AddRect(statusBox.Min, statusBox.Max, AuroraToneU32(0.07f), 8.f, 0, 1.f);
        const char* text = wallView.open ? wallView.prompt.c_str()
            : wallReady ? "Wall detected. Ready to arm Prefire." : "Not set. Open the analyzer to begin.";
        const ImVec4 tone = wallView.open
            ? (wallView.scanning ? AuroraAccentTone() : wallView.failed ? ImVec4(0.88f, 0.88f, 0.90f, 1.f) : AuroraTone(0.96f))
            : (wallReady ? ImVec4(0.97f, 0.97f, 0.98f, 1.f) : ImVec4(0.94f, 0.94f, 0.96f, 1.f));
        const float dotY = statusBox.GetCenter().y;
        draw->AddCircleFilled(ImVec2(statusBox.Min.x + 14.f, dotY), 3.0f, ImGui::GetColorU32(tone), 12);
        const std::string fitted = AuroraCrosshairFitText(AuroraFont(small_font), 14.f,
            text, statusBox.GetWidth() - 38.f);
        draw->AddText(AuroraFont(small_font), 14.f,
            ImVec2(statusBox.Min.x + 26.f, dotY - 8.f), ImGui::GetColorU32(tone), fitted.c_str());
    }
    y = prefireRowTop[2];

    // Primary analyzer button and the Advanced Settings entry.
    {
        const float advW = compactPrefire ? 92.f : 112.f;
        const ImRect openBtn(ImVec2(targetX, y), ImVec2(targetX + targetW - advW - 10.f, y + 32.f));
        ImGui::PushID("##wallAnalyzerOpen");
        ImGui::SetCursorScreenPos(openBtn.Min);
        ImGui::InvisibleButton("##open", openBtn.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            AuroraSetTip("Open the analyzer, or scan when its window is open. The analyzer key does the same.");
        }
        if (ImGui::IsItemClicked())
            AuroraPrefireWallScan();
        const float hover = AuroraHoverBlend("##wallAnalyzerOpenHover", hovered);
        draw->AddRectFilled(openBtn.Min, openBtn.Max, AuroraAccentColorU32(0.12f + hover * 0.10f), aurora_radius_control);
        draw->AddRect(openBtn.Min, openBtn.Max, AuroraAccentColorU32(0.34f + hover * 0.18f), aurora_radius_control, 0, 1.f);
        const char* openText = wallView.open ? "Scan" : "Open Analyzer";
        const std::string fittedOpen = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_body, openText, openBtn.GetWidth() - 16.f);
        const float openW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, fittedOpen.c_str());
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(openBtn.GetCenter().x - openW * 0.5f, openBtn.GetCenter().y - 8.f),
            AuroraToneU32(0.94f), fittedOpen.c_str());
        ImGui::PopID();

        const ImRect advBtn(ImVec2(openBtn.Max.x + 10.f, y), ImVec2(targetX + targetW, y + 32.f));
        ImGui::PushID("##wallAnalyzerAdvanced");
        ImGui::SetCursorScreenPos(advBtn.Min);
        ImGui::InvisibleButton("##advanced", advBtn.GetSize());
        const bool advHovered = ImGui::IsItemHovered();
        if (advHovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            AuroraSetTip("Manual pick mode, pixel detail and offsets.");
        }
        if (ImGui::IsItemClicked())
            g_wallAdvancedOpen = true;
        const float advHover = AuroraHoverBlend("##wallAnalyzerAdvHover", advHovered);
        draw->AddRectFilled(advBtn.Min, advBtn.Max,
            ImGui::GetColorU32(AuroraControlSurface(0.34f + advHover * 0.14f)), aurora_radius_control);
        draw->AddRect(advBtn.Min, advBtn.Max, AuroraToneU32(0.10f + advHover * 0.12f), aurora_radius_control, 0, 1.f);
        const std::string fittedAdv = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption, "Advanced", advBtn.GetWidth() - 14.f);
        const float advWText = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, fittedAdv.c_str());
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(advBtn.GetCenter().x - advWText * 0.5f, advBtn.GetCenter().y - 7.f),
            AuroraToneU32(0.80f + advHover * 0.12f), fittedAdv.c_str());
        ImGui::PopID();
    }
    y = prefireRowTop[3];

    float tolerance = settings.tolerance / 2.55f;
    const float previousTolerance = tolerance;
    AuroraCrosshairSliderRow(draw, "##PrefireTolerance", "Match strength", &tolerance,
        0.f, 100.f, "%.0f%%", targetX, prefireRowTop[3], targetW,
        "Match strength: how closely a pixel must match the detected wall. 0% is exact; high values also accept nearby shades.");
    if (tolerance != previousTolerance)
    {
        AuroraPrefireSetTolerance(static_cast<int>(std::lround(tolerance * 2.55f)));
        settings = AuroraPrefireGetSettings();
    }
    y = prefireRowTop[4] + ((prefireRowH[4] - (compactPrefire ? 22.f : 28.f)) * 0.5f);

    draw->AddText(AuroraFont(small_font), aurora_font_label, ImVec2(targetX, y + (compactPrefire ? 2.f : 5.f)),
        AuroraToneU32(0.90f), "Scan area");
    const float scanRowH = compactPrefire ? 22.f : 28.f;
    const ImRect adjustBox(ImVec2(targetX + targetW - 78.f - 116.f, y - (compactPrefire ? 1.f : 2.f)),
        ImVec2(targetX + targetW - 78.f - 8.f, y + scanRowH));
    ImGui::PushID("##PrefireAdjustBox");
    ImGui::SetCursorScreenPos(adjustBox.Min);
    ImGui::InvisibleButton("##adjustBox", adjustBox.GetSize());
    const bool adjustHovered = ImGui::IsItemHovered();
    if (adjustHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (adjustHovered)
        AuroraSetTip("Drag the box on the monitor. Enter saves, Escape cancels.");
    if (ImGui::IsItemClicked())
        AuroraPrefireBeginBoxEdit();
    const float adjustHover = AuroraHoverBlend("##PrefireAdjustBoxHover", adjustHovered);
    draw->AddRectFilled(adjustBox.Min, adjustBox.Max,
        ImGui::GetColorU32(AuroraControlSurface(0.34f + adjustHover * 0.16f)), aurora_radius_control);
    draw->AddRect(adjustBox.Min, adjustBox.Max, AuroraAccentColorU32(0.20f + adjustHover * 0.16f),
        aurora_radius_control, 0, 1.f);
    const float adjustTextWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, "Adjust scan box");
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(adjustBox.GetCenter().x - adjustTextWidth * 0.5f, adjustBox.GetCenter().y - 7.f),
        AuroraToneU32(0.78f + adjustHover * 0.16f), "Adjust scan box");
    ImGui::PopID();
    const ImRect resetBox(ImVec2(targetX + targetW - 78.f, y - (compactPrefire ? 1.f : 2.f)),
        ImVec2(targetX + targetW, y + scanRowH));
    ImGui::PushID("##PrefireResetBox");
    ImGui::SetCursorScreenPos(resetBox.Min);
    ImGui::InvisibleButton("##resetBox", resetBox.GetSize());
    const bool resetHovered = ImGui::IsItemHovered();
    if (resetHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (resetHovered)
        AuroraSetTip("Restore a centered 500 x 380 scan area at its default size.");
    if (ImGui::IsItemClicked())
    {
        AuroraPrefireResetBox();
        settings = AuroraPrefireGetSettings();
    }
    const float resetBoxHover = AuroraHoverBlend("##PrefireResetBoxHover", resetHovered);
    draw->AddRectFilled(resetBox.Min, resetBox.Max,
        ImGui::GetColorU32(AuroraControlSurface(0.34f + resetBoxHover * 0.16f)), aurora_radius_control);
    draw->AddRect(resetBox.Min, resetBox.Max, AuroraToneU32(0.10f + resetBoxHover * 0.14f),
        aurora_radius_control, 0, 1.f);
    const float resetTextWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, "Reset box");
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(resetBox.GetCenter().x - resetTextWidth * 0.5f, resetBox.GetCenter().y - 7.f),
        AuroraToneU32(0.68f + resetBoxHover * 0.20f), "Reset box");
    ImGui::PopID();
    y = prefireRowTop[5] + ((prefireRowH[5] - (compactPrefire ? 24.f : 26.f)) * 0.5f);

    const int monitorCount = ImMax(1, AuroraPrefireMonitorCount());
    const int monitorIndex = AuroraPrefireMonitorIndex();
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_body, ImVec2(targetX, y + (compactPrefire ? 3.f : 5.f)),
        AuroraToneU32(0.86f), "Monitor");
    float monitorX = targetX + 66.f;
    for (int monitor = 0; monitor < monitorCount && monitor < 6; ++monitor)
    {
        const float monitorChipH = compactPrefire ? 24.f : 26.f;
        const ImRect chip(ImVec2(monitorX, y), ImVec2(monitorX + 44.f, y + monitorChipH));
        ImGui::PushID(monitor);
        ImGui::SetCursorScreenPos(chip.Min);
        ImGui::InvisibleButton("##monitor", chip.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            AuroraSetTip("Keep the scan box and its preview on this monitor.");
        }
        if (ImGui::IsItemClicked())
        {
            AuroraPrefireSetMonitorIndex(monitor);
            AuroraRequestConfigSave();
            settings = AuroraPrefireGetSettings();
        }
        const bool selected = monitor == monitorIndex;
        const float monitorHover = AuroraHoverBlend("##monitorHover", hovered);
        draw->AddRectFilled(chip.Min, chip.Max,
            selected ? AuroraAccentColorU32(0.12f)
                : ImGui::GetColorU32(AuroraControlSurface(0.28f + monitorHover * 0.14f)), 7.f);
        draw->AddRect(chip.Min, chip.Max,
            selected ? AuroraAccentColorU32(0.32f) : AuroraToneU32(0.09f + monitorHover * 0.10f),
            7.f, 0, 1.f);
        char monitorLabel[16] = {};
        std::snprintf(monitorLabel, sizeof(monitorLabel), "M%d", monitor + 1);
        const float monitorLabelWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, monitorLabel);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(chip.GetCenter().x - monitorLabelWidth * 0.5f, chip.GetCenter().y - 7.f),
            AuroraToneU32(selected ? 0.94f : 0.80f + monitorHover * 0.16f), monitorLabel);
        ImGui::PopID();
        monitorX += 50.f;
    }
    y = prefireRowTop[6];

    const float fullFieldWidth = 90.f;
    const float fullFieldGap = 12.f;
    const float fullFieldsWidth = fullFieldWidth * 2.f + fullFieldGap;
    const float mapWidth = compactPrefire
        ? ImClamp(targetW * 0.34f, 96.f, 150.f)
        : ImClamp(targetW - fullFieldsWidth - 50.f, 140.f, 170.f);
    const float mapHeight = mapWidth * 0.50f;
    const ImRect preview(ImVec2(targetX, y), ImVec2(targetX + mapWidth, y + mapHeight));
    AuroraPrefireBoxPreview(draw, preview, settings);

    const float fieldGap = compactPrefire ? 8.f : fullFieldGap;
    const float fieldsX = compactPrefire ? preview.Max.x + 12.f
        : targetX + targetW - fullFieldsWidth;
    const float fieldsWidth = compactPrefire ? targetW - mapWidth - 12.f : fullFieldsWidth;
    const float fieldWidth = compactPrefire ? (fieldsWidth - fieldGap) * 0.5f : fullFieldWidth;
    int boxX = settings.boxLeft;
    int boxY = settings.boxTop;
    int boxW = settings.boxRight - settings.boxLeft;
    int boxH = settings.boxBottom - settings.boxTop;
    int leftValue = boxX, topValue = boxY, widthValue = boxW, heightValue = boxH;
    float fieldsBottom = y;
    if (compactPrefire)
    {
        const float secondRowY = y + 28.f;
        leftValue = AuroraPrefireInlineNumberField(draw, "##PrefireBoxX", "X", boxX, -10000, 10000,
            fieldsX, y, fieldWidth);
        topValue = AuroraPrefireInlineNumberField(draw, "##PrefireBoxY", "Y", boxY, -10000, 10000,
            fieldsX + fieldWidth + fieldGap, y, fieldWidth);
        widthValue = AuroraPrefireInlineNumberField(draw, "##PrefireBoxW", "W", boxW, 1, 10000,
            fieldsX, secondRowY, fieldWidth);
        heightValue = AuroraPrefireInlineNumberField(draw, "##PrefireBoxH", "H", boxH, 1, 10000,
            fieldsX + fieldWidth + fieldGap, secondRowY, fieldWidth);
        fieldsBottom = y + 54.f;
    }
    else
    {
        // 2 x 2 grid of 90 px fields with 12 px gaps. Each label shares the
        // exact left edge of its own field.
        const float secondRowY = y + 44.f;
        leftValue = AuroraPrefireNumberField(draw, "##PrefireBoxX", "X", boxX, -10000, 10000,
            fieldsX, y, fullFieldWidth);
        topValue = AuroraPrefireNumberField(draw, "##PrefireBoxY", "Y", boxY, -10000, 10000,
            fieldsX + fullFieldWidth + fullFieldGap, y, fullFieldWidth);
        widthValue = AuroraPrefireNumberField(draw, "##PrefireBoxW", "W", boxW, 1, 10000,
            fieldsX, secondRowY, fullFieldWidth);
        heightValue = AuroraPrefireNumberField(draw, "##PrefireBoxH", "H", boxH, 1, 10000,
            fieldsX + fullFieldWidth + fullFieldGap, secondRowY, fullFieldWidth);
        fieldsBottom = secondRowY + 40.f;
    }
    if (leftValue != boxX || topValue != boxY || widthValue != boxW || heightValue != boxH)
    {
        // Width and height grow/shrink around the current centre. Moving X/Y
        // still moves the whole box, so the scan area never only expands to
        // the right or downward.
        const int centeredLeft = widthValue != boxW
            ? boxX + boxW / 2 - widthValue / 2 : leftValue;
        const int centeredTop = heightValue != boxH
            ? boxY + boxH / 2 - heightValue / 2 : topValue;
        AuroraPrefireSetBox(centeredLeft, centeredTop,
            centeredLeft + widthValue, centeredTop + heightValue);
        settings = AuroraPrefireGetSettings();
    }
    // Round 23: show / floating status / cooldown / scan rate sit in the same
    // evenly spread row grid as the rows above them.
    const float rowHeight = prefireRowH[7];
    const float controlH = 28.f;
    (void)fieldsBottom;
    const float showCenterY = prefireRowTop[7] + rowHeight * 0.5f;
    const float switchW = 36.f;
    const float switchH = 20.f;
    const float keyW = compactPrefire ? 66.f : 84.f;
    const float clearW = 16.f;
    const float showRight = targetX + targetW;
    const ImRect boxClearRect(ImVec2(showRight - clearW, showCenterY - controlH * 0.5f),
        ImVec2(showRight, showCenterY + controlH * 0.5f));
    const ImRect boxKeyRect(ImVec2(boxClearRect.Min.x - 4.f - keyW, showCenterY - controlH * 0.5f),
        ImVec2(boxClearRect.Min.x - 4.f, showCenterY + controlH * 0.5f));
    const ImRect showSwitch(ImVec2(boxKeyRect.Min.x - 8.f - switchW, showCenterY - switchH * 0.5f),
        ImVec2(boxKeyRect.Min.x - 8.f, showCenterY + switchH * 0.5f));
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(targetX, showCenterY - 8.f),
        AuroraToneU32(0.80f), "Show scan box");
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(showSwitch.Min.x - 32.f, showCenterY - 8.f),
        AuroraToneU32(settings.drawBox ? 0.90f : 0.82f), settings.drawBox ? "On" : "Off");
    bool showBox = settings.drawBox;
    AuroraCrosshairSwitch(draw, "##PrefireShowBox", showSwitch, &showBox);
    if (showBox != settings.drawBox)
    {
        AuroraPrefireSetDrawBox(showBox);
        AuroraRequestConfigSave();
    }
    bool& boxHotkeyRecording = g_prefireBoxHotkeyRecording;
    ImGui::PushID("##PrefireBoxHotkey");
    ImGui::SetCursorScreenPos(boxKeyRect.Min);
    ImGui::InvisibleButton("##boxHotkey", boxKeyRect.GetSize());
    const bool boxKeyHovered = ImGui::IsItemHovered();
    if (boxKeyHovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        AuroraSetTip("Record a hotkey that shows or hides the scan box overlay.");
    }
    if (ImGui::IsItemClicked())
        boxHotkeyRecording = !boxHotkeyRecording;
    if (boxHotkeyRecording)
    {
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
        {
            if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
                continue;
            if (key == ImGuiKey_Escape)
            {
                boxHotkeyRecording = false;
                break;
            }
            const int vk = AuroraVirtualKeyFromImGuiKey(key);
            if (vk > 0)
                AuroraPrefireBoxHotkeySet(vk);
            boxHotkeyRecording = false;
            break;
        }
    }
    const int boxHotkey = AuroraPrefireBoxHotkey();
    std::string boxKeyLabel = boxHotkeyRecording ? "Press a key..."
        : boxHotkey > 0 ? AuroraPrefireKeyName(boxHotkey) : "Not set";
    const float boxKeyHover = AuroraHoverBlend("##PrefireBoxHotkeyHover", boxKeyHovered);
    draw->AddRectFilled(boxKeyRect.Min, boxKeyRect.Max,
        ImGui::GetColorU32(AuroraControlSurface(boxHotkeyRecording ? 0.52f : 0.30f + boxKeyHover * 0.14f)), 7.f);
    draw->AddRect(boxKeyRect.Min, boxKeyRect.Max,
        boxHotkeyRecording ? AuroraAccentColorU32(0.55f)
            : AuroraToneU32(0.10f + boxKeyHover * 0.08f), 7.f, 0, 1.f);
    const std::string fittedBoxKey = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        boxKeyLabel, boxKeyRect.GetWidth() - 12.f);
    const float boxKeyWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, fittedBoxKey.c_str());
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(boxKeyRect.GetCenter().x - boxKeyWidth * 0.5f, boxKeyRect.GetCenter().y - 7.f),
        AuroraToneU32(boxHotkeyRecording ? 0.96f : 0.86f), fittedBoxKey.c_str());
    ImGui::PopID();
    ImGui::SetCursorScreenPos(boxClearRect.Min);
    ImGui::InvisibleButton("##boxHotkeyClear", boxClearRect.GetSize());
    const bool boxClearHovered = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked())
        AuroraPrefireBoxHotkeyClear();
    const bool showBoxClear = boxHotkey > 0 && (boxKeyHovered || boxClearHovered || boxHotkeyRecording);
    if (showBoxClear)
    {
        if (boxClearHovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImVec2 boxClearCenter = boxClearRect.GetCenter();
        draw->AddLine(boxClearCenter - ImVec2(4.f, 4.f), boxClearCenter + ImVec2(4.f, 4.f),
            AuroraToneU32(boxClearHovered ? 0.86f : 0.56f), 1.2f);
        draw->AddLine(boxClearCenter + ImVec2(-4.f, 4.f), boxClearCenter + ImVec2(4.f, -4.f),
            AuroraToneU32(boxClearHovered ? 0.86f : 0.56f), 1.2f);
    }

    const float overlayRowTop = prefireRowTop[8];
    const bool compactOverlay = targetW < 360.f;
    const float lockWidth = compactOverlay ? 54.f : 72.f;
    const float overlayKeyWidth = compactOverlay ? 50.f : keyW;
    const float overlayHeight = rowHeight;
    const float overlayCenterY = overlayRowTop + rowHeight * 0.5f;
    const float overlayLine2Y = overlayRowTop + 34.f;
    const ImRect overlayLockRect(ImVec2(showRight - lockWidth, overlayCenterY - controlH * 0.5f),
        ImVec2(showRight, overlayCenterY + controlH * 0.5f));
    const ImRect overlayKeyRect(ImVec2(overlayLockRect.Min.x - 6.f - overlayKeyWidth, overlayCenterY - controlH * 0.5f),
        ImVec2(overlayLockRect.Min.x - 6.f, overlayCenterY + controlH * 0.5f));
    const ImRect overlaySwitch(ImVec2(overlayKeyRect.Min.x - 6.f - switchW, overlayCenterY - switchH * 0.5f),
        ImVec2(overlayKeyRect.Min.x - 6.f, overlayCenterY + switchH * 0.5f));
    bool overlayEnabled = settings.overlayStatusEnabled;
    AuroraCrosshairSwitch(draw, "##PrefireOverlayEnabled", overlaySwitch, &overlayEnabled);
    if (overlayEnabled != settings.overlayStatusEnabled)
    {
        AuroraPrefireSetOverlayEnabled(overlayEnabled);
        AuroraRequestConfigSave();
    }
    {
        const float labelMaxW = ImMax(48.f, overlaySwitch.Min.x - 8.f - targetX);
        const std::string fittedLabel = AuroraCrosshairFitText(AuroraFont(small_font), aurora_font_body,
            "Floating status", labelMaxW);
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(targetX, overlayCenterY - 8.f), AuroraToneU32(0.80f), fittedLabel.c_str());
    }
    ImGui::PushID("##PrefireOverlayHotkey");
    ImGui::SetCursorScreenPos(overlayKeyRect.Min);
    ImGui::InvisibleButton("##overlayHotkey", overlayKeyRect.GetSize());
    const bool overlayKeyHovered = ImGui::IsItemHovered();
    if (overlayKeyHovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        AuroraSetTip("Show/hide hotkey for the floating status. Right-click clears it.");
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
        g_prefireOverlayHotkeyRecording = !g_prefireOverlayHotkeyRecording;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        AuroraPrefireOverlayHotkeyClear();
        g_prefireOverlayHotkeyRecording = false;
    }
    if (g_prefireOverlayHotkeyRecording)
    {
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
        {
            if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
                continue;
            if (key == ImGuiKey_Escape)
            {
                g_prefireOverlayHotkeyRecording = false;
                break;
            }
            const int vk = AuroraVirtualKeyFromImGuiKey(key);
            if (vk > 0)
                AuroraPrefireOverlayHotkeySet(vk);
            g_prefireOverlayHotkeyRecording = false;
            break;
        }
    }
    const int overlayHotkey = AuroraPrefireOverlayHotkey();
    const std::string overlayKeyLabel = g_prefireOverlayHotkeyRecording ? "Press a key..."
        : overlayHotkey > 0 ? AuroraPrefireKeyName(overlayHotkey) : "Not set";
    const float overlayKeyHover = AuroraHoverBlend("##PrefireOverlayKeyHover", overlayKeyHovered);
    draw->AddRectFilled(overlayKeyRect.Min, overlayKeyRect.Max,
        ImGui::GetColorU32(AuroraControlSurface(g_prefireOverlayHotkeyRecording ? 0.52f : 0.30f + overlayKeyHover * 0.14f)), 7.f);
    draw->AddRect(overlayKeyRect.Min, overlayKeyRect.Max,
        g_prefireOverlayHotkeyRecording ? AuroraAccentColorU32(0.55f)
            : AuroraToneU32(0.10f + overlayKeyHover * 0.08f), 7.f, 0, 1.f);
    const std::string fittedOverlayKey = AuroraCrosshairFitText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        overlayKeyLabel, overlayKeyRect.GetWidth() - 10.f);
    const float fittedOverlayWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, fittedOverlayKey.c_str());
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(overlayKeyRect.GetCenter().x - fittedOverlayWidth * 0.5f, overlayKeyRect.GetCenter().y - 7.f),
        AuroraToneU32(g_prefireOverlayHotkeyRecording ? 0.96f : 0.80f), fittedOverlayKey.c_str());
    ImGui::PopID();
    ImGui::PushID("##PrefireOverlayLock");
    ImGui::SetCursorScreenPos(overlayLockRect.Min);
    ImGui::InvisibleButton("##overlayLock", overlayLockRect.GetSize());
    const bool overlayLockHovered = ImGui::IsItemHovered();
    if (overlayLockHovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        AuroraSetTip(settings.overlayStatusLocked ? "Unlock to drag the floating status."
                                                  : "Lock the status so clicks pass through.");
    }
    if (ImGui::IsItemClicked())
    {
        AuroraPrefireSetOverlayLocked(!settings.overlayStatusLocked);
        AuroraRequestConfigSave();
    }
    const float overlayLockHover = AuroraHoverBlend("##PrefireOverlayLockHover", overlayLockHovered);
    draw->AddRectFilled(overlayLockRect.Min, overlayLockRect.Max,
        ImGui::GetColorU32(AuroraControlSurface(0.30f + overlayLockHover * 0.14f)), 7.f);
    draw->AddRect(overlayLockRect.Min, overlayLockRect.Max, AuroraToneU32(0.10f + overlayLockHover * 0.08f), 7.f, 0, 1.f);
    const char* overlayLockLabel = settings.overlayStatusLocked ? "Locked" : "Unlocked";
    const float overlayLockWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, overlayLockLabel);
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(overlayLockRect.GetCenter().x - overlayLockWidth * 0.5f, overlayLockRect.GetCenter().y - 7.f),
        AuroraToneU32(0.82f), overlayLockLabel);
    ImGui::PopID();

    // Cooldown and scan rate sit on the card's bottom grid: label left, track
    // middle, minus / 72 px value / plus on the right. Scan rate keeps the
    // full 20 px bottom padding.
    {
        float cooldown = static_cast<float>(settings.cooldownMs);
        const float previousCooldown = cooldown;
        AuroraCrosshairSliderRow(draw, "##PrefireCooldown", "Cooldown", &cooldown,
            0.f, 2000.f, "%.0f ms", targetX, prefireRowTop[9] + (prefireRowH[9] * 0.5f - 20.f), targetW,
            "Minimum wait between shots. Default 300 ms; 0 disables the cooldown.", 50.f);
        if (cooldown != previousCooldown)
        {
            AuroraPrefireSetCooldownMs(static_cast<int>(std::lround(cooldown)));
            AuroraRequestConfigSave();
            settings = AuroraPrefireGetSettings();
        }

        float scanRate = static_cast<float>(settings.scanRateMs);
        const float previousScanRate = scanRate;
        AuroraCrosshairSliderRow(draw, "##PrefireScanRate", "Scan rate", &scanRate,
            static_cast<float>(pm::kMinScanRateMs), static_cast<float>(pm::kMaxScanRateMs), "%.0f ms",
            targetX, prefireRowTop[10] + (prefireRowH[10] * 0.5f - 20.f), targetW,
            "How often Prefire checks the scan box. 1 ms is 1000 Hz; 50 ms is 20 Hz.", 1.f);
        if (scanRate != previousScanRate)
        {
            AuroraPrefireSetScanRateMs(static_cast<int>(std::lround(scanRate)));
            AuroraRequestConfigSave();
            settings = AuroraPrefireGetSettings();
        }
    }

    const float triggerX = triggerCard.Min.x + pad;
    const float triggerW = triggerCard.GetWidth() - pad * 2.f;
    float triggerY = triggerCard.Min.y + pad;
    draw->AddText(AuroraFont(aurora_section_font), aurora_font_label, ImVec2(triggerX, triggerY),
        AuroraToneU32(0.90f), "Trigger");
    if (settings.clickKey == settings.comboKey)
    {
        const char* warning = "Combo wins";
        const float warningWidth = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, warning);
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(triggerCard.Max.x - pad - warningWidth, triggerY + 4.f),
            ImGui::GetColorU32(ImVec4(0.66f, 0.66f, 0.66f, 0.88f)), warning);
    }
    triggerY += triggerTitleH + tGap;

    // 1. Toggle mode.
    const float modeTop = triggerY;
    const float modeCenterY = modeTop + modeRowH * 0.5f;
    draw->AddText(AuroraFont(small_font), aurora_font_body,
        ImVec2(triggerX, modeCenterY - 8.f), AuroraToneU32(0.80f), "Toggle mode");
    const char* modeValueText = settings.triggerToggleMode ? "Toggle" : "Hold";
    const float modeValueW = AuroraTextWidth(AuroraFont(aurora_tiny_font), aurora_font_caption, modeValueText);
    draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(triggerX + triggerW - 36.f - 8.f - modeValueW, modeCenterY - 7.f),
        AuroraToneU32(0.86f), modeValueText);
    const ImRect triggerModeSwitch(ImVec2(triggerX + triggerW - 36.f, modeCenterY - 10.f),
        ImVec2(triggerX + triggerW, modeCenterY + 10.f));
    bool triggerToggleMode = settings.triggerToggleMode;
    AuroraCrosshairSwitch(draw, "##PrefireTriggerToggleMode", triggerModeSwitch, &triggerToggleMode);
    if (triggerToggleMode != settings.triggerToggleMode)
    {
        AuroraPrefireSetTriggerToggleMode(triggerToggleMode);
        AuroraRequestConfigSave();
        settings = AuroraPrefireGetSettings();
    }
    triggerY += modeRowH + tGap;

    // 2-3. Shoot and Shoot + Wall rows.
    const bool recording = AuroraPrefireKeyRecording();
    const int recordingSlot = AuroraPrefireRecordingSlot();
    AuroraPrefireTriggerRow(draw, "Shoot", settings.clickKey, status.clickHeld,
        recording && recordingSlot == 0, 0, triggerX, triggerY, triggerW, stackedTriggers, shootRowH);
    triggerY += shootRowH + tGap;
    AuroraPrefireTriggerRow(draw, "Shoot + Wall", settings.comboKey, status.comboHeld,
        recording && recordingSlot == 1, 1, triggerX, triggerY, triggerW, stackedTriggers, comboRowH);
    triggerY += comboRowH + tGap;

    // Shoot + Wall: delay between the shot and the Wall tap (0 to 100 ms).
    {
        float wallDelay = static_cast<float>(settings.wallDelayMs);
        const float previousWallDelay = wallDelay;
        AuroraCrosshairSliderRow(draw, "##PrefireWallDelay", "Shoot to wall delay", &wallDelay,
            0.f, 100.f, "%.0f ms", triggerX, triggerY - 2.f, triggerW,
            "Wait after the shot before tapping Wall in Shoot + Wall.");
        if (wallDelay != previousWallDelay)
        {
            AuroraPrefireSetWallDelayMs(static_cast<int>(std::lround(wallDelay)));
            AuroraRequestConfigSave();
            settings = AuroraPrefireGetSettings();
        }
        triggerY += wallDelayRowH + tGap;
    }

    // 4. Pump out after kill.
    const float triggerRight = triggerX + triggerW;
    const float pumpTop = triggerY;
    const float pumpCenterY = pumpTop + (pumpWarning ? 15.f : pumpRowH * 0.5f);
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(triggerX, pumpCenterY - 8.f),
        AuroraToneU32(0.80f), "Pump out after kill");
    const ImRect pumpSwitch(ImVec2(triggerRight - 36.f, pumpCenterY - 10.f),
        ImVec2(triggerRight, pumpCenterY + 10.f));
    bool pumpAfterShot = settings.pressPumpAtEnd;
    AuroraCrosshairSwitch(draw, "##PrefirePumpAtEnd", pumpSwitch, &pumpAfterShot);
    if (pumpAfterShot != settings.pressPumpAtEnd)
    {
        AuroraPrefireSetPressPumpAtEnd(pumpAfterShot);
        AuroraRequestConfigSave();
        settings = AuroraPrefireGetSettings();
    }
    if (pumpWarning)
    {
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption,
            ImVec2(triggerX, pumpTop + 28.f),
            ImGui::GetColorU32(ImVec4(0.66f, 0.66f, 0.66f, 0.92f)),
            "Set the Shotgun slot in Keybinds.");
    }
    triggerY += pumpRowH + tGap;

    // 5. Pump delay row: 16 px above and 16 px below.
    if (settings.pressPumpAtEnd)
    {
        float pumpDelay = static_cast<float>(settings.pumpDelayMs);
        const float previousPumpDelay = pumpDelay;
        AuroraCrosshairSliderRow(draw, "##PrefirePumpDelay", "Pump delay after kill", &pumpDelay,
            0.f, 250.f, "%.0f ms", triggerX, triggerY - 2.f, triggerW,
            "Wait after Place Building is released before tapping the shotgun slot.");
        if (pumpDelay != previousPumpDelay)
        {
            AuroraSequenceSetDelay(AuroraSeqPrefire, 2, static_cast<int>(std::lround(pumpDelay)));
            AuroraRequestConfigSave();
            settings = AuroraPrefireGetSettings();
        }
        triggerY += pumpDelayRowH + tGap;
    }

    // 6. Require miss threshold.
    const float missCenterY = triggerY + missToggleH * 0.5f;
    draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(triggerX, missCenterY - 8.f),
        AuroraToneU32(0.80f), "Require miss threshold");
    const ImRect missSwitch(ImVec2(triggerRight - 36.f, missCenterY - 10.f),
        ImVec2(triggerRight, missCenterY + 10.f));
    bool missEnabled = settings.missFramesEnabled;
    AuroraCrosshairSwitch(draw, "##PrefireMissEnabled", missSwitch, &missEnabled);
    if (missEnabled != settings.missFramesEnabled)
    {
        AuroraPrefireSetMissFramesEnabled(missEnabled);
        AuroraRequestConfigSave();
        settings = AuroraPrefireGetSettings();
    }
    triggerY += missToggleH + tGap;

    // 7. Miss frames.
    float missFrames = static_cast<float>(settings.missFrames);
    const float previousMissFrames = missFrames;
    AuroraCrosshairSliderRow(draw, "##PrefireMissFrames", "Miss frames", &missFrames,
        1.f, 10.f, "%.0f", triggerX, triggerY - 2.f, triggerW,
        "Frames both colors must stay gone before the shot. Higher is safer, but reacts later.");
    if (missFrames != previousMissFrames)
    {
        AuroraPrefireSetMissFrames(static_cast<int>(std::lround(missFrames)));
        if (!settings.missFramesEnabled)
            AuroraPrefireSetMissFramesEnabled(true);
        AuroraRequestConfigSave();
        settings = AuroraPrefireGetSettings();
    }
    triggerY += missFramesH + tGap;

    // 8. Toggle behavior (single inline row).
    if (showToggleBehavior)
    {
        const float optionAlpha = ImClamp(toggleReveal, 0.f, 1.f);
        if (optionAlpha > 0.01f)
        {
            const float optionTop = triggerY;
            const char* toggleLabel = "Toggle behavior";
            ImFont* tinyFont = AuroraFont(aurora_tiny_font);
            const ImVec2 labelExtent = tinyFont->CalcTextSizeA(aurora_font_caption, FLT_MAX, 0.f, toggleLabel);
            const float toggleLabelW = labelExtent.x;
            draw->AddText(tinyFont, aurora_font_caption,
                ImVec2(triggerX, optionTop + (toggleBehaviorH - labelExtent.y) * 0.5f),
                ImGui::GetColorU32(ImVec4(0.66f, 0.66f, 0.66f, 0.78f * optionAlpha)), toggleLabel);
            const float chipStartX = triggerX + toggleLabelW + 10.f;
            const float chipAreaW = triggerW - toggleLabelW - 10.f;
            const float chipStep = 8.f;
            const float chipHeight = 26.f;
            const float chipTop = optionTop + (toggleBehaviorH - chipHeight) * 0.5f;
            const float chipWidth = (chipAreaW - chipStep) * 0.5f;
            for (int option = 0; option < 2; ++option)
            {
                const ImRect chip(ImVec2(chipStartX + option * (chipWidth + chipStep), chipTop),
                    ImVec2(chipStartX + option * (chipWidth + chipStep) + chipWidth, chipTop + chipHeight));
                ImGui::PushID(800 + option);
                ImGui::SetCursorScreenPos(chip.Min);
                ImGui::InvisibleButton("##toggleBehavior", chip.GetSize());
                const bool hovered = ImGui::IsItemHovered();
                const bool selected = settings.toggleShootOnce == (option == 0);
                if (hovered)
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                const float optionHover = AuroraHoverBlend("##toggleBehaviorHover", hovered);
                draw->AddRectFilled(chip.Min, chip.Max,
                    ImGui::GetColorU32(AuroraControlSurface((selected ? 0.54f : 0.32f + optionHover * 0.12f) * optionAlpha)), 7.f);
                draw->AddRect(chip.Min, chip.Max,
                    selected ? AuroraAccentColorU32(0.34f * optionAlpha)
                        : AuroraToneU32((0.10f + optionHover * 0.08f) * optionAlpha), 7.f, 0, 1.f);
                const char* optionLabel = option == 0 ? "Shoot once" : "Until stopped";
                const std::string fittedOption = AuroraCrosshairFitText(tinyFont, aurora_font_caption,
                    optionLabel, chip.GetWidth() - 16.f);
                const float optionWidth = AuroraTextWidth(tinyFont, aurora_font_caption, fittedOption.c_str());
                const ImVec2 optionExtent = tinyFont->CalcTextSizeA(aurora_font_caption, FLT_MAX, 0.f, fittedOption.c_str());
                draw->AddText(tinyFont, aurora_font_caption,
                    ImVec2(chip.GetCenter().x - optionWidth * 0.5f, chip.GetCenter().y - optionExtent.y * 0.5f),
                    ImGui::GetColorU32(ImVec4(selected ? 0.94f : 0.70f, selected ? 0.94f : 0.70f,
                        selected ? 0.94f : 0.70f, optionAlpha)), fittedOption.c_str());
                if (ImGui::IsItemClicked())
                {
                    AuroraPrefireSetToggleShootOnce(option == 0);
                    AuroraRequestConfigSave();
                    settings = AuroraPrefireGetSettings();
                }
                ImGui::PopID();
            }
        }
        triggerY += toggleBehaviorH + tGap;
    }

    // 9. Trigger delay (last row, 20 px above the card bottom).
    float delay = static_cast<float>(settings.delayMs);
    const float previousDelay = delay;
    AuroraCrosshairSliderRow(draw, "##PrefireDelay", "Trigger delay", &delay,
        0.f, 500.f, "%.0f ms", triggerX, triggerY - 2.f, triggerW,
        "Extra wait after both colors disappear. 0 ms clicks immediately; 500 ms waits half a second.");
    if (delay != previousDelay)
        AuroraSequenceSetDelay(AuroraSeqPrefire, 0, static_cast<int>(std::lround(delay)));
    triggerY += delayH;

    if (triggerCard.Max.y - triggerY >= 30.f)
    {
        const float statusHeight = ImClamp(triggerCard.Max.y - triggerY - 8.f, 0.f, 100.f);
        const ImRect statusPanel(ImVec2(triggerX, triggerCard.Max.y - 20.f - statusHeight),
            ImVec2(triggerX + triggerW, triggerCard.Max.y - 20.f));
        AuroraPrefireStatusPanel(draw, statusPanel, status, settings, notice);
    }
}


void AuroraDrawPrefirePage(ImDrawList* draw, const ImRect& content)
{
    constexpr float kSoundBarSpace = 64.f;
    ImRect body = content;
    body.Max.y = ImMax(body.Min.y + 140.f, body.Max.y - kSoundBarSpace);
    AuroraDrawPrefirePageBody(draw, body);
    const ImRect soundBar(ImVec2(content.Min.x, content.Max.y - 50.f), content.Max);
    AuroraDrawFeatureSoundBar(draw, soundBar, AuroraSeqPrefire);
}

void AuroraDrawPlaceholderPage(ImDrawList* draw, const ImRect& content, const char* title, const char* icon)
{
    AuroraPageHeader(draw, content, title);
    const ImRect panel(ImVec2(content.Min.x, content.Min.y + 42.f), content.Max);
    AuroraCard(draw, panel);
    const float centerX = panel.GetCenter().x;
    const float centerY = panel.GetCenter().y;
    const float tileSize = 56.f;
    const ImRect tile(ImVec2(centerX - tileSize * 0.5f, centerY - tileSize * 0.5f - 18.f),
        ImVec2(centerX + tileSize * 0.5f, centerY + tileSize * 0.5f - 18.f));
    AuroraIconTile(draw, tile);
    AuroraDrawIcon(draw, icon, tile.Min + ImVec2(16.f, 16.f), tile.Max - ImVec2(16.f, 16.f),
        AuroraToneU32(0.62f));
    AuroraCenteredText(draw, AuroraFont(small_font), aurora_font_caption, centerX, tile.Max.y + 16.f,
        AuroraToneU32(0.56f), "Not available yet");
    AuroraCenteredText(draw, AuroraFont(aurora_tiny_font), aurora_font_caption, centerX, tile.Max.y + 40.f,
        AuroraToneU32(0.36f), "This screen is planned for a later update.");
}

void AuroraDrawColorPopups()
{
    ImGuiContext& g = *GImGui;
    static const char* pickerNames[4] = { "##AuroraPickerMain", "##AuroraPickerAccent", "##AuroraPickerPrefire1", "##AuroraPickerPrefire2" };
    bool anyPickerOpen = false;
    for (int slot = 0; slot < 4; ++slot)
        anyPickerOpen = anyPickerOpen || g_pickers[slot].open;
    if (anyPickerOpen)
        AuroraDrawPopupBackdrop();
    for (int slot = 0; slot < 4; ++slot)
    {
        PickerState& state = g_pickers[slot];
        if (!state.open)
            continue;
        ImColor& color = AuroraPickerColor(slot);
        ImGui::PushID(slot);
        // Round 20: the picker opens as a centered dialog so it never covers
        // the colour well that opened it, and reads as one clean overlay.
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(236.f, 0.f), ImVec2(236.f, 600.f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.f, 10.f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetColorU32(AuroraSurface(1.f)));
        ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetColorU32(AuroraMainBorderTone(0.34f).Value));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
            | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize
            | ImGuiWindowFlags_NoFocusOnAppearing;
        const bool pickerVisible = ImGui::Begin(pickerNames[slot], nullptr, flags);
        bool pickerHovered = false;
        if (pickerVisible)
        {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            pickerHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
            const ImVec2 pickerPos = ImGui::GetWindowPos();
            const ImVec2 pickerSize = ImGui::GetWindowSize();
            const ImVec2 pickerContent = ImGui::GetCursorScreenPos();
            draw->AddText(AuroraFont(aurora_section_font), aurora_font_body, pickerContent, AuroraToneU32(0.86f), "Color picker");
            // Round 22: visible close X in the top-right corner, same style as
            // the other dialogs.
            const ImRect pickerClose(ImVec2(pickerPos.x + pickerSize.x - 42.f, pickerPos.y + 7.f),
                ImVec2(pickerPos.x + pickerSize.x - 10.f, pickerPos.y + 39.f));
            ImGui::SetCursorScreenPos(pickerClose.Min);
            ImGui::InvisibleButton("##closePicker", pickerClose.GetSize());
            const bool pickerCloseHovered = ImGui::IsItemHovered();
            if (pickerCloseHovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
                state.open = false;
            draw->AddRectFilled(pickerClose.Min, pickerClose.Max,
                ImGui::GetColorU32(AuroraControlTone(pickerCloseHovered ? 0.46f : 0.26f).Value), 8.f);
            const ImVec2 pickerCloseCenter = pickerClose.GetCenter();
            draw->AddLine(pickerCloseCenter - ImVec2(4.f, 4.f), pickerCloseCenter + ImVec2(4.f, 4.f),
                AuroraToneU32(pickerCloseHovered ? 0.94f : 0.74f), 1.4f);
            draw->AddLine(pickerCloseCenter + ImVec2(-4.f, 4.f), pickerCloseCenter + ImVec2(4.f, -4.f),
                AuroraToneU32(pickerCloseHovered ? 0.94f : 0.74f), 1.4f);
            ImGui::SetCursorScreenPos(pickerContent);
            ImGui::Dummy(ImVec2(0.f, 18.f));

            const ImVec2 svMin = ImGui::GetCursorScreenPos();
            const ImVec2 svSize(208.f, 92.f);
            ImGui::InvisibleButton("##SV", svSize);
            if (ImGui::IsItemActive())
            {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                state.saturation = ImClamp((mouse.x - svMin.x) / svSize.x, 0.f, 1.f);
                state.value = 1.f - ImClamp((mouse.y - svMin.y) / svSize.y, 0.f, 1.f);
            }
            float r = 1.f, gg = 1.f, b = 1.f;
            ImGui::ColorConvertHSVtoRGB(state.hue, 1.f, 1.f, r, gg, b);
            const ImU32 hueColor = IM_COL32(static_cast<int>(r * 255.f), static_cast<int>(gg * 255.f), static_cast<int>(b * 255.f), 255);
            draw->AddRectFilledMultiColor(svMin, svMin + svSize, IM_COL32_WHITE, hueColor, hueColor, IM_COL32_WHITE);
            draw->AddRectFilledMultiColor(svMin, svMin + svSize, 0, 0, IM_COL32_BLACK, IM_COL32_BLACK);
            draw->AddRect(svMin, svMin + svSize, AuroraToneU32(0.35f), 4.f, 0, 1.f);
            const ImVec2 marker(svMin.x + state.saturation * svSize.x, svMin.y + (1.f - state.value) * svSize.y);
            draw->AddCircleFilled(marker, 5.f, IM_COL32(255, 255, 255, 250), 20);
            draw->AddCircle(marker, 6.2f, IM_COL32(12, 10, 20, 200), 20, 1.f);

            ImGui::Dummy(ImVec2(0.f, 6.f));
            const ImVec2 hueMin = ImGui::GetCursorScreenPos();
            const ImVec2 hueSize(208.f, 12.f);
            ImGui::InvisibleButton("##Hue", hueSize);
            if (ImGui::IsItemActive())
                state.hue = ImClamp((ImGui::GetIO().MousePos.x - hueMin.x) / hueSize.x, 0.f, 0.999f);
            for (int i = 0; i < 32; ++i)
            {
                float r0, g0, b0, r1, g1, b1;
                ImGui::ColorConvertHSVtoRGB(i / 32.f, 1.f, 1.f, r0, g0, b0);
                ImGui::ColorConvertHSVtoRGB((i + 1) / 32.f, 1.f, 1.f, r1, g1, b1);
                draw->AddRectFilledMultiColor(
                    ImVec2(hueMin.x + hueSize.x * i / 32.f, hueMin.y),
                    ImVec2(hueMin.x + hueSize.x * (i + 1) / 32.f, hueMin.y + hueSize.y),
                    IM_COL32(static_cast<int>(r0 * 255), static_cast<int>(g0 * 255), static_cast<int>(b0 * 255), 255),
                    IM_COL32(static_cast<int>(r1 * 255), static_cast<int>(g1 * 255), static_cast<int>(b1 * 255), 255),
                    IM_COL32(static_cast<int>(r1 * 255), static_cast<int>(g1 * 255), static_cast<int>(b1 * 255), 255),
                    IM_COL32(static_cast<int>(r0 * 255), static_cast<int>(g0 * 255), static_cast<int>(b0 * 255), 255));
            }
            const float hueX = hueMin.x + state.hue * hueSize.x;
            draw->AddRectFilled(ImVec2(hueX - 1.5f, hueMin.y - 2.f), ImVec2(hueX + 1.5f, hueMin.y + hueSize.y + 2.f), IM_COL32(255, 255, 255, 255), 2.f);

            const ImVec4 previousColor = color.Value;
            ImGui::ColorConvertHSVtoRGB(state.hue, state.saturation, state.value, color.Value.x, color.Value.y, color.Value.z);
            color.Value.w = 1.f;
            if (slot < 2
                && (previousColor.x != color.Value.x || previousColor.y != color.Value.y
                    || previousColor.z != color.Value.z))
                AuroraRequestConfigSave();
            if (slot >= 2)
            {
                const int r = static_cast<int>(color.Value.x * 255.f + 0.5f);
                const int g = static_cast<int>(color.Value.y * 255.f + 0.5f);
                const int b = static_cast<int>(color.Value.z * 255.f + 0.5f);
                const AuroraPrefireSettings settings = AuroraPrefireGetSettings();
                const int target = slot - 2;
                if (!settings.targetSet[target] || settings.targetR[target] != r
                    || settings.targetG[target] != g || settings.targetB[target] != b)
                    AuroraPrefireSetTargetColor(target, r, g, b);
            }
            char hex[16];
            std::snprintf(hex, sizeof(hex), "#%02X%02X%02X",
                static_cast<int>(color.Value.x * 255.f + 0.5f),
                static_cast<int>(color.Value.y * 255.f + 0.5f),
                static_cast<int>(color.Value.z * 255.f + 0.5f));
            ImGui::Dummy(ImVec2(0.f, 6.f));
            draw->AddText(AuroraFont(aurora_semibold_font), 16.f, ImGui::GetCursorScreenPos(), AuroraToneU32(0.96f), hex);
            ImGui::Dummy(ImVec2(0.f, 16.f));
        }
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        ImGui::PopID();

        // A click anywhere outside the picker dismisses it, the same way a
        // native colour well behaves.
        const bool clickedOutside = state.open && !pickerHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
            && ImGui::GetFrameCount() > state.openedFrame + 2;
        if (clickedOutside || ImGui::IsKeyPressed(ImGuiKey_Escape))
            state.open = false;
    }
}



bool AuroraAnyPopupOpen()
{
    bool anyOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    anyOpen = anyOpen || g_soundPopupOpen || g_profileConfirmOpen || g_profileImportCodeOpen
        || g_profileDeleteOpen || g_profileExportOpen || g_hotkeyPickerOpen
        || g_crosshairColorOpen || g_crosshairPresetsOpen || g_crosshairSaveOpen
        || g_crosshairExportOpen || g_dragBindMenu >= 0 || g_wallBindMenu >= 0
        || g_wallAdvancedOpen || AuroraFeatureSoundChooserIsOpen();
    for (int i = 0; i < 4; ++i)
        anyOpen = anyOpen || g_pickers[i].open;
    return anyOpen;
}

void AuroraDrawPopupScrim(ImDrawList* draw)
{
    if (!draw)
        return;
    if (!AuroraAnyPopupOpen())
        return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    draw->AddRectFilled(ImVec2(0.f, 0.f), display, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.62f)));
}

void AuroraDrawTipOverlay()
{
    if (!aurora_tips_enabled || g_aurora_tip.empty())
        return;

    ImGuiIO& io = ImGui::GetIO();
    const float maxWidth = 300.f;
    const float estimatedHeight = 112.f;
    ImVec2 tipPos(io.MousePos.x + 18.f, io.MousePos.y + 18.f);
    if (tipPos.x + maxWidth > io.DisplaySize.x - 12.f)
        tipPos.x = io.MousePos.x - maxWidth - 18.f;
    if (tipPos.y + estimatedHeight > io.DisplaySize.y - 12.f)
        tipPos.y = io.MousePos.y - estimatedHeight - 18.f;
    tipPos.x = ImClamp(tipPos.x, 10.f, ImMax(10.f, io.DisplaySize.x - maxWidth - 10.f));
    tipPos.y = ImClamp(tipPos.y, 10.f, ImMax(10.f, io.DisplaySize.y - estimatedHeight - 10.f));
    ImGui::SetNextWindowPos(tipPos, ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(180.f, 0.f), ImVec2(maxWidth, FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(13.f, 11.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(180.f, 0.f));
    ImGui::PushFont(AuroraFont(small_font));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs
        | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground;
    if (ImGui::Begin("##AuroraTip", nullptr, flags))
    {
        const ImVec2 pos = ImGui::GetWindowPos();
        const ImVec2 size = ImGui::GetWindowSize();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(pos, pos + size, ImGui::GetColorU32(AuroraSurface(0.97f)), 10.f);
        draw->AddRect(pos, pos + size, AuroraAccentColorU32(0.20f), 10.f, 0, 1.f);
        draw->AddRectFilled(pos + ImVec2(1.f, 8.f), pos + ImVec2(3.f, size.y - 8.f),
            AuroraAccentColorU32(0.74f), 1.f);
        ImGui::SetCursorScreenPos(pos + ImVec2(13.f, 11.f));
        ImGui::PushTextWrapPos(size.x - 13.f);
        ImGui::TextColored(AuroraTone(0.88f), "%s", g_aurora_tip.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleVar(4);
}

void AuroraShowToast(const char* text, double seconds)
{
    if (!text || !*text)
        return;
    std::snprintf(g_auroraToastText, sizeof(g_auroraToastText), "%s", text);
    g_auroraToastUntil = ImGui::GetTime() + seconds;
}

void AuroraDrawToast()
{
    const double left = g_auroraToastUntil - ImGui::GetTime();
    if (left <= 0.0 || !g_auroraToastText[0])
        return;
    const float fade = static_cast<float>(ImClamp(left / 0.25, 0.0, 1.0));
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float fontSize = 16.f;
    const float textWidth = AuroraTextWidth(AuroraFont(aurora_semibold_font), fontSize, g_auroraToastText);
    const ImVec2 center(viewport->Pos.x + viewport->Size.x * 0.5f,
        viewport->Pos.y + 84.f);
    const ImRect box(ImVec2(center.x - textWidth * 0.5f - 18.f, center.y - 17.f),
        ImVec2(center.x + textWidth * 0.5f + 18.f, center.y + 17.f));
    fg->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(AuroraSurface(0.88f * fade)), 10.f);
    fg->AddRect(box.Min, box.Max, AuroraAccentColorU32(0.30f * fade), 10.f, 0, 1.f);
    fg->AddText(AuroraFont(aurora_semibold_font), fontSize,
        ImVec2(center.x - textWidth * 0.5f, center.y - 9.f),
        AuroraToneU32(0.94f * fade), g_auroraToastText);
}
// ---------------------------------------------------------------------------
// Round 16: Wall Color Analyzer window and Advanced Settings window.
// ---------------------------------------------------------------------------
static void AuroraDrawWrappedText(ImDrawList* draw, ImFont* font, float size, ImVec2 pos, float maxWidth,
    const std::string& text, ImU32 color, float lineGap = 4.f)
{
    std::string line;
    float y = pos.y;
    auto flush = [&]() {
        if (!line.empty())
        {
            draw->AddText(font, size, ImVec2(pos.x, y), color, line.c_str());
            y += size + lineGap;
            line.clear();
        }
    };
    std::string word;
    for (size_t i = 0; i <= text.size(); ++i)
    {
        const char c = i < text.size() ? text[i] : ' ';
        if (c != ' ')
        {
            word.push_back(c);
            continue;
        }
        if (!word.empty())
        {
            const std::string candidate = line.empty() ? word : line + " " + word;
            if (!line.empty() && AuroraTextWidth(font, size, candidate.c_str()) > maxWidth)
            {
                flush();
                line = word;
            }
            else
            {
                line = candidate;
            }
            word.clear();
        }
    }
    flush();
}

void AuroraDrawWallAnalyzerWindow()
{
    const AuroraWallAnalyzerView view = AuroraPrefireWallGetView();
    if (!view.open)
        return;
    AuroraDrawPopupBackdrop();
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = 460.f;
    // Round 30: one fixed height for idle, hit, scanning and done, so the
    // dialog and its buttons never move when a scan starts or ends.
    const float height = 196.f;
    const ImVec2 pos(viewport->Pos.x + (viewport->Size.x - width) * 0.5f,
        viewport->Pos.y + (viewport->Size.y - height) * 0.5f - 18.f);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ImGui::Begin("##AuroraWallColorAnalyzerWindow", nullptr, flags))
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const ImVec2 size = ImGui::GetWindowSize();
        draw->AddRectFilled(p, p + size, ImGui::GetColorU32(AuroraSurface(1.f)), 16.f);
        draw->AddRect(p + ImVec2(0.5f, 0.5f), p + size - ImVec2(0.5f, 0.5f), AuroraAccentColorU32(0.26f), 16.f, 0, 1.f);
        draw->AddRectFilled(p + ImVec2(20.f, 22.f), p + ImVec2(24.f, 42.f), AuroraAccentColorU32(0.84f), 2.f);
        draw->AddText(AuroraFont(aurora_semibold_font), 20.f, p + ImVec2(34.f, 21.f),
            AuroraToneU32(0.96f), "Wall Color Analyzer");

        if (view.scanning)
        {
            draw->AddText(AuroraFont(aurora_semibold_font), 17.f, p + ImVec2(24.f, 76.f),
                AuroraToneU32(0.96f), "Analyzing");
            const float trackX = 24.f, trackY = 108.f, trackW = width - 48.f;
            draw->AddRectFilled(ImVec2(p.x + trackX, p.y + trackY), ImVec2(p.x + trackX + trackW, p.y + trackY + 5.f),
                AuroraToneU32(0.26f), 2.5f);
            const float phase = static_cast<float>(std::fmod(ImGui::GetTime() * 0.9, 1.0));
            const float barW = trackW * 0.30f;
            const float barX = trackX + (trackW - barW) * (0.5f - 0.5f * std::cos(phase * 6.2831853f));
            draw->AddRectFilled(ImVec2(p.x + barX, p.y + trackY), ImVec2(p.x + barX + barW, p.y + trackY + 5.f),
                AuroraAccentColorU32(0.90f), 2.5f);
        }
        else
        {
            AuroraDrawWrappedText(draw, AuroraFont(aurora_section_font), 16.f, p + ImVec2(24.f, 66.f), width - 48.f,
                view.prompt, AuroraToneU32(0.94f), 5.f);
        }

        const float btnY = p.y + size.y - 56.f;
        // Round 22: same right-aligned button row as the other dialogs.
        const float analyzerBtnW = 180.f;
        const float analyzerBtnGap = 12.f;
        const float analyzerBtnX = p.x + (width - (analyzerBtnW * 2.f + analyzerBtnGap)) * 0.5f;
        const ImRect scanBtn(ImVec2(analyzerBtnX, btnY),
            ImVec2(analyzerBtnX + analyzerBtnW, btnY + 34.f));
        const ImRect closeBtn(ImVec2(scanBtn.Max.x + analyzerBtnGap, btnY),
            ImVec2(scanBtn.Max.x + analyzerBtnGap + analyzerBtnW, btnY + 34.f));
        ImGui::PushID("##wallAnalyzerScanButton");
        ImGui::SetCursorScreenPos(scanBtn.Min);
        ImGui::InvisibleButton("##scan", scanBtn.GetSize());
        const bool scanHovered = ImGui::IsItemHovered();
        if (scanHovered && !view.scanning)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked() && !view.scanning)
            AuroraPrefireWallScan();
        const float scanHover = AuroraHoverBlend("##wallAnalyzerScanHover", scanHovered && !view.scanning);
        draw->AddRectFilled(scanBtn.Min, scanBtn.Max,
            AuroraControlU32(view.scanning ? 0.24f : 0.46f + scanHover * 0.14f), aurora_radius_control);
        draw->AddRect(scanBtn.Min, scanBtn.Max,
            view.scanning ? AuroraToneU32(0.08f) : AuroraToneU32(0.16f + scanHover * 0.12f), aurora_radius_control, 0, 1.f);
        const char* scanLabel = view.scanning ? "Scanning..." : (view.wallDetected ? "Scan again" : "Scan");
        const float scanW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, scanLabel);
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(scanBtn.GetCenter().x - scanW * 0.5f, scanBtn.GetCenter().y - 8.f),
            AuroraToneU32(view.scanning ? 0.60f : 0.96f), scanLabel);
        ImGui::PopID();

        ImGui::PushID("##wallAnalyzerCloseButton");
        ImGui::SetCursorScreenPos(closeBtn.Min);
        ImGui::InvisibleButton("##close", closeBtn.GetSize());
        const bool closeHovered = ImGui::IsItemHovered();
        if (closeHovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            AuroraPrefireWallClose();
        const float closeHover = AuroraHoverBlend("##wallAnalyzerCloseHover", closeHovered);
        draw->AddRectFilled(closeBtn.Min, closeBtn.Max,
            ImGui::GetColorU32(AuroraControlSurface(0.34f + closeHover * 0.14f)), aurora_radius_control);
        draw->AddRect(closeBtn.Min, closeBtn.Max, AuroraToneU32(0.10f + closeHover * 0.12f), aurora_radius_control, 0, 1.f);
        const float closeW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, "Close");
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(closeBtn.GetCenter().x - closeW * 0.5f, closeBtn.GetCenter().y - 8.f),
            AuroraToneU32(0.94f), "Close");
        ImGui::PopID();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            AuroraPrefireWallClose();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void AuroraDrawWallAdvancedWindow()
{
    if (g_wallAdvancedOpen)
        AuroraDrawPopupBackdrop();
    if (!g_wallAdvancedOpen)
        return;
    const AuroraWallAnalyzerView view = AuroraPrefireWallGetView();
    const AuroraPrefireSettings settings = AuroraPrefireGetSettings();
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = 520.f;
    const float height = g_wallManualPick ? 444.f : 220.f;
    const ImVec2 pos(viewport->Pos.x + (viewport->Size.x - width) * 0.5f,
        viewport->Pos.y + (viewport->Size.y - height) * 0.5f - 10.f);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##AuroraWallAdvancedWindow", nullptr, flags))
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const ImVec2 size = ImGui::GetWindowSize();
        draw->AddRectFilled(p, p + size, ImGui::GetColorU32(AuroraSurface(1.f)), 16.f);
        draw->AddRect(p + ImVec2(0.5f, 0.5f), p + size - ImVec2(0.5f, 0.5f), AuroraToneU32(0.16f), 16.f, 0, 1.f);
        draw->AddText(AuroraFont(aurora_semibold_font), 19.f, p + ImVec2(24.f, 20.f),
            AuroraToneU32(0.96f), "Advanced Settings");
        draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, p + ImVec2(24.f, 48.f),
            AuroraToneU32(0.86f), "Wall Color Analyzer");
        const ImRect toggleRow(ImVec2(p.x + 24.f, p.y + 76.f), ImVec2(p.x + width - 24.f, p.y + 110.f));
        ImGui::PushID("##wallManualPickRow");
        ImGui::SetCursorScreenPos(toggleRow.Min);
        ImGui::InvisibleButton("##manualPick", toggleRow.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            g_wallManualPick = !g_wallManualPick;
        draw->AddText(AuroraFont(small_font), aurora_font_body, ImVec2(toggleRow.Min.x, toggleRow.GetCenter().y - 8.f),
            AuroraToneU32(0.88f), "Manual pick mode");
        const ImRect sw(ImVec2(toggleRow.Max.x - 36.f, toggleRow.GetCenter().y - 10.f),
            ImVec2(toggleRow.Max.x, toggleRow.GetCenter().y + 10.f));
        AuroraCrosshairSwitch(draw, "##manualPickSwitch", sw, &g_wallManualPick);
        ImGui::PopID();

        if (g_wallManualPick)
        {
            AuroraPrefireTargetRow(draw, ImRect(ImVec2(p.x + 24.f, p.y + 126.f), ImVec2(p.x + (width - 24.f) * 0.5f - 6.f, p.y + 184.f)),
                0, settings);
            AuroraPrefireTargetRow(draw, ImRect(ImVec2(p.x + width * 0.5f + 6.f, p.y + 126.f), ImVec2(p.x + width - 24.f, p.y + 184.f)),
                1, settings);
            draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, p + ImVec2(24.f, 202.f),
                AuroraToneU32(0.80f), "Manual colour values");
            if (settings.targetSet[0])
            {
                char hex[320] = {};
                std::snprintf(hex, sizeof(hex), "1: #%02X%02X%02X", settings.targetR[0], settings.targetG[0], settings.targetB[0]);
                draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, p + ImVec2(24.f, 224.f),
                    AuroraToneU32(0.82f), hex);
            }
            if (settings.targetSet[1])
            {
                char hex[320] = {};
                std::snprintf(hex, sizeof(hex), "2: #%02X%02X%02X", settings.targetR[1], settings.targetG[1], settings.targetB[1]);
                draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, p + ImVec2(280.f, 224.f),
                    AuroraToneU32(0.82f), hex);
            }
            draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, p + ImVec2(24.f, 258.f),
                AuroraToneU32(0.80f), "Sampled 3 x 3 pixels");
            const float cell = 26.f;
            const ImVec2 gridOrigin(p.x + 24.f, p.y + 280.f);
            for (int y = 0; y < 3; ++y)
            {
                for (int x = 0; x < 3; ++x)
                {
                    const ImVec2 a = gridOrigin + ImVec2(x * (cell + 4.f), y * (cell + 4.f));
                    const ImVec2 b = a + ImVec2(cell, cell);
                    const int rr2 = view.hasDetail ? view.patch[y][x][0] : 0;
                    const int gg2 = view.hasDetail ? view.patch[y][x][1] : 0;
                    const int bb2 = view.hasDetail ? view.patch[y][x][2] : 0;
                    draw->AddRectFilled(a, b, IM_COL32(rr2, gg2, bb2, 255), 4.f);
                    draw->AddRect(a, b, AuroraToneU32(0.16f), 4.f, 0, 1.f);
                }
            }
            char offsetText[96] = {};
            std::snprintf(offsetText, sizeof(offsetText), "Sample offset  X %d   Y %d", view.offsetX, view.offsetY);
            draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, p + ImVec2(130.f, 280.f),
                AuroraToneU32(0.86f), offsetText);
            draw->AddText(AuroraFont(aurora_tiny_font), aurora_font_caption, p + ImVec2(130.f, 304.f),
                AuroraToneU32(0.80f), view.hasDetail ? "Detail from the last analyzer scan." : "Run the analyzer to fill the detail.");
        }

        const ImRect closeBtn(ImVec2(p.x + width - 24.f - 92.f, p.y + size.y - 54.f),
            ImVec2(p.x + width - 24.f, p.y + size.y - 20.f));
        ImGui::PushID("##wallAdvancedCloseButton");
        ImGui::SetCursorScreenPos(closeBtn.Min);
        ImGui::InvisibleButton("##close", closeBtn.GetSize());
        const bool closeHovered = ImGui::IsItemHovered();
        if (closeHovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked() || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            g_wallAdvancedOpen = false;
        const float closeHover = AuroraHoverBlend("##wallAdvancedCloseHover", closeHovered);
        draw->AddRectFilled(closeBtn.Min, closeBtn.Max,
            ImGui::GetColorU32(AuroraControlSurface(0.34f + closeHover * 0.14f)), aurora_radius_control);
        draw->AddRect(closeBtn.Min, closeBtn.Max, AuroraToneU32(0.10f + closeHover * 0.12f), aurora_radius_control, 0, 1.f);
        const float closeW = AuroraTextWidth(AuroraFont(small_font), aurora_font_body, "Close");
        draw->AddText(AuroraFont(small_font), aurora_font_body,
            ImVec2(closeBtn.GetCenter().x - closeW * 0.5f, closeBtn.GetCenter().y - 8.f),
            AuroraToneU32(0.86f), "Close");
        ImGui::PopID();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

// ---------------------------------------------------------------------------
// CI capture helpers: put the menu into popup states without user input.
// ---------------------------------------------------------------------------
void AuroraCaptureResetOverlays()
{
    AuroraPrefireWallClose();
    g_wallAdvancedOpen = false;
    g_wallManualPick = false;
    g_hotkeyPickerOpen = false;
    g_hotkeyPickerSearch[0] = 0;
    g_profileDeleteOpen = false;
    g_profileImportCodeOpen = false;
    g_profileExportOpen = false;
    g_profileConfirmOpen = false;
    g_profilePendingText.clear();
    g_crosshairPresetsOpen = false;
    g_crosshairExportOpen = false;
    g_crosshairSaveOpen = false;
    g_crosshairColorOpen = false;
    g_crosshairColorFrame = 0;
    g_crosshairColorSlot = -1;
    g_crosshairColorTarget = 0;
    g_dragBindMenu = -1;
    g_wallBindMenu = -1;
    g_soundPopupOpen = false;
    AuroraCloseFeatureSoundChooser();
    for (PickerState& picker : g_pickers)
        picker.open = false;
}

bool AuroraCaptureOpenPopup(int popup)
{
    AuroraCaptureResetOverlays();
    switch (popup)
    {
    case AuroraCapturePopupHotkeyPicker:
        g_hotkeyPickerOpen = true;
        g_hotkeyPickerVk = VK_F8;
        g_hotkeyPickerSearch[0] = 0;
        g_hotkeyPickerOpened = ImGui::GetTime() - 1.0;
        return true;
    case AuroraCapturePopupProfileDelete:
        g_profileDeleteName = "Main";
        g_profileDeletePath = "profiles/Main.ini";
        g_profileDeleteOpen = true;
        return true;
    case AuroraCapturePopupProfileImportCode:
    {
        const std::string code = AuroraBuildShareCode(AuroraProfileFileText());
        std::snprintf(g_profileImportCode, sizeof(g_profileImportCode), "%s", code.c_str());
        g_profileImportCodeOpen = true;
        return true;
    }
    case AuroraCapturePopupProfileExport:
        std::snprintf(g_profileExportName, sizeof(g_profileExportName), "%s", "Main");
        std::snprintf(g_profileExportCode, sizeof(g_profileExportCode), "%s",
            AuroraBuildShareCode(AuroraProfileFileText()).c_str());
        g_profileExportOpen = true;
        return true;
    case AuroraCapturePopupCrosshairPresets:
        g_crosshairPresetsOpen = true;
        return true;
    case AuroraCapturePopupDragBindMenu:
        g_dragBindMenu = 0;
        g_dragBindMenuFrame = ImGui::GetFrameCount() - 2;
        g_dragBindMenuOpened = ImGui::GetTime() - 1.0;
        g_dragBindMenuAnchor = ImVec2(420.f, 300.f);
        return true;
    case AuroraCapturePopupWallBindMenu:
        g_wallBindMenu = 0;
        g_wallBindMenuFrame = ImGui::GetFrameCount() - 2;
        g_wallBindMenuOpened = ImGui::GetTime() - 1.0;
        g_wallBindMenuAnchor = ImVec2(420.f, 300.f);
        return true;
    case AuroraCapturePopupColorPicker:
        g_pickers[1].open = true;
        g_pickers[1].openedFrame = ImGui::GetFrameCount();
        g_pickers[1].hue = 0.58f;
        g_pickers[1].saturation = 0.f;
        g_pickers[1].value = 1.f;
        g_pickers[1].anchor = ImVec2(ImMax(16.f, ImGui::GetIO().DisplaySize.x - 252.f - 28.f), 424.f);
        return true;
    case AuroraCapturePopupHidden:
        return true;
    case AuroraCapturePopupProfileConfirm:
        g_profilePendingText = AuroraProfileFileText();
        g_profileConfirmOpen = true;
        return true;
    case AuroraCapturePopupSoundPicker:
        g_soundPopupAnchor = ImVec2(ImMax(16.f, ImGui::GetIO().DisplaySize.x - 264.f - 32.f), 236.f);
        g_soundFieldHeight = 32.f;
        g_soundPopupOpen = true;
        return true;
    case AuroraCapturePopupCrosshairExport:
        std::snprintf(g_crosshairExportCode, sizeof(g_crosshairExportCode), "%s",
            AuroraCrosshairCode(aurora_crosshair_presets[0]).c_str());
        g_crosshairExportOpen = true;
        return true;
    case AuroraCapturePopupSaveCrosshair:
        std::snprintf(g_crosshairPresetName, sizeof(g_crosshairPresetName), "%s", "Util 1");
        g_crosshairSaveOpen = true;
        return true;
    case AuroraCapturePopupPrefireColorPicker:
        g_pickers[2].open = true;
        g_pickers[2].openedFrame = ImGui::GetFrameCount();
        g_pickers[2].hue = 0.58f;
        g_pickers[2].saturation = 0.62f;
        g_pickers[2].value = 0.90f;
        g_pickers[2].anchor = ImVec2(ImMax(16.f, ImGui::GetIO().DisplaySize.x - 252.f - 28.f), 330.f);
        return true;
    case AuroraCapturePopupWallBindWallSlot:
        g_wallBindMenu = 1;
        g_wallBindMenuFrame = ImGui::GetFrameCount() - 2;
        g_wallBindMenuOpened = ImGui::GetTime() - 1.0;
        g_wallBindMenuAnchor = ImVec2(420.f, 300.f);
        return true;
    case AuroraCapturePopupCrosshairColor:
        g_crosshairColorOpen = true;
        g_crosshairColorFrame = ImGui::GetFrameCount() - 2;
        g_crosshairColorSlot = ImClamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1);
        g_crosshairColorTarget = 0;
        g_crosshairPickerHue = 0.56f;
        g_crosshairPickerSaturation = 0.72f;
        g_crosshairPickerValue = 0.96f;
        g_crosshairColorAnchor = ImVec2(ImMax(16.f, ImGui::GetIO().DisplaySize.x - 260.f), 300.f);
        return true;
    case AuroraCapturePopupPrefireSoundChooser:
        AuroraOpenFeatureSoundChooser(AuroraSoundFeaturePrefire, 0);
        return true;
    case AuroraCapturePopupWallAnalyzerOpen:
        AuroraPrefireWallCaptureState(1);
        return true;
    case AuroraCapturePopupWallAnalyzerAnalyzing:
        AuroraPrefireWallCaptureState(2);
        return true;
    case AuroraCapturePopupWallAnalyzerHit:
        AuroraPrefireWallCaptureState(3);
        return true;
    case AuroraCapturePopupWallAnalyzerDone:
        AuroraPrefireWallCaptureState(6);
        return true;
    case AuroraCapturePopupSoundPlaying:
    {
        const int cue = AuroraAudioSoundIndex("Select 1");
        if (cue >= 0)
            AuroraAudioPlay(cue, 0.8f);
        return true;
    }
    default:
        return false;
    }
}

std::string AuroraBindSlotMenuLabel(int row, int slot, int option)
{
    return AuroraBindSlotMenuLabelInternal(row, slot, option);
}

bool AuroraBindEscapeSelfTest()
{
    return AuroraBindEscapeSelfTestInternal();
}
