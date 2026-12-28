"""Compiles the shaders embedded in the modern renderer (gfx_direct3d11_modern.cpp) without building or starting the
game: a mistake in the HLSL is otherwise only found when the renderer turns itself off at run time.

usage: python -I scripts/qa/check_shaders.py
The world shader (default.shader.hlsl) is a template expanded by the game: its errors are in the game's log.
"""
import ctypes
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCE = os.path.join(ROOT, "Shipwright", "libultraship", "src", "fast", "backends", "gfx_direct3d11_modern.cpp")


class Macro(ctypes.Structure):
    _fields_ = [("name", ctypes.c_char_p), ("value", ctypes.c_char_p)]


def blob_text(blob):
    table = ctypes.cast(ctypes.cast(blob, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
    pointer = ctypes.WINFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p)(table[3])(blob)
    size = ctypes.WINFUNCTYPE(ctypes.c_size_t, ctypes.c_void_p)(table[4])(blob)
    return ctypes.string_at(pointer, size)


def main():
    text = open(SOURCE, encoding="utf-8").read()
    shaders = {}
    for m in re.finditer(r'const char\* (k\w+Shader) = ((?:\s*(?://[^\n]*\n)*\s*R"\(.*?\)")+);', text, re.S):
        shaders[m.group(1)] = "".join(re.findall(r'R"\((.*?)\)"', m.group(2), re.S))
    calls = re.findall(r'ModernCompile\((k\w+Shader), "(\w+)", "(\w+)", (true|false)\)', text)
    calls += [("kPostShader", entry, "ps_4_1", msaa) for entry, msaa in re.findall(r'\{ "(PS\w+)", (true|false), &', text)]
    compiler = ctypes.WinDLL("d3dcompiler_47")
    failed = 0
    for shader, entry, profile, msaa in calls:
        code = shaders[shader].encode()
        macros = (Macro * 2)(Macro(b"MODERN_MSAA", b"1" if msaa == "true" else b"0"), Macro(None, None))
        out, errors = ctypes.c_void_p(), ctypes.c_void_p()
        result = compiler.D3DCompile(code, ctypes.c_size_t(len(code)), None, macros, None, entry.encode(),
                                     profile.encode(), 1 << 15, 0, ctypes.byref(out), ctypes.byref(errors))
        message = blob_text(errors).decode(errors="replace").strip("\0\n ") if errors.value else ""
        if result != 0:
            failed += 1
            print(f"FAILED {shader} {entry} msaa={msaa}\n{message}")
        elif message:
            print(f"warning {shader} {entry} msaa={msaa}\n{message}")
    print(f"{len(calls)} shaders compiled, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
