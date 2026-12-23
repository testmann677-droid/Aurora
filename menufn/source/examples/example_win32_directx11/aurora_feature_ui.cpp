#include "aurora_feature_ui.h"

#include "imgui_settings.h"
#include "aurora_audio.h"
#include "aurora_pages.h"
#include "aurora_sequence.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
    ImFont* SeqFont(ImFont* preferred)
    {
        return preferred ? preferred : ImGui::GetFont();
    }

    float SeqTextWidth(ImFont* font, float size, const char* text)
    {
        if (!font || !text || !*text)
            return 0.f;
        return font->CalcTextSizeA(size, FLT_MAX, 0.f, text).x;
    }

    ImVec4 SeqTextColor(float alpha)
    {
        // Primary labels (alpha 0.80 and up) are pure white #FFFFFF; only
        // hints and inactive labels keep a softer alpha.
        if (alpha >= 0.80f)
            return ImVec4(1.f, 1.f, 1.f, 1.f);
        return ImVec4(1.f, 1.f, 1.f, alpha);
    }

    ImU32 SeqTextU32(float alpha)
    {
        return ImGui::GetColorU32(SeqTextColor(alpha));
    }

    ImU32 SeqAccentU32(float alpha)
    {
        ImVec4 c = AuroraAccentTone();
        c.w = alpha;
        return ImGui::GetColorU32(c);
    }

    ImU32 SeqSurfaceU32(float alpha)
    {
        ImVec4 c = AuroraSurfaceTone(alpha).Value;
        return ImGui::GetColorU32(c);
    }

    // Same readable control step the rest of the app uses for buttons and
    // fields, so no feature page has its own button variant.
    ImU32 SeqControlU32(float alpha)
    {
        return ImGui::GetColorU32(AuroraControlTone(alpha).Value);
    }

    std::string FitText(ImFont* font, float size, const std::string& text, float maxWidth)
    {
        if (maxWidth <= 4.f || text.empty())
            return text;
        if (SeqTextWidth(font, size, text.c_str()) <= maxWidth)
            return text;
        std::string fitted = text;
        while (fitted.size() > 1 && SeqTextWidth(font, size, (fitted + "...").c_str()) > maxWidth)
            fitted.pop_back();
        return fitted + "...";
    }

    void CenterText(ImDrawList* draw, ImFont* font, float size, const ImRect& rect, ImU32 color, const char* text)
    {
        const float width = SeqTextWidth(font, size, text);
        const float height = font ? font->CalcTextSizeA(size, FLT_MAX, 0.f, text).y : size;
        draw->AddText(font, size,
            ImVec2(rect.GetCenter().x - width * 0.5f, rect.GetCenter().y - height * 0.5f),
            color, text);
    }

    bool DrawPillButton(ImDrawList* draw, const char* id, const ImRect& rect, const char* label,
        bool active, bool enabled = true)
    {
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos(rect.Min);
        const bool pressed = ImGui::InvisibleButton("##pill", rect.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered && enabled)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
        const ImVec4 base = enabled ? AuroraControlTone(active ? 0.50f : 0.40f).Value
            : AuroraControlTone(0.30f).Value;
        ImVec4 fill = base;
        if (active && enabled)
            fill = ImLerp(base, AuroraAccentTone(), 0.16f);
        if (hovered && enabled)
            fill = ImLerp(fill, ImVec4(1.f, 1.f, 1.f, fill.w), 0.06f);
        draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(fill), aurora_radius_control);
        const ImU32 border = active && enabled ? SeqAccentU32(0.46f)
            : ImGui::GetColorU32(SeqTextColor(enabled ? (hovered ? 0.18f : 0.10f) : 0.05f));
        draw->AddRect(rect.Min, rect.Max, border, aurora_radius_control, 0, 1.f);
        const float fontSize = rect.GetHeight() >= 32.f ? 15.f : 13.f;
        ImFont* font = SeqFont(small_font);
        const float textW = SeqTextWidth(font, fontSize, label);
        const float textH = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, label).y;
        draw->AddText(font, fontSize,
            ImVec2(rect.GetCenter().x - textW * 0.5f, rect.GetCenter().y - textH * 0.5f),
            ImGui::GetColorU32(SeqTextColor(enabled ? (active ? 0.96f : 0.86f) : 0.58f)), label);
        return pressed && enabled;
    }

    void PreviewFeatureSound(int feature, bool on)
    {
        const AuroraFeatureSoundSettings settings = AuroraAudioGetFeatureSound(feature);
        if (settings.useBeep)
        {
            AuroraAudioPlayBeep(on);
            return;
        }
        const int soundCount = static_cast<int>(AuroraSoundNames().size());
        int index = settings.soundIndex;
        if (index < 0 || index >= soundCount)
            index = soundCount > 0 ? 0 : -1;
        const float semitones = settings.pitchVariation
            ? static_cast<float>(on ? settings.pitchSemitones : -settings.pitchSemitones) : 0.f;
        const float pitch = std::pow(2.f, semitones / 12.f);
        if (index >= 0)
            AuroraAudioPlayPitched(index, std::max(0.05f, aurora_sound_volume), pitch);
        else
            AuroraAudioPlayBeep(on);
    }

    struct TransitionBadgeLayout
{
    ImRect delay;
    ImRect branch;
};

// One fixed 40 px arrow column between two steps. The delay row sits above the
// arrow line and the branch row sits below it. Both rows use 12 px text so they
// stay readable, and the whole column stays inside the sequence card.
TransitionBadgeLayout LayoutTransitionBadges(const ImVec2& center, float gapWidth)
{
    const float width = std::clamp(gapWidth - 4.f, 30.f, 42.f);
    TransitionBadgeLayout layout;
    layout.delay = ImRect(ImVec2(center.x - width * 0.5f, center.y - 27.f),
        ImVec2(center.x + width * 0.5f, center.y - 12.f));
    layout.branch = ImRect(ImVec2(center.x - width * 0.5f, center.y + 12.f),
        ImVec2(center.x + width * 0.5f, center.y + 27.f));
    return layout;
}

const char* ShortConditionName(AuroraSeqCondition condition)
{
    switch (condition)
    {
    case AuroraSeqIfTriggerHeld: return "Held";
    case AuroraSeqIfTargetFound: return "Target";
    case AuroraSeqIfKeyMissing: return "No key";
    default: return "Always";
    }
}

void DrawArrowColumn(ImDrawList* draw, const ImVec2& center, const TransitionBadgeLayout& layout)
{
    // Clean 1 px line with an arrow head, centred in the column.
    const float half = layout.delay.GetWidth() * 0.5f;
    const float x0 = center.x - half + 2.f;
    const float x1 = center.x + half - 5.f;
    draw->AddLine(ImVec2(x0, center.y), ImVec2(x1, center.y), SeqTextU32(0.30f), 1.f);
    draw->AddTriangleFilled(ImVec2(x1, center.y - 3.5f), ImVec2(x1, center.y + 3.5f),
        ImVec2(center.x + half - 1.f, center.y), SeqTextU32(0.36f));
}

void DrawDelayBadge(ImDrawList* draw, int feature, int transition, const ImRect& rect, bool active)
{
    char text[24] = {};
    std::snprintf(text, sizeof(text), "%d ms", AuroraSequenceDelayMs(feature, transition));
    draw->AddRectFilled(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        SeqControlU32(active ? 0.56f : 0.34f), 5.f);
    draw->AddRect(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        active ? SeqAccentU32(0.38f) : SeqTextU32(0.10f), 5.f, 0, 1.f);
    CenterText(draw, SeqFont(small_font), 12.f, rect,
        active ? SeqTextU32(0.98f) : SeqTextU32(0.86f), text);
}

void DrawBranchBadge(ImDrawList* draw, int feature, int transition, const ImRect& rect)
{
    const AuroraSeqCondition condition = AuroraSequenceConditionAt(feature, transition);
    const bool conditional = condition != AuroraSeqAlways;
    const char* text = ShortConditionName(condition);
    draw->AddRectFilled(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        SeqControlU32(conditional ? 0.42f : 0.32f), 5.f);
    draw->AddRect(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        conditional ? SeqAccentU32(0.34f) : SeqTextU32(0.09f), 5.f, 0, 1.f);
    const std::string fitted = FitText(SeqFont(small_font), 12.f, text, rect.GetWidth() - 2.f);
    CenterText(draw, SeqFont(small_font), 12.f, rect,
        SeqTextU32(conditional ? 1.f : 0.68f), fitted.c_str());
}

void DrawTransitionPopup(int feature, int transition)
    {
        if (!ImGui::BeginPopup("##seqTransition"))
            return;
        AuroraDrawPopupBackdrop();
        const int currentDelay = AuroraSequenceDelayMs(feature, transition);
        char header[64] = {};
        std::snprintf(header, sizeof(header), "Transition %d  |  %d ms", transition + 1, currentDelay);
        ImGui::TextUnformatted(header);
        ImGui::Separator();
        static const int steps[] = { -25, -10, -5, 5, 10, 25 };
        for (int step : steps)
        {
            char label[32] = {};
            std::snprintf(label, sizeof(label), "%+d ms", step);
            if (ImGui::Selectable(label))
            {
                AuroraSequenceSetDelay(feature, transition, currentDelay + step);
                AuroraRequestConfigSave();
            }
        }
        ImGui::Separator();
        for (int c = 0; c < AuroraSeqConditionCount; ++c)
        {
            const AuroraSeqCondition condition = static_cast<AuroraSeqCondition>(c);
            const bool selected = AuroraSequenceConditionAt(feature, transition) == condition;
            if (ImGui::Selectable(AuroraSequenceConditionName(condition), selected))
            {
                AuroraSequenceSetCondition(feature, transition, condition);
                AuroraRequestConfigSave();
            }
        }
        ImGui::EndPopup();
    }
}

void AuroraDrawFeatureSoundBar(ImDrawList* draw, const ImRect& rect, int feature)
{
    if (rect.GetWidth() < 220.f || rect.GetHeight() < 28.f)
        return;
    feature = std::clamp(feature, 0, static_cast<int>(AuroraSoundFeatureCount) - 1);

    draw->AddRectFilled(rect.Min, rect.Max, SeqSurfaceU32(0.80f), aurora_radius_card);
    draw->AddRect(rect.Min, rect.Max, SeqTextU32(0.08f), aurora_radius_card, 0, 1.f);

    AuroraFeatureSoundSettings settings = AuroraAudioGetFeatureSound(feature);
    const float rowCenter = rect.GetCenter().y;
    const float height = std::min(36.f, rect.GetHeight() - 8.f);
    const float top = rowCenter - height * 0.5f;
    const float inset = 16.f;

    const char* title = AuroraSequenceFeatureName(feature);
    ImFont* labelFont = SeqFont(small_font);
    const bool narrowBar = rect.GetWidth() < 700.f;
    const ImVec2 titleExtent = narrowBar ? ImVec2(0.f, 0.f)
        : labelFont->CalcTextSizeA(aurora_font_caption, FLT_MAX, 0.f, title);
    if (!narrowBar)
        draw->AddText(labelFont, aurora_font_caption,
            ImVec2(rect.Min.x + inset, rowCenter - titleExtent.y * 0.5f), SeqTextU32(0.88f), title);

    // Three groups: sound switches, pitch stepper, previews. Groups are
    // separated by 20 px gaps with a 1 px divider so nothing runs together.
    const float baseW[] = { 54.f, 54.f, 62.f, 30.f, 56.f, 30.f, 94.f, 94.f };
    const char* pitchLabel = "Pitch";
    const float pitchLabelW = SeqTextWidth(labelFont, aurora_font_caption, pitchLabel);
    const float innerGap = 8.f;
    const float groupGap = 20.f;
    const float dividerW = 1.f;
    const float group1 = baseW[0] + baseW[1] + baseW[2] + innerGap * 2.f;
    const float group2 = pitchLabelW + innerGap + baseW[3] + baseW[4] + baseW[5] + innerGap * 3.f;
    const float group3 = baseW[6] + baseW[7] + innerGap;
    const float baseTotal = group1 + group2 + group3 + (groupGap * 2.f + dividerW) * 2.f;
    const float available = rect.GetWidth() - inset * 2.f - titleExtent.x - 16.f;
    const float compact = std::min(1.f, std::max(0.55f, available / baseTotal));
    const float total = baseTotal * compact;
    float x = rect.GetCenter().x - total * 0.5f;
    x = std::max(x, rect.Min.x + inset + titleExtent.x + 16.f);
    x = std::min(x, rect.Max.x - inset - total);

    const float gap = innerGap * compact;
    const float gGap = groupGap * compact;
    const float divW = std::max(1.f, dividerW * compact);
    auto divider = [&]()
    {
        x += gGap;
        draw->AddRectFilled(ImVec2(x, rowCenter - 11.f), ImVec2(x + divW, rowCenter + 11.f), SeqTextU32(0.14f));
        x += divW + gGap;
    };
    auto button = [&](const char* label, float baseWidth, bool active) -> bool
    {
        const ImRect box(ImVec2(x, top), ImVec2(x + baseWidth * compact, top + height));
        const bool clicked = DrawPillButton(draw, label, box, label, active);
        x = box.Max.x + gap;
        return clicked;
    };

    if (button("On", baseW[0], settings.onEnabled))
    {
        settings.onEnabled = !settings.onEnabled;
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    if (button("Off", baseW[1], settings.offEnabled))
    {
        settings.offEnabled = !settings.offEnabled;
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    if (button("Beep", baseW[2], settings.useBeep))
    {
        settings.useBeep = !settings.useBeep;
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    x -= gap;

    divider();

    draw->AddText(labelFont, aurora_font_caption,
        ImVec2(x, rowCenter - titleExtent.y * 0.5f), SeqTextU32(0.86f), pitchLabel);
    x += pitchLabelW + gap;
    const ImRect minusBox(ImVec2(x, top), ImVec2(x + baseW[3] * compact, top + height));
    if (DrawPillButton(draw, "##pitchDown", minusBox, "-", false))
    {
        settings.pitchSemitones = std::max(1, settings.pitchSemitones - 1);
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    x = minusBox.Max.x + gap;
    char pitchText[24] = {};
    std::snprintf(pitchText, sizeof(pitchText), "%d st", settings.pitchSemitones);
    const ImRect pitchBox(ImVec2(x, top), ImVec2(x + baseW[4] * compact, top + height));
    draw->AddRectFilled(pitchBox.Min, pitchBox.Max, SeqControlU32(0.34f), aurora_radius_control);
    draw->AddRect(pitchBox.Min, pitchBox.Max, SeqTextU32(0.10f), aurora_radius_control, 0, 1.f);
    CenterText(draw, SeqFont(small_font), 14.f, pitchBox, SeqTextU32(0.90f), pitchText);
    x = pitchBox.Max.x + gap;
    const ImRect plusBox(ImVec2(x, top), ImVec2(x + baseW[5] * compact, top + height));
    if (DrawPillButton(draw, "##pitchUp", plusBox, "+", false))
    {
        settings.pitchSemitones = std::min(12, settings.pitchSemitones + 1);
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    x = plusBox.Max.x;

    divider();

    // A short "Playing" state shows while a preview cue is audible.
    static double g_previewUntil[32] = {};
    static int g_previewWhich[32] = {};
    const double now = ImGui::GetTime();
    const bool playing = now < g_previewUntil[feature];
    const int playingWhich = playing ? g_previewWhich[feature] : 0;
    const ImRect previewOn(ImVec2(x, top), ImVec2(x + baseW[6] * compact, top + height));
    if (DrawPillButton(draw, "##previewOn", previewOn, playingWhich == 1 ? "Playing" : "Preview On", playingWhich == 1))
    {
        PreviewFeatureSound(feature, true);
        g_previewUntil[feature] = now + 0.85;
        g_previewWhich[feature] = 1;
    }
    x = previewOn.Max.x + gap;
    const ImRect previewOff(ImVec2(x, top), ImVec2(x + baseW[7] * compact, top + height));
    if (DrawPillButton(draw, "##previewOff", previewOff, playingWhich == 2 ? "Playing" : "Preview Off", playingWhich == 2))
    {
        PreviewFeatureSound(feature, false);
        g_previewUntil[feature] = now + 0.85;
        g_previewWhich[feature] = 2;
    }
}

void AuroraDrawSequenceTransition(ImDrawList* draw, int feature, int transition,
    const ImVec2& arrowCenter, float gapWidth)
{
    if (transition < 0 || transition >= AuroraSequenceStepCount(feature) - 1)
        return;
    const TransitionBadgeLayout layout = LayoutTransitionBadges(arrowCenter, gapWidth);
    static int activeTransition[AuroraSeqCount] = {};
    const bool active = activeTransition[feature] == transition;
    DrawArrowColumn(draw, arrowCenter, layout);
    DrawDelayBadge(draw, feature, transition, layout.delay, active);
    DrawBranchBadge(draw, feature, transition, layout.branch);

    const ImVec2 savedCursor = ImGui::GetCursorScreenPos();
    ImGui::PushID(feature * 100 + transition);
    ImGui::SetCursorScreenPos(layout.delay.Min);
    ImGui::InvisibleButton("##seqDelay", layout.delay.GetSize());
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked())
    {
        activeTransition[feature] = transition;
        ImGui::OpenPopup("##seqTransition");
    }
    // Keep the popup anchored to the badge that opened it.
    ImGui::SetNextWindowPos(ImVec2(layout.delay.Min.x, layout.delay.Max.y + 4.f), ImGuiCond_Appearing);
    DrawTransitionPopup(feature, transition);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(savedCursor);
}

void AuroraDrawSequenceEditorCard(ImDrawList* draw, const ImRect& rect, int feature,
    const std::string* stepLabels, int stepCount, const bool* missing, int* clickedStep)
{
    if (clickedStep)
        *clickedStep = -1;
    if (rect.GetHeight() < 84.f || rect.GetWidth() < 180.f)
        return;
    stepCount = std::clamp(stepCount, 1, kAuroraSequenceMaxSteps);
    const int transitions = stepCount - 1;
    static int selectedTransition[AuroraSeqCount] = {};
    static int activeFocus[AuroraSeqCount] = {};

    draw->AddRectFilled(rect.Min, rect.Max, SeqSurfaceU32(0.80f), aurora_radius_card);
    draw->AddRect(rect.Min, rect.Max, SeqTextU32(0.08f), aurora_radius_card, 0, 1.f);

    const float pad = 20.f;
    const float innerX = rect.Min.x + pad;
    const float innerW = rect.GetWidth() - pad * 2.f;
    draw->AddText(SeqFont(small_font), aurora_font_caption,
        ImVec2(innerX, rect.Min.y + 17.f), SeqTextU32(0.90f), "Sequence");

    const float chipH = 36.f;
    const float headerBottom = rect.Min.y + 42.f;
    const float footerReserve = transitions > 0 ? (24.f + 16.f + pad) : pad;
    const float areaBottom = rect.Max.y - footerReserve;
    const float chipTop = headerBottom + ImMax(0.f, (areaBottom - headerBottom - chipH) * 0.5f);
    const float rowCenterY = chipTop + chipH * 0.5f;
    const float arrowGap = transitions > 0 ? 44.f : 0.f;
    const float chipW = std::max(36.f, (innerW - arrowGap * transitions) / stepCount);
    float cursorX = innerX;

    for (int step = 0; step < stepCount; ++step)
    {
        const ImRect chip(ImVec2(cursorX, chipTop), ImVec2(cursorX + chipW, chipTop + chipH));
        const bool isMissing = missing && missing[step];
        std::string source = stepLabels && !stepLabels[step].empty()
            ? stepLabels[step] : std::string(AuroraSequenceStepLabel(feature, step));
        const bool clickToSet = source.empty() || source == "Click to set key";
        if (clickToSet)
            source = "Click to set key";
        const std::string label = FitText(SeqFont(small_font), 13.f, source, chip.GetWidth() - 12.f);

        ImGui::PushID(feature * 50 + step);
        ImGui::SetCursorScreenPos(chip.Min);
        const bool clicked = ImGui::InvisibleButton("##seqStep", chip.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
        draw->AddRectFilled(chip.Min, chip.Max,
            SeqControlU32(activeFocus[feature] == step ? 0.50f : hovered ? 0.44f : 0.38f), aurora_radius_control);
        draw->AddRect(chip.Min, chip.Max,
            isMissing ? ImGui::GetColorU32(ImVec4(0.95f, 0.58f, 0.44f, 0.55f))
                : activeFocus[feature] == step ? SeqAccentU32(0.48f) : SeqTextU32(hovered ? 0.16f : 0.09f),
            8.f, 0, 1.f);
        CenterText(draw, SeqFont(small_font), 13.f, chip,
            isMissing ? ImGui::GetColorU32(ImVec4(0.95f, 0.70f, 0.58f, 0.94f))
                : clickToSet ? SeqTextU32(0.62f) : SeqTextU32(0.90f),
            label.c_str());
        if (clicked)
        {
            activeFocus[feature] = step;
            if (clickedStep)
                *clickedStep = step;
        }

        if (step + 1 < stepCount)
        {
            const float midX = chip.Max.x + arrowGap * 0.5f;
            const TransitionBadgeLayout layout = LayoutTransitionBadges(ImVec2(midX, rowCenterY), arrowGap);
            const bool selected = selectedTransition[feature] == step;
            DrawArrowColumn(draw, ImVec2(midX, rowCenterY), layout);
            DrawDelayBadge(draw, feature, step, layout.delay, selected);
            DrawBranchBadge(draw, feature, step, layout.branch);

            ImGui::PushID(feature * 70 + step);
            ImGui::SetCursorScreenPos(layout.delay.Min);
            ImGui::InvisibleButton("##editorDelay", layout.delay.GetSize());
            const bool delayHovered = ImGui::IsItemHovered();
            if (delayHovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
            {
                selectedTransition[feature] = step;
                activeFocus[feature] = -1;
                ImGui::OpenPopup("##seqTransition");
            }
            ImGui::SetNextWindowPos(ImVec2(layout.delay.Min.x, layout.delay.Max.y + 4.f), ImGuiCond_Appearing);
            DrawTransitionPopup(feature, step);
            ImGui::PopID();
        }
        cursorX = chip.Max.x + arrowGap;
    }

    if (transitions <= 0)
        return;
    const int transition = std::clamp(selectedTransition[feature], 0, transitions - 1);
    const float footerH = 24.f;
    const float footerY = rect.Max.y - pad - footerH;
    if (footerY < chipTop + chipH + 8.f)
        return;

    char label[48] = {};
    std::snprintf(label, sizeof(label), "Transition %d", transition + 1);
    draw->AddText(SeqFont(aurora_tiny_font), aurora_font_caption,
        ImVec2(innerX, footerY + 5.f), SeqTextU32(0.56f), label);

    float bx = innerX + 94.f;
    const ImRect minusRect(ImVec2(bx, footerY), ImVec2(bx + 24.f, footerY + footerH));
    if (DrawPillButton(draw, "##footerMinus", minusRect, "-", false))
    {
        AuroraSequenceSetDelay(feature, transition, AuroraSequenceDelayMs(feature, transition) - 5);
        AuroraRequestConfigSave();
    }
    bx = minusRect.Max.x + 4.f;
    char valueText[24] = {};
    std::snprintf(valueText, sizeof(valueText), "%d ms", AuroraSequenceDelayMs(feature, transition));
    const ImRect valueRect(ImVec2(bx, footerY), ImVec2(bx + 64.f, footerY + footerH));
    draw->AddRectFilled(valueRect.Min, valueRect.Max, SeqControlU32(0.40f), aurora_radius_control);
    draw->AddRect(valueRect.Min, valueRect.Max, SeqAccentU32(0.24f), aurora_radius_control, 0, 1.f);
    CenterText(draw, SeqFont(aurora_tiny_font), 11.f, valueRect, SeqTextU32(0.92f), valueText);
    bx = valueRect.Max.x + 4.f;
    const ImRect plusRect(ImVec2(bx, footerY), ImVec2(bx + 24.f, footerY + footerH));
    if (DrawPillButton(draw, "##footerPlus", plusRect, "+", false))
    {
        AuroraSequenceSetDelay(feature, transition, AuroraSequenceDelayMs(feature, transition) + 5);
        AuroraRequestConfigSave();
    }
    bx = plusRect.Max.x + 10.f;

    const float branchW = std::max(70.f, rect.Max.x - pad - bx);
    const ImRect branchRect(ImVec2(bx, footerY), ImVec2(bx + branchW, footerY + footerH));
    const AuroraSeqCondition condition = AuroraSequenceConditionAt(feature, transition);
    const std::string branchLabel = FitText(SeqFont(aurora_tiny_font), 11.f,
        std::string("Branch: ") + AuroraSequenceConditionName(condition), branchRect.GetWidth() - 12.f);
    ImGui::PushID(feature * 90 + transition);
    ImGui::SetCursorScreenPos(branchRect.Min);
    const bool branchClicked = ImGui::InvisibleButton("##footerBranch", branchRect.GetSize());
    const bool branchHovered = ImGui::IsItemHovered();
    if (branchHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopID();
    draw->AddRectFilled(branchRect.Min, branchRect.Max,
        SeqControlU32(branchHovered ? 0.48f : 0.36f), aurora_radius_control);
    draw->AddRect(branchRect.Min, branchRect.Max,
        condition != AuroraSeqAlways ? SeqAccentU32(0.40f) : SeqTextU32(0.10f), aurora_radius_control, 0, 1.f);
    CenterText(draw, SeqFont(aurora_tiny_font), 11.f, branchRect,
        SeqTextU32(condition != AuroraSeqAlways ? 0.94f : 0.86f), branchLabel.c_str());
    if (branchClicked)
    {
        AuroraSequenceNextCondition(feature, transition);
        AuroraRequestConfigSave();
    }
}

bool AuroraDrawBindSlotSelector(const char* popupId, const std::vector<std::string>& slotLabels,
    const std::vector<bool>& conflicts, int currentSlot, int* chosen)
{
    bool picked = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.f, 4.f));
    if (ImGui::BeginPopup(popupId))
    {
        AuroraDrawPopupBackdrop();
        const int count = static_cast<int>(slotLabels.size());
        for (int slot = 0; slot < count; ++slot)
        {
            const bool conflict = slot < static_cast<int>(conflicts.size()) && conflicts[slot];
            const bool selected = slot == currentSlot;
            const std::string label = slotLabels[slot] + (conflict ? "  (! conflict)" : "");
            if (ImGui::Selectable(label.c_str(), selected))
            {
                if (chosen)
                    *chosen = slot;
                picked = true;
            }
            if (conflict && ImGui::IsItemHovered())
                ImGui::SetTooltip("This key is already used by another macro trigger.");
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    return picked;
}
