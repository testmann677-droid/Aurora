#define IMGUI_DEFINE_MATH_OPERATORS
#include "aurora_crosshair.h"
#include "imgui_internal.h"

#include "aurora_sharecode.h"

#include <cmath>
#include <cstring>

namespace
{
    const char* kStyleNames[kAuroraCrosshairStyleCount] = {
        "Plus", "Dot", "Plus dot", "Ring", "Ring dot", "Cross",
        "Diagonal", "Brackets", "Box", "T stem", "Chevron", "Circle ticks"
    };

    const char kCodePrefix[] = "crosshair_";
}

const char* AuroraCrosshairStyleName(int style)
{
    if (style < 0 || style >= kAuroraCrosshairStyleCount)
        return kStyleNames[0];
    return kStyleNames[style];
}

void AuroraCrosshairSanitize(AuroraCrosshairPreset& preset)
{
    preset.style = ImClamp(preset.style, 0, kAuroraCrosshairStyleCount - 1);
    auto finite = [](float value) { return std::isfinite(value); };
    if (!finite(preset.thickness)) preset.thickness = 2.f;
    if (!finite(preset.size)) preset.size = 24.f;
    if (!finite(preset.width)) preset.width = 0.f;
    if (!finite(preset.height)) preset.height = 0.f;
    if (!finite(preset.gap)) preset.gap = 0.f;
    if (!finite(preset.dotSize)) preset.dotSize = 0.f;
    if (!finite(preset.outlineThickness)) preset.outlineThickness = 1.f;
    if (!finite(preset.roundness)) preset.roundness = 0.f;
    if (!finite(preset.opacity)) preset.opacity = 1.f;
    if (!finite(preset.color.x) || !finite(preset.color.y) || !finite(preset.color.z))
        preset.color = ImVec4(1.f, 1.f, 1.f, 1.f);
    if (!finite(preset.outlineColor.x) || !finite(preset.outlineColor.y) || !finite(preset.outlineColor.z))
        preset.outlineColor = ImVec4(0.f, 0.f, 0.f, 1.f);

    preset.thickness = ImClamp(preset.thickness, 0.5f, 16.f);
    preset.size = ImClamp(preset.size, 4.f, 160.f);
    preset.width = preset.width <= 0.f ? 0.f : ImClamp(preset.width, 4.f, 160.f);
    preset.height = preset.height <= 0.f ? 0.f : ImClamp(preset.height, 4.f, 160.f);
    preset.gap = ImClamp(preset.gap, 0.f, 80.f);
    preset.dotSize = ImClamp(preset.dotSize, 0.f, 24.f);
    preset.outlineThickness = ImClamp(preset.outlineThickness, 0.5f, 6.f);
    preset.roundness = ImClamp(preset.roundness, 0.f, 1.f);
    preset.opacity = ImClamp(preset.opacity, 0.05f, 1.f);
    auto clampColor = [](ImVec4& c)
    {
        c.x = ImClamp(c.x, 0.f, 1.f);
        c.y = ImClamp(c.y, 0.f, 1.f);
        c.z = ImClamp(c.z, 0.f, 1.f);
        c.w = 1.f;
    };
    clampColor(preset.color);
    clampColor(preset.outlineColor);
}

void AuroraCrosshairBuildShape(const AuroraCrosshairPreset& rawPreset, AuroraCrosshairShape& shape)
{
    shape.lineCount = 0;
    shape.dotCount = 0;
    shape.circleCount = 0;

    AuroraCrosshairPreset preset = rawPreset;
    AuroraCrosshairSanitize(preset);

    const float halfW = ImMax(2.f, (preset.width > 0.f ? preset.width : preset.size) * 0.5f);
    const float halfH = ImMax(2.f, (preset.height > 0.f ? preset.height : preset.size) * 0.5f);
    const float radius = ImMin(halfW, halfH);
    const float thickness = preset.thickness;
    const float gap = preset.gap > 0.f ? ImMin(preset.gap, radius * 1.6f) : ImMax(1.f, radius * 0.28f);
    const float dot = preset.dotSize > 0.f ? preset.dotSize
        : ImMax(1.3f, radius * 0.14f + thickness * 0.45f);

    auto line = [&](float x1, float y1, float x2, float y2)
    {
        if (shape.lineCount < kAuroraCrosshairMaxLines)
            shape.lines[shape.lineCount++] = AuroraCrosshairLine{ x1, y1, x2, y2 };
    };
    auto dotAt = [&](float x, float y, float r)
    {
        if (shape.dotCount < kAuroraCrosshairMaxDots)
            shape.dots[shape.dotCount++] = AuroraCrosshairDot{ x, y, r };
    };
    auto circleAt = [&](float x, float y, float r)
    {
        if (shape.circleCount < kAuroraCrosshairMaxCircles)
            shape.circles[shape.circleCount++] = AuroraCrosshairCircle{ x, y, r };
    };

    switch (preset.style)
    {
    case 0:
        line(-halfW, 0.f, -gap, 0.f);
        line(gap, 0.f, halfW, 0.f);
        line(0.f, -halfH, 0.f, -gap);
        line(0.f, gap, 0.f, halfH);
        break;
    case 1:
        dotAt(0.f, 0.f, dot);
        break;
    case 2:
        line(-halfW, 0.f, -gap, 0.f);
        line(gap, 0.f, halfW, 0.f);
        line(0.f, -halfH, 0.f, -gap);
        line(0.f, gap, 0.f, halfH);
        dotAt(0.f, 0.f, dot);
        break;
    case 3:
        circleAt(0.f, 0.f, radius * 0.78f);
        break;
    case 4:
        circleAt(0.f, 0.f, radius * 0.78f);
        dotAt(0.f, 0.f, dot);
        break;
    case 5:
        line(-halfW, 0.f, halfW, 0.f);
        line(0.f, -halfH, 0.f, halfH);
        break;
    case 6:
    {
        const float diagonalX = halfW * 0.70710678f;
        const float diagonalY = halfH * 0.70710678f;
        const float gapX = gap * 0.70710678f;
        const float gapY = gap * 0.70710678f;
        line(-diagonalX, -diagonalY, -gapX, -gapY);
        line(diagonalX, diagonalY, gapX, gapY);
        line(diagonalX, -diagonalY, gapX, -gapY);
        line(-diagonalX, diagonalY, -gapX, gapY);
        break;
    }
    case 7:
    {
        const float extentX = halfW * 0.78f;
        const float extentY = halfH * 0.78f;
        const float armX = ImMax(3.f, halfW * 0.32f);
        const float armY = ImMax(3.f, halfH * 0.32f);
        line(-extentX, -extentY, -extentX + armX, -extentY);
        line(-extentX, -extentY, -extentX, -extentY + armY);
        line(extentX, -extentY, extentX - armX, -extentY);
        line(extentX, -extentY, extentX, -extentY + armY);
        line(-extentX, extentY, -extentX + armX, extentY);
        line(-extentX, extentY, -extentX, extentY - armY);
        line(extentX, extentY, extentX - armX, extentY);
        line(extentX, extentY, extentX, extentY - armY);
        break;
    }
    case 8:
        line(-halfW, -halfH, halfW, -halfH);
        line(halfW, -halfH, halfW, halfH);
        line(halfW, halfH, -halfW, halfH);
        line(-halfW, halfH, -halfW, -halfH);
        break;
    case 9:
        line(-halfW, -halfH, halfW, -halfH);
        line(0.f, -halfH, 0.f, halfH);
        break;
    case 10:
        line(-halfW, halfH * 0.62f, 0.f, -halfH * 0.62f);
        line(0.f, -halfH * 0.62f, halfW, halfH * 0.62f);
        break;
    case 11:
        circleAt(0.f, 0.f, radius * 0.62f);
        line(-halfW, 0.f, -radius * 0.72f, 0.f);
        line(radius * 0.72f, 0.f, halfW, 0.f);
        line(0.f, -halfH, 0.f, -radius * 0.72f);
        line(0.f, radius * 0.72f, 0.f, halfH);
        break;
    default:
        break;
    }
}

std::string AuroraCrosshairCode(const AuroraCrosshairPreset& rawPreset)
{
    AuroraCrosshairPreset preset = rawPreset;
    AuroraCrosshairSanitize(preset);

    std::vector<std::uint8_t> data;
    data.push_back(1); // version
    data.push_back(static_cast<std::uint8_t>(preset.style & 0xFF));
    std::uint8_t flags = 0;
    if (preset.enabled) flags |= 0x01;
    if (preset.outline) flags |= 0x02;
    data.push_back(flags);
    AuroraAppendU16(data, static_cast<std::uint16_t>(preset.thickness * 10.f + 0.5f));
    AuroraAppendU16(data, static_cast<std::uint16_t>(preset.size * 10.f + 0.5f));
    AuroraAppendU16(data, static_cast<std::uint16_t>(preset.width * 10.f + 0.5f));
    AuroraAppendU16(data, static_cast<std::uint16_t>(preset.height * 10.f + 0.5f));
    AuroraAppendU16(data, static_cast<std::uint16_t>(preset.gap * 10.f + 0.5f));
    AuroraAppendU16(data, static_cast<std::uint16_t>(preset.dotSize * 10.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.roundness * 255.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.opacity * 255.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.color.x * 255.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.color.y * 255.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.color.z * 255.f + 0.5f));
    AuroraAppendU16(data, static_cast<std::uint16_t>(preset.outlineThickness * 10.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.outlineColor.x * 255.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.outlineColor.y * 255.f + 0.5f));
    data.push_back(static_cast<std::uint8_t>(preset.outlineColor.z * 255.f + 0.5f));
    AuroraAppendU32(data, AuroraChecksum32(data.data(), data.size()));
    return std::string(kCodePrefix) + AuroraBase64UrlEncode(data);
}

bool AuroraCrosshairFromCode(const std::string& rawCode, AuroraCrosshairPreset& out)
{
    std::string code;
    code.reserve(rawCode.size());
    for (char ch : rawCode)
        if (ch != 32 && ch != 9 && ch != 13 && ch != 10)
            code.push_back(ch);
    if (code.empty())
        return false;
    const std::size_t prefixLength = sizeof(kCodePrefix) - 1;
    if (code.size() <= prefixLength || code.compare(0, prefixLength, kCodePrefix) != 0)
        return false;

    std::vector<std::uint8_t> data;
    if (!AuroraBase64UrlDecode(code.substr(prefixLength), data))
        return false;
    if (data.size() < 6)
        return false;

    const std::uint32_t expected = AuroraChecksum32(data.data(), data.size() - 4);
    std::size_t checksumOffset = data.size() - 4;
    std::uint32_t stored = 0;
    if (!AuroraReadU32(data, checksumOffset, stored) || stored != expected)
        return false;
    if (data[0] != 1)
        return false;

    std::size_t offset = 1;
    AuroraCrosshairPreset preset;
    preset.style = data[offset++];
    const std::uint8_t flags = data[offset++];
    preset.enabled = (flags & 0x01) != 0;
    preset.outline = (flags & 0x02) != 0;
    std::uint16_t thickness = 0, size = 0, width = 0, height = 0, gap = 0, dot = 0;
    std::uint16_t outlineThickness = 0;
    if (!AuroraReadU16(data, offset, thickness)
        || !AuroraReadU16(data, offset, size)
        || !AuroraReadU16(data, offset, width)
        || !AuroraReadU16(data, offset, height)
        || !AuroraReadU16(data, offset, gap)
        || !AuroraReadU16(data, offset, dot))
        return false;
    preset.thickness = thickness / 10.f;
    preset.size = size / 10.f;
    preset.width = width / 10.f;
    preset.height = height / 10.f;
    preset.gap = gap / 10.f;
    preset.dotSize = dot / 10.f;
    if (offset + 7 > data.size())
        return false;
    preset.roundness = data[offset++] / 255.f;
    preset.opacity = data[offset++] / 255.f;
    preset.color = ImVec4(data[offset] / 255.f, data[offset + 1] / 255.f, data[offset + 2] / 255.f, 1.f);
    offset += 3;
    if (!AuroraReadU16(data, offset, outlineThickness))
        return false;
    preset.outlineThickness = outlineThickness / 10.f;
    if (offset + 3 > data.size())
        return false;
    preset.outlineColor = ImVec4(data[offset] / 255.f, data[offset + 1] / 255.f, data[offset + 2] / 255.f, 1.f);

    AuroraCrosshairSanitize(preset);
    out = preset;
    return true;
}

AuroraSavedCrosshair aurora_crosshair_saved[kAuroraCrosshairSavedMax];
int aurora_crosshair_saved_count = 0;
