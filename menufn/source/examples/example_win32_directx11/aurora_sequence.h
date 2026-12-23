#pragma once

#include <string>

// Shared typed sequence model used by every Aurora macro page and engine.
// Each macro is a short typed sequence of steps joined by transitions. Every
// transition carries its own editable delay and an optional branch condition.
enum AuroraSeqFeature : int
{
    AuroraSeqDragEdit = 0,
    AuroraSeqEditStyle,
    AuroraSeqRapidEdit,
    AuroraSeqPickup,
    AuroraSeqAutoBuild,
    AuroraSeqWallRetake,
    AuroraSeqPrefire,
    AuroraSeqCount
};

enum AuroraSeqStepKind : int
{
    AuroraSeqStepTrigger = 0,
    AuroraSeqStepAction,
    AuroraSeqStepWait
};

enum AuroraSeqCondition : int
{
    AuroraSeqAlways = 0,
    AuroraSeqIfTriggerHeld,
    AuroraSeqIfTargetFound,
    AuroraSeqIfKeyMissing,
    AuroraSeqConditionCount
};

constexpr int kAuroraSequenceMaxSteps = 8;
constexpr int kAuroraSequenceMaxTransitions = kAuroraSequenceMaxSteps - 1;

struct AuroraSequenceTransition
{
    int delayMs = 0;
    AuroraSeqCondition condition = AuroraSeqAlways;
};

struct AuroraSequence
{
    int stepCount = 0;
    AuroraSeqStepKind kinds[kAuroraSequenceMaxSteps] = {};
    std::string labels[kAuroraSequenceMaxSteps];
    AuroraSequenceTransition transitions[kAuroraSequenceMaxTransitions];
};

// The built-in step script for one feature. Labels are also used by the shared
// editor; a page may substitute its current bind names when it draws.
const AuroraSequence& AuroraSequenceDefault(int feature);
const char* AuroraSequenceFeatureName(int feature);

// Runtime model. All lookups are clamped so a bad index is never fatal.
int AuroraSequenceStepCount(int feature);
const char* AuroraSequenceStepLabel(int feature, int step);
AuroraSeqStepKind AuroraSequenceStepKindAt(int feature, int step);
int AuroraSequenceDelayMs(int feature, int transition);
void AuroraSequenceSetDelay(int feature, int transition, int milliseconds);
AuroraSeqCondition AuroraSequenceConditionAt(int feature, int transition);
void AuroraSequenceSetCondition(int feature, int transition, AuroraSeqCondition condition);
AuroraSeqCondition AuroraSequenceNextCondition(int feature, int transition);
const char* AuroraSequenceConditionName(AuroraSeqCondition condition);

// Conditional branch evaluator shared by the engines. A transition runs only
// when its condition matches the live macro state.
bool AuroraSequenceConditionMet(int feature, int transition,
    bool triggerHeld, bool targetFound, bool keyMissing);

// Pull live engine delay settings into the model. Called after config load so
// old config files (without sequence lines) keep their exact timing.
void AuroraSequencePullFromEngines();

// Config persistence. One line per feature:
//   sequence <feature> <nTransitions> <delay> <condition> ...
std::string AuroraSequenceConfigText();
bool AuroraSequenceApplyLine(int feature, const int* values, int valueCount);

// Self-test helper: restore every feature to its built-in defaults.
void AuroraSequenceResetDefaults();
