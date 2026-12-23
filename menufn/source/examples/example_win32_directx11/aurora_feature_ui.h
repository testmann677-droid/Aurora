#define IMGUI_DEFINE_MATH_OPERATORS
#pragma once

#include "imgui.h"
#include "imgui_internal.h"
#include "aurora_sequence.h"

#include <string>
#include <vector>

// Shared feature controls for Phase 2 (typed sequence editor) and Phase 10
// (per-tab cue sound controls). Drawn with the same black/grey + accent palette
// as the rest of Aurora, independent of the page implementation.

// Compact sound strip placed inside each macro tab. Shows On, Off, Beep,
// pitch step controls and Preview On / Preview Off for one feature.
void AuroraDrawFeatureSoundBar(ImDrawList* draw, const ImRect& rect, int feature);
// Round 21: picker for the On sound (slot 0) and the Off sound (slot 1).
void AuroraOpenFeatureSoundChooser(int feature, int slot);
void AuroraCloseFeatureSoundChooser();
bool AuroraFeatureSoundChooserIsOpen();

// Small editable transition badge pair drawn on an existing sequence strip:
// the delay sits above the arrow and the branch condition sits below it.
// `arrowCenter` is the middle of the arrow between two steps; `gapWidth` is
// the free space between the two step tiles.
void AuroraDrawSequenceTransition(ImDrawList* draw, int feature, int transition,
    const ImVec2& arrowCenter, float gapWidth);

// Full shared typed sequence editor card. Draws all typed steps, arrows,
// per-transition delay badges above each arrow, conditional branch badges
// below each arrow, and a footer to edit the selected transition.
// `clickedStep` returns the step index clicked this frame, or -1.
void AuroraDrawSequenceEditorCard(ImDrawList* draw, const ImRect& rect, int feature,
    const std::string* stepLabels, int stepCount, const bool* missing, int* clickedStep);

// Reusable bind-slot selector list used by every bind popup. Returns true when
// the user chose a slot; `chosen` receives the index. Slot labels show the key
// for each slot and a conflict warning when that key is already in use.
bool AuroraDrawBindSlotSelector(const char* popupId, const std::vector<std::string>& slotLabels,
    const std::vector<bool>& conflicts, int currentSlot, int* chosen);
