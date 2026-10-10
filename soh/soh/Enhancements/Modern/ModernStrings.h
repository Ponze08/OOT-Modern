#pragma once

#ifdef __cplusplus

#include <cstdint>

// Central string table for new OOT Modern interface text (English + Italian, English fallback).
// Original/localized game text is never routed through here.
namespace Modern {

enum class Str : uint16_t {
    // Settings page
    SidebarName,
    SectionInterface,
    Mode,
    ModeTooltip,
    ModeClassic,
    ModeModern,
    UiScale,
    UiScaleTooltip,
    ReducedMotion,
    ReducedMotionTooltip,
    Language,
    LanguageTooltip,
    LanguageAuto,
    LanguageEnglish,
    LanguageItalian,
    SectionHud,
    HudHearts,
    HudHeartsTooltip,
    HudMagic,
    HudMagicTooltip,
    HudCounters,
    HudCountersTooltip,
    HudActionPrompts,
    HudActionPromptsTooltip,
    HudShowValues,
    HudShowValuesTooltip,
    HudPanelOpacity,
    HudPanelOpacityTooltip,
    HudUltrawideFull,
    HudUltrawideFullTooltip,
    SectionStatus,
    StatusClassic,
    StatusModern,
    StatusNoGame,
    StatusClassicKept,
    RestoreDefaults,
    RestoreDefaultsTooltip,
    RestoreConfirmTitle,
    RestoreConfirmMessage,
    ButtonRestore,
    ButtonCancel,
    RequiresModern,
    // HUD
    HudMax,
    COUNT
};

enum class Lang : uint8_t {
    English = 0,
    Italian = 1,
};

// Language actually used for new UI text, resolved from the setting (Auto follows the OS UI language).
Lang GetLanguage();

const char* Tr(Str id);

// Readable label for an A-button do-action (DoAction enum from z64.h). Returns nullptr for no action.
const char* DoActionLabel(uint16_t doAction);

} // namespace Modern

#endif // __cplusplus
