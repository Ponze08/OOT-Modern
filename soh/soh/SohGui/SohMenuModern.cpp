#include "SohMenu.h"
#include "SohModals.h"
#include "UIWidgets.hpp"
#include "soh/Enhancements/Modern/ModernGraphics.h"
#include "soh/Enhancements/Modern/ModernHud.h"
#include "soh/Enhancements/Modern/ModernRender.h"
#include "soh/Enhancements/Modern/ModernSettings.h"
#include "soh/Enhancements/Modern/ModernStrings.h"

extern "C" {
extern PlayState* gPlayState;
}

namespace SohGui {

extern std::shared_ptr<SohMenu> mSohMenu;
extern std::shared_ptr<SohModalWindow> mModalWindow;
using namespace UIWidgets;
using Modern::Str;
using Modern::Tr;

namespace {

// Labels are resolved every frame so the OOT Modern language option applies immediately.
WidgetFunc Localized(Str label, Str tooltip) {
    return [label, tooltip](WidgetInfo& info) {
        info.name = Tr(label);
        info.options->tooltip = Tr(tooltip);
    };
}

// Same, and greyed out while the Classic mode is selected (HUD options only affect Modern).
WidgetFunc LocalizedModernOnly(Str label, Str tooltip) {
    return [label, tooltip](WidgetInfo& info) {
        info.name = Tr(label);
        info.options->tooltip = Tr(tooltip);
        info.options->disabled = !Modern::IsModernMode();
        info.options->disabledTooltip = Tr(Str::RequiresModern);
    };
}

WidgetFunc LocalizedHeader(Str label) {
    return [label](WidgetInfo& info) { info.name = Tr(label); };
}

// Modern renderer options: greyed out when the backend cannot run it and, for the lighting details, while
// modern lighting is off.
WidgetFunc LocalizedRender(Str label, Str tooltip, bool needsLighting) {
    return [label, tooltip, needsLighting](WidgetInfo& info) {
        info.name = Tr(label);
        info.options->tooltip = Tr(tooltip);
        const bool supported = Modern::Render::IsSupported();
        info.options->disabled = !supported || (needsLighting && !Modern::Render::IsActive());
        info.options->disabledTooltip = Tr(supported ? Str::RenderRequiresLighting : Str::RenderUnsupported);
    };
}

} // namespace

void SohMenu::AddMenuModern() {
    AddSidebarEntry("Settings", "OOT Modern", 2);
    WidgetPath path = { "Settings", "OOT Modern", SECTION_COLUMN_1 };

    // Interface
    AddWidget(path, "OOT Modern Interface", WIDGET_SEPARATOR_TEXT).PreFunc(LocalizedHeader(Str::SectionInterface));
    AddWidget(path, "Interface Mode", WIDGET_CVAR_COMBOBOX)
        .CVar(CVAR_MODERN_MODE)
        .RaceDisable(false)
        .PreFunc([](WidgetInfo& info) {
            Localized(Str::Mode, Str::ModeTooltip)(info);
            auto options = std::static_pointer_cast<ComboboxOptions>(info.options);
            options->comboMap = { { static_cast<int32_t>(Modern::UiMode::Classic), Tr(Str::ModeClassic) },
                                  { static_cast<int32_t>(Modern::UiMode::Modern), Tr(Str::ModeModern) } };
        })
        .Options(ComboboxOptions()
                     .ComboMap({ { 0, "Classic" }, { 1, "Modern" } })
                     .DefaultIndex(static_cast<uint32_t>(Modern::UiMode::Classic))
                     .LabelPosition(LabelPositions::Far)
                     .ComponentAlignment(ComponentAlignments::Right));
    AddWidget(path, "Interface Scale", WIDGET_CVAR_SLIDER_FLOAT)
        .CVar(CVAR_MODERN_UI_SCALE)
        .RaceDisable(false)
        .PreFunc(Localized(Str::UiScale, Str::UiScaleTooltip))
        .Options(FloatSliderOptions()
                     .IsPercentage()
                     .Min(Modern::kUiScaleMin)
                     .Max(Modern::kUiScaleMax)
                     .Step(0.05f)
                     .DefaultValue(Modern::kUiScaleDefault));
    AddWidget(path, "Reduced Motion", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_REDUCED_MOTION)
        .RaceDisable(false)
        .PreFunc(Localized(Str::ReducedMotion, Str::ReducedMotionTooltip));
    AddWidget(path, "Interface Language", WIDGET_CVAR_COMBOBOX)
        .CVar(CVAR_MODERN_LANGUAGE)
        .RaceDisable(false)
        .PreFunc([](WidgetInfo& info) {
            Localized(Str::Language, Str::LanguageTooltip)(info);
            auto options = std::static_pointer_cast<ComboboxOptions>(info.options);
            options->comboMap = {
                { static_cast<int32_t>(Modern::LanguageSetting::Auto), Tr(Str::LanguageAuto) },
                { static_cast<int32_t>(Modern::LanguageSetting::English), Tr(Str::LanguageEnglish) },
                { static_cast<int32_t>(Modern::LanguageSetting::Italian), Tr(Str::LanguageItalian) },
            };
        })
        .Options(ComboboxOptions()
                     .ComboMap({ { 0, "Automatic (system)" }, { 1, "English" }, { 2, "Italiano" } })
                     .DefaultIndex(static_cast<uint32_t>(Modern::LanguageSetting::Auto))
                     .LabelPosition(LabelPositions::Far)
                     .ComponentAlignment(ComponentAlignments::Right));

    // Graphics
    AddWidget(path, "OOT Modern Graphics", WIDGET_SEPARATOR_TEXT).PreFunc(LocalizedHeader(Str::SectionGraphics));
    AddWidget(path, "Graphics Profile", WIDGET_CVAR_COMBOBOX)
        .CVar(CVAR_MODERN_GRAPHICS_PROFILE)
        .RaceDisable(false)
        .PreFunc([](WidgetInfo& info) {
            Localized(Str::GraphicsProfile, Str::GraphicsProfileTooltip)(info);
            auto options = std::static_pointer_cast<ComboboxOptions>(info.options);
            options->comboMap = {
                { static_cast<int32_t>(Modern::GraphicsProfile::Original), Tr(Str::GraphicsOriginal) },
                { static_cast<int32_t>(Modern::GraphicsProfile::Modern), Tr(Str::GraphicsModern) },
                { static_cast<int32_t>(Modern::GraphicsProfile::Maximum), Tr(Str::GraphicsMaximum) },
            };
        })
        .Callback([](WidgetInfo& info) {
            Modern::ApplyGraphicsProfile(static_cast<Modern::GraphicsProfile>(
                CVarGetInteger(CVAR_MODERN_GRAPHICS_PROFILE, static_cast<int32_t>(Modern::GraphicsProfile::Original))));
        })
        .Options(ComboboxOptions()
                     .ComboMap({ { 0, "Original" }, { 1, "Modern" }, { 2, "Maximum" } })
                     .DefaultIndex(static_cast<uint32_t>(Modern::GraphicsProfile::Original))
                     .LabelPosition(LabelPositions::Far)
                     .ComponentAlignment(ComponentAlignments::Right));
    AddWidget(path, "Visual Effects", WIDGET_CVAR_COMBOBOX)
        .CVar(CVAR_MODERN_FX_LEVEL)
        .RaceDisable(false)
        .PreFunc([](WidgetInfo& info) {
            Localized(Str::GraphicsEffects, Str::GraphicsEffectsTooltip)(info);
            auto options = std::static_pointer_cast<ComboboxOptions>(info.options);
            options->comboMap = {
                { 0, Tr(Str::GraphicsEffectsOff) },
                { 1, Tr(Str::GraphicsEffectsSubtle) },
                { 2, Tr(Str::GraphicsEffectsVivid) },
            };
        })
        .Options(ComboboxOptions()
                     .ComboMap({ { 0, "Off" }, { 1, "Subtle" }, { 2, "Vivid" } })
                     .DefaultIndex(0)
                     .LabelPosition(LabelPositions::Far)
                     .ComponentAlignment(ComponentAlignments::Right));
    AddWidget(path, "Modern Lighting", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_RENDER_LIGHTING)
        .RaceDisable(false)
        .PreFunc(LocalizedRender(Str::RenderLighting, Str::RenderLightingTooltip, false));
    AddWidget(path, "Sun Shadows", WIDGET_CVAR_COMBOBOX)
        .CVar(CVAR_MODERN_RENDER_SHADOWS)
        .RaceDisable(false)
        .PreFunc([](WidgetInfo& info) {
            LocalizedRender(Str::RenderShadows, Str::RenderShadowsTooltip, true)(info);
            auto options = std::static_pointer_cast<ComboboxOptions>(info.options);
            options->comboMap = {
                { 0, Tr(Str::GraphicsEffectsOff) },
                { 1, Tr(Str::RenderShadowsMedium) },
                { 2, Tr(Str::RenderShadowsHigh) },
            };
        })
        .Options(ComboboxOptions()
                     .ComboMap({ { 0, "Off" }, { 1, "Medium" }, { 2, "High" } })
                     .DefaultIndex(1)
                     .LabelPosition(LabelPositions::Far)
                     .ComponentAlignment(ComponentAlignments::Right));
    AddWidget(path, "Ambient Occlusion", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_RENDER_AO)
        .RaceDisable(false)
        .PreFunc(LocalizedRender(Str::RenderAo, Str::RenderAoTooltip, true))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Surface Relief", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_RENDER_RELIEF)
        .RaceDisable(false)
        .PreFunc(LocalizedRender(Str::RenderRelief, Str::RenderReliefTooltip, true))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Grass", WIDGET_CVAR_COMBOBOX)
        .CVar(CVAR_MODERN_RENDER_GRASS)
        .RaceDisable(false)
        .PreFunc([](WidgetInfo& info) {
            LocalizedRender(Str::RenderGrass, Str::RenderGrassTooltip, true)(info);
            auto options = std::static_pointer_cast<ComboboxOptions>(info.options);
            options->comboMap = {
                { 0, Tr(Str::GraphicsEffectsOff) },
                { 1, Tr(Str::RenderGrassNormal) },
                { 2, Tr(Str::RenderGrassDense) },
            };
        })
        .Options(ComboboxOptions()
                     .ComboMap({ { 0, "Off" }, { 1, "Normal" }, { 2, "Dense" } })
                     .DefaultIndex(1)
                     .LabelPosition(LabelPositions::Far)
                     .ComponentAlignment(ComponentAlignments::Right));
    AddWidget(path, "Foliage", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_RENDER_FOLIAGE)
        .RaceDisable(false)
        .PreFunc(LocalizedRender(Str::RenderFoliage, Str::RenderFoliageTooltip, true))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Reflections", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_RENDER_REFLECTIONS)
        .RaceDisable(false)
        .PreFunc(LocalizedRender(Str::RenderReflections, Str::RenderReflectionsTooltip, true))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Dynamic Sky", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_RENDER_SKY)
        .RaceDisable(false)
        .PreFunc(LocalizedRender(Str::RenderSky, Str::RenderSkyTooltip, true))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Sharp Textures", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_RENDER_TEXTURES)
        .RaceDisable(false)
        .PreFunc(LocalizedRender(Str::RenderTextures, Str::RenderTexturesTooltip, false));

    // Status
    AddWidget(path, "OOT Modern Status", WIDGET_SEPARATOR_TEXT).PreFunc(LocalizedHeader(Str::SectionStatus));
    AddWidget(path, "OOT Modern Status Text", WIDGET_TEXT).PreFunc([](WidgetInfo& info) {
        if (!Modern::IsModernMode()) {
            info.name = Tr(Str::StatusClassic);
        } else if (gPlayState == nullptr) {
            info.name = std::string(Tr(Str::StatusModern)) + "\n" + Tr(Str::StatusNoGame);
        } else {
            info.name = Tr(Str::StatusModern);
        }
    });
    AddWidget(path, "OOT Modern Classic Components", WIDGET_TEXT).PreFunc([](WidgetInfo& info) {
        info.name = Tr(Str::StatusClassicKept);
    });
    AddWidget(path, "Restore OOT Modern Defaults", WIDGET_BUTTON)
        .RaceDisable(false)
        .PreFunc(Localized(Str::RestoreDefaults, Str::RestoreDefaultsTooltip))
        .Callback([](WidgetInfo& info) {
            mModalWindow->RegisterPopup(Tr(Str::RestoreConfirmTitle), Tr(Str::RestoreConfirmMessage),
                                        Tr(Str::ButtonRestore), Tr(Str::ButtonCancel),
                                        []() { Modern::RestoreDefaults(); }, nullptr);
        });

    // Screens
    path.column = SECTION_COLUMN_2;
    AddWidget(path, "OOT Modern Screens", WIDGET_SEPARATOR_TEXT).PreFunc(LocalizedHeader(Str::SectionScreens));
    AddWidget(path, "Modern Start and Title Screen", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_FRONTEND_TITLE)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::FrontendTitle, Str::FrontendTitleTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern File Select", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_FRONTEND_FILESELECT)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::FrontendFileSelect, Str::FrontendFileSelectTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern Pause Menu", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_FRONTEND_PAUSE)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::FrontendPause, Str::FrontendPauseTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern Dialogue Boxes", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_FRONTEND_DIALOGUE)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::FrontendDialogue, Str::FrontendDialogueTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern Place Names", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_FRONTEND_PLACE_NAMES)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::FrontendPlaceNames, Str::FrontendPlaceNamesTooltip))
        .Options(CheckboxOptions().DefaultValue(true));

    // Modern HUD
    AddWidget(path, "OOT Modern HUD", WIDGET_SEPARATOR_TEXT).PreFunc(LocalizedHeader(Str::SectionHud));
    AddWidget(path, "Modern Hearts", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_HUD_HEARTS)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::HudHearts, Str::HudHeartsTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern Magic Meter", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_HUD_MAGIC)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::HudMagic, Str::HudMagicTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern Rupees and Keys", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_HUD_COUNTERS)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::HudCounters, Str::HudCountersTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern Action Prompts", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_HUD_ACTION_PROMPTS)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::HudActionPrompts, Str::HudActionPromptsTooltip))
        .Options(CheckboxOptions().DefaultValue(true));
    AddWidget(path, "Modern HUD Numeric Values", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_HUD_SHOW_VALUES)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::HudShowValues, Str::HudShowValuesTooltip));
    AddWidget(path, "Modern HUD Panel Opacity", WIDGET_CVAR_SLIDER_FLOAT)
        .CVar(CVAR_MODERN_HUD_PANEL_OPACITY)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::HudPanelOpacity, Str::HudPanelOpacityTooltip))
        .Options(FloatSliderOptions().IsPercentage().Step(0.05f).DefaultValue(Modern::kPanelOpacityDefault));
    AddWidget(path, "Modern HUD Full Width on Ultrawide", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_MODERN_HUD_ULTRAWIDE_FULL)
        .RaceDisable(false)
        .PreFunc(LocalizedModernOnly(Str::HudUltrawideFull, Str::HudUltrawideFullTooltip));
}

} // namespace SohGui
