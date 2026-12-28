param(
    [Parameter(Mandatory)][int]$ProcessId,
    [Parameter(Mandatory)][int]$ScanCode,
    [int]$HoldMs = 120
)
# Sends one key press to the game window ONLY: WM_KEYDOWN/WM_KEYUP are posted to the main window of the given
# process (no global SendInput), so nothing else can receive them even when another window has the focus.
# The game reads the scancode from lParam (gfx_dxgi.cpp OnKeydown) and accepts background input by default.
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class KeyIn {
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    public static bool Send(IntPtr wnd, int scan, bool up) {
        uint vk = MapVirtualKey((uint)(scan & 0xFF) | (scan > 0xFF ? 0xE000u : 0u), 3); // MAPVK_VSC_TO_VK_EX
        long l = 1 | ((long)(scan & 0xFF) << 16) | (scan > 0xFF ? (1L << 24) : 0) | (up ? (3L << 30) : 0);
        return PostMessage(wnd, up ? 0x0101u : 0x0100u, (IntPtr)vk, (IntPtr)l); // WM_KEYUP / WM_KEYDOWN
    }
}
"@
$proc = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
if (-not $proc -or $proc.MainWindowHandle -eq [IntPtr]::Zero) { "SKIPPED: game window not found"; exit 2 }
$wnd = $proc.MainWindowHandle
$owner = [uint32]0
[void][KeyIn]::GetWindowThreadProcessId($wnd, [ref]$owner)
if ($owner -ne [uint32]$ProcessId) { "SKIPPED: window does not belong to the game"; exit 2 }
if (-not [KeyIn]::Send($wnd, $ScanCode, $false)) { "SKIPPED: key could not be posted"; exit 2 }
Start-Sleep -Milliseconds $HoldMs
[void][KeyIn]::Send($wnd, $ScanCode, $true)
"pressed scancode $ScanCode"
