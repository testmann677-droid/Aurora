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
    const std::vector<std::string>& names = AuroraSoundNames();
    int index = on ? settings.onSoundIndex : settings.offSoundIndex;
    if (index < 0 && settings.onSoundIndex < 0 && settings.offSoundIndex < 0)
        index = settings.soundIndex; // old configs kept one shared cue
    if (index < 0 || index >= static_cast<int>(names.size()))
    {
        index = AuroraAudioSoundIndex("Select 1");
        if (index < 0 && !names.empty())
            index = 0;
    }
    const float semitones = static_cast<float>(on ? kAuroraOnSemitones : kAuroraOffSemitones);
    const float pitch = std::pow(2.f, semitones / 12.f);
    if (index >= 0)
        AuroraAudioPlayPitched(index, std::max(0.05f, aurora_sound_volume), pitch);
    else
        AuroraAudioPlayBeep(on);
}

int g_featureSoundChooserFeature = -1;
int g_featureSoundChooserSlot = 0;

std::string FeatureSoundName(int index)
{
    const std::vector<std::string>& names = AuroraSoundNames();
    if (index >= 0 && index < static_cast<int>(names.size()))
        return names[static_cast<size_t>(index)];
    const int fallback = AuroraAudioSoundIndex("Select 1");
    if (fallback >= 0 && fallback < static_cast<int>(names.size()))
        return names[static_cast<size_t>(fallback)];
    return names.empty() ? std::string("Select 1") : names[0];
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
    // Round 30: a little wider and taller so "Always" is not cramped.
    const float width = std::clamp(gapWidth - 12.f, 34.f, 52.f);
    TransitionBadgeLayout layout;
    layout.delay = ImRect(ImVec2(center.x - width * 0.5f, center.y - 28.f),
        ImVec2(center.x + width * 0.5f, center.y - 11.f));
    layout.branch = ImRect(ImVec2(center.x - width * 0.5f, center.y + 11.f),
        ImVec2(center.x + width * 0.5f, center.y + 28.f));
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
    draw->AddLine(ImVec2(x0, center.y), ImVec2(x1, center.y), SeqTextU32(0.52f), 1.f);
    draw->AddTriangleFilled(ImVec2(x1, center.y - 3.5f), ImVec2(x1, center.y + 3.5f),
        ImVec2(center.x + half - 1.f, center.y), SeqTextU32(0.62f));
}

void DrawDelayBadge(ImDrawList* draw, int feature, int transition, const ImRect& rect, bool active)
{
    char text[24] = {};
    std::snprintf(text, sizeof(text), "%d ms", AuroraSequenceDelayMs(feature, transition));
    draw->AddRectFilled(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        SeqControlU32(active ? 0.56f : 0.34f), 5.f);
    draw->AddRect(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        active ? SeqAccentU32(0.38f) : SeqTextU32(0.10f), 5.f, 0, 1.f);
    CenterText(draw, SeqFont(small_font), 13.f, rect,
        active ? SeqTextU32(1.f) : SeqTextU32(0.96f), text);
}

void DrawBranchBadge(ImDrawList* draw, int feature, int transition, const ImRect& rect)
{
    const AuroraSeqCondition condition = AuroraSequenceConditionAt(feature, transition);
    const bool conditional = condition != AuroraSeqAlways;
    const char* text = ShortConditionName(condition);
    draw->AddRectFilled(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        SeqControlU32(conditional ? 0.44f : 0.38f), 5.f);
    draw->AddRect(ImVec2(rect.Min.x, rect.Min.y + 1.f), ImVec2(rect.Max.x, rect.Max.y - 1.f),
        conditional ? SeqAccentU32(0.36f) : SeqTextU32(0.14f), 5.f, 0, 1.f);
    const std::string fitted = FitText(SeqFont(small_font), 13.f, text, rect.GetWidth() - 4.f);
    CenterText(draw, SeqFont(small_font), 13.f, rect,
        SeqTextU32(conditional ? 1.f : 0.94f), fitted.c_str());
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

void AuroraOpenFeatureSoundChooser(int feature, int slot)
{
    g_featureSoundChooserFeature = std::clamp(feature, 0, static_cast<int>(AuroraSoundFeatureCount) - 1);
    g_featureSoundChooserSlot = slot == 1 ? 1 : 0;
}

void AuroraCloseFeatureSoundChooser()
{
    g_featureSoundChooserFeature = -1;
}

bool AuroraFeatureSoundChooserIsOpen()
{
    return g_featureSoundChooserFeature >= 0;
}

void AuroraDrawFeatureSoundBar(ImDrawList* draw, const ImRect& rect, int feature)
{
    if (rect.GetWidth() < 220.f || rect.GetHeight() < 28.f)
        return;
    feature = std::clamp(feature, 0, static_cast<int>(AuroraSoundFeatureCount) - 1);

    draw->AddRectFilled(rect.Min, rect.Max, SeqSurfaceU32(0.80f), aurora_radius_card);
    draw->AddRect(rect.Min, rect.Max, SeqTextU32(0.08f), aurora_radius_card, 0, 1.f);

    AuroraFeatureSoundSettings settings = AuroraAudioGetFeatureSound(feature);
    const bool isPrefire = feature == AuroraSoundFeaturePrefire;
    const float rowCenter = rect.GetCenter().y;
    const float height = std::min(36.f, rect.GetHeight() - 8.f);
    const float top = rowCenter - height * 0.5f;
    const float inset = 14.f;

    // Round 21: the tab name stays as a prefix label on every size.
    const char* title = AuroraSequenceFeatureName(feature);
    ImFont* labelFont = SeqFont(small_font);
    const ImVec2 titleExtent = labelFont->CalcTextSizeA(aurora_font_caption, FLT_MAX, 0.f, title);

    // Groups: [On Off Beep] | [On sound picker, Off sound picker] | [Preview On, Preview Off].
    // Pitch is fixed per action now, so there is no pitch control.
    const float onW = 46.f, offW = 46.f, beepW = 56.f;
    const float pickerW = 128.f, previewW = 90.f;
    const float innerGap = 8.f;
    const float groupGap = 14.f;
    const float dividerW = 1.f;
    const float titledW = titleExtent.x + 10.f;
    const float group1 = onW + offW + beepW + innerGap * 2.f;
    const float groupPickers = pickerW + pickerW + innerGap;
    const float groupPreviews = previewW + previewW + innerGap;
    const float sep = groupGap * 2.f + dividerW;
    const float baseTotal = isPrefire
        ? titledW + group1 + sep + groupPickers + sep + groupPreviews
        : titledW + group1 + sep + groupPreviews;
    const float compact = std::min(1.f, std::max(0.62f, (rect.GetWidth() - inset * 2.f) / baseTotal));
    const float total = baseTotal * compact;
    float x = rect.Min.x + ImMax(inset, (rect.GetWidth() - total) * 0.5f);

    draw->AddText(labelFont, aurora_font_caption,
        ImVec2(x, rowCenter - titleExtent.y * 0.5f), SeqTextU32(0.88f), title);
    x += titledW * compact;

    const float gap = innerGap * compact;
    const float gGap = groupGap * compact;
    const float divW = std::max(1.f, dividerW * compact);
    auto divider = [&]()
    {
        x += gGap;
        draw->AddRectFilled(ImVec2(x, rowCenter - 11.f), ImVec2(x + divW, rowCenter + 11.f), SeqTextU32(0.14f));
        x += divW + gGap;
    };
    auto pill = [&](const char* label, float baseWidth, bool active) -> bool
    {
        const ImRect box(ImVec2(x, top), ImVec2(x + baseWidth * compact, top + height));
        const bool clicked = DrawPillButton(draw, label, box, label, active);
        x = box.Max.x + gap;
        return clicked;
    };
    auto chooserButton = [&](const char* id, const char* prefix, const std::string& soundName, bool active, int slot) -> bool
    {
        const float w = pickerW * compact;
        const ImRect box(ImVec2(x, top), ImVec2(x + w, top + height));
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos(box.Min);
        const bool clicked = ImGui::InvisibleButton("##chooser", box.GetSize());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
        ImVec4 fill = AuroraControlTone(active ? 0.54f : 0.40f).Value;
        if (hovered)
            fill = ImLerp(fill, ImVec4(1.f, 1.f, 1.f, fill.w), 0.06f);
        if (active)
            fill = ImLerp(fill, AuroraAccentTone(), 0.16f);
        draw->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(fill), aurora_radius_control);
        draw->AddRect(box.Min, box.Max,
            active ? SeqAccentU32(0.46f) : ImGui::GetColorU32(SeqTextColor(hovered ? 0.18f : 0.10f)),
            aurora_radius_control, 0, 1.f);
        const std::string text = std::string(prefix) + soundName;
        const float caretW = 10.f;
        const std::string fitted = FitText(labelFont, 14.f, text, w - caretW - 18.f);
        const float fontSize = 14.f;
        const float textW = SeqTextWidth(labelFont, fontSize, fitted.c_str());
        const float textH = labelFont->CalcTextSizeA(fontSize, FLT_MAX, 0.f, fitted.c_str()).y;
        const float textX = box.GetCenter().x - (textW + caretW) * 0.5f;
        draw->AddText(labelFont, fontSize,
            ImVec2(textX, box.GetCenter().y - textH * 0.5f),
            ImGui::GetColorU32(SeqTextColor(active ? 0.96f : 0.86f)), fitted.c_str());
        const float caretX = textX + textW + 5.f;
        const float caretY = box.GetCenter().y - 1.5f;
        const ImU32 caretTone = SeqTextU32(active ? 0.90f : 0.72f);
        draw->AddLine(ImVec2(caretX, caretY), ImVec2(caretX + 4.f, caretY + 4.f), caretTone, 1.4f);
        draw->AddLine(ImVec2(caretX + 4.f, caretY + 4.f), ImVec2(caretX + 8.f, caretY), caretTone, 1.4f);
        x = box.Max.x + gap;
        return clicked;
    };

    if (pill("On", onW, settings.onEnabled))
    {
        settings.onEnabled = !settings.onEnabled;
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    if (pill("Off", offW, settings.offEnabled))
    {
        settings.offEnabled = !settings.offEnabled;
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    if (pill("Beep", beepW, settings.useBeep))
    {
        settings.useBeep = !settings.useBeep;
        AuroraAudioSetFeatureSound(feature, settings);
        AuroraRequestConfigSave();
    }
    x -= gap;

    if (isPrefire)
    {
        divider();
        const std::string onName = FeatureSoundName(settings.onSoundIndex);
        const std::string offName = FeatureSoundName(settings.offSoundIndex);
        if (chooserButton("##onSoundChooser", "On: ", onName,
                g_featureSoundChooserFeature == feature && g_featureSoundChooserSlot == 0, 0))
            AuroraOpenFeatureSoundChooser(feature, 0);
        if (chooserButton("##offSoundChooser", "Off: ", offName,
                g_featureSoundChooserFeature == feature && g_featureSoundChooserSlot == 1, 1))
            AuroraOpenFeatureSoundChooser(feature, 1);
        x -= gap;
    }

    divider();

    // A short "Playing" state shows while a preview cue is audible.
    static double g_previewUntil[32] = {};
    static int g_previewWhich[32] = {};
    const double now = ImGui::GetTime();
    const bool playing = now < g_previewUntil[feature];
    const int playingWhich = playing ? g_previewWhich[feature] : 0;
    const ImRect previewOn(ImVec2(x, top), ImVec2(x + previewW * compact, top + height));
    if (DrawPillButton(draw, "##previewOn", previewOn, playingWhich == 1 ? "Playing" : "Preview On", playingWhich == 1))
    {
        PreviewFeatureSound(feature, true);
        g_previewUntil[feature] = now + 0.85;
        g_previewWhich[feature] = 1;
    }
    x = previewOn.Max.x + gap;
    const ImRect previewOff(ImVec2(x, top), ImVec2(x + previewW * compact, top + height));
    if (DrawPillButton(draw, "##previewOff", previewOff, playingWhich == 2 ? "Playing" : "Preview Off", playingWhich == 2))
    {
        PreviewFeatureSound(feature, false);
        g_previewUntil[feature] = now + 0.85;
        g_previewWhich[feature] = 2;
    }

    // Round 21: sound chooser dialog for the Prefire On / Off cues.
    if (g_featureSoundChooserFeature != feature)
        return;
    const std::vector<std::string>& names = AuroraSoundNames();
    if (names.empty())
        return;
    AuroraDrawPopupBackdrop();
    const int slot = g_featureSoundChooserSlot;
    const float dlgW = 468.f;
    const int rows = (static_cast<int>(names.size()) + 1) / 2;
    const float rowH = 34.f;
    const float rowStep = 40.f;
    const float dlgH = 62.f + rows * rowStep + 12.f;
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 dpos(viewport->Pos.x + (viewport->Size.x - dlgW) * 0.5f,
        viewport->Pos.y + (viewport->Size.y - dlgH) * 0.5f - 18.f);
    ImGui::SetNextWindowPos(dpos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(dlgW, dlgH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, aurora_radius_card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
    bool closedByEsc = false;
    ImGui::PushID("##AuroraFeatureSoundChooser");
    if (ImGui::Begin("AuroraFeatureSoundChooser", nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        dl->AddRectFilled(wp, wp + ws, ImGui::GetColorU32(AuroraSurfaceTone(1.f).Value), 16.f);
        dl->AddRect(wp + ImVec2(0.5f, 0.5f), wp + ws - ImVec2(0.5f, 0.5f), AuroraAccentColorU32(0.26f), 16.f, 0, 1.f);
        dl->AddRectFilled(wp + ImVec2(20.f, 22.f), wp + ImVec2(24.f, 42.f), AuroraAccentColorU32(0.84f), 2.f);
        dl->AddText(SeqFont(aurora_semibold_font), 20.f, wp + ImVec2(34.f, 21.f),
            SeqTextU32(0.97f), slot == 0 ? "On sound" : "Off sound");
        // Close button (X) in the title row.
        const ImRect closeRect(ImVec2(wp.x + ws.x - 46.f, wp.y + 14.f), ImVec2(wp.x + ws.x - 14.f, wp.y + 46.f));
        ImGui::SetCursorScreenPos(closeRect.Min);
        ImGui::InvisibleButton("##closeChooser", closeRect.GetSize());
        const bool closeHovered = ImGui::IsItemHovered();
        if (closeHovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            closedByEsc = true;
        dl->AddRectFilled(closeRect.Min, closeRect.Max,
            ImGui::GetColorU32(AuroraControlTone(closeHovered ? 0.46f : 0.26f).Value), 8.f);
        const ImVec2 cc = closeRect.GetCenter();
        dl->AddLine(cc - ImVec2(4.f, 4.f), cc + ImVec2(4.f, 4.f), SeqTextU32(closeHovered ? 0.94f : 0.74f), 1.4f);
        dl->AddLine(cc + ImVec2(-4.f, 4.f), cc + ImVec2(4.f, -4.f), SeqTextU32(closeHovered ? 0.94f : 0.74f), 1.4f);

        const int current = slot == 0 ? settings.onSoundIndex : settings.offSoundIndex;
        int selected = current;
        if (selected < 0 || selected >= static_cast<int>(names.size()))
            selected = AuroraAudioSoundIndex("Select 1");
        const float colW = 204.f;
        const float colGap = 12.f;
        const float startX = wp.x + (ws.x - (colW * 2.f + colGap)) * 0.5f;
        const float startY = wp.y + 62.f;
        for (int i = 0; i < static_cast<int>(names.size()); ++i)
        {
            const int col = i % 2;
            const int row = i / 2;
            const ImRect box(ImVec2(startX + col * (colW + colGap), startY + row * rowStep),
                ImVec2(startX + col * (colW + colGap) + colW, startY + row * rowStep + rowH));
            ImGui::PushID(i);
            ImGui::SetCursorScreenPos(box.Min);
            ImGui::InvisibleButton("##sound", box.GetSize());
            const bool hovered = ImGui::IsItemHovered();
            const bool isSelected = i == selected;
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImVec4 fill = AuroraControlTone(isSelected ? 0.54f : 0.30f + (hovered ? 0.12f : 0.f)).Value;
            if (isSelected)
                fill = ImLerp(fill, AuroraAccentTone(), 0.14f);
            dl->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(fill), 8.f);
            dl->AddRect(box.Min, box.Max,
                isSelected ? AuroraAccentColorU32(0.42f) : AuroraToneU32(0.09f + (hovered ? 0.08f : 0.f)), 8.f, 0, 1.f);
            const std::string label = FitText(SeqFont(small_font), 14.f, names[static_cast<size_t>(i)], colW - 22.f);
            const float lw = SeqTextWidth(SeqFont(small_font), 14.f, label.c_str());
            dl->AddText(SeqFont(small_font), 14.f,
                ImVec2(box.GetCenter().x - lw * 0.5f, box.GetCenter().y - 8.f),
                SeqTextU32(isSelected ? 0.98f : 0.88f), label.c_str());
            if (isSelected)
            {
                const ImVec2 dot(box.Max.x - 14.f, box.GetCenter().y);
                dl->AddCircleFilled(dot, 3.2f, AuroraAccentColorU32(0.90f), 12);
            }
            if (ImGui::IsItemClicked())
            {
                if (slot == 0)
                    settings.onSoundIndex = i;
                else
                    settings.offSoundIndex = i;
                settings.soundIndex = settings.onSoundIndex;
                AuroraAudioSetFeatureSound(feature, settings);
                AuroraRequestConfigSave();
                const float semitones = static_cast<float>(slot == 0 ? kAuroraOnSemitones : kAuroraOffSemitones);
                AuroraAudioPlayPitched(i, std::max(0.05f, aurora_sound_volume), std::pow(2.f, semitones / 12.f));
                closedByEsc = true;
            }
            ImGui::PopID();
        }
    }
    ImGui::End();
    ImGui::PopID();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        closedByEsc = true;
    if (closedByEsc)
        AuroraCloseFeatureSoundChooser();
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
    if (feature == AuroraSeqPickup || feature == AuroraSeqWallRetake)
        return;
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
    const bool readOnly = feature == AuroraSeqAutoBuild;
    static int selectedTransition[AuroraSeqCount] = {};
    static int activeFocus[AuroraSeqCount] = {};

    draw->AddRectFilled(rect.Min, rect.Max, SeqSurfaceU32(0.80f), aurora_radius_card);
    draw->AddRect(rect.Min, rect.Max, SeqTextU32(0.08f), aurora_radius_card, 0, 1.f);

    const float pad = 20.f;
    const float innerX = rect.Min.x + pad;
    const float innerW = rect.GetWidth() - pad * 2.f;
    draw->AddText(SeqFont(small_font), aurora_font_caption,
        ImVec2(innerX, rect.Min.y + 17.f), SeqTextU32(0.97f), "Sequence");

    const float headerBottom = rect.Min.y + 42.f;
    const float footerReserve = (transitions > 0 && feature != AuroraSeqAutoBuild) ? (24.f + 16.f + pad) : pad;
    const float areaBottom = rect.Max.y - footerReserve;
    const float areaH = ImMax(36.f, areaBottom - headerBottom);
    const float chipH = ImClamp(areaH - 72.f, 36.f, feature == AuroraSeqAutoBuild ? 132.f : 220.f);
    const float chipTop = headerBottom + ImMax(0.f, (areaH - chipH) * 0.5f);
    const float rowCenterY = chipTop + chipH * 0.5f;
    const float arrowGap = transitions > 0 ? 62.f : 0.f;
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
        bool clicked = false;
        bool hovered = false;
        if (!readOnly)
        {
            ImGui::SetCursorScreenPos(chip.Min);
            clicked = ImGui::InvisibleButton("##seqStep", chip.GetSize());
            hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        ImGui::PopID();
        draw->AddRectFilled(chip.Min, chip.Max,
            SeqControlU32(activeFocus[feature] == step ? 0.50f : hovered ? 0.44f : 0.38f), aurora_radius_control);
        draw->AddRect(chip.Min, chip.Max,
            isMissing ? ImGui::GetColorU32(ImVec4(0.66f, 0.66f, 0.66f, 0.55f))
                : activeFocus[feature] == step ? SeqAccentU32(0.48f) : SeqTextU32(hovered ? 0.16f : 0.09f),
            8.f, 0, 1.f);
        CenterText(draw, SeqFont(small_font), 13.f, chip,
            isMissing ? ImGui::GetColorU32(ImVec4(0.92f, 0.92f, 0.94f, 1.f))
                : clickToSet ? SeqTextU32(0.86f) : SeqTextU32(0.94f),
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
            if (readOnly)
            {
                cursorX = chip.Max.x + arrowGap;
                continue;
            }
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

    if (transitions <= 0 || readOnly)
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
