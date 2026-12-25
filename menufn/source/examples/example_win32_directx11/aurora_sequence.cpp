#include "aurora_sequence.h"

#include "aurora_dragmacro.h"
#include "aurora_prefire.h"
#include "aurora_utility.h"

#include <algorithm>
#include <sstream>

namespace
{
    const char* kFeatureNames[AuroraSeqCount] = {
        "Drag Edit", "Edit Style", "Rapid Edit", "Pickup", "Auto Build", "Wall Retake", "Prefire"
    };

    struct DefaultStep
    {
        AuroraSeqStepKind kind;
        const char* label;
    };

    struct DefaultSequence
    {
        int stepCount;
        DefaultStep steps[kAuroraSequenceMaxSteps];
        int delays[kAuroraSequenceMaxTransitions];
    };

    // Built-in scripts. Delays mirror the engine defaults; PullFromEngines()
    // updates transition 0 from the live config after loading.
    const DefaultSequence kDefaults[AuroraSeqCount] = {
        { 2, { { AuroraSeqStepTrigger, "Trigger" }, { AuroraSeqStepAction, "Select" } }, { 2 } },
        { 3, { { AuroraSeqStepAction, "Prefix" }, { AuroraSeqStepTrigger, "Trigger" }, { AuroraSeqStepAction, "Select" } }, { 2, 2 } },
        { 2, { { AuroraSeqStepAction, "Select" }, { AuroraSeqStepTrigger, "Edit" } }, { 5 } },
        { 4, { { AuroraSeqStepTrigger, "Trigger" }, { AuroraSeqStepAction, "Tap 1" }, { AuroraSeqStepAction, "Tap 2" }, { AuroraSeqStepAction, "Tap 3" } }, { 2, 2, 2 } },
        { 2, { { AuroraSeqStepTrigger, "Trigger" }, { AuroraSeqStepAction, "Place" } }, { 0 } },
        { 5, { { AuroraSeqStepAction, "Place" }, { AuroraSeqStepWait, "Gap" }, { AuroraSeqStepAction, "Shoot" }, { AuroraSeqStepWait, "Gap" }, { AuroraSeqStepAction, "Wall" } }, { 0, 0, 0, 0 } },
        { 4, { { AuroraSeqStepTrigger, "Trigger" }, { AuroraSeqStepWait, "Scan" }, { AuroraSeqStepAction, "Click" }, { AuroraSeqStepAction, "Pump" } }, { 0, 0, 0 } }
    };

    AuroraSequence g_sequences[AuroraSeqCount];
    bool g_initialized = false;

    // Round 31: drag, edit style, rapid and pickup engines cap delays at
    // 250 ms; the sequence editor and config use the same cap.
    int MaxDelayForFeature(int feature)
    {
        switch (feature)
        {
        case AuroraSeqDragEdit:
        case AuroraSeqEditStyle:
        case AuroraSeqRapidEdit:
        case AuroraSeqPickup:
            return 250;
        default:
            return 2000;
        }
    }

    int ClampFeature(int feature)
    {
        return std::clamp(feature, 0, static_cast<int>(AuroraSeqCount) - 1);
    }

    int ClampTransition(int feature, int transition)
    {
        const int count = std::max(0, g_sequences[ClampFeature(feature)].stepCount - 1);
        if (count <= 0)
            return -1;
        return std::clamp(transition, 0, count - 1);
    }

    void ResetOne(int feature)
    {
        AuroraSequence& sequence = g_sequences[feature];
        sequence = AuroraSequence();
        const DefaultSequence& def = kDefaults[feature];
        sequence.stepCount = std::clamp(def.stepCount, 1, static_cast<int>(kAuroraSequenceMaxSteps));
        for (int i = 0; i < sequence.stepCount; ++i)
        {
            sequence.kinds[i] = def.steps[i].kind;
            sequence.labels[i] = def.steps[i].label ? def.steps[i].label : "";
        }
        for (int i = 0; i + 1 < sequence.stepCount; ++i)
        {
            sequence.transitions[i].delayMs = std::clamp(def.delays[i], 0, 2000);
            sequence.transitions[i].condition = AuroraSeqAlways;
        }
    }

    void EnsureInit()
    {
        if (g_initialized)
            return;
        g_initialized = true;
        for (int feature = 0; feature < AuroraSeqCount; ++feature)
            ResetOne(feature);
    }

    void PushDelayToEngine(int feature, int transition, int milliseconds)
    {
        switch (feature)
        {
        case AuroraSeqDragEdit:
        case AuroraSeqEditStyle:
            AuroraDragMacroSetDelayMs(milliseconds);
            break;
        case AuroraSeqRapidEdit:
            AuroraUtilitySetRapidDelayMs(milliseconds);
            if (transition == 0)
                AuroraUtilitySetRapidResetDelayMs(milliseconds);
            break;
        case AuroraSeqPickup:
            if (transition == 0)
                AuroraUtilitySetPickupDelayMs(milliseconds);
            break;
        case AuroraSeqPrefire:
            if (transition == 0)
                AuroraPrefireSetDelayMs(milliseconds);
            else if (transition == 2)
                AuroraPrefireSetPumpDelayMs(milliseconds);
            break;
        default:
            break;
        }
    }
}

const char* AuroraSequenceFeatureName(int feature)
{
    return kFeatureNames[ClampFeature(feature)];
}

const AuroraSequence& AuroraSequenceDefault(int feature)
{
    EnsureInit();
    return g_sequences[ClampFeature(feature)];
}

int AuroraSequenceStepCount(int feature)
{
    EnsureInit();
    return g_sequences[ClampFeature(feature)].stepCount;
}

const char* AuroraSequenceStepLabel(int feature, int step)
{
    EnsureInit();
    const AuroraSequence& sequence = g_sequences[ClampFeature(feature)];
    const int index = std::clamp(step, 0, sequence.stepCount - 1);
    return sequence.labels[index].c_str();
}

AuroraSeqStepKind AuroraSequenceStepKindAt(int feature, int step)
{
    EnsureInit();
    const AuroraSequence& sequence = g_sequences[ClampFeature(feature)];
    const int index = std::clamp(step, 0, sequence.stepCount - 1);
    return sequence.kinds[index];
}

int AuroraSequenceDelayMs(int feature, int transition)
{
    EnsureInit();
    feature = ClampFeature(feature);
    transition = ClampTransition(feature, transition);
    if (transition < 0)
        return 0;
    return g_sequences[feature].transitions[transition].delayMs;
}

void AuroraSequenceSetDelay(int feature, int transition, int milliseconds)
{
    EnsureInit();
    feature = ClampFeature(feature);
    transition = ClampTransition(feature, transition);
    if (transition < 0)
        return;
    milliseconds = std::clamp(milliseconds, 0, MaxDelayForFeature(feature));
    g_sequences[feature].transitions[transition].delayMs = milliseconds;
    PushDelayToEngine(feature, transition, milliseconds);
}

AuroraSeqCondition AuroraSequenceConditionAt(int feature, int transition)
{
    EnsureInit();
    feature = ClampFeature(feature);
    transition = ClampTransition(feature, transition);
    if (transition < 0)
        return AuroraSeqAlways;
    return g_sequences[feature].transitions[transition].condition;
}

void AuroraSequenceSetCondition(int feature, int transition, AuroraSeqCondition condition)
{
    EnsureInit();
    feature = ClampFeature(feature);
    transition = ClampTransition(feature, transition);
    if (transition < 0)
        return;
    if (condition < AuroraSeqAlways || condition >= AuroraSeqConditionCount)
        condition = AuroraSeqAlways;
    g_sequences[feature].transitions[transition].condition = condition;
}

AuroraSeqCondition AuroraSequenceNextCondition(int feature, int transition)
{
    AuroraSeqCondition next = static_cast<AuroraSeqCondition>(
        (static_cast<int>(AuroraSequenceConditionAt(feature, transition)) + 1) % AuroraSeqConditionCount);
    AuroraSequenceSetCondition(feature, transition, next);
    return next;
}

const char* AuroraSequenceConditionName(AuroraSeqCondition condition)
{
    switch (condition)
    {
    case AuroraSeqIfTriggerHeld: return "If trigger held";
    case AuroraSeqIfTargetFound: return "If target found";
    case AuroraSeqIfKeyMissing: return "If key missing";
    default: return "Always";
    }
}

bool AuroraSequenceConditionMet(int feature, int transition,
    bool triggerHeld, bool targetFound, bool keyMissing)
{
    switch (AuroraSequenceConditionAt(feature, transition))
    {
    case AuroraSeqIfTriggerHeld: return triggerHeld;
    case AuroraSeqIfTargetFound: return targetFound;
    case AuroraSeqIfKeyMissing: return keyMissing;
    default: return true;
    }
}

void AuroraSequencePullFromEngines()
{
    EnsureInit();
    g_sequences[AuroraSeqDragEdit].transitions[0].delayMs = std::clamp(AuroraDragMacroDelayMs(), 0, 250);
    g_sequences[AuroraSeqEditStyle].transitions[0].delayMs = std::clamp(AuroraDragMacroDelayMs(), 0, 250);
    g_sequences[AuroraSeqEditStyle].transitions[1].delayMs = std::clamp(AuroraDragMacroDelayMs(), 0, 250);
    g_sequences[AuroraSeqRapidEdit].transitions[0].delayMs = std::clamp(AuroraUtilityRapidDelayMs(), 0, 250);
    g_sequences[AuroraSeqPickup].transitions[0].delayMs = std::clamp(AuroraUtilityPickupDelayMs(), 0, 250);
    const AuroraPrefireSettings prefire = AuroraPrefireGetSettings();
    g_sequences[AuroraSeqPrefire].transitions[0].delayMs = std::clamp(prefire.delayMs, 0, 2000);
    g_sequences[AuroraSeqPrefire].transitions[2].delayMs = std::clamp(prefire.pumpDelayMs, 0, 2000);
}

std::string AuroraSequenceConfigText()
{
    EnsureInit();
    std::ostringstream out;
    for (int feature = 0; feature < AuroraSeqCount; ++feature)
    {
        const AuroraSequence& sequence = g_sequences[feature];
        const int transitions = std::max(0, sequence.stepCount - 1);
        out << "sequence " << feature << ' ' << transitions;
        for (int i = 0; i < transitions; ++i)
            out << ' ' << sequence.transitions[i].delayMs << ' '
                << static_cast<int>(sequence.transitions[i].condition);
        out << '\n';
    }
    return out.str();
}

bool AuroraSequenceApplyLine(int feature, const int* values, int valueCount)
{
    EnsureInit();
    if (feature < 0 || feature >= AuroraSeqCount || !values || valueCount < 1)
        return false;
    AuroraSequence& sequence = g_sequences[feature];
    const int maxTransitions = std::max(0, sequence.stepCount - 1);
    const int transitions = std::clamp(values[0], 0, maxTransitions);
    if (valueCount < 1 + transitions * 2)
        return false;
    for (int i = 0; i < transitions; ++i)
    {
        sequence.transitions[i].delayMs = std::clamp(values[1 + i * 2], 0, MaxDelayForFeature(feature));
        int condition = std::clamp(values[2 + i * 2], 0, static_cast<int>(AuroraSeqConditionCount) - 1);
        sequence.transitions[i].condition = static_cast<AuroraSeqCondition>(condition);
    }
    return true;
}

void AuroraSequenceResetDefaults()
{
    g_initialized = true;
    for (int feature = 0; feature < AuroraSeqCount; ++feature)
        ResetOne(feature);
}
