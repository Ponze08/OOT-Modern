param(
    [Parameter(Mandatory)][int]$ProcessId,
    [Parameter(Mandatory)][ValidateSet("move", "left", "right", "middle", "wheel")][string]$Action,
    [double]$X = 0.5,
    [double]$Y = 0.5,
    [int]$HoldMs = 120,
    [int]$Notches = 1
)
# Mouse input for the game window ONLY: messages are posted to the main window of the given process (no global
# SendInput, no click reaches another window). X/Y are fractions of the window's client area.
# ImGui decides what the mouse hovers from the real cursor (WindowFromPoint), so the game window is kept on top
# (without taking the focus) and the cursor is placed over the target point before the messages are posted.
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class MouseIn {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    public static IntPtr Pack(int x, int y) { return (IntPtr)(((y & 0xFFFF) << 16) | (x & 0xFFFF)); }
}
"@
# Physical pixels, like the game (otherwise a scaled desktop shrinks the client rectangle).
[void][MouseIn]::SetProcessDPIAware()
$proc = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
if (-not $proc -or $proc.MainWindowHandle -eq [IntPtr]::Zero) { "SKIPPED: game window not found"; exit 2 }
$wnd = $proc.MainWindowHandle
$owner = [uint32]0
[void][MouseIn]::GetWindowThreadProcessId($wnd, [ref]$owner)
if ($owner -ne [uint32]$ProcessId) { "SKIPPED: window does not belong to the game"; exit 2 }
$rect = New-Object MouseIn+RECT
[void][MouseIn]::GetClientRect($wnd, [ref]$rect)
$cx = [int](($rect.Right - $rect.Left) * $X)
$cy = [int](($rect.Bottom - $rect.Top) * $Y)
$pos = [MouseIn]::Pack($cx, $cy)
$screen = New-Object MouseIn+POINT
$screen.X = $cx; $screen.Y = $cy
[void][MouseIn]::ClientToScreen($wnd, [ref]$screen)
# HWND_TOPMOST, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE
[void][MouseIn]::SetWindowPos($wnd, [IntPtr](-1), 0, 0, 0, 0, 0x0013)
[void][MouseIn]::SetCursorPos($screen.X, $screen.Y)
Start-Sleep -Milliseconds 80
# WM_MOUSEMOVE first so the pointer is where the click happens.
[void][MouseIn]::PostMessage($wnd, 0x0200, [IntPtr]::Zero, $pos)
Start-Sleep -Milliseconds 60
switch ($Action) {
    "move" { }
    "wheel" {
        $pt = New-Object MouseIn+POINT
        $pt.X = $cx; $pt.Y = $cy
        [void][MouseIn]::ClientToScreen($wnd, [ref]$pt)
        for ($i = 0; $i -lt [math]::Abs($Notches); $i++) {
            $delta = if ($Notches -gt 0) { 120 } else { -120 }
            $w = [IntPtr](($delta -band 0xFFFF) -shl 16)
            [void][MouseIn]::PostMessage($wnd, 0x020A, $w, [MouseIn]::Pack($pt.X, $pt.Y))
            Start-Sleep -Milliseconds 150
        }
    }
    default {
        $codes = @{ "left" = @(0x0201, 0x0202, 0x0001); "right" = @(0x0204, 0x0205, 0x0002); "middle" = @(0x0207, 0x0208, 0x0010) }
        $c = $codes[$Action]
        [void][MouseIn]::PostMessage($wnd, $c[0], [IntPtr]$c[2], $pos)
        Start-Sleep -Milliseconds $HoldMs
        [void][MouseIn]::PostMessage($wnd, $c[1], [IntPtr]::Zero, $pos)
    }
}
"mouse $Action at $cx,$cy"
