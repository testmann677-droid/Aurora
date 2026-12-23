#pragma once

#include "imgui.h"

#include <string>

// Shared crosshair model. The ImGui preview and the GDI+ desktop overlay both
// build their strokes from AuroraCrosshairBuildShape, so what you see in the
// editor is what the overlay draws.

constexpr int kAuroraCrosshairStyleCount = 12;
constexpr int kAuroraCrosshairSavedMax = 24;
constexpr int kAuroraCrosshairMaxLines = 48;
constexpr int kAuroraCrosshairMaxDots = 6;
constexpr int kAuroraCrosshairMaxCircles = 4;

struct AuroraCrosshairPreset
{
    int style = 0;
    float thickness = 2.f;
    float size = 24.f;      // overall footprint in physical pixels
    ImVec4 color = ImVec4(1.f, 1.f, 1.f, 1.f);
    bool enabled = true;
    // Extended editor values. Zero means "derive from size/thickness", which
    // keeps old configurations looking exactly as they did.
    bool outline = false;
    float outlineThickness = 1.f;
    ImVec4 outlineColor = ImVec4(0.f, 0.f, 0.f, 1.f);
    float roundness = 0.f;  // 0 sharp caps, 1 fully round
    float gap = 0.f;        // 0 = automatic center gap
    float dotSize = 0.f;    // 0 = automatic dot size
    float width = 0.f;      // 0 = use size
    float height = 0.f;     // 0 = use size
    float opacity = 1.f;
};

struct AuroraCrosshairLine
{
    float x1, y1, x2, y2;
};

struct AuroraCrosshairDot
{
    float x, y, radius;
};

struct AuroraCrosshairCircle
{
    float x, y, radius;
};

struct AuroraCrosshairShape
{
    AuroraCrosshairLine lines[kAuroraCrosshairMaxLines] = {};
    int lineCount = 0;
    AuroraCrosshairDot dots[kAuroraCrosshairMaxDots] = {};
    int dotCount = 0;
    AuroraCrosshairCircle circles[kAuroraCrosshairMaxCircles] = {};
    int circleCount = 0;
};

struct AuroraSavedCrosshair
{
    char name[40] = {};
    AuroraCrosshairPreset preset;
};

void AuroraCrosshairBuildShape(const AuroraCrosshairPreset& preset, AuroraCrosshairShape& shape);
const char* AuroraCrosshairStyleName(int style);

// Applies editor ranges so a corrupt preset can never produce a broken overlay.
void AuroraCrosshairSanitize(AuroraCrosshairPreset& preset);

extern AuroraSavedCrosshair aurora_crosshair_saved[kAuroraCrosshairSavedMax];
extern int aurora_crosshair_saved_count;

// Compact `crosshair_...` share code. The decoder rejects malformed input.
std::string AuroraCrosshairCode(const AuroraCrosshairPreset& preset);
bool AuroraCrosshairFromCode(const std::string& code, AuroraCrosshairPreset& out);
