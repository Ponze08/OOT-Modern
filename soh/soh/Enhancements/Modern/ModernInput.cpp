#include "ModernInput.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>
#include <SDL2/SDL.h>
#include <spdlog/spdlog.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#include <ship/controller/controldeck/ControlDeck.h>
#include <ship/controller/controldevice/controller/Controller.h>
#include <ship/controller/controldevice/controller/mapping/keyboard/KeyboardKeyToAxisDirectionMapping.h>
#include <ship/controller/controldevice/controller/mapping/keyboard/KeyboardKeyToButtonMapping.h>
#include <ship/controller/controldevice/controller/mapping/mouse/MouseButtonToAxisDirectionMapping.h>
#include <ship/controller/controldevice/controller/mapping/mouse/MouseButtonToButtonMapping.h>
#include <ship/controller/controldevice/controller/mapping/mouse/MouseWheelToAxisDirectionMapping.h>
#include <ship/controller/controldevice/controller/mapping/mouse/MouseWheelToButtonMapping.h>
#include <ship/controller/controldevice/controller/mapping/mouse/WheelHandler.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLAxisDirectionToAxisDirectionMapping.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLAxisDirectionToButtonMapping.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLButtonToAxisDirectionMapping.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLButtonToButtonMapping.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLGyroMapping.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLLEDMapping.h>

#include "ModernFileSelect.h"
#include "ModernLayout.h"
#include "ModernOverlay.h"
#include "ModernPause.h"
#include "ModernPlatform.h"
#include "ModernSettings.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/OTRGlobals.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "message_data_textbox_types.h"
#include "src/overlays/gamestates/ovl_file_choose/file_choose.h"
extern PlayState* gPlayState;
}

namespace Modern::Input {

namespace {

constexpr uint8_t kPort = 0;

std::shared_ptr<Ship::Controller> Pad() {
    return Ship::Context::GetRawInstance()->GetControlDeck()->GetControllerByPort(kPort);
}

std::shared_ptr<Ship::Window> Wnd() {
    return Ship::Context::GetRawInstance()->GetWindow();
}

// --- Options of Ship of Harkinian set by the modern schemes -------------------------------------------------------

struct ManagedOption {
    const char* cvar;
    bool isFloat;
    float sohDefault;
};

// Everything a modern scheme may change; all of it is saved before and put back by Classic.
const ManagedOption kOptions[] = {
    { CVAR_SETTING("EnableMouse"), false, 0.0f },
    { CVAR_SETTING("AutoCaptureMouse"), false, 1.0f },
    { CVAR_SETTING("DisableThirdPersonMouse"), false, 0.0f },
    { CVAR_SETTING("FreeLook.Enabled"), false, 0.0f },
    { CVAR_SETTING("FreeLook.InvertXAxis"), false, 0.0f },
    { CVAR_SETTING("FreeLook.InvertYAxis"), false, 1.0f },
    { CVAR_SETTING("FreeLook.CameraSensitivity.X"), true, 1.0f },
    { CVAR_SETTING("FreeLook.CameraSensitivity.Y"), true, 1.0f },
    { CVAR_SETTING("Controls.InvertAimingYAxis"), false, 1.0f },
    { CVAR_SETTING("Controls.RightStickAim"), false, 0.0f },
    { CVAR_SETTING("FirstPersonCameraSensitivity.X"), true, 1.0f },
    { CVAR_SETTING("FirstPersonCameraSensitivity.Y"), true, 1.0f },
    { CVAR_SETTING("DisableFirstPersonAutoCenterView"), false, 0.0f },
    { CVAR_SETTING("CustomOcarina.Dpad"), false, 0.0f },
    { CVAR_SETTING("CustomOcarina.RightStick"), false, 0.0f },
    { CVAR_SETTING("Mods.AlternateAssetsHotkey"), false, 1.0f },
};

std::string BackupName(const char* cvar) {
    std::string name = CVAR_MODERN("InputBackup.");
    for (const char* c = cvar; *c != '\0'; c++) {
        name += (*c == '.') ? '_' : *c;
    }
    return name;
}

float ReadOption(const ManagedOption& o) {
    return o.isFloat ? CVarGetFloat(o.cvar, o.sohDefault)
                     : static_cast<float>(CVarGetInteger(o.cvar, static_cast<int32_t>(o.sohDefault)));
}

void WriteOption(const char* cvar, float value) {
    for (const ManagedOption& o : kOptions) {
        if (strcmp(o.cvar, cvar) == 0) {
            if (o.isFloat) {
                CVarSetFloat(cvar, value);
            } else {
                CVarSetInteger(cvar, static_cast<int32_t>(value));
            }
            return;
        }
    }
}

// An option the player never set is remembered as unset, so Classic leaves the configuration exactly as it was.
void BackupOptions() {
    for (const ManagedOption& o : kOptions) {
        const std::string backup = BackupName(o.cvar);
        CVarSetFloat(backup.c_str(), ReadOption(o));
        CVarSetInteger((backup + "__Unset").c_str(), CVarGet(o.cvar) == nullptr ? 1 : 0);
    }
}

void RestoreOptions() {
    for (const ManagedOption& o : kOptions) {
        const std::string backup = BackupName(o.cvar);
        const std::string unset = backup + "__Unset";
        if (CVarGet(backup.c_str()) == nullptr) {
            continue;
        }
        if (CVarGetInteger(unset.c_str(), 0)) {
            CVarClear(o.cvar);
        } else {
            WriteOption(o.cvar, CVarGetFloat(backup.c_str(), o.sohDefault));
        }
        CVarClear(backup.c_str());
        CVarClear(unset.c_str());
    }
}

float Sensitivity() {
    return std::clamp(CVarGetFloat(CVAR_MODERN_INPUT_SENSITIVITY, 1.0f), 0.2f, 3.0f);
}

// Camera options shared by both modern schemes (third-person free look and first-person/aiming).
void WriteCameraOptions(Scheme scheme) {
    const float invert = CVarGetInteger(CVAR_MODERN_INPUT_INVERT_Y, 0) ? 1.0f : 0.0f;
    const float sens = Sensitivity();
    WriteOption(CVAR_SETTING("FreeLook.Enabled"), 1.0f);
    WriteOption(CVAR_SETTING("FreeLook.InvertXAxis"), 0.0f);
    // 1 = pushing up / moving the mouse up looks down (SoH default); modern default is 0.
    WriteOption(CVAR_SETTING("FreeLook.InvertYAxis"), invert);
    WriteOption(CVAR_SETTING("Controls.InvertAimingYAxis"), invert);
    WriteOption(CVAR_SETTING("FreeLook.CameraSensitivity.X"), sens);
    WriteOption(CVAR_SETTING("FreeLook.CameraSensitivity.Y"), sens);
    // Mouse aiming moves 6 units per count against 40 for the camera: keep both at a similar feel.
    const float aim = scheme == Scheme::MouseKeyboard ? sens * 1.5f : sens;
    WriteOption(CVAR_SETTING("FirstPersonCameraSensitivity.X"), aim);
    WriteOption(CVAR_SETTING("FirstPersonCameraSensitivity.Y"), aim);
    // The first-person view keeps where the mouse, the right stick or the gyro put it.
    WriteOption(CVAR_SETTING("DisableFirstPersonAutoCenterView"), 1.0f);
}

void WriteSchemeOptions(Scheme scheme) {
    WriteCameraOptions(scheme);
    if (scheme == Scheme::MouseKeyboard) {
        WriteOption(CVAR_SETTING("EnableMouse"), 1.0f);
        WriteOption(CVAR_SETTING("AutoCaptureMouse"), 1.0f);
        WriteOption(CVAR_SETTING("DisableThirdPersonMouse"), 0.0f);
        // Arrow keys (D-pad) also play the C notes; Tab opens the pause menu instead of switching assets.
        WriteOption(CVAR_SETTING("CustomOcarina.Dpad"), 1.0f);
        WriteOption(CVAR_SETTING("Mods.AlternateAssetsHotkey"), 0.0f);
    } else if (scheme == Scheme::Controller) {
        WriteOption(CVAR_SETTING("Controls.RightStickAim"), 1.0f);
        // C notes on the right stick (where the C buttons were) and on the D-pad.
        WriteOption(CVAR_SETTING("CustomOcarina.RightStick"), 1.0f);
        WriteOption(CVAR_SETTING("CustomOcarina.Dpad"), 1.0f);
    }
}

// Same side effects as the SoH input editor widgets, plus ShipInit for hook-based options.
void RefreshOptions() {
    auto window = Wnd();
    window->SetAutoCaptureMouse(CVarGetInteger(CVAR_SETTING("EnableMouse"), 0) &&
                                CVarGetInteger(CVAR_SETTING("AutoCaptureMouse"), 1));
    for (const ManagedOption& o : kOptions) {
        ShipInit::Init(o.cvar);
    }
    window->GetGui()->SaveConsoleVariablesNextFrame();
}

// --- Mappings -------------------------------------------------------------------------------------------------------

enum class DeviceSet { KeyboardMouse, Gamepad };

bool InSet(Ship::PhysicalDeviceType type, DeviceSet set) {
    if (set == DeviceSet::Gamepad) {
        return type == Ship::PhysicalDeviceType::SDLGamepad;
    }
    return type == Ship::PhysicalDeviceType::Keyboard || type == Ship::PhysicalDeviceType::Mouse;
}

const char* BackupMappingsName(DeviceSet set) {
    return set == DeviceSet::Gamepad ? CVAR_MODERN("InputBackup.GamepadMappings")
                                     : CVAR_MODERN("InputBackup.KeyboardMouseMappings");
}

std::shared_ptr<Ship::ControllerStick> Stick(int32_t index) {
    return index == Ship::RIGHT_STICK ? Pad()->GetRightStick() : Pad()->GetLeftStick();
}

// Ids of every button and stick mapping of the set (the id encodes the whole mapping, see the parsers below).
std::vector<std::string> CollectIds(DeviceSet set) {
    std::vector<std::string> ids;
    for (auto& [bitmask, button] : Pad()->GetAllButtons()) {
        for (auto& [id, mapping] : button->GetAllButtonMappings()) {
            if (InSet(mapping->GetPhysicalDeviceType(), set)) {
                ids.push_back(id);
            }
        }
    }
    for (int32_t s = Ship::LEFT_STICK; s <= Ship::RIGHT_STICK; s++) {
        for (auto& [direction, mappings] : Stick(s)->GetAllAxisDirectionMappings()) {
            for (auto& [id, mapping] : mappings) {
                if (InSet(mapping->GetPhysicalDeviceType(), set)) {
                    ids.push_back(id);
                }
            }
        }
    }
    return ids;
}

void ClearSet(DeviceSet set) {
    for (auto& [bitmask, button] : Pad()->GetAllButtons()) {
        std::vector<std::string> ids;
        for (auto& [id, mapping] : button->GetAllButtonMappings()) {
            if (InSet(mapping->GetPhysicalDeviceType(), set)) {
                ids.push_back(id);
            }
        }
        for (const std::string& id : ids) {
            button->ClearButtonMapping(id);
        }
    }
    for (int32_t s = Ship::LEFT_STICK; s <= Ship::RIGHT_STICK; s++) {
        auto stick = Stick(s);
        std::vector<std::pair<Ship::Direction, std::string>> ids;
        for (auto& [direction, mappings] : stick->GetAllAxisDirectionMappings()) {
            for (auto& [id, mapping] : mappings) {
                if (InSet(mapping->GetPhysicalDeviceType(), set)) {
                    ids.emplace_back(direction, id);
                }
            }
        }
        for (const auto& [direction, id] : ids) {
            stick->ClearAxisDirectionMapping(direction, id);
        }
    }
}

void AddButton(CONTROLLERBUTTONS_T bitmask, std::shared_ptr<Ship::ControllerButtonMapping> mapping) {
    auto buttons = Pad()->GetAllButtons();
    auto it = buttons.find(bitmask);
    if (it == buttons.end() || it->second == nullptr) {
        return;
    }
    it->second->AddButtonMapping(mapping);
    mapping->SaveToConfig();
    it->second->SaveButtonMappingIdsToConfig();
}

void AddAxis(int32_t stickIndex, int32_t direction, std::shared_ptr<Ship::ControllerAxisDirectionMapping> mapping) {
    if (stickIndex < Ship::LEFT_STICK || stickIndex > Ship::RIGHT_STICK || direction < Ship::LEFT ||
        direction > Ship::DOWN) {
        return;
    }
    auto stick = Stick(stickIndex);
    stick->AddAxisDirectionMapping(static_cast<Ship::Direction>(direction), mapping);
    mapping->SaveToConfig();
    stick->SaveAxisDirectionMappingIdsToConfig();
}

// Rebuilds a mapping from its id (formats of the GetButtonMappingId/GetAxisDirectionMappingId implementations).
void AddFromId(const std::string& id) {
    const char* s = id.c_str();
    int port = 0, a = 0, b = 0, c = 0;
    char sign = 0;
    if (sscanf(s, "P%d-B%d-KB%d", &port, &a, &b) == 3) {
        AddButton(static_cast<CONTROLLERBUTTONS_T>(a),
                  std::make_shared<Ship::KeyboardKeyToButtonMapping>(kPort, static_cast<CONTROLLERBUTTONS_T>(a),
                                                                     static_cast<Ship::KbScancode>(b)));
    } else if (sscanf(s, "P%d-B%d-MOUSE%d", &port, &a, &b) == 3) {
        AddButton(static_cast<CONTROLLERBUTTONS_T>(a),
                  std::make_shared<Ship::MouseButtonToButtonMapping>(kPort, static_cast<CONTROLLERBUTTONS_T>(a),
                                                                     static_cast<Ship::MouseBtn>(b)));
    } else if (sscanf(s, "P%d-B%d-WHEEL%d", &port, &a, &b) == 3) {
        AddButton(static_cast<CONTROLLERBUTTONS_T>(a),
                  std::make_shared<Ship::MouseWheelToButtonMapping>(kPort, static_cast<CONTROLLERBUTTONS_T>(a),
                                                                    static_cast<Ship::WheelDirection>(b)));
    } else if (sscanf(s, "P%d-B%d-SDLB%d", &port, &a, &b) == 3) {
        AddButton(static_cast<CONTROLLERBUTTONS_T>(a),
                  std::make_shared<Ship::SDLButtonToButtonMapping>(kPort, static_cast<CONTROLLERBUTTONS_T>(a), b));
    } else if (sscanf(s, "P%d-B%d-SDLA%d-AD%c", &port, &a, &b, &sign) == 4) {
        AddButton(static_cast<CONTROLLERBUTTONS_T>(a),
                  std::make_shared<Ship::SDLAxisDirectionToButtonMapping>(
                      kPort, static_cast<CONTROLLERBUTTONS_T>(a), b, sign == 'P' ? 1 : -1));
    } else if (sscanf(s, "P%d-S%d-D%d-KB%d", &port, &a, &b, &c) == 4) {
        AddAxis(a, b,
                std::make_shared<Ship::KeyboardKeyToAxisDirectionMapping>(kPort, static_cast<Ship::StickIndex>(a),
                                                                          static_cast<Ship::Direction>(b),
                                                                          static_cast<Ship::KbScancode>(c)));
    } else if (sscanf(s, "P%d-S%d-D%d-MOUSE%d", &port, &a, &b, &c) == 4) {
        AddAxis(a, b,
                std::make_shared<Ship::MouseButtonToAxisDirectionMapping>(kPort, static_cast<Ship::StickIndex>(a),
                                                                          static_cast<Ship::Direction>(b),
                                                                          static_cast<Ship::MouseBtn>(c)));
    } else if (sscanf(s, "P%d-S%d-D%d-WHEEL%d", &port, &a, &b, &c) == 4) {
        AddAxis(a, b,
                std::make_shared<Ship::MouseWheelToAxisDirectionMapping>(kPort, static_cast<Ship::StickIndex>(a),
                                                                         static_cast<Ship::Direction>(b),
                                                                         static_cast<Ship::WheelDirection>(c)));
    } else if (sscanf(s, "P%d-S%d-D%d-SDLB%d", &port, &a, &b, &c) == 4) {
        AddAxis(a, b,
                std::make_shared<Ship::SDLButtonToAxisDirectionMapping>(kPort, static_cast<Ship::StickIndex>(a),
                                                                        static_cast<Ship::Direction>(b), c));
    } else if (sscanf(s, "P%d-S%d-D%d-SDLA%d-AD%c", &port, &a, &b, &c, &sign) == 5) {
        AddAxis(a, b,
                std::make_shared<Ship::SDLAxisDirectionToAxisDirectionMapping>(
                    kPort, static_cast<Ship::StickIndex>(a), static_cast<Ship::Direction>(b), c, sign == 'P' ? 1 : -1));
    }
}

void MarkConfigured() {
    CVarSetInteger(CVAR_PREFIX_CONTROLLERS ".Port1.HasConfig", 1);
}

void BackupAndClear(DeviceSet set) {
    std::string list;
    for (const std::string& id : CollectIds(set)) {
        list += id;
        list += ',';
    }
    CVarSetString(BackupMappingsName(set), list.c_str());
    ClearSet(set);
}

void RestoreSet(DeviceSet set) {
    const char* name = BackupMappingsName(set);
    if (CVarGet(name) == nullptr) {
        return;
    }
    const std::string list = CVarGetString(name, "");
    ClearSet(set);
    std::stringstream stream(list);
    std::string id;
    while (std::getline(stream, id, ',')) {
        if (!id.empty()) {
            AddFromId(id);
        }
    }
    CVarClear(name);
    MarkConfigured();
}

using Ship::KbScancode;

// Mouse & keyboard: keys only (the mouse buttons are context-sensitive, see ProcessPads).
void AddKeyboardLayout() {
    const struct {
        CONTROLLERBUTTONS_T bitmask;
        KbScancode key;
    } buttons[] = {
        { BTN_A, KbScancode::LUS_KB_SPACE },      { BTN_A, KbScancode::LUS_KB_E },
        { BTN_B, KbScancode::LUS_KB_F },          { BTN_Z, KbScancode::LUS_KB_Z },
        { BTN_R, KbScancode::LUS_KB_SHIFT },      { BTN_L, KbScancode::LUS_KB_M },
        { BTN_START, KbScancode::LUS_KB_TAB },    { BTN_START, KbScancode::LUS_KB_ENTER },
        { BTN_CLEFT, KbScancode::LUS_KB_1 },      { BTN_CDOWN, KbScancode::LUS_KB_2 },
        { BTN_CRIGHT, KbScancode::LUS_KB_3 },     { BTN_CUP, KbScancode::LUS_KB_Q },
        { BTN_CUP, KbScancode::LUS_KB_4 },        { BTN_DUP, KbScancode::LUS_KB_ARROWKEY_UP },
        { BTN_DDOWN, KbScancode::LUS_KB_ARROWKEY_DOWN }, { BTN_DLEFT, KbScancode::LUS_KB_ARROWKEY_LEFT },
        { BTN_DRIGHT, KbScancode::LUS_KB_ARROWKEY_RIGHT },
    };
    for (const auto& bind : buttons) {
        AddButton(bind.bitmask, std::make_shared<Ship::KeyboardKeyToButtonMapping>(kPort, bind.bitmask, bind.key));
    }
    const struct {
        Ship::Direction direction;
        KbScancode key;
    } moves[] = {
        { Ship::LEFT, KbScancode::LUS_KB_A },
        { Ship::RIGHT, KbScancode::LUS_KB_D },
        { Ship::UP, KbScancode::LUS_KB_W },
        { Ship::DOWN, KbScancode::LUS_KB_S },
    };
    for (const auto& move : moves) {
        AddAxis(Ship::LEFT_STICK, move.direction,
                std::make_shared<Ship::KeyboardKeyToAxisDirectionMapping>(kPort, Ship::LEFT_STICK, move.direction,
                                                                          move.key));
    }
    MarkConfigured();
}

// Controller: A action, B/X sword, Y + bumpers items, LT target, RT shield, right stick camera, R3 first person.
void AddGamepadLayout() {
    const struct {
        CONTROLLERBUTTONS_T bitmask;
        int32_t button;
    } buttons[] = {
        { BTN_A, SDL_CONTROLLER_BUTTON_A },
        { BTN_B, SDL_CONTROLLER_BUTTON_B },
        { BTN_B, SDL_CONTROLLER_BUTTON_X },
        { BTN_CDOWN, SDL_CONTROLLER_BUTTON_Y },
        { BTN_CLEFT, SDL_CONTROLLER_BUTTON_LEFTSHOULDER },
        { BTN_CRIGHT, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER },
        { BTN_CUP, SDL_CONTROLLER_BUTTON_RIGHTSTICK },
        { BTN_L, SDL_CONTROLLER_BUTTON_BACK },
        { BTN_L, SDL_CONTROLLER_BUTTON_TOUCHPAD },
        { BTN_START, SDL_CONTROLLER_BUTTON_START },
        { BTN_DUP, SDL_CONTROLLER_BUTTON_DPAD_UP },
        { BTN_DDOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
        { BTN_DLEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT },
        { BTN_DRIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
    };
    for (const auto& bind : buttons) {
        AddButton(bind.bitmask, std::make_shared<Ship::SDLButtonToButtonMapping>(kPort, bind.bitmask, bind.button));
    }
    AddButton(BTN_Z,
              std::make_shared<Ship::SDLAxisDirectionToButtonMapping>(kPort, BTN_Z, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 1));
    AddButton(BTN_R, std::make_shared<Ship::SDLAxisDirectionToButtonMapping>(kPort, BTN_R,
                                                                             SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 1));
    const struct {
        int32_t stick;
        Ship::Direction direction;
        int32_t axis;
        int32_t sign;
    } axes[] = {
        { Ship::LEFT_STICK, Ship::LEFT, SDL_CONTROLLER_AXIS_LEFTX, -1 },
        { Ship::LEFT_STICK, Ship::RIGHT, SDL_CONTROLLER_AXIS_LEFTX, 1 },
        { Ship::LEFT_STICK, Ship::UP, SDL_CONTROLLER_AXIS_LEFTY, -1 },
        { Ship::LEFT_STICK, Ship::DOWN, SDL_CONTROLLER_AXIS_LEFTY, 1 },
        { Ship::RIGHT_STICK, Ship::LEFT, SDL_CONTROLLER_AXIS_RIGHTX, -1 },
        { Ship::RIGHT_STICK, Ship::RIGHT, SDL_CONTROLLER_AXIS_RIGHTX, 1 },
        { Ship::RIGHT_STICK, Ship::UP, SDL_CONTROLLER_AXIS_RIGHTY, -1 },
        { Ship::RIGHT_STICK, Ship::DOWN, SDL_CONTROLLER_AXIS_RIGHTY, 1 },
    };
    for (const auto& a : axes) {
        AddAxis(a.stick, a.direction,
                std::make_shared<Ship::SDLAxisDirectionToAxisDirectionMapping>(
                    kPort, static_cast<Ship::StickIndex>(a.stick), a.direction, a.axis, a.sign));
    }
    MarkConfigured();
}

// Extras added for the controller scheme when the player had none (removed again by Classic).
constexpr int32_t kExtraRumble = 1;
constexpr int32_t kExtraLed = 2;
constexpr int32_t kExtraGyro = 4;

bool AnyPadHasGyro() {
    for (const auto& [instanceId, gamepad] : Ship::Context::GetRawInstance()
                                                 ->GetControlDeck()
                                                 ->GetConnectedPhysicalDeviceManager()
                                                 ->GetConnectedSDLGamepadsForPort(kPort)) {
        if (SDL_GameControllerHasSensor(gamepad, SDL_SENSOR_GYRO)) {
            return true;
        }
    }
    return false;
}

void UpdateGyroExtra() {
    int32_t extras = CVarGetInteger(CVAR_MODERN("InputBackup.Extras"), 0);
    auto gyro = Pad()->GetGyro();
    const bool want = CVarGetInteger(CVAR_MODERN_INPUT_GYRO, 1) != 0;
    if (want && gyro->GetGyroMapping() == nullptr && AnyPadHasGyro()) {
        auto mapping = std::make_shared<Ship::SDLGyroMapping>(kPort, 1.0f, 0.0f, 0.0f, 0.0f);
        mapping->Recalibrate();
        gyro->SetGyroMapping(mapping);
        mapping->SaveToConfig();
        gyro->SaveGyroMappingIdToConfig();
        extras |= kExtraGyro;
    } else if (!want && (extras & kExtraGyro)) {
        gyro->ClearGyroMapping();
        extras &= ~kExtraGyro;
    }
    CVarSetInteger(CVAR_MODERN("InputBackup.Extras"), extras);
}

void AddGamepadExtras() {
    int32_t extras = 0;
    auto rumble = Pad()->GetRumble();
    if (rumble->GetAllRumbleMappings().empty()) {
        rumble->AddDefaultMappings(Ship::PhysicalDeviceType::SDLGamepad);
        extras |= kExtraRumble;
    }
    auto led = Pad()->GetLED();
    if (led->GetAllLEDMappings().empty()) {
        // Colour from the game: the tunic by default (Settings > Controls > LED).
        auto mapping = std::make_shared<Ship::SDLLEDMapping>(kPort, LED_COLOR_SOURCE_GAME, Color_RGB8{ 255, 255, 255 });
        led->AddLEDMapping(mapping);
        mapping->SaveToConfig();
        led->SaveLEDMappingIdsToConfig();
        extras |= kExtraLed;
    }
    CVarSetInteger(CVAR_MODERN("InputBackup.Extras"), extras);
    UpdateGyroExtra();
}

void RemoveGamepadExtras() {
    const int32_t extras = CVarGetInteger(CVAR_MODERN("InputBackup.Extras"), 0);
    if (extras & kExtraRumble) {
        Pad()->GetRumble()->ClearAllMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
    }
    if (extras & kExtraLed) {
        Pad()->GetLED()->ClearAllMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
    }
    if (extras & kExtraGyro) {
        Pad()->GetGyro()->ClearGyroMapping();
    }
    CVarClear(CVAR_MODERN("InputBackup.Extras"));
}

// --- Devices ----------------------------------------------------------------------------------------------------

Device sLastDevice = Device::Keyboard;
bool sDeviceKnown = false;

Device FamilyOf(SDL_GameController* gamepad) {
    switch (SDL_GameControllerGetType(gamepad)) {
        case SDL_CONTROLLER_TYPE_PS3:
        case SDL_CONTROLLER_TYPE_PS4:
        case SDL_CONTROLLER_TYPE_PS5:
            return Device::PlayStation;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return Device::Nintendo;
        default:
            return Device::Xbox;
    }
}

void UpdateActiveDevice() {
    for (const auto& [instanceId, gamepad] : Ship::Context::GetRawInstance()
                                                 ->GetControlDeck()
                                                 ->GetConnectedPhysicalDeviceManager()
                                                 ->GetConnectedSDLGamepadsForPort(kPort)) {
        bool used = false;
        for (int32_t b = 0; b < SDL_CONTROLLER_BUTTON_MAX && !used; b++) {
            used = SDL_GameControllerGetButton(gamepad, static_cast<SDL_GameControllerButton>(b)) != 0;
        }
        for (int32_t a = 0; a < SDL_CONTROLLER_AXIS_MAX && !used; a++) {
            used = std::abs(SDL_GameControllerGetAxis(gamepad, static_cast<SDL_GameControllerAxis>(a))) > 14000;
        }
        if (used) {
            sLastDevice = FamilyOf(gamepad);
            sDeviceKnown = true;
            return;
        }
    }
    if (!Platform::GameWindowFocused()) {
        return;
    }
    bool keyboard = false;
    for (int32_t k = ImGuiKey_Tab; k <= ImGuiKey_KeypadEqual && !keyboard; k++) {
        keyboard = ImGui::IsKeyDown(static_cast<ImGuiKey>(k));
    }
    const ImGuiIO& io = ImGui::GetIO();
    keyboard = keyboard || io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2] ||
               std::fabs(io.MouseDelta.x) + std::fabs(io.MouseDelta.y) > 2.0f || Wnd()->IsMouseCaptured();
    if (keyboard) {
        sLastDevice = Device::Keyboard;
        sDeviceKnown = true;
    }
}

// --- Mouse pointing in menus --------------------------------------------------------------------------------------

struct HitEntry {
    Hit kind;
    int32_t index;
    ImVec2 min;
    ImVec2 max;
};

std::vector<HitEntry> sHits;
ImVec2 sLastMousePos(-1.0f, -1.0f);

const HitEntry* HitAt(ImVec2 pos) {
    // Last registered wins (drawn on top).
    for (auto it = sHits.rbegin(); it != sHits.rend(); ++it) {
        if (pos.x >= it->min.x && pos.x < it->max.x && pos.y >= it->min.y && pos.y < it->max.y) {
            return &*it;
        }
    }
    return nullptr;
}

void PlaySystemSfx(uint16_t sfxId) {
    Audio_PlaySfxGeneral(sfxId, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultReverb);
}

// Pause cursor writes mirror what the page code does when the stick moves the cursor there (z_kaleido_*.c).
// Returns true when the selection changed.
bool SelectPause(PauseContext* pauseCtx, const HitEntry& hit) {
    const bool songShown = hit.kind == Hit::PauseQuest && pauseCtx->unk_1E4 == 8;
    if (pauseCtx->state != 6 || (pauseCtx->unk_1E4 != 0 && !songShown)) {
        return false;
    }
    switch (hit.kind) {
        case Hit::PauseItem: {
            const int slot = hit.index;
            if (pauseCtx->pageIndex != PAUSE_ITEM || slot < 0 || slot >= 24 ||
                gSaveContext.inventory.items[slot] == ITEM_NONE) {
                return false;
            }
            if (pauseCtx->cursorSpecialPos == 0 && pauseCtx->cursorPoint[PAUSE_ITEM] == slot) {
                return false;
            }
            pauseCtx->cursorSpecialPos = 0;
            pauseCtx->nameDisplayTimer = 0;
            pauseCtx->cursorPoint[PAUSE_ITEM] = slot;
            pauseCtx->cursorX[PAUSE_ITEM] = slot % 6;
            pauseCtx->cursorY[PAUSE_ITEM] = slot / 6;
            pauseCtx->cursorSlot[PAUSE_ITEM] = slot;
            pauseCtx->cursorItem[PAUSE_ITEM] = gSaveContext.inventory.items[slot];
            return true;
        }
        case Hit::PauseEquip: {
            const int col = hit.index % 4;
            const int row = hit.index / 4;
            if (pauseCtx->pageIndex != PAUSE_EQUIP) {
                return false;
            }
            if (pauseCtx->cursorSpecialPos == 0 && pauseCtx->cursorX[PAUSE_EQUIP] == col &&
                pauseCtx->cursorY[PAUSE_EQUIP] == row) {
                return false;
            }
            pauseCtx->cursorSpecialPos = 0;
            pauseCtx->nameDisplayTimer = 0;
            pauseCtx->cursorX[PAUSE_EQUIP] = col;
            pauseCtx->cursorY[PAUSE_EQUIP] = row;
            pauseCtx->cursorPoint[PAUSE_EQUIP] = col + row * 4;
            return true;
        }
        case Hit::PauseQuest: {
            const int point = hit.index;
            if (pauseCtx->pageIndex != PAUSE_QUEST) {
                return false;
            }
            if (pauseCtx->cursorSpecialPos == 0 && pauseCtx->cursorPoint[PAUSE_QUEST] == point) {
                return false;
            }
            int16_t item = PAUSE_ITEM_NONE;
            if (point == 0x18) {
                item = (gSaveContext.inventory.questItems & 0xF0000000) != 0 ? 0x72 : PAUSE_ITEM_NONE;
            } else if (CHECK_QUEST_ITEM(point)) {
                item = point < 6 ? point + 0x66 : point < 0x12 ? point + 0x54 : point + 0x5A;
            }
            pauseCtx->cursorSpecialPos = 0;
            pauseCtx->nameDisplayTimer = 0;
            pauseCtx->unk_1E4 = 0;
            pauseCtx->cursorPoint[PAUSE_QUEST] = point;
            pauseCtx->cursorSlot[PAUSE_QUEST] = point;
            pauseCtx->cursorItem[PAUSE_QUEST] = item;
            return true;
        }
        default:
            return false;
    }
}

bool SelectPrompt(PauseContext* pauseCtx, const HitEntry& hit) {
    if (hit.kind != Hit::PromptChoice || pauseCtx->promptChoice == hit.index) {
        return false;
    }
    pauseCtx->promptChoice = static_cast<int16_t>(hit.index);
    return true;
}

// Rows of a 2/3-choice message, from the positions Message_HandleChoiceSelection draws the arrow at.
bool SelectMessageChoice(MessageContext* msgCtx, ImVec2 mouse) {
    Layout::Rect image;
    if (!Overlay::ComputeGameImage(&image) || image.h <= 0.0f) {
        return false;
    }
    const float scale = image.h / 240.0f;
    const Layout::Point origin = Layout::N64ToScreen(image, 0.0f, 0.0f);
    const float x = (mouse.x - origin.x) / scale;
    const float y = (mouse.y - origin.y) / scale;
    if (x < R_TEXTBOX_X || x > R_TEXTBOX_X + R_TEXTBOX_WIDTH) {
        return false;
    }
    const int count = msgCtx->textboxEndType == TEXTBOX_ENDTYPE_2_CHOICE ? 2 : 3;
    const int first = count == 2 ? 1 : 0;
    for (int i = 0; i < count; i++) {
        const float top = R_TEXT_CHOICE_YPOS(first + i) - 3.0f;
        if (y >= top && y < top + 16.0f) {
            if (msgCtx->choiceIndex != i) {
                msgCtx->choiceIndex = static_cast<u8>(i);
                return true;
            }
            return false;
        }
    }
    return false;
}

// What the cursor of the original equipment page can stand on
bool EquipmentOwned(int row, int col) {
    if (col > 0) {
        const bool broken = row == 0 && col == 3 && (gBitFlags[3] & gSaveContext.inventory.equipment) != 0;
        return broken || (gBitFlags[row * 4 + col - 1] & gSaveContext.inventory.equipment) != 0;
    }
    static constexpr int kUpgrades[4] = { UPG_BULLET_BAG, UPG_BOMB_BAG, UPG_STRENGTH, UPG_SCALE };
    return CUR_UPG_VALUE(kUpgrades[row]) != 0 ||
           (row == 0 && LINK_AGE_IN_YEARS != YEARS_CHILD && CUR_UPG_VALUE(UPG_QUIVER) != 0);
}

// The Nintendo 64 pause pages: the areas to click are where the game drew its items (KaleidoScope_InitVertices), seen
// from the pause camera. Only for the page in front, at rest.
void AddOriginalPauseHits(const PauseContext* pauseCtx) {
    Layout::Rect image;
    if (Pause::IsActive() || pauseCtx->state != 6 || (pauseCtx->unk_1E4 != 0 && pauseCtx->unk_1E4 != 8) ||
        !Overlay::ComputeGameImage(&image)) {
        return;
    }
    const float eye = std::sqrt(pauseCtx->eye.x * pauseCtx->eye.x + pauseCtx->eye.z * pauseCtx->eye.z);
    const float distance = eye + WREG(3) / 100.0f;
    if (distance < 1.0f || pauseCtx->view.fovy < 1.0f) {
        return;
    }
    const float focal = SCREEN_HEIGHT * 0.5f / std::tan(pauseCtx->view.fovy * 0.5f * 3.14159265f / 180.0f);
    const float scale = 0.78f * focal / distance;
    const auto add = [&](Hit kind, int32_t index, float left, float top, float right, float bottom) {
        const Layout::Point a = Layout::N64ToScreen(image, SCREEN_WIDTH * 0.5f + left * scale,
                                                    SCREEN_HEIGHT * 0.5f - top * scale);
        const Layout::Point b = Layout::N64ToScreen(image, SCREEN_WIDTH * 0.5f + right * scale,
                                                    SCREEN_HEIGHT * 0.5f - bottom * scale);
        sHits.push_back({ kind, index, ImVec2(a.x, a.y), ImVec2(b.x, b.y) });
    };
    const auto addAll = [&](Hit kind, const Vtx* vtx, int count) {
        for (int i = 0; vtx != nullptr && i < count; i++) {
            if (kind == Hit::PauseEquip && !EquipmentOwned(i / 4, i % 4)) {
                continue;
            }
            const Vtx* v = vtx + i * 4;
            add(kind, i, v[0].v.ob[0], v[0].v.ob[1], v[3].v.ob[0], v[3].v.ob[1]);
        }
    };
    add(Hit::PauseZ, 0, -132.0f, 26.0f, -106.0f, -22.0f);
    add(Hit::PauseR, 0, 106.0f, 26.0f, 132.0f, -22.0f);
    switch (pauseCtx->pageIndex) {
        case PAUSE_ITEM:
            addAll(Hit::PauseItem, pauseCtx->itemVtx, 24);
            break;
        case PAUSE_EQUIP:
            addAll(Hit::PauseEquip, pauseCtx->equipVtx, 16);
            break;
        case PAUSE_QUEST:
            addAll(Hit::PauseQuest, pauseCtx->questVtx, 25);
            break;
        default:
            break;
    }
}

// --- Per-frame state ----------------------------------------------------------------------------------------------

enum class Ctx { Play, Title, Pause, Choice, Message, Ocarina, FileSelect, OtherMenu };

Ctx CurrentContext() {
    if (gPlayState == nullptr) {
        return FileSelect::IsActive() ? Ctx::FileSelect : Ctx::OtherMenu;
    }
    if (gSaveContext.gameMode == GAMEMODE_TITLE_SCREEN) {
        return Ctx::Title;
    }
    const PauseContext* pauseCtx = &gPlayState->pauseCtx;
    if (pauseCtx->state != 0 || pauseCtx->debugState != 0) {
        return Ctx::Pause;
    }
    const MessageContext* msgCtx = &gPlayState->msgCtx;
    if (msgCtx->msgMode != MSGMODE_NONE) {
        if (msgCtx->textBoxType == TEXTBOX_TYPE_OCARINA ||
            (msgCtx->msgMode >= MSGMODE_OCARINA_STARTING && msgCtx->msgMode <= MSGMODE_FROGS_WAITING)) {
            return Ctx::Ocarina;
        }
        if (msgCtx->msgMode == MSGMODE_TEXT_DONE && (msgCtx->textboxEndType == TEXTBOX_ENDTYPE_2_CHOICE ||
                                                     msgCtx->textboxEndType == TEXTBOX_ENDTYPE_3_CHOICE)) {
            return Ctx::Choice;
        }
        return Ctx::Message;
    }
    return Ctx::Play;
}

bool IsMenuContext(Ctx ctx) {
    return ctx == Ctx::Pause || ctx == Ctx::Choice || ctx == Ctx::FileSelect || ctx == Ctx::OtherMenu ||
           ctx == Ctx::Title;
}

// Item button of a held bow, slingshot, hookshot or boomerang: clicking fires it like pressing that button again.
CONTROLLERBUTTONS_T HeldRangedItemButton() {
    static const CONTROLLERBUTTONS_T kItemButtons[] = { BTN_B,   BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT,
                                                        BTN_DUP, BTN_DDOWN, BTN_DLEFT, BTN_DRIGHT };
    Player* player = GET_PLAYER(gPlayState);
    if (player == nullptr) {
        return 0;
    }
    const s8 action = player->heldItemAction;
    const bool ranged = (action >= PLAYER_IA_BOW && action <= PLAYER_IA_LONGSHOT) || action == PLAYER_IA_BOOMERANG;
    if (!ranged || player->heldItemButton <= 0 || player->heldItemButton >= ARRAY_COUNT(kItemButtons)) {
        return 0;
    }
    return kItemButtons[player->heldItemButton];
}

// Buttons a mouse button stands for, decided when it goes down and kept until it is released (so a click that
// starts in play and ends in a message box does not turn into a confirm).
struct MouseButtonState {
    bool down = false;
    CONTROLLERBUTTONS_T bits = 0;
};
MouseButtonState sLeft, sRight, sMiddle;

// One-frame presses (page switches by wheel or tab click), each followed by a released frame.
std::vector<CONTROLLERBUTTONS_T> sPulses;
bool sPulseReleased = false;
int32_t sPendingPageSteps = 0; // > 0: R presses still to send, < 0: Z presses

bool sLastWantCapture = false;
bool sCapturedByUs = false;

// Like ControlDeck::MouseGameInputBlocked, but the OOT Modern overlays count as the game image: libultraship
// drops their NoMouseInputs flag while the cursor is free, so ImGui reports them as hovered.
// Clicks only reach the window under the pointer, so no focus check here (unlike the capture below).
bool MouseBlocked() {
    const ImGuiWindow* hovered = ImGui::GetCurrentContext()->HoveredWindow;
    if (hovered == nullptr) {
        return true;
    }
    hovered = hovered->RootWindow != nullptr ? hovered->RootWindow : hovered;
    if (hovered->ID == Wnd()->GetGui()->GetMainGameWindowID()) {
        return false;
    }
    return strncmp(hovered->Name, "OOT Modern", 10) != 0;
}

void UpdateCapture(Ctx ctx, bool mkScheme) {
    auto window = Wnd();
    auto gui = window->GetGui();
    if (gui == nullptr || gui->GetMenuOrMenubarVisible() || !Platform::GameWindowFocused()) {
        // libultraship releases the mouse for its menus; never grab it for another application, and give it back
        // when the player switches away (a clipped cursor would stay stuck in the game window).
        if (sCapturedByUs && window->IsMouseCaptured() && !Platform::GameWindowFocused()) {
            window->SetMouseCapture(false);
        }
        sCapturedByUs = false;
        sLastWantCapture = false;
        return;
    }
    if (!mkScheme) {
        if (sCapturedByUs && window->IsMouseCaptured()) {
            window->SetMouseCapture(false);
        }
        sCapturedByUs = false;
        sLastWantCapture = false;
        return;
    }
    const bool pointer = CVarGetInteger(CVAR_MODERN_INPUT_POINTER, 1) != 0;
    const bool menu = IsMenuContext(ctx) && pointer;
    if (menu) {
        // Always a free cursor in menus.
        if (window->IsMouseCaptured()) {
            window->SetMouseCapture(false);
        }
        sLastWantCapture = false;
        return;
    }
    const bool want = gPlayState != nullptr && ctx != Ctx::Title;
    // Only on changes, so F2 (libultraship's capture toggle) still frees the mouse until the next change.
    if (want != sLastWantCapture) {
        if (want && !window->IsMouseCaptured()) {
            window->SetMouseCapture(true);
            sCapturedByUs = true;
        }
        sLastWantCapture = want;
    }
}

CONTROLLERBUTTONS_T BitsForPress(Ctx ctx, int button, const HitEntry* hit) {
    // button: 0 left, 1 right, 2 middle
    switch (ctx) {
        case Ctx::Play: {
            const CONTROLLERBUTTONS_T item = HeldRangedItemButton();
            if (button == 0) {
                return item != 0 ? item : BTN_B;
            }
            if (button == 1) {
                return item != 0 ? BTN_B : BTN_Z;
            }
            return BTN_CUP;
        }
        case Ctx::Message:
        case Ctx::Choice:
            return button == 0 ? BTN_A : button == 1 ? BTN_B : 0;
        case Ctx::Title:
            return button == 0 ? BTN_START : 0;
        case Ctx::Pause: {
            const PauseContext* pauseCtx = &gPlayState->pauseCtx;
            if (button == 1) {
                // While the pages appear and leave too: the keys shown beside "Save" and "Close" stay the same
                const bool pages = (pauseCtx->state >= 4 && pauseCtx->state <= 6) || pauseCtx->state == 0x12;
                return pages ? BTN_START : BTN_B;
            }
            if (button != 0) {
                return 0;
            }
            if (hit == nullptr) {
                // Nothing to click on this page or question of the Nintendo 64 pause: the button confirms
                return sHits.empty() ? BTN_A : 0;
            }
            switch (hit->kind) {
                case Hit::PauseZ:
                    return BTN_Z;
                case Hit::PauseR:
                    return BTN_R;
                case Hit::PausePage: {
                    if (pauseCtx->state != 6 || pauseCtx->unk_1E4 != 0) {
                        return 0;
                    }
                    const int steps = (hit->index - pauseCtx->pageIndex + 4) % 4;
                    if (steps == 2) {
                        sPendingPageSteps = 1; // the second step once the first switch has finished
                    }
                    return steps == 0 ? 0 : steps == 3 ? BTN_Z : BTN_R;
                }
                default:
                    return BTN_A;
            }
        }
        case Ctx::FileSelect:
            if (button == 0 && hit != nullptr && hit->kind == Hit::FileBack) {
                return BTN_B;
            }
            return button == 0 ? (hit != nullptr ? BTN_A : 0) : button == 1 ? BTN_B : 0;
        case Ctx::OtherMenu:
            return button == 0 ? BTN_A : button == 1 ? BTN_B : 0;
        case Ctx::Ocarina:
        default:
            return 0;
    }
}

// --- Typing the name of a file ------------------------------------------------------------------------------------

std::deque<uint32_t> sTyped;
bool sNameByArrows = false; // the cursor of the name keyboard was moved with the arrow keys

// The computer keyboard writes the name: its keys are letters, not the buttons they stand for in play.
bool IsTypingName(const FileChooseContext* fc = nullptr) {
    return gPlayState == nullptr && GetAppliedScheme() == Scheme::MouseKeyboard && FileSelect::IsNameEntry(fc) &&
           !Wnd()->GetGui()->GetMenuOrMenubarVisible() && !ImGui::GetIO().WantTextInput;
}

// Moves the cursor of the original keyboard to a letter (0..64).
void PointAtNameKey(FileChooseContext* fc, int32_t index) {
    fc->kbdX = static_cast<s16>(index % 13);
    fc->kbdY = static_cast<s16>(index / 13);
    fc->charIndex = static_cast<s16>(index);
}

void PointAtNameButton(FileChooseContext* fc, int32_t button) {
    fc->kbdX = static_cast<s16>(button);
    fc->kbdY = 5;
}

// One typed letter per game frame, as if its key had been chosen on the original keyboard.
void ApplyTyping(FileChooseContext* fc, ::Input* input) {
    if (!IsTypingName(fc) || sTyped.empty()) {
        return;
    }
    const uint32_t c = sTyped.front();
    sTyped.pop_front();
    if (c == '\r') {
        if (!sNameByArrows) {
            PointAtNameButton(fc, FS_KBD_BTN_END);
        }
        input->press.button |= BTN_A;
        return;
    }
    if (c == '\b') {
        if (fc->newFileNameCharCount > 0) {
            input->press.button |= BTN_B;
        }
        return;
    }
    const int32_t key = FileSelect::NameKeyFor(c);
    if (key < 0) {
        return;
    }
    if (FileSelect::IsNameFull(fc)) {
        PlaySystemSfx(NA_SE_SY_FSEL_ERROR);
        return;
    }
    sNameByArrows = false;
    PointAtNameKey(fc, key);
    input->press.button |= BTN_A;
}

// The arrow keys are the D-pad, which the menus of the game ignore: there they move the cursor like the stick.
void ArrowsToStick(OSContPad* pad) {
    if (!Platform::GameWindowFocused() || Wnd()->GetGui()->GetMenuOrMenubarVisible()) {
        return;
    }
    const int x = ImGui::IsKeyDown(ImGuiKey_RightArrow) - ImGui::IsKeyDown(ImGuiKey_LeftArrow);
    const int y = ImGui::IsKeyDown(ImGuiKey_UpArrow) - ImGui::IsKeyDown(ImGuiKey_DownArrow);
    if (x == 0 && y == 0) {
        return;
    }
    pad->button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
    pad->stick_x = static_cast<int8_t>(x * 80);
    pad->stick_y = static_cast<int8_t>(y * 80);
}

void ProcessPads(OSContPad* pads) {
    // A scheme chosen outside the menu (configuration file, restore defaults) is applied once everything is up.
    static bool sSchemeChecked = false;
    if (!sSchemeChecked) {
        sSchemeChecked = true;
        const int32_t wanted = CVarGetInteger(CVAR_MODERN_INPUT_SCHEME, 0);
        if (wanted != static_cast<int32_t>(GetAppliedScheme()) && wanted >= 0 &&
            wanted <= static_cast<int32_t>(Scheme::Controller)) {
            ApplyScheme(static_cast<Scheme>(wanted));
        }
    }
    const Scheme scheme = GetAppliedScheme();
    UpdateActiveDevice();
    const Ctx ctx = CurrentContext();
    UpdateCapture(ctx, scheme == Scheme::MouseKeyboard);
    if (scheme != Scheme::MouseKeyboard) {
        sLeft = sRight = sMiddle = MouseButtonState();
        sPulses.clear();
        sPendingPageSteps = 0;
        return;
    }
    OSContPad* pad = &pads[kPort];
    auto window = Wnd();
    const bool blocked = MouseBlocked();
    const bool pointer = PointerActive();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool moved = std::fabs(mouse.x - sLastMousePos.x) + std::fabs(mouse.y - sLastMousePos.y) > 0.5f;
    sLastMousePos = mouse;
    if (ctx == Ctx::Pause && pointer && !Pause::IsActive()) {
        sHits.clear();
        AddOriginalPauseHits(&gPlayState->pauseCtx);
    }
    const HitEntry* hit = pointer && !blocked ? HitAt(mouse) : nullptr;

    // Hover: the menu cursor follows the mouse (file select is applied in its own hook, see RegisterModernInput).
    if (pointer && !blocked && gPlayState != nullptr) {
        if (ctx == Ctx::Pause && hit != nullptr && moved) {
            PauseContext* pauseCtx = &gPlayState->pauseCtx;
            if (SelectPause(pauseCtx, *hit) || SelectPrompt(pauseCtx, *hit)) {
                PlaySystemSfx(NA_SE_SY_CURSOR);
            }
        } else if (ctx == Ctx::Choice && moved) {
            if (SelectMessageChoice(&gPlayState->msgCtx, mouse)) {
                PlaySystemSfx(NA_SE_SY_CURSOR);
            }
        }
    }

    if (IsTypingName() && ActiveDevice() == Device::Keyboard) {
        pad->button = 0;
        pad->stick_x = pad->stick_y = 0;
        sNameByArrows = sNameByArrows || ImGui::IsKeyDown(ImGuiKey_LeftArrow) ||
                        ImGui::IsKeyDown(ImGuiKey_RightArrow) || ImGui::IsKeyDown(ImGuiKey_UpArrow) ||
                        ImGui::IsKeyDown(ImGuiKey_DownArrow);
    }
    if (ctx == Ctx::FileSelect || ctx == Ctx::OtherMenu || ctx == Ctx::Choice) {
        ArrowsToStick(pad);
    }

    // Mouse buttons
    MouseButtonState* states[3] = { &sLeft, &sRight, &sMiddle };
    const Ship::MouseBtn ids[3] = { Ship::LUS_MOUSE_BTN_LEFT, Ship::LUS_MOUSE_BTN_RIGHT, Ship::LUS_MOUSE_BTN_MIDDLE };
    for (int i = 0; i < 3; i++) {
        const bool down = !blocked && window->GetMouseState(ids[i]);
        if (down && !states[i]->down) {
            CONTROLLERBUTTONS_T bits = BitsForPress(ctx, i, hit);
            // A click on a pause entry that was not selected yet only selects it (the next click confirms).
            if (ctx == Ctx::Pause && i == 0 && hit != nullptr && bits == BTN_A) {
                PauseContext* pauseCtx = &gPlayState->pauseCtx;
                if (SelectPause(pauseCtx, *hit) || SelectPrompt(pauseCtx, *hit)) {
                    PlaySystemSfx(NA_SE_SY_CURSOR);
                    bits = 0;
                }
            } else if (ctx == Ctx::Choice && i == 0 && SelectMessageChoice(&gPlayState->msgCtx, mouse)) {
                PlaySystemSfx(NA_SE_SY_CURSOR);
                bits = 0;
            }
            states[i]->bits = bits;
        } else if (!down) {
            states[i]->bits = 0;
        }
        states[i]->down = down;
        pad->button |= states[i]->bits;
    }

    // Wheel in the pause menu: previous/next page.
    if (ctx == Ctx::Pause && !blocked && gPlayState->pauseCtx.state == 6) {
        const float wheel = Ship::WheelHandler::GetInstance()->GetCoords().y;
        if (wheel > 0.0f) {
            sPulses.push_back(BTN_Z);
        } else if (wheel < 0.0f) {
            sPulses.push_back(BTN_R);
        }
    }
    if (ctx == Ctx::Pause && sPendingPageSteps != 0 && gPlayState->pauseCtx.state == 6 &&
        gPlayState->pauseCtx.unk_1E4 == 0 && sPulses.empty() && !sLeft.down) {
        sPulses.push_back(sPendingPageSteps > 0 ? BTN_R : BTN_Z);
        sPendingPageSteps = 0;
    }
    if (ctx != Ctx::Pause) {
        sPulses.clear();
        sPendingPageSteps = 0;
    }
    if (!sPulses.empty()) {
        if (!sPulseReleased) {
            pad->button |= sPulses.front();
            sPulseReleased = true;
        } else {
            sPulses.erase(sPulses.begin());
            sPulseReleased = false;
        }
    }

    // QA only (not in the menu): log what the mouse does, once per change.
    if (CVarGetInteger(CVAR_MODERN("Input.Debug"), 0)) {
        static std::string sLast;
        const ImGuiWindow* hovered = ImGui::GetCurrentContext()->HoveredWindow;
        char line[256];
        snprintf(line, sizeof(line),
                 "ModernInput ctx=%d blocked=%d pointer=%d captured=%d mouse=%.0f,%.0f hit=%d/%d hits=%zu "
                 "buttons=%d%d%d bits=%04X hovered=%s",
                 static_cast<int>(ctx), blocked, pointer, window->IsMouseCaptured(), mouse.x, mouse.y,
                 hit != nullptr ? static_cast<int>(hit->kind) : -1, hit != nullptr ? hit->index : -1, sHits.size(),
                 sLeft.down, sRight.down, sMiddle.down, pad->button, hovered != nullptr ? hovered->Name : "none");
        if (sLast != line) {
            sLast = line;
            SPDLOG_INFO("{}", line);
        }
    }

    // Walk: Left Ctrl makes the keyboard stick a gentle tilt, like holding an analog stick halfway.
    if (ctx == Ctx::Play && Platform::GameWindowFocused() && ImGui::IsKeyDown(ImGuiKey_LeftCtrl)) {
        pad->stick_x = static_cast<int8_t>(pad->stick_x * 0.45f);
        pad->stick_y = static_cast<int8_t>(pad->stick_y * 0.45f);
    }
}

// File select: the mouse moves the cursor of the original menu before FileChoose reads the buttons.
void ApplyFileSelectPointer(FileChooseContext* fc, ::Input* input) {
    static ImVec2 sPointer(-1.0f, -1.0f);
    if (!PointerActive() || MouseBlocked()) {
        return;
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool moved = std::fabs(mouse.x - sPointer.x) + std::fabs(mouse.y - sPointer.y) > 0.5f;
    sPointer = mouse;
    const HitEntry* hit = HitAt(mouse);
    if (hit == nullptr) {
        return;
    }
    // A resting pointer leaves the cursor to the keys
    const bool clicked = (input->press.button & sLeft.bits & BTN_A) != 0;
    if (!moved && !clicked) {
        return;
    }
    const bool config = fc->menuMode == FS_MENU_MODE_CONFIG;
    const s16 mode = fc->configMode;
    const s16 index = static_cast<s16>(hit->index);
    bool changed = false;
    const auto point = [&changed](s16& cursor, s16 value) {
        changed = cursor != value;
        cursor = value;
    };
    switch (hit->kind) {
        case Hit::FileCard:
        case Hit::FileButton:
            if (config && (mode == CM_MAIN_MENU || mode == CM_SELECT_COPY_SOURCE || mode == CM_SELECT_COPY_DEST ||
                           mode == CM_ERASE_SELECT)) {
                point(fc->buttonIndex, index);
            }
            break;
        case Hit::FileConfirm:
            if (config && (mode == CM_COPY_CONFIRM || mode == CM_ERASE_CONFIRM)) {
                point(fc->buttonIndex, index);
            } else if (fc->menuMode == FS_MENU_MODE_SELECT && fc->selectMode == SM_CONFIRM_FILE) {
                point(fc->confirmButtonIndex, index);
            }
            break;
        case Hit::FileQuest:
            if (config && mode == CM_QUEST_MENU && fc->questType[fc->buttonIndex] != hit->index) {
                fc->questType[fc->buttonIndex] = static_cast<s8>(hit->index);
                GameInteractor_ExecuteOnUpdateFileQuestSelection(static_cast<uint8_t>(hit->index));
                changed = true;
            }
            break;
        // A click on a letter writes it at once, also when the pointer had not selected it yet
        case Hit::FileKey:
            if (config && mode == CM_NAME_ENTRY && (fc->kbdY == 5 || fc->charIndex != index)) {
                PointAtNameKey(fc, index);
                sNameByArrows = false;
                PlaySystemSfx(NA_SE_SY_FSEL_CURSOR);
            }
            return;
        case Hit::FileKeyButton:
            if (config && mode == CM_NAME_ENTRY && (fc->kbdY != 5 || fc->kbdX != index)) {
                PointAtNameButton(fc, index);
                sNameByArrows = false;
                PlaySystemSfx(NA_SE_SY_FSEL_CURSOR);
            }
            return;
        case Hit::FileOptionRow:
        case Hit::FileOption:
            if (config && mode == CM_OPTIONS_MENU) {
                const int32_t row = hit->kind == Hit::FileOption ? hit->index / 8 : hit->index;
                uint8_t* current = FileSelect::OptionsRow();
                changed = *current != row;
                *current = static_cast<uint8_t>(row);
                if (clicked) {
                    if (hit->kind == Hit::FileOption && FileSelect::OptionsValue(row) != hit->index % 8) {
                        FileSelect::SetOptionsValue(row, hit->index % 8);
                        changed = true;
                    }
                    // The button would move to the next row
                    input->press.button &= ~BTN_A;
                }
            }
            break;
        default:
            return;
    }
    if (changed) {
        PlaySystemSfx(NA_SE_SY_FSEL_CURSOR);
        // A click on an entry that was not selected yet only selects it.
        input->press.button &= ~BTN_A;
    }
}

void OnFileSelectInput(void* gameState) {
    if (GetAppliedScheme() != Scheme::MouseKeyboard) {
        return;
    }
    FileChooseContext* fc = static_cast<FileChooseContext*>(gameState);
    ::Input* input = &fc->state.input[0];
    // The mouse goes back from the name at once; the button would erase a letter at a time
    if (FileSelect::IsNameEntry(fc) && (input->press.button & (sLeft.bits | sRight.bits) & BTN_B) != 0) {
        FileSelect::ClearName(fc);
    }
    ApplyTyping(fc, input);
    ApplyFileSelectPointer(fc, input);
}

void RegisterModernInput() {
    COND_HOOK(OnFileChooseMain, true, OnFileSelectInput);
}

static RegisterShipInitFunc initFunc(RegisterModernInput, {});

} // namespace

Scheme GetAppliedScheme() {
    switch (CVarGetInteger(CVAR_MODERN_INPUT_APPLIED, 0)) {
        case static_cast<int32_t>(Scheme::MouseKeyboard):
            return Scheme::MouseKeyboard;
        case static_cast<int32_t>(Scheme::Controller):
            return Scheme::Controller;
        default:
            return Scheme::Classic;
    }
}

void ApplyScheme(Scheme scheme) {
    const Scheme applied = GetAppliedScheme();
    if (applied == scheme) {
        if (scheme != Scheme::Classic) {
            ApplyCameraOptions();
        }
        CVarSetInteger(CVAR_MODERN_INPUT_SCHEME, static_cast<int32_t>(scheme));
        return;
    }
    // Undo the previous scheme first, so the backups always hold the player's own setup.
    if (applied == Scheme::MouseKeyboard) {
        RestoreSet(DeviceSet::KeyboardMouse);
        if (sCapturedByUs && Wnd()->IsMouseCaptured()) {
            Wnd()->SetMouseCapture(false);
        }
        sCapturedByUs = false;
    } else if (applied == Scheme::Controller) {
        RestoreSet(DeviceSet::Gamepad);
        RemoveGamepadExtras();
    }
    if (applied != Scheme::Classic) {
        RestoreOptions();
    }

    if (scheme == Scheme::MouseKeyboard) {
        BackupOptions();
        BackupAndClear(DeviceSet::KeyboardMouse);
        AddKeyboardLayout();
        WriteSchemeOptions(scheme);
    } else if (scheme == Scheme::Controller) {
        BackupOptions();
        BackupAndClear(DeviceSet::Gamepad);
        AddGamepadLayout();
        AddGamepadExtras();
        WriteSchemeOptions(scheme);
    }
    sLastWantCapture = false;
    CVarSetInteger(CVAR_MODERN_INPUT_APPLIED, static_cast<int32_t>(scheme));
    CVarSetInteger(CVAR_MODERN_INPUT_SCHEME, static_cast<int32_t>(scheme));
    RefreshOptions();
    Ship::Context::GetRawInstance()->GetConsoleVariables()->Save();
}

void ApplyCameraOptions() {
    const Scheme scheme = GetAppliedScheme();
    if (scheme == Scheme::Classic) {
        return;
    }
    WriteCameraOptions(scheme);
    if (scheme == Scheme::Controller) {
        UpdateGyroExtra();
    }
    RefreshOptions();
}

Device ActiveDevice() {
    if (!sDeviceKnown) {
        const char* name = nullptr;
        Device family = Device::Keyboard;
        if (GetAppliedScheme() != Scheme::MouseKeyboard && ConnectedPad(&name, &family)) {
            return family;
        }
        return Device::Keyboard;
    }
    return sLastDevice;
}

PromptStyle ResolvedPromptStyle() {
    const int32_t setting = CVarGetInteger(CVAR_MODERN_INPUT_PROMPTS, static_cast<int32_t>(PromptStyle::Auto));
    if (setting > static_cast<int32_t>(PromptStyle::Auto) && setting <= static_cast<int32_t>(PromptStyle::N64)) {
        return static_cast<PromptStyle>(setting);
    }
    switch (ActiveDevice()) {
        case Device::Xbox:
            return PromptStyle::Xbox;
        case Device::PlayStation:
            return PromptStyle::PlayStation;
        case Device::Nintendo:
            return PromptStyle::Nintendo;
        default:
            return PromptStyle::Keyboard;
    }
}

bool ConnectedPad(const char** name, Device* family) {
    for (const auto& [instanceId, gamepad] : Ship::Context::GetRawInstance()
                                                 ->GetControlDeck()
                                                 ->GetConnectedPhysicalDeviceManager()
                                                 ->GetConnectedSDLGamepadsForPort(kPort)) {
        if (name != nullptr) {
            *name = SDL_GameControllerName(gamepad);
        }
        if (family != nullptr) {
            *family = FamilyOf(gamepad);
        }
        return true;
    }
    return false;
}

void BeginHits() {
    sHits.clear();
}

void AddHit(Hit kind, int32_t index, const ImVec2& min, const ImVec2& max) {
    if (GetAppliedScheme() != Scheme::MouseKeyboard) {
        return;
    }
    sHits.push_back({ kind, index, min, max });
}

void CollectTyping() {
    if (!IsTypingName()) {
        sTyped.clear();
        sNameByArrows = false;
        return;
    }
    for (const ImWchar c : ImGui::GetIO().InputQueueCharacters) {
        if (sTyped.size() < 32) {
            sTyped.push_back(c);
        }
    }
}

int32_t MouseButtonFor(uint32_t bitmask) {
    if (GetAppliedScheme() != Scheme::MouseKeyboard) {
        return -1;
    }
    const Ctx ctx = CurrentContext();
    for (int32_t button = 0; button < 3; button++) {
        // A click on a menu entry confirms it: prompts for A show the left button wherever entries are clickable.
        const HitEntry entry = { Hit::PauseItem, 0, ImVec2(), ImVec2() };
        const bool menu = ctx == Ctx::Pause || ctx == Ctx::FileSelect;
        if (BitsForPress(ctx, button, menu ? &entry : nullptr) & bitmask) {
            return button;
        }
    }
    return -1;
}

bool PointerActive() {
    return GetAppliedScheme() == Scheme::MouseKeyboard && CVarGetInteger(CVAR_MODERN_INPUT_POINTER, 1) != 0 &&
           !Wnd()->IsMouseCaptured();
}

} // namespace Modern::Input

extern "C" void ModernInput_ProcessPads(void* pads) {
    Modern::Input::ProcessPads(static_cast<OSContPad*>(pads));
}
