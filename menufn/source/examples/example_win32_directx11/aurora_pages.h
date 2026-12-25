#define IMGUI_DEFINE_MATH_OPERATORS
#pragma once

#include "imgui.h"
#include "imgui_internal.h"
#include "aurora_system.h"
#include "aurora_crosshair.h"

#include <string>
#include <vector>

// Round 24: small text helpers shared with the window header in main.cpp.
ImFont* AuroraFont(ImFont* font);
float AuroraTextWidth(ImFont* font, float size, const char* text);

// Shared preference state written by the Settings page and persisted by main.cpp.
extern bool aurora_hover_sounds_enabled;
extern int aurora_hover_sound_index;
extern float aurora_sound_volume;
extern bool aurora_cpu_temp_enabled;
extern int aurora_close_action;
extern int aurora_minimize_action;
extern int aurora_hotkey_vk;
extern int aurora_hotkey_mods;
extern bool aurora_hotkey_recording;
extern bool aurora_hotkey_conflict;
extern int aurora_crosshair_hotkey_vk;
extern int aurora_crosshair_hotkey_mods;
extern bool aurora_crosshair_hotkey_recording;
extern bool aurora_crosshair_hotkey_conflict;
extern bool aurora_prefire_hotkey_recording;
extern int aurora_drag_hotkey_recording;
bool AuroraWallCaptureActive();
extern int aurora_drag_hotkey_warning_index;
extern double aurora_drag_hotkey_warning_until;
extern bool aurora_gpu_temp_enabled;
extern bool aurora_hide_from_taskbar;
extern bool aurora_hide_from_capture;
extern bool aurora_tips_enabled;
extern bool aurora_pause_when_menu_open;

constexpr int kAuroraKeybindCount = 19;
constexpr int kAuroraWeaponSlotCount = 5;
// 0 Rifle, 1 Shotgun, 2 SMG, 3 Heals, 4 Util. Stored beside the keybinds,
// never inside them, so rebinding a slot cannot change its semantic type.
extern int aurora_weapon_types[kAuroraWeaponSlotCount];
extern int aurora_weapon_named[kAuroraWeaponSlotCount];
ImVec4 AuroraTone(float alpha);
ImU32 AuroraToneU32(float alpha);
const char* AuroraWeaponTypeName(int type);
// Keybinds row (14..18) whose slot is marked as `type`, else 14.
int AuroraWeaponRowForType(int type);
extern int aurora_keybind_codes[kAuroraKeybindCount][2];
// 0 = Bindings list, 1 = Hotkeys keyboard view (Keybinds page).
extern int aurora_keybinds_view;

constexpr int kAuroraCrosshairSlotCount = 6;

extern AuroraCrosshairPreset aurora_crosshair_presets[kAuroraCrosshairSlotCount];
extern int aurora_crosshair_active_slot;
extern bool aurora_crosshair_overlay_enabled;
extern int aurora_crosshair_screen_width;
extern int aurora_crosshair_screen_height;
extern int aurora_crosshair_offset_x;
extern int aurora_crosshair_offset_y;
extern bool aurora_ram_show_bytes;

const char* AuroraCrosshairStyleName(int style);
bool AuroraKeybindIsCapturing();

// Every recorder suspends the global hotkeys and the macro hooks so function
// keys (F7/F8 and friends) can be captured instead of being swallowed.
enum AuroraHotkeyKind
{
    AuroraHotkeyKindNone = 0,
    AuroraHotkeyKindMenu,
    AuroraHotkeyKindCrosshair,
    AuroraHotkeyKindPrefire,
    AuroraHotkeyKindPrefireBox,
    AuroraHotkeyKindDrag,
    AuroraHotkeyKindUtility,
    AuroraHotkeyKindSuspend,
    AuroraHotkeyKindPrefireOverlay,
    AuroraHotkeyKindWall
};

void AuroraClearHotkeyConflicts(int virtualKey, int keepKind, int keepIndex);
// Hotkeys keyboard view: read or assign one of the global hotkey slots.
int AuroraGlobalHotkeyGet(int kind);
void AuroraGlobalHotkeyAssign(int kind, int virtualKey);
bool AuroraHotkeyCaptureActive();
bool AuroraPageHotkeyCaptureActive();

void AuroraDrawLogoMark(ImDrawList* draw, const ImVec2& min, const ImVec2& max, float opacity);
void AuroraDrawWordmark(ImDrawList* draw, float centerX, float top, const char* text, float size, float spacing, float alpha);
float AuroraWordmarkWidth(const char* text, float size, float spacing);

// Height reserved by the plain page title and by the title + status + hotkey
// header used on feature pages.
constexpr float kAuroraPageHeaderHeight = 54.f;
constexpr float kAuroraStatusHeaderHeight = 90.f;

// Lets the UI pages request an immediate, atomic config write (main.cpp).
void AuroraRequestConfigSave();

float AuroraPageHeader(ImDrawList* draw, const ImRect& content, const char* title);
float AuroraPageStatusHeader(ImDrawList* draw, const ImRect& content, const char* title,
    const char* stateText, int stateKind, const char* hotkeyText, bool recording,
    bool* hotkeyClicked, bool* clearClicked, const char* tip, bool* stateClicked = nullptr);

void AuroraDrawHomePage(ImDrawList* draw, const ImRect& content, const AuroraSystemStats& stats);
int AuroraProcessGaugeCap(int count);
void AuroraSetHomeTempSensor(int sensor);
int AuroraHomeTempSensor();
void AuroraSyncEditStyleFromEngine();
void AuroraDrawSettingsPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawKeybindsPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawHotkeyPopupOverlay();
void AuroraDrawCrosshairsPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawDragEditPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawEditStylePage(ImDrawList* draw, const ImRect& content);
void AuroraDrawRapidEditPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawPickupPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawAutoBuildPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawWallRetakePage(ImDrawList* draw, const ImRect& content);
void AuroraDrawPrefirePage(ImDrawList* draw, const ImRect& content);
void AuroraDrawEmptyPage(ImDrawList* draw, const ImRect& content);
void AuroraDrawPlaceholderPage(ImDrawList* draw, const ImRect& content, const char* title, const char* icon);
void AuroraDrawColorPopups();
void AuroraDrawPopupBackdrop();
void AuroraDrawPopupScrim(ImDrawList* draw);
bool AuroraAnyPopupOpen();
void AuroraDrawSoundPopup();
void AuroraResetTips();
void AuroraShowToast(const char* text, double seconds = 1.6);
void AuroraDrawToast();
void AuroraDrawUndoToast();
void AuroraDrawTipOverlay();

int AuroraSettingsSection();
void AuroraSetSettingsSection(int section);

// Configuration profiles and share codes (implemented in main.cpp).
std::string AuroraProfileDirectory();
std::string AuroraSanitizeProfileName(const std::string& name);
std::string AuroraProfileFileText();
bool AuroraWriteProfileFile(const std::string& name, const std::string& text);
bool AuroraReadTextFile(const std::string& path, std::string& text);
bool AuroraWriteTextFile(const std::string& path, const std::string& text);
bool AuroraApplyProfileText(const std::string& text);
std::string AuroraBuildShareCode(const std::string& text);
bool AuroraApplyShareCode(const std::string& code, std::string& error);
bool AuroraDecodeShareCode(const std::string& code, std::string& text, std::string& error);
void AuroraBeginHotkeyRecording();
void AuroraCancelHotkeyRecording();
void AuroraHotkeyLabel(char* buffer, int size);
void AuroraHotkeyLabelFor(char* buffer, int size, int vk, int mods);
void AuroraEditStyleApplyPendingToggle();
void AuroraCrosshairHotkeyLabel(char* buffer, int size);
void AuroraPrefireHotkeyLabel(char* buffer, int size);
void AuroraBeginPrefireHotkeyRecording();
void AuroraCancelPrefireHotkeyRecording();
void AuroraPrefireHotkeyClear();
void AuroraPrefireBoxHotkeySet(int vk);
void AuroraPrefireOverlayHotkeySet(int vk);
int AuroraPrefireOverlayHotkey();
void AuroraPrefireOverlayHotkeyClear();
void AuroraPrefireBoxHotkeyClear();
int AuroraPrefireBoxHotkey();
int AuroraVirtualKeyFromImGuiKey(int code);
void AuroraBeginCrosshairHotkeyRecording();
void AuroraCancelCrosshairHotkeyRecording();
void AuroraCrosshairHotkeyClear();
void AuroraBeginDragHotkeyRecording(int index);
void AuroraCancelDragHotkeyRecording();
void AuroraAcceptDragHotkey(int vk);
void AuroraCloseDragBindMenu();
void AuroraCancelAllPageCaptures();
void AuroraDrawWallAnalyzerWindow();
void AuroraDrawWallAdvancedWindow();
int AuroraWallAnalyzerHotkey();
void AuroraWallAnalyzerHotkeySet(int vk);
void AuroraWallAnalyzerHotkeyClear();
std::string AuroraBindSlotMenuLabel(int row, int slot, int option);
bool AuroraBindEscapeSelfTest();

// CI capture helpers: drive popup states without user input.
enum AuroraCapturePopup : int
{
    AuroraCapturePopupNone = 0,
    AuroraCapturePopupHotkeyPicker,
    AuroraCapturePopupProfileDelete,
    AuroraCapturePopupProfileImportCode,
    AuroraCapturePopupProfileExport,
    AuroraCapturePopupCrosshairPresets,
    AuroraCapturePopupDragBindMenu,
    AuroraCapturePopupWallBindMenu,
    AuroraCapturePopupColorPicker,
    AuroraCapturePopupHidden,
    AuroraCapturePopupProfileConfirm,
    AuroraCapturePopupSoundPicker,
    AuroraCapturePopupCrosshairExport,
    AuroraCapturePopupSaveCrosshair,
    AuroraCapturePopupPrefireColorPicker,
    AuroraCapturePopupWallBindWallSlot,
    AuroraCapturePopupCrosshairColor,
    AuroraCapturePopupWallAnalyzerOpen,
    AuroraCapturePopupWallAnalyzerAnalyzing,
    AuroraCapturePopupWallAnalyzerHit,
    AuroraCapturePopupWallAnalyzerDone,
    AuroraCapturePopupSoundPlaying,
    AuroraCapturePopupPrefireSoundChooser,
};
void AuroraCaptureResetOverlays();
bool AuroraCaptureOpenPopup(int popup);
