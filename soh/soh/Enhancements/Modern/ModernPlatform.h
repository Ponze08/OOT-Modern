#pragma once

#ifdef __cplusplus

// Small platform queries kept out of the game-header translation units (windows.h clashes with them).
namespace Modern::Platform {

// True when the window in the foreground belongs to this process (always true where it cannot be checked).
bool GameWindowFocused();

} // namespace Modern::Platform

#endif // __cplusplus
