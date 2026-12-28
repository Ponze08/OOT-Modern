#pragma once

// OOT Modern: G_MODERN sub-commands the game code sends to libultraship's Modern renderer (handled by
// gfx_modern_handler_custom in src/fast/interpreter.cpp; the world pass commands live in libultra/gbi.h). Other
// renderers ignore them. Include after the game's gbi (z64.h / global.h).

// Between an "on" and an "off", with Modern texture quality on, 2D pictures are rebuilt at a higher resolution before
// upload: on = 1 title pictures and lettering (every edge followed), 2 pictures of pre-rendered rooms (JPEG cleaned,
// only strong edges followed; tiles of a larger picture are cut from the whole picture rebuilt once), 3 icons and maps
// whose colours change while they are shown
#define gSPModernUiUpscale(pkt, on)                                 \
    {                                                               \
        Gfx* _g = (Gfx*)(pkt);                                      \
                                                                    \
        _g->words.w0 = _SHIFTL(G_MODERN, 24, 8) | _SHIFTL(4, 0, 8); \
        _g->words.w1 = (on);                                        \
    }

// What follows is a character or a creature (1) or an object (0): how much Rounded Models bends its edges
#define gSPModernLiving(pkt, on)                                    \
    {                                                               \
        Gfx* _g = (Gfx*)(pkt);                                      \
                                                                    \
        _g->words.w0 = _SHIFTL(G_MODERN, 24, 8) | _SHIFTL(5, 0, 8); \
        _g->words.w1 = (on);                                        \
    }

