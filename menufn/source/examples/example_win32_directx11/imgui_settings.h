#pragma once

#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui_internal.h"

#include <string>
#include <cstring>
#include <cmath>
#include <map>

// Default theme: dark neutral. The background is the darkest tone, the accent
// and text are the lightest, and every surface sits between them.
inline ImColor main_color(0, 0, 0, 255);
// Round 15 central accent: warm light sand #FFE8C4. White was the old
// default; it cannot be made lighter, so this is the 10 percent lighter tone.
inline ImColor aurora_accent_color(255, 232, 196, 255);

inline ImColor text_color[3] = { ImColor(245, 245, 247, 255), ImColor(200, 200, 205, 255), ImColor(138, 138, 144, 255) };

// Clean black and grey defaults. There is no tinted purple or blue in the base
// palette; AuroraApplyThemePalette keeps these neutral on every launch.
inline ImColor foreground_color(0.55f, 0.55f, 0.58f, 0.18f);
inline ImColor background_color(0, 0, 0, 158);
inline ImColor second_color(22, 22, 24, 190);
inline ImColor stroke_color(112, 112, 118, 118);
inline ImColor child_color(14, 14, 16, 150);
inline ImColor scroll_bg_col(0, 0, 0, 192);
inline ImColor winbg_color(0, 0, 0, 204);
inline ImColor topbar_color(0, 0, 0, 176);
inline int aurora_background_opacity = 90;

inline float AuroraColorLuminance(const ImVec4& c)
{
    return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

// One typography scale for every label so pages do not drift between 12.5px
// and 18px variants that look almost, but not quite, the same.
inline constexpr float aurora_font_caption = 13.f;
inline constexpr float aurora_font_body = 16.f;
inline constexpr float aurora_font_label = 17.f;
inline constexpr float aurora_font_title = 32.f;
// Big numeric readouts (clock, temperatures, usage meters) sit on the same
// scale point so the Home page stops mixing 40px and 42px values.
inline constexpr float aurora_font_display = 52.f;

// One spacing / radius system for cards, rows, and controls.
inline constexpr float aurora_space_1 = 4.f;
inline constexpr float aurora_space_2 = 8.f;
inline constexpr float aurora_space_3 = 12.f;
inline constexpr float aurora_space_4 = 16.f;
inline constexpr float aurora_space_5 = 24.f;
inline constexpr float aurora_radius_card = 16.f;
inline constexpr float aurora_radius_control = 8.f;
inline constexpr float aurora_card_padding = 20.f;
// Home readouts: the gauge numbers and the gauge row height share one scale.
inline constexpr float aurora_gauge_value_size = 64.f;
inline constexpr float aurora_home_gauge_height = 168.f;
inline constexpr float aurora_readout_size = 64.f;

inline ImColor AuroraMainTone()
{
    ImVec4 c = main_color.Value;
    const float maxChannel = ImMax(c.x, ImMax(c.y, c.z));
    const bool lightMain = AuroraColorLuminance(c) >= 0.58f;
    if (maxChannel <= 0.001f)
        c = ImVec4(0.14f, 0.14f, 0.14f, c.w);
    else
    {
        const float factor = lightMain ? 0.78f : 1.22f;
        c.x = ImClamp(c.x * factor, 0.f, 1.f);
        c.y = ImClamp(c.y * factor, 0.f, 1.f);
        c.z = ImClamp(c.z * factor, 0.f, 1.f);
    }
    c.w = 1.f;
    return ImColor(c);
}

// Every card, panel and content box is 59 % darker than the earlier round so
// it blends into the black backdrop. Controls keep their own readable grey
// step so buttons, fields and key boxes stay clear against the dark panels.
inline constexpr float kAuroraPanelDarken = 0.41f;

inline ImVec4 AuroraSurfaceBase()
{
    ImVec4 c = main_color.Value;
    const float maxChannel = ImMax(c.x, ImMax(c.y, c.z));
    const bool lightMain = AuroraColorLuminance(c) >= 0.58f;
    if (maxChannel <= 0.001f)
        c = ImVec4(0.14f, 0.14f, 0.14f, c.w);
    else
    {
        // Scale RGB together to preserve the selected hue and saturation.
        const float factor = lightMain ? 0.70f : 1.18f;
        c.x = ImClamp(c.x * factor, 0.f, 1.f);
        c.y = ImClamp(c.y * factor, 0.f, 1.f);
        c.z = ImClamp(c.z * factor, 0.f, 1.f);
    }
    return c;
}

inline ImColor AuroraSurfaceTone(float alpha = 1.f)
{
    ImVec4 c = AuroraSurfaceBase();
    c.x *= kAuroraPanelDarken;
    c.y *= kAuroraPanelDarken;
    c.z *= kAuroraPanelDarken;
    c.w = alpha;
    return ImColor(c);
}

inline ImColor AuroraControlTone(float alpha = 1.f)
{
    ImVec4 c = AuroraSurfaceBase();
    c.w = alpha;
    return ImColor(c);
}

inline ImColor AuroraSearchSurfaceTone(float alpha = 0.96f)
{
    ImVec4 c = AuroraControlTone(alpha).Value;
    const bool lightMain = AuroraColorLuminance(main_color.Value) >= 0.58f;
    const float factor = lightMain ? 0.93f : 1.04f;
    c.x = ImClamp(c.x * factor, 0.f, 1.f);
    c.y = ImClamp(c.y * factor, 0.f, 1.f);
    c.z = ImClamp(c.z * factor, 0.f, 1.f);
    c.w = alpha;
    return ImColor(c);
}

inline ImColor AuroraMainInnerTone(float alpha = 1.f)
{
    ImVec4 c = main_color.Value;
    const bool lightMain = AuroraColorLuminance(c) >= 0.58f;
    const ImVec4 target = lightMain ? ImVec4(0.f, 0.f, 0.f, c.w) : ImVec4(1.f, 1.f, 1.f, c.w);
    c = ImLerp(c, target, 0.22f);
    c.w = alpha;
    return ImColor(c);
}

inline ImColor AuroraMainBorderTone(float alpha = 0.78f)
{
    ImVec4 c = AuroraMainTone().Value;
    const bool lightMain = AuroraColorLuminance(main_color.Value) >= 0.58f;
    const float factor = lightMain ? 0.90f : 1.10f;
    c.x = ImClamp(c.x * factor, 0.f, 1.f);
    c.y = ImClamp(c.y * factor, 0.f, 1.f);
    c.z = ImClamp(c.z * factor, 0.f, 1.f);
    c.w = alpha;
    return ImColor(c);
}

inline ImVec4 AuroraAccentTone()
{
    return aurora_accent_color.Value;
}

inline ImVec4 AuroraAccentText(float alpha = 1.f)
{
    ImVec4 c = AuroraAccentTone();
    const bool pureBlack = c.x <= 0.001f && c.y <= 0.001f && c.z <= 0.001f;
    c.w = pureBlack ? 1.f : c.w * alpha;
    return c;
}

// Body text derived from the accent keeps the chosen hue. In particular a
// pure-white accent must stay white; the old lavender substitution made
// #FFFFFF look like a purple theme.
inline ImVec4 AuroraReadableTextTone(float alpha = 1.f)
{
    const ImVec4 accent = AuroraAccentTone();
    // Dark theme: text is the lightest tone of the ramp. A white accent gives
    // pure #FFFFFF; any other accent is lifted toward white so text stays
    // readable and clearly lighter than the buttons and the accent itself.
    const float accentLum = AuroraColorLuminance(accent);
    ImVec4 c;
    if (accentLum >= 0.985f)
    {
        c = ImVec4(1.f, 1.f, 1.f, 1.f);
    }
    else
    {
        c = ImLerp(accent, ImVec4(1.f, 1.f, 1.f, 1.f), 0.45f);
        const float lum = AuroraColorLuminance(c);
        if (lum < 0.86f)
        {
            const float lift = (0.86f - lum) / ImMax(0.0001f, 1.f - lum);
            c = ImLerp(c, ImVec4(1.f, 1.f, 1.f, 1.f), ImClamp(lift, 0.f, 1.f));
        }
    }
    c.w = alpha;
    return c;
}

inline ImU32 AuroraAccentColorU32(float alpha = 1.f)
{
    return ImGui::GetColorU32(AuroraAccentText(alpha));
}

inline void AuroraSanitizeAccentColor()
{
    // Clamp the stored accent without substituting a different colour. White is
    // a valid accent and must render as #FFFFFF everywhere it is used.
    ImVec4 c = aurora_accent_color.Value;
    c.x = ImClamp(c.x, 0.f, 1.f);
    c.y = ImClamp(c.y, 0.f, 1.f);
    c.z = ImClamp(c.z, 0.f, 1.f);
    c.w = 1.f;
    aurora_accent_color = ImColor(c);
}

inline void AuroraApplyThemePalette()
{
    AuroraSanitizeAccentColor();
    const float bodyOpacity = ImClamp(aurora_background_opacity / 100.f, 0.f, 1.f);
    ImVec4 main = main_color.Value;
    // A near-white surface makes every card, row and input white while the
    // text stays white too, which is unreadable. Keep the surface dark.
    if (AuroraColorLuminance(main) > 0.55f)
    {
        // A near-white surface would put white text on white cards. Fall back
        // to a neutral charcoal, never a purple tint, so a chosen white accent
        // still renders as true #FFFFFF everywhere it is used.
        main = ImVec4(0.125f, 0.125f, 0.135f, main.w);
        main_color = ImColor(main.x, main.y, main.z, 1.f);
    }
    main.w = bodyOpacity;
    winbg_color = ImColor(main);
    child_color = ImColor(main);
    scroll_bg_col = ImColor(main);
    background_color = ImColor(main.x, main.y, main.z, bodyOpacity);
    // Top bar sits 10% darker than the body surface.
    topbar_color = ImColor(main.x * 0.90f, main.y * 0.90f, main.z * 0.90f, ImMax(0.f, bodyOpacity - 0.12f));

    // One shared surface shade keeps tabs, cards, and settings rows consistent.
    // Icon tiles keep AuroraMainInnerTone and therefore retain their existing color.
    // Surfaces stay readable regardless of the window opacity setting.
    second_color = AuroraSurfaceTone(ImMax(bodyOpacity, 0.90f));
    // Buttons sit between the background and the text: keep their surface
    // under the accent and well under the white text tone.
    {
        ImVec4 button = second_color.Value;
        const float buttonLum = AuroraColorLuminance(button);
        const float ceiling = 0.30f;
        if (buttonLum > ceiling)
        {
            const float scale = ceiling / ImMax(0.0001f, buttonLum);
            button.x = ImClamp(button.x * scale, 0.f, 1.f);
            button.y = ImClamp(button.y * scale, 0.f, 1.f);
            button.z = ImClamp(button.z * scale, 0.f, 1.f);
            second_color = ImColor(button.x, button.y, button.z, button.w);
        }
    }
    foreground_color = AuroraMainBorderTone(0.78f);
    stroke_color = AuroraMainBorderTone(0.42f);

    text_color[0] = ImColor(AuroraReadableTextTone(1.f));
    text_color[1] = ImColor(AuroraReadableTextTone(0.82f));
    text_color[2] = ImColor(AuroraReadableTextTone(0.55f));
}

// One-click accent presets shared by the Edit Style palette and the tests.
// White stays the default so a fresh install starts on the clean monochrome look.
inline constexpr int kAuroraAccentPresetCount = 11;
inline ImVec4 AuroraAccentPresetColor(int index)
{
    static const ImVec4 presets[kAuroraAccentPresetCount] = {
        ImVec4(1.00f, 0.90980f, 0.76863f, 1.f), // default warm sand #FFE8C4
        ImVec4(0.72f, 0.72f, 0.75f, 1.f), // grey
        ImVec4(0.35f, 0.80f, 1.00f, 1.f), // ice
        ImVec4(0.27f, 0.86f, 0.70f, 1.f), // mint
        ImVec4(0.32f, 0.84f, 0.48f, 1.f), // green
        ImVec4(0.72f, 0.90f, 0.30f, 1.f), // lime
        ImVec4(1.00f, 0.82f, 0.24f, 1.f), // yellow
        ImVec4(1.00f, 0.56f, 0.22f, 1.f), // orange
        ImVec4(1.00f, 0.34f, 0.34f, 1.f), // red
        ImVec4(1.00f, 0.40f, 0.68f, 1.f), // pink
        ImVec4(0.72f, 0.48f, 1.00f, 1.f), // violet
    };
    return presets[index >= 0 && index < kAuroraAccentPresetCount ? index : 0];
}

inline void AuroraApplyAccentPreset(int index)
{
    const ImVec4 c = AuroraAccentPresetColor(index);
    aurora_accent_color = ImColor(c.x, c.y, c.z, 1.f);
    AuroraApplyThemePalette();
}

inline bool AuroraAccentMatches(const ImVec4& color)
{
    const ImVec4 accent = AuroraAccentTone();
    return std::fabs(color.x - accent.x) < 0.004f && std::fabs(color.y - accent.y) < 0.004f
        && std::fabs(color.z - accent.z) < 0.004f;
}

inline void AuroraAccentColorBytes(int& r, int& g, int& b)
{
    const ImVec4 accent = AuroraAccentTone();
    r = static_cast<int>(ImClamp(accent.x, 0.f, 1.f) * 255.f + 0.5f);
    g = static_cast<int>(ImClamp(accent.y, 0.f, 1.f) * 255.f + 0.5f);
    b = static_cast<int>(ImClamp(accent.z, 0.f, 1.f) * 255.f + 0.5f);
}

// Default crosshair colours are near-white. Tie them to the live accent so an
// accent change reaches the desktop crosshair and every preview at once.
// A colour the user picks explicitly is left alone.
inline ImVec4 AuroraResolveCrosshairColor(const ImVec4& chosen)
{
    const bool nearWhite = chosen.x >= 0.94f && chosen.y >= 0.94f && chosen.z >= 0.94f;
    if (!nearWhite)
        return chosen;
    ImVec4 c = AuroraAccentTone();
    c.w = chosen.w;
    return c;
}

inline ImTextureID aurora_icon_texture = nullptr;
inline ImFont* aurora_semibold_font = nullptr;
inline ImFont* aurora_nav_font = nullptr;
inline ImFont* aurora_title_font = nullptr;
inline ImFont* aurora_metric_font = nullptr;
inline ImFont* aurora_counter_font = nullptr;
inline ImFont* aurora_hero_font = nullptr;
inline ImFont* aurora_number_font = nullptr;
inline ImFont* aurora_clock_font = nullptr;
inline ImFont* aurora_ram_font = nullptr;
inline ImFont* aurora_tiny_font = nullptr;
inline ImFont* aurora_section_font = nullptr;

// Shared navigation geometry so tabs and page layout always agree.
inline float aurora_nav_width = 216.f;
inline float aurora_nav_height = 38.f;

inline bool aurora_starfield_enabled = false;
inline int aurora_star_density = 100;
inline float aurora_star_speed = 0.55f;
inline int aurora_star_brightness = 100;
inline int aurora_star_size = 100;
inline bool aurora_tab_shine_enabled = true;
inline bool aurora_sunrays_enabled = false;
inline bool aurora_panel_shine_enabled = true;
inline bool aurora_reduced_motion = false;
inline bool aurora_window_anim_enabled = true;
inline bool aurora_slider_card = true;
inline bool aurora_home_highlight = true;

struct AuroraHoverSheenState {
    float progress = 0.f;
    bool wasHovered = false;
    bool active = false;
};

inline std::map<ImGuiID, AuroraHoverSheenState> aurora_hover_sheen_states;
inline ImGuiID aurora_active_sheen_id = 0;

// ---- Rounded polygon clipping -------------------------------------------------
// ImGui clip rects are axis aligned, so every sheen/hover shape is clipped against
// the actual rounded-rectangle polygon instead. This guarantees nothing spills into
// the transparent corners of tabs, rows and buttons.
inline void AuroraRoundedRectPoints(const ImVec2& min, const ImVec2& max, float rounding, ImVec2* out, int& count)
{
    rounding = ImMax(0.f, ImMin(rounding, ImMin(max.x - min.x, max.y - min.y) * 0.5f));
    const float cx[4] = { min.x + rounding, max.x - rounding, max.x - rounding, min.x + rounding };
    const float cy[4] = { min.y + rounding, min.y + rounding, max.y - rounding, max.y - rounding };
    const float start[4] = { 3.14159265f, 4.71238898f, 0.f, 1.57079633f };
    const int steps = 6;
    count = 0;
    for (int corner = 0; corner < 4; ++corner)
    {
        for (int i = 0; i <= steps; ++i)
        {
            const float angle = start[corner] + (1.57079633f * static_cast<float>(i) / static_cast<float>(steps));
            out[count++] = ImVec2(cx[corner] + std::cos(angle) * rounding, cy[corner] + std::sin(angle) * rounding);
        }
    }
}

inline float AuroraEdgeCross(const ImVec2& a, const ImVec2& b, const ImVec2& p)
{
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

inline int AuroraClipPolygonToConvex(const ImVec2* subject, int subjectCount, const ImVec2* clip, int clipCount, ImVec2* output)
{
    float area = 0.f;
    for (int i = 0; i < clipCount; ++i)
    {
        const ImVec2& a = clip[i];
        const ImVec2& b = clip[(i + 1) % clipCount];
        area += a.x * b.y - b.x * a.y;
    }
    const float orientation = area >= 0.f ? 1.f : -1.f;

    ImVec2 input[96];
    ImVec2 buffer[96];
    int count = ImMin(subjectCount, 96);
    for (int i = 0; i < count; ++i)
        input[i] = subject[i];

    for (int edge = 0; edge < clipCount && count > 0; ++edge)
    {
        const ImVec2 a = clip[edge];
        const ImVec2 b = clip[(edge + 1) % clipCount];
        int written = 0;
        for (int i = 0; i < count; ++i)
        {
            const ImVec2 current = input[i];
            const ImVec2 next = input[(i + 1) % count];
            const float currentDistance = AuroraEdgeCross(a, b, current) * orientation;
            const float nextDistance = AuroraEdgeCross(a, b, next) * orientation;
            const bool currentInside = currentDistance >= 0.f;
            const bool nextInside = nextDistance >= 0.f;
            if (currentInside && nextInside)
            {
                buffer[written++] = next;
            }
            else if (currentInside && !nextInside)
            {
                const float t = currentDistance / (currentDistance - nextDistance);
                buffer[written++] = ImLerp(current, next, t);
            }
            else if (!currentInside && nextInside)
            {
                const float t = currentDistance / (currentDistance - nextDistance);
                buffer[written++] = ImLerp(current, next, t);
                buffer[written++] = next;
            }
            if (written > 90)
                break;
        }
        count = ImMin(written, 96);
        for (int i = 0; i < count; ++i)
            input[i] = buffer[i];
    }
    for (int i = 0; i < count; ++i)
        output[i] = input[i];
    return count;
}

inline void AuroraAddRoundedClipFilled(ImDrawList* draw, const ImVec2* points, int pointCount, ImU32 color, const ImVec2& min, const ImVec2& max, float rounding)
{
    if (!draw || pointCount < 3)
        return;
    ImVec2 bounds[40];
    int boundsCount = 0;
    AuroraRoundedRectPoints(min, max, rounding, bounds, boundsCount);
    ImVec2 result[96];
    const int count = AuroraClipPolygonToConvex(points, pointCount, bounds, boundsCount, result);
    if (count >= 3)
        draw->AddConvexPolyFilled(result, count, color);
}

inline void AuroraDrawHoverSheen(ImDrawList* draw, const ImRect& bb, ImGuiID id, bool hovered, float duration = 0.36f, float rounding = 7.f)
{
    if (!draw) return;
    AuroraHoverSheenState& state = aurora_hover_sheen_states[id];
    if (!aurora_panel_shine_enabled || aurora_reduced_motion)
    {
        state.wasHovered = hovered;
        state.active = false;
        if (aurora_active_sheen_id == id) aurora_active_sheen_id = 0;
        return;
    }
    if (hovered && !state.wasHovered)
    {
        aurora_active_sheen_id = id;
        state.progress = 0.f;
        state.active = true;
    }
    state.wasHovered = hovered;
    if (!state.active || aurora_active_sheen_id != id) return;

    const float travel = bb.GetWidth() + bb.GetHeight() * 2.f;
    const float x = bb.Min.x - bb.GetHeight() + state.progress * travel;
    const ImVec2 outer[] = {
        ImVec2(x, bb.Min.y + 2.f), ImVec2(x + 40.f, bb.Min.y + 2.f),
        ImVec2(x + 10.f, bb.Max.y - 2.f), ImVec2(x - 30.f, bb.Max.y - 2.f)
    };
    const ImVec2 mid[] = {
        ImVec2(x + 13.f, bb.Min.y + 2.f), ImVec2(x + 27.f, bb.Min.y + 2.f),
        ImVec2(x - 3.f, bb.Max.y - 2.f), ImVec2(x - 17.f, bb.Max.y - 2.f)
    };
    const ImVec2 core[] = {
        ImVec2(x + 18.f, bb.Min.y + 2.f), ImVec2(x + 22.f, bb.Min.y + 2.f),
        ImVec2(x - 8.f, bb.Max.y - 2.f), ImVec2(x - 12.f, bb.Max.y - 2.f)
    };
    const ImVec4 accent = AuroraAccentTone();
    const ImVec4 accentSoft = ImLerp(accent, ImVec4(1.f, 1.f, 1.f, 1.f), 0.55f);
    ImVec4 outerColor = accent; outerColor.w = 0.13f;
    ImVec4 midColor = accentSoft; midColor.w = 0.175f;
    ImVec4 coreColor = ImVec4(1.f, 1.f, 1.f, 0.24f);
    const ImVec2 clipMin = bb.Min + ImVec2(3.f, 3.f);
    const ImVec2 clipMax = bb.Max - ImVec2(3.f, 3.f);
    const float clipRounding = ImMax(2.f, rounding - 3.f);
    AuroraAddRoundedClipFilled(draw, outer, IM_ARRAYSIZE(outer), ImGui::GetColorU32(outerColor), clipMin, clipMax, clipRounding);
    AuroraAddRoundedClipFilled(draw, mid, IM_ARRAYSIZE(mid), ImGui::GetColorU32(midColor), clipMin, clipMax, clipRounding);
    AuroraAddRoundedClipFilled(draw, core, IM_ARRAYSIZE(core), ImGui::GetColorU32(coreColor), clipMin, clipMax, clipRounding);

    state.progress += ImGui::GetIO().DeltaTime / ImMax(0.01f, duration);
    if (state.progress >= 1.f)
    {
        state.progress = 1.f;
        state.active = false;
        if (aurora_active_sheen_id == id) aurora_active_sheen_id = 0;
    }
}


inline int AuroraIconIndex(const char* name)
{
    static const char* iconNames[] = {
        "layout-grid", "square-pen", "zap", "pencil-sparkles", "square-plus",
        "square-arrow-up-right-exit", "layers-arrow-up", "settings-2", "user",
        "crosshair", "keyboard", "minus", "x", "search", "save", "brush"
    };
    if (!name) return -1;
    for (int i = 0; i < IM_ARRAYSIZE(iconNames); ++i)
        if (strcmp(name, iconNames[i]) == 0) return i;
    return -1;
}

inline void AuroraDrawIcon(ImDrawList* draw, const char* name, ImVec2 min, ImVec2 max, ImU32 tint)
{
    if (!draw || !name)
        return;
    if (strcmp(name, "globe") == 0)
    {
        const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        const float radiusX = (max.x - min.x) * 0.43f;
        const float radiusY = (max.y - min.y) * 0.43f;
        draw->AddCircle(center, ImMin(radiusX, radiusY), tint, 24, 1.35f);
        ImVec2 meridian[17];
        ImVec2 meridian2[17];
        for (int i = 0; i < 17; ++i)
        {
            const float angle = -1.57079632679f + i * 3.14159265359f / 16.f;
            const float y = center.y + ImSin(angle) * radiusY;
            const float xOffset = ImCos(angle) * radiusX * 0.40f;
            meridian[i] = ImVec2(center.x + xOffset, y);
            meridian2[i] = ImVec2(center.x - xOffset, y);
        }
        draw->AddPolyline(meridian, IM_ARRAYSIZE(meridian), tint, ImDrawFlags_None, 1.1f);
        draw->AddPolyline(meridian2, IM_ARRAYSIZE(meridian2), tint, ImDrawFlags_None, 1.1f);
        draw->AddLine(ImVec2(center.x - radiusX, center.y), ImVec2(center.x + radiusX, center.y), tint, 1.1f);
        return;
    }
    // The 24px atlas crosshair turns into a plain ring at tab size; draw crisp ticks instead.
    if (strcmp(name, "crosshair") == 0)
    {
        const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        const float radius = ImMin(max.x - min.x, max.y - min.y) * 0.40f;
        const float inner = radius * 0.56f;
        const float thickness = 1.45f;
        draw->AddCircle(center, radius, tint, 28, thickness);
        draw->AddLine(ImVec2(center.x - radius, center.y), ImVec2(center.x - inner, center.y), tint, thickness);
        draw->AddLine(ImVec2(center.x + inner, center.y), ImVec2(center.x + radius, center.y), tint, thickness);
        draw->AddLine(ImVec2(center.x, center.y - radius), ImVec2(center.x, center.y - inner), tint, thickness);
        draw->AddLine(ImVec2(center.x, center.y + inner), ImVec2(center.x, center.y + radius), tint, thickness);
        return;
    }
    // The starfield uses tiny procedural diamonds instead of atlas cells.
    if (strcmp(name, "astroid") == 0 || strcmp(name, "sparkle") == 0 || strcmp(name, "sparkles") == 0)
    {
        const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        const float radius = ImMin(max.x - min.x, max.y - min.y) * 0.5f;
        auto diamond = [&](float cx, float cy, float r)
        {
            ImVec2 points[4] = {
                ImVec2(cx, cy - r), ImVec2(cx + r * 0.56f, cy),
                ImVec2(cx, cy + r), ImVec2(cx - r * 0.56f, cy)
            };
            draw->AddConvexPolyFilled(points, 4, tint);
        };
        diamond(center.x, center.y, radius);
        if (strcmp(name, "sparkles") == 0)
            diamond(center.x + radius * 0.86f, center.y - radius * 0.72f, radius * 0.42f);
        return;
    }
    const int index = AuroraIconIndex(name);
    if (!aurora_icon_texture || index < 0) return;
    const ImVec2 cell((index % 7) / 7.0f, (index / 7) / 3.0f);
    const ImVec2 uv0(cell.x, cell.y);
    const ImVec2 uv1(cell.x + 1.0f / 7.0f, cell.y + 1.0f / 3.0f);
    draw->AddImage(aurora_icon_texture, min, max, uv0, uv1, tint);
}

inline ImFont* icon_font;

inline ImFont* logo_font;

inline ImFont* icon_big_font;

inline ImFont* medium_font;

inline ImFont* small_font;

inline ImFont* small_icon_font;

inline ImFont* arrow_icons;

inline ImVec2 frame_size(300, 46);

inline float anim_speed = 8.f;

static inline ImDrawList* foremenu_drawlist;

inline ImColor GetDarkColor(const ImColor& color)
{
    // �������� �������� ������� ����� �� �������� �����.
    float r, g, b, a;
    r = color.Value.x;
    g = color.Value.y;
    b = color.Value.z;
    a = 255;

    // ��������� ������ ��� ��������� "�������" �����.
    // ����� � ��������� ��������� ���������� ����� �������� ����� � ������ ������,
    // ����� ������� ��� ����� ������. �� ������ ��������� ��� ������ �� ������ ����������.
    float darkPercentage = 0.4f; // ������� ������� (�� 0.0 �� 1.0).
    float darkR = r * darkPercentage;
    float darkG = g * darkPercentage;
    float darkB = b * darkPercentage;

    // �������� � ������� ������ ����.
    return ImColor(darkR, darkG, darkB, a);
}

inline float ImDegToRad(float degrees)
{
    static const float deg_to_rad = 0.01745329251994329576923690768489f;
    return degrees * deg_to_rad;
}

inline ImColor GetColorWithAlpha(ImColor color, float alpha)
{
return ImColor(color.Value.x, color.Value.y, color.Value.z, alpha);
}

inline ImVec2 center_text(ImVec2 min, ImVec2 max, const char* text)
{
    return min + (max - min) / 2 - ImGui::CalcTextSize(text) / 2;
}

inline int rotation_start_index;
inline void ImRotateStart()
{
    rotation_start_index = ImGui::GetWindowDrawList()->VtxBuffer.Size;
}

inline ImVec2 ImRotationCenter()
{
    ImVec2 l(FLT_MAX, FLT_MAX), u(-FLT_MAX, -FLT_MAX); // bounds

    const auto& buf = ImGui::GetWindowDrawList()->VtxBuffer;
    for (int i = rotation_start_index; i < buf.Size; i++)
        l = ImMin(l, buf[i].pos), u = ImMax(u, buf[i].pos);

    return ImVec2((l.x + u.x) / 2, (l.y + u.y) / 2); // or use _ClipRectStack?
}

inline ImVec4 ImColorToImVec4(const ImColor& color)
{
    return ImVec4(color.Value.x, color.Value.y, color.Value.z, color.Value.w);
}

inline void Pickerbox(std::string label, bool* v, float col[4])
{
    std::string picker_name = "##picker" + label;

    frame_size = ImVec2(230, 46);

    ImGui::Checkbox(label.c_str(), v);

    ImGui::SameLine();

    frame_size = ImVec2(60, 46);

    ImGui::ColorEdit4(picker_name.c_str(), (float*)col, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_PickerHueBar | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoAlpha, true);

    frame_size = ImVec2(300, 46);
}


inline void Keybindbox(std::string label, bool* v, int* key)
{
    std::string picker_name = "##keybind" + label;

    frame_size = ImVec2(230, 46);

    ImGui::Checkbox(label.c_str(), v);

    ImGui::SameLine();

    frame_size = ImVec2(60, 46);

    ImGui::Keybind(picker_name.c_str(), key);

    frame_size = ImVec2(300, 46);

}


inline void ImRotateEnd(float rad, ImVec2 center = ImRotationCenter())
{
    float s = sin(rad), c = cos(rad);
    center = ImRotate(center, s, c) - center;

    auto& buf = ImGui::GetWindowDrawList()->VtxBuffer;
    for (int i = rotation_start_index; i < buf.Size; i++)
        buf[i].pos = ImRotate(buf[i].pos, s, c) - center;
}

inline void rect_glow(ImDrawList* draw, ImVec2 start, ImVec2 end, ImColor col, float rounding, float intensity) {
    while (true) {
        if (col.Value.w < 0.0019f)
            break;

        draw->AddRectFilled(start, end, col, rounding);

        col.Value.w -= col.Value.w / intensity;
        start = ImVec2(start.x - 1, start.y - 1);
        end = ImVec2(end.x + 1, end.y + 1);
    }
}

inline void ShadeVertsLinearColorGradientSetAlpha(ImDrawList* draw_list, int vert_start_idx, int vert_end_idx, ImVec2 gradient_p0, ImVec2 gradient_p1, ImU32 col0, ImU32 col1)
{
    ImVec2 gradient_extent = gradient_p1 - gradient_p0;
    float gradient_inv_length2 = 1.0f / ImLengthSqr(gradient_extent);
    ImDrawVert* vert_start = draw_list->VtxBuffer.Data + vert_start_idx;
    ImDrawVert* vert_end = draw_list->VtxBuffer.Data + vert_end_idx;
    const int col0_r = (int)(col0 >> IM_COL32_R_SHIFT) & 0xFF;
    const int col0_g = (int)(col0 >> IM_COL32_G_SHIFT) & 0xFF;
    const int col0_b = (int)(col0 >> IM_COL32_B_SHIFT) & 0xFF;
    const int col0_a = (int)(col0 >> IM_COL32_A_SHIFT) & 0xFF;
    const int col_delta_r = ((int)(col1 >> IM_COL32_R_SHIFT) & 0xFF) - col0_r;
    const int col_delta_g = ((int)(col1 >> IM_COL32_G_SHIFT) & 0xFF) - col0_g;
    const int col_delta_b = ((int)(col1 >> IM_COL32_B_SHIFT) & 0xFF) - col0_b;
    const int col_delta_a = ((int)(col1 >> IM_COL32_A_SHIFT) & 0xFF) - col0_a;
    for (ImDrawVert* vert = vert_start; vert < vert_end; vert++)
    {
        float d = ImDot(vert->pos - gradient_p0, gradient_extent);
        float t = ImClamp(d * gradient_inv_length2, 0.0f, 1.0f);
        int r = (int)(col0_r + col_delta_r * t);
        int g = (int)(col0_g + col_delta_g * t);
        int b = (int)(col0_b + col_delta_b * t);
        int a = (int)(col0_a + col_delta_a * t);
        vert->col = (r << IM_COL32_R_SHIFT) | (g << IM_COL32_G_SHIFT) | (b << IM_COL32_B_SHIFT) | (a << IM_COL32_A_SHIFT);
    }
}
