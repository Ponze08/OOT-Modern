#include "ModernGlyphs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <imgui.h>
#include <SDL2/SDL.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <libultraship/libultra/controller.h>
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/controller/controldeck/ControlDeck.h>
#include <ship/controller/controldevice/controller/Controller.h>

#include "ModernFonts.h"
#include "ModernInput.h"
#include "ModernStrings.h"
#include "ModernTheme.h"

namespace Modern::Glyphs {

namespace {

using Input::PromptStyle;

struct Binding {
    enum Kind : uint8_t { None, Key, Mouse, PadButton, PadAxis } kind = None;
    int32_t code = 0; // scancode, mouse button, SDL button or SDL axis
    int32_t sign = 0; // axis half
};

constexpr Theme::Rgb kCapFill = { 0x1E, 0x24, 0x2A };
constexpr Theme::Rgb kCapEdge = { 0xD8, 0xDC, 0xE0 };

CONTROLLERBUTTONS_T Bit(Button button) {
    switch (button) {
        case Button::A:
            return BTN_A;
        case Button::B:
            return BTN_B;
        case Button::Z:
            return BTN_Z;
        case Button::R:
            return BTN_R;
        case Button::L:
            return BTN_L;
        case Button::Start:
            return BTN_START;
        case Button::CUp:
            return BTN_CUP;
        case Button::CDown:
            return BTN_CDOWN;
        case Button::CLeft:
            return BTN_CLEFT;
        case Button::CRight:
            return BTN_CRIGHT;
        case Button::DUp:
            return BTN_DUP;
        case Button::DDown:
            return BTN_DDOWN;
        case Button::DLeft:
            return BTN_DLEFT;
        case Button::DRight:
            return BTN_DRIGHT;
        default:
            return 0;
    }
}

std::vector<std::string> SortedIds(CONTROLLERBUTTONS_T bitmask) {
    std::vector<std::string> ids;
    auto pad = Ship::Context::GetRawInstance()->GetControlDeck()->GetControllerByPort(0);
    auto buttons = pad->GetAllButtons();
    auto it = buttons.find(bitmask);
    if (it == buttons.end() || it->second == nullptr) {
        return ids;
    }
    for (auto& [id, mapping] : it->second->GetAllButtonMappings()) {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

// Keys the Modern layouts use, most telling first (E before Space for A, Tab before Enter for Start...).
int KeyRank(int scancode) {
    static const int kOrder[] = { 18 /*E*/, 16 /*Q*/, 2, 3, 4, 5, 33 /*F*/, 44 /*Z*/, 50 /*M*/, 42 /*Shift*/,
                                  15 /*Tab*/, 57 /*Space*/, 28 /*Enter*/, 45 /*X*/, 46 /*C*/, 19 /*R*/ };
    for (size_t i = 0; i < sizeof(kOrder) / sizeof(kOrder[0]); i++) {
        if (kOrder[i] == scancode) {
            return static_cast<int>(i);
        }
    }
    return 100 + scancode;
}

Binding KeyboardBinding(CONTROLLERBUTTONS_T bitmask) {
    Binding best;
    // Context-sensitive mouse buttons of the Mouse & keyboard scheme (Input::ProcessPads) come first.
    static const int32_t kMouseIds[3] = { Ship::LUS_MOUSE_BTN_LEFT, Ship::LUS_MOUSE_BTN_RIGHT,
                                          Ship::LUS_MOUSE_BTN_MIDDLE };
    const int32_t mouse = Input::MouseButtonFor(bitmask);
    if (mouse >= 0 && mouse < 3) {
        return { Binding::Mouse, kMouseIds[mouse], 0 };
    }
    int bestRank = 1 << 20;
    for (const std::string& id : SortedIds(bitmask)) {
        int port = 0, bit = 0, code = 0;
        if (sscanf(id.c_str(), "P%d-B%d-KB%d", &port, &bit, &code) == 3) {
            const int rank = KeyRank(code);
            if (rank < bestRank) {
                bestRank = rank;
                best = { Binding::Key, code, 0 };
            }
        } else if (sscanf(id.c_str(), "P%d-B%d-MOUSE%d", &port, &bit, &code) == 3) {
            const int rank = 500 + code;
            if (rank < bestRank) {
                bestRank = rank;
                best = { Binding::Mouse, code, 0 };
            }
        }
    }
    return best;
}

Binding PadBinding(CONTROLLERBUTTONS_T bitmask) {
    Binding best;
    int bestRank = 1 << 20;
    for (const std::string& id : SortedIds(bitmask)) {
        int port = 0, bit = 0, code = 0;
        char sign = 0;
        if (sscanf(id.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &code) == 3) {
            if (code < bestRank) {
                bestRank = code;
                best = { Binding::PadButton, code, 0 };
            }
        } else if (sscanf(id.c_str(), "P%d-B%d-SDLA%d-AD%c", &port, &bit, &code, &sign) == 4) {
            // Triggers are the primary input of Z/R; stick halves (classic C buttons) come after buttons.
            const int rank = code >= SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 50 + code : 100 + code;
            if (rank < bestRank) {
                bestRank = rank;
                best = { Binding::PadAxis, code, sign == 'P' ? 1 : -1 };
            }
        }
    }
    return best;
}

float TextW(float size, const char* text) {
    return FontForSize(size)->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

void CenteredText(ImDrawList* dl, float size, ImVec2 center, Theme::Rgb color, float alpha, const char* text) {
    dl->AddText(FontForSize(size), size, ImVec2(center.x - TextW(size, text) * 0.5f, center.y - size * 0.55f),
                Theme::Color(color, alpha), text);
}

// direction: 0 left, 1 down, 2 right, 3 up
void Arrow(ImDrawList* dl, ImVec2 c, float r, int direction, ImU32 color) {
    ImVec2 a, b, d;
    switch (direction) {
        case 0:
            a = ImVec2(c.x - r, c.y), b = ImVec2(c.x + r * 0.7f, c.y - r), d = ImVec2(c.x + r * 0.7f, c.y + r);
            break;
        case 1:
            a = ImVec2(c.x, c.y + r), b = ImVec2(c.x - r, c.y - r * 0.7f), d = ImVec2(c.x + r, c.y - r * 0.7f);
            break;
        case 3:
            a = ImVec2(c.x, c.y - r), b = ImVec2(c.x + r, c.y + r * 0.7f), d = ImVec2(c.x - r, c.y + r * 0.7f);
            break;
        default:
            a = ImVec2(c.x + r, c.y), b = ImVec2(c.x - r * 0.7f, c.y - r), d = ImVec2(c.x - r * 0.7f, c.y + r);
            break;
    }
    dl->AddTriangleFilled(a, b, d, color);
}

// --- N64 ------------------------------------------------------------------------------------------------------------

float DrawN64(ImDrawList* dl, float x, float cy, float h, Button button, float alpha) {
    const ImVec2 c(x + h * 0.5f, cy);
    const float r = h * 0.5f;
    Theme::Rgb color = Theme::kTextSecondary;
    const char* label = nullptr;
    int arrow = -1;
    switch (button) {
        case Button::A:
            color = { 90, 90, 255 }, label = "A";
            break;
        case Button::B:
            color = { 0, 160, 70 }, label = "B";
            break;
        case Button::Z:
            label = "Z";
            break;
        case Button::R:
            label = "R";
            break;
        case Button::L:
            label = "L";
            break;
        case Button::Start:
            label = "St";
            break;
        case Button::CItems:
            color = { 255, 200, 0 }, label = "C";
            break;
        case Button::CLeft:
            color = { 255, 200, 0 }, arrow = 0;
            break;
        case Button::CDown:
            color = { 255, 200, 0 }, arrow = 1;
            break;
        case Button::CRight:
            color = { 255, 200, 0 }, arrow = 2;
            break;
        case Button::CUp:
            color = { 255, 200, 0 }, arrow = 3;
            break;
        default: {
            // D-pad: cross with the pressed arm lit.
            const float t = h * 0.3f;
            const ImU32 dark = Theme::Color(kCapFill, alpha);
            dl->AddRectFilled(ImVec2(c.x - t * 0.5f, cy - r), ImVec2(c.x + t * 0.5f, cy + r), dark, t * 0.2f);
            dl->AddRectFilled(ImVec2(x, cy - t * 0.5f), ImVec2(x + h, cy + t * 0.5f), dark, t * 0.2f);
            const int dir = button == Button::DLeft ? 0 : button == Button::DDown ? 1 : button == Button::DRight ? 2 : 3;
            Arrow(dl, ImVec2(c.x + (dir == 0 ? -r * 0.62f : dir == 2 ? r * 0.62f : 0.0f),
                             cy + (dir == 1 ? r * 0.62f : dir == 3 ? -r * 0.62f : 0.0f)),
                  t * 0.42f, dir, Theme::Color(Theme::kAccent, alpha));
            return h;
        }
    }
    dl->AddCircleFilled(c, r, Theme::Color(color, alpha), 32);
    if (arrow >= 0) {
        dl->AddCircle(c, r, Theme::Color(Theme::kOutline, alpha), 32, std::max(1.0f, h * 0.06f));
        Arrow(dl, c, h * 0.26f, arrow, Theme::Color(Theme::kBackground, alpha));
        return h;
    }
    const float size = h * (strlen(label) > 1 ? 0.5f : 0.66f);
    CenteredText(dl, size, c, color.r + color.g > 400 ? Theme::kBackground : Theme::kTextPrimary, alpha, label);
    return h;
}

// --- Keyboard and mouse -------------------------------------------------------------------------------------------

std::string KeyLabel(int scancode) {
    const bool it = GetLanguage() == Lang::Italian;
    switch (scancode) {
        case 1:
            return "Esc";
        case 14:
            return "Backspace"; // in Italian too: "Canc" is the other key, Delete
        case 15:
            return "Tab";
        case 28:
            return it ? "Invio" : "Enter";
        case 29:
            return "Ctrl";
        case 42:
        case 54:
            return it ? "Maiusc" : "Shift";
        case 56:
            return "Alt";
        case 57:
            return it ? "Spazio" : "Space";
        case 58:
            return "Caps";
        default:
            break;
    }
    if (scancode >= 59 && scancode <= 68) {
        return "F" + std::to_string(scancode - 58);
    }
    if (scancode == 87 || scancode == 88) {
        return "F" + std::to_string(scancode - 76);
    }
    // Letters and digits as printed on the player's own keyboard layout.
    const char* name = Ship::Context::GetRawInstance()->GetWindow()->GetKeyName(scancode);
    if (name != nullptr && name[0] != '\0' && strlen(name) <= 3) {
        return name;
    }
    static const char* kRow1 = "1234567890";
    static const char* kRow2 = "QWERTYUIOP";
    static const char* kRow3 = "ASDFGHJKL";
    static const char* kRow4 = "ZXCVBNM";
    if (scancode >= 2 && scancode <= 11) {
        return std::string(1, kRow1[scancode - 2]);
    }
    if (scancode >= 16 && scancode <= 25) {
        return std::string(1, kRow2[scancode - 16]);
    }
    if (scancode >= 30 && scancode <= 38) {
        return std::string(1, kRow3[scancode - 30]);
    }
    if (scancode >= 44 && scancode <= 50) {
        return std::string(1, kRow4[scancode - 44]);
    }
    return name != nullptr && name[0] != '\0' ? std::string(name).substr(0, 6) : "?";
}

int ArrowOfKey(int scancode) {
    switch (scancode) {
        case 331:
            return 0;
        case 336:
            return 1;
        case 333:
            return 2;
        case 328:
            return 3;
        default:
            return -1;
    }
}

float KeyCapWidth(int scancode, float h) {
    if (ArrowOfKey(scancode) >= 0) {
        return h;
    }
    const std::string label = KeyLabel(scancode);
    const float size = h * (label.size() > 1 ? 0.46f : 0.56f);
    return std::max(h, TextW(size, label.c_str()) + h * 0.55f);
}

float DrawKeyCap(ImDrawList* dl, float x, float cy, float h, int scancode, float alpha) {
    const float w = KeyCapWidth(scancode, h);
    const ImVec2 min(x, cy - h * 0.5f);
    const ImVec2 max(x + w, cy + h * 0.5f);
    const float rounding = h * 0.22f;
    // Key with a darker base, like a keycap seen from above.
    dl->AddRectFilled(min, max, Theme::Color(Theme::kOutline, alpha * 0.9f), rounding);
    dl->AddRectFilled(min, ImVec2(max.x, max.y - h * 0.1f), Theme::Color(kCapFill, alpha * 0.96f), rounding);
    dl->AddRect(min, max, Theme::Color(kCapEdge, alpha * 0.85f), rounding, 0, std::max(1.0f, h * 0.055f));
    const ImVec2 c((min.x + max.x) * 0.5f, cy - h * 0.04f);
    const int arrow = ArrowOfKey(scancode);
    if (arrow >= 0) {
        Arrow(dl, c, h * 0.22f, arrow, Theme::Color(Theme::kTextPrimary, alpha));
    } else {
        const std::string label = KeyLabel(scancode);
        CenteredText(dl, h * (label.size() > 1 ? 0.46f : 0.56f), c, Theme::kTextPrimary, alpha, label.c_str());
    }
    return w;
}

// The keys moving the control stick, up-left-down-right ("WASD"), from the stick mappings of port 1; empty when one
// is missing or is not a single-letter key (arrows, keypad...)
std::string StickKeysLabel() {
    static const char* kDirs[4] = { "Up", "Left", "Down", "Right" };
    std::string label;
    for (const char* dir : kDirs) {
        const std::string name = std::string("gSettings.Controllers.Port1.LeftStick.") + dir + "AxisDirectionMappingIds";
        const std::string ids = CVarGetString(name.c_str(), "");
        const size_t pos = ids.find("-KB");
        if (pos == std::string::npos) {
            return "";
        }
        const std::string key = KeyLabel(atoi(ids.c_str() + pos + 3));
        if (key.size() != 1) {
            return "";
        }
        label += key;
    }
    return label;
}

float StickWidth(PromptStyle style, float h) {
    if (style == PromptStyle::Keyboard) {
        const std::string label = StickKeysLabel();
        if (!label.empty()) {
            return std::max(h, TextW(h * 0.46f, label.c_str()) + h * 0.55f);
        }
    }
    return h;
}

float DrawStick(ImDrawList* dl, float x, float cy, float h, PromptStyle style, float alpha) {
    if (style == PromptStyle::Keyboard) {
        const std::string label = StickKeysLabel();
        if (!label.empty()) {
            // One wide keycap naming the movement keys
            const float w = StickWidth(style, h);
            const ImVec2 min(x, cy - h * 0.5f);
            const ImVec2 max(x + w, cy + h * 0.5f);
            const float rounding = h * 0.22f;
            dl->AddRectFilled(min, max, Theme::Color(Theme::kOutline, alpha * 0.9f), rounding);
            dl->AddRectFilled(min, ImVec2(max.x, max.y - h * 0.1f), Theme::Color(kCapFill, alpha * 0.96f), rounding);
            dl->AddRect(min, max, Theme::Color(kCapEdge, alpha * 0.85f), rounding, 0, std::max(1.0f, h * 0.055f));
            CenteredText(dl, h * 0.46f, ImVec2((min.x + max.x) * 0.5f, cy - h * 0.04f), Theme::kTextPrimary, alpha,
                         label.c_str());
            return w;
        }
    }
    // A thumbstick seen from above: base ring and raised cap
    const ImVec2 c(x + h * 0.5f, cy);
    const float line = std::max(1.0f, h * 0.055f);
    dl->AddCircleFilled(c, h * 0.5f, Theme::Color(Theme::kOutline, alpha * 0.9f), 28);
    dl->AddCircle(c, h * 0.5f - line * 0.5f, Theme::Color(kCapEdge, alpha * 0.6f), 28, line);
    dl->AddCircleFilled(c, h * 0.3f, Theme::Color(kCapFill, alpha), 24);
    dl->AddCircle(c, h * 0.3f, Theme::Color(kCapEdge, alpha * 0.9f), 24, line);
    return h;
}

float DrawMouse(ImDrawList* dl, float x, float cy, float h, int which, float alpha) {
    const float w = h * 0.7f;
    const ImVec2 min(x, cy - h * 0.5f);
    const ImVec2 max(x + w, cy + h * 0.5f);
    const float cxm = x + w * 0.5f;
    const float split = cy - h * 0.06f;
    const ImU32 edge = Theme::Color(kCapEdge, alpha * 0.9f);
    const ImU32 lit = Theme::Color(Theme::kAccent, alpha);
    dl->AddRectFilled(min, max, Theme::Color(kCapFill, alpha * 0.96f), w * 0.48f);
    if (which == Ship::LUS_MOUSE_BTN_LEFT) {
        dl->AddRectFilled(min, ImVec2(cxm, split), lit, w * 0.48f, ImDrawFlags_RoundCornersTopLeft);
    } else if (which == Ship::LUS_MOUSE_BTN_RIGHT) {
        dl->AddRectFilled(ImVec2(cxm, min.y), ImVec2(max.x, split), lit, w * 0.48f, ImDrawFlags_RoundCornersTopRight);
    }
    dl->AddRect(min, max, edge, w * 0.48f, 0, std::max(1.0f, h * 0.055f));
    dl->AddLine(ImVec2(cxm, min.y), ImVec2(cxm, split), edge, std::max(1.0f, h * 0.045f));
    dl->AddLine(ImVec2(min.x, split), ImVec2(max.x, split), edge, std::max(1.0f, h * 0.045f));
    // Wheel
    const ImVec2 wmin(cxm - w * 0.09f, min.y + h * 0.12f);
    const ImVec2 wmax(cxm + w * 0.09f, min.y + h * 0.3f);
    dl->AddRectFilled(wmin, wmax, which == Ship::LUS_MOUSE_BTN_MIDDLE ? lit : edge, w * 0.09f);
    return w;
}

// --- Pads ---------------------------------------------------------------------------------------------------------

Theme::Rgb FaceColor(PromptStyle style, int button) {
    if (style == PromptStyle::Xbox) {
        switch (button) {
            case SDL_CONTROLLER_BUTTON_A:
                return { 0x6E, 0xC1, 0x4A };
            case SDL_CONTROLLER_BUTTON_B:
                return { 0xE8, 0x4A, 0x3E };
            case SDL_CONTROLLER_BUTTON_X:
                return { 0x3D, 0x8D, 0xEB };
            default:
                return { 0xF2, 0xC0, 0x2C };
        }
    }
    if (style == PromptStyle::PlayStation) {
        switch (button) {
            case SDL_CONTROLLER_BUTTON_A:
                return { 0x8F, 0xB3, 0xFF };
            case SDL_CONTROLLER_BUTTON_B:
                return { 0xFF, 0x6B, 0x75 };
            case SDL_CONTROLLER_BUTTON_X:
                return { 0xF0, 0x91, 0xD0 };
            default:
                return { 0x4E, 0xD6, 0xB0 };
        }
    }
    return Theme::kTextPrimary;
}

const char* PillLabel(PromptStyle style, const Binding& b) {
    const bool xbox = style == PromptStyle::Xbox;
    const bool ps = style == PromptStyle::PlayStation;
    if (b.kind == Binding::PadAxis) {
        if (b.code == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
            return xbox ? "LT" : ps ? "L2" : "ZL";
        }
        if (b.code == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
            return xbox ? "RT" : ps ? "R2" : "ZR";
        }
        return nullptr;
    }
    switch (b.code) {
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
            return xbox ? "LB" : ps ? "L1" : "L";
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
            return xbox ? "RB" : ps ? "R1" : "R";
        case SDL_CONTROLLER_BUTTON_LEFTSTICK:
            return ps ? "L3" : "LS";
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:
            return ps ? "R3" : "RS";
        case SDL_CONTROLLER_BUTTON_START:
            return xbox ? "Menu" : ps ? "Options" : "+";
        case SDL_CONTROLLER_BUTTON_BACK:
            return xbox ? "View" : ps ? "Create" : "-";
        case SDL_CONTROLLER_BUTTON_GUIDE:
            return "Home";
        case SDL_CONTROLLER_BUTTON_TOUCHPAD:
            return "Touchpad";
        case SDL_CONTROLLER_BUTTON_MISC1:
            return ps ? "Mute" : "Share";
        default:
            return nullptr;
    }
}

bool IsFace(const Binding& b) {
    return b.kind == Binding::PadButton && b.code >= SDL_CONTROLLER_BUTTON_A && b.code <= SDL_CONTROLLER_BUTTON_Y;
}

int DpadDirection(const Binding& b) {
    if (b.kind != Binding::PadButton) {
        return -1;
    }
    switch (b.code) {
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
            return 0;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            return 1;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
            return 2;
        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            return 3;
        default:
            return -1;
    }
}

float PillWidth(const char* label, float h) {
    return std::max(h * 1.2f, TextW(h * 0.5f, label) + h * 0.6f);
}

float PadWidth(PromptStyle style, const Binding& b, float h) {
    if (IsFace(b) || DpadDirection(b) >= 0 || (b.kind == Binding::PadAxis && PillLabel(style, b) == nullptr)) {
        return h;
    }
    const char* label = PillLabel(style, b);
    return label != nullptr ? PillWidth(label, h) : h;
}

float DrawPad(ImDrawList* dl, float x, float cy, float h, PromptStyle style, const Binding& b, float alpha) {
    const ImVec2 c(x + h * 0.5f, cy);
    const float r = h * 0.5f;
    const ImU32 fill = Theme::Color(kCapFill, alpha * 0.96f);
    const ImU32 edge = Theme::Color(kCapEdge, alpha * 0.75f);
    const float line = std::max(1.0f, h * 0.075f);
    if (IsFace(b)) {
        dl->AddCircleFilled(c, r, fill, 32);
        dl->AddCircle(c, r, edge, 32, std::max(1.0f, h * 0.05f));
        const ImU32 color = Theme::Color(FaceColor(style, b.code), alpha);
        if (style == PromptStyle::PlayStation) {
            const float s = r * 0.42f;
            switch (b.code) {
                case SDL_CONTROLLER_BUTTON_A:
                    dl->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), color, line);
                    dl->AddLine(ImVec2(c.x - s, c.y + s), ImVec2(c.x + s, c.y - s), color, line);
                    break;
                case SDL_CONTROLLER_BUTTON_B:
                    dl->AddCircle(c, s * 1.05f, color, 24, line);
                    break;
                case SDL_CONTROLLER_BUTTON_X:
                    dl->AddRect(ImVec2(c.x - s * 0.9f, c.y - s * 0.9f), ImVec2(c.x + s * 0.9f, c.y + s * 0.9f), color,
                                0.0f, 0, line);
                    break;
                default:
                    dl->AddTriangle(ImVec2(c.x, c.y - s * 1.05f), ImVec2(c.x + s * 1.05f, c.y + s * 0.75f),
                                    ImVec2(c.x - s * 1.05f, c.y + s * 0.75f), color, line);
                    break;
            }
        } else {
            static const char* kLetters[4] = { "A", "B", "X", "Y" };
            CenteredText(dl, h * 0.6f, c, FaceColor(style, b.code), alpha, kLetters[b.code]);
        }
        return h;
    }
    const int dpad = DpadDirection(b);
    if (dpad >= 0) {
        const float t = h * 0.32f;
        dl->AddRectFilled(ImVec2(c.x - t * 0.5f, cy - r), ImVec2(c.x + t * 0.5f, cy + r), fill, t * 0.2f);
        dl->AddRectFilled(ImVec2(x, cy - t * 0.5f), ImVec2(x + h, cy + t * 0.5f), fill, t * 0.2f);
        const ImVec2 arm(c.x + (dpad == 0 ? -r * 0.62f : dpad == 2 ? r * 0.62f : 0.0f),
                         cy + (dpad == 1 ? r * 0.62f : dpad == 3 ? -r * 0.62f : 0.0f));
        Arrow(dl, arm, t * 0.42f, dpad, Theme::Color(Theme::kAccent, alpha));
        return h;
    }
    const char* label = PillLabel(style, b);
    if (label == nullptr) {
        // Half of a stick (classic C buttons on the right stick): stick top with an arrow.
        dl->AddCircleFilled(c, r, fill, 32);
        dl->AddCircle(c, r * 0.62f, edge, 32, line * 0.7f);
        dl->AddCircle(c, r, edge, 32, std::max(1.0f, h * 0.05f));
        const bool horizontal = b.code == SDL_CONTROLLER_AXIS_LEFTX || b.code == SDL_CONTROLLER_AXIS_RIGHTX;
        const int dir = horizontal ? (b.sign < 0 ? 0 : 2) : (b.sign < 0 ? 3 : 1);
        Arrow(dl, ImVec2(c.x + (dir == 0 ? -r * 0.55f : dir == 2 ? r * 0.55f : 0.0f),
                         cy + (dir == 1 ? r * 0.55f : dir == 3 ? -r * 0.55f : 0.0f)),
              h * 0.16f, dir, Theme::Color(Theme::kAccent, alpha));
        const bool right = b.code == SDL_CONTROLLER_AXIS_RIGHTX || b.code == SDL_CONTROLLER_AXIS_RIGHTY;
        CenteredText(dl, h * 0.34f, c, Theme::kTextPrimary, alpha, right ? "R" : "L");
        return h;
    }
    const float w = PillWidth(label, h);
    const float ph = h * 0.8f;
    const ImVec2 min(x, cy - ph * 0.5f);
    const ImVec2 max(x + w, cy + ph * 0.5f);
    dl->AddRectFilled(min, max, fill, ph * 0.45f);
    dl->AddRect(min, max, edge, ph * 0.45f, 0, std::max(1.0f, h * 0.05f));
    CenteredText(dl, h * 0.5f, ImVec2((min.x + max.x) * 0.5f, cy), Theme::kTextPrimary, alpha, label);
    return w;
}

// --- Dispatch -----------------------------------------------------------------------------------------------------

float SingleWidth(PromptStyle style, Button button, float h) {
    if (style == PromptStyle::N64) {
        return h;
    }
    if (style == PromptStyle::Keyboard) {
        const Binding b = KeyboardBinding(Bit(button));
        if (b.kind == Binding::Key) {
            return KeyCapWidth(b.code, h);
        }
        return b.kind == Binding::Mouse ? h * 0.7f : h;
    }
    const Binding b = PadBinding(Bit(button));
    return b.kind == Binding::None ? h : PadWidth(style, b, h);
}

float DrawSingle(ImDrawList* dl, float x, float cy, float h, PromptStyle style, Button button, float alpha) {
    if (style == PromptStyle::Keyboard) {
        const Binding b = KeyboardBinding(Bit(button));
        if (b.kind == Binding::Key) {
            return DrawKeyCap(dl, x, cy, h, b.code, alpha);
        }
        if (b.kind == Binding::Mouse) {
            return DrawMouse(dl, x, cy, h, b.code, alpha);
        }
    } else if (style != PromptStyle::N64) {
        const Binding b = PadBinding(Bit(button));
        if (b.kind != Binding::None) {
            return DrawPad(dl, x, cy, h, style, b, alpha);
        }
    }
    // Nothing bound for this device: the original N64 look still names the button.
    return DrawN64(dl, x, cy, h, button, alpha);
}

constexpr Button kItemButtons[3] = { Button::CLeft, Button::CDown, Button::CRight };

} // namespace

float KeyWidth(int scancode, float height) {
    return KeyCapWidth(scancode, height);
}

float DrawKey(ImDrawList* dl, float x, float centerY, float height, int scancode, float alpha) {
    return DrawKeyCap(dl, x, centerY, height, scancode, alpha);
}

bool IsN64Style() {
    return Input::ResolvedPromptStyle() == PromptStyle::N64;
}

float Width(Button button, float height) {
    const PromptStyle style = Input::ResolvedPromptStyle();
    if (button == Button::Stick) {
        return StickWidth(style, height);
    }
    if (button == Button::CItems && style != PromptStyle::N64) {
        float w = 0.0f;
        for (int i = 0; i < 3; i++) {
            w += SingleWidth(style, kItemButtons[i], height) + (i < 2 ? height * 0.14f : 0.0f);
        }
        return w;
    }
    return SingleWidth(style, button, height);
}

float Draw(ImDrawList* dl, float x, float centerY, float height, Button button, float alpha) {
    const PromptStyle style = Input::ResolvedPromptStyle();
    if (button == Button::Stick) {
        return DrawStick(dl, x, centerY, height, style, alpha);
    }
    if (button == Button::CItems && style != PromptStyle::N64) {
        float cursor = x;
        for (int i = 0; i < 3; i++) {
            cursor += DrawSingle(dl, cursor, centerY, height, style, kItemButtons[i], alpha);
            cursor += i < 2 ? height * 0.14f : 0.0f;
        }
        return cursor - x;
    }
    return DrawSingle(dl, x, centerY, height, style, button, alpha);
}

} // namespace Modern::Glyphs
