#pragma once

// OOT Modern: G_MODERN sub-commands the game code sends to libultraship's Modern renderer (handled by
// gfx_modern_handler_custom in src/fast/interpreter.cpp; the world pass commands live in libultra/gbi.h). Other
// renderers ignore them. Include after the game's gbi (z64.h / global.h).

// Between an "on" and an "off", with Modern texture quality on: title pictures and lettering are rebuilt at a higher
// resolution before upload
#define gSPModernUiUpscale(pkt, on)                                 \
    {                                                               \
        Gfx* _g = (Gfx*)(pkt);                                      \
                                                                    \
        _g->words.w0 = _SHIFTL(G_MODERN, 24, 8) | _SHIFTL(4, 0, 8); \
        _g->words.w1 = (on);                                        \
    }

