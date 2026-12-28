"""Puts the shaders of the working copy into the QA copy of the game without building it (seconds instead of the
minutes the linker takes), to compare variants quickly. The real build still has to be made afterwards.

- shaders embedded in gfx_direct3d11_modern.cpp: their text is replaced inside runtime/_qa/_exe/soh.exe (only that
  copy: use it with QA_EXE); comments and indentation are dropped to stay within the room of the old text.
- the world shader (default.shader.hlsl): replaced inside Shipwright/build/x64/soh/soh.o2r, like the build target
  GenerateSohOtr does; the QA sessions copy that archive when they start.

usage: python -I scripts/qa/try_shaders.py
"""
import os
import re
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FAST = os.path.join(ROOT, "Shipwright", "libultraship", "src", "fast")
SOURCE = os.path.join(FAST, "backends", "gfx_direct3d11_modern.cpp")
WORLD = os.path.join(FAST, "shaders", "directx", "default.shader.hlsl")
ENTRY = "shaders/directx/default.shader.hlsl"
EXE = os.environ.get("QA_EXE") or os.path.join(ROOT, "runtime", "_qa", "_exe", "soh.exe")
if os.path.join("runtime", "_qa").lower() not in os.path.normpath(EXE).lower():
    sys.exit(f"{EXE} is not a test copy under runtime/_qa")
ARCHIVE = os.path.join(ROOT, "Shipwright", "build", "x64", "soh", "soh.o2r")


def embedded():
    text = open(SOURCE, encoding="utf-8").read()
    for m in re.finditer(r'const char\* (k\w+Shader) = ((?:\s*(?://[^\n]*\n)*\s*R"\(.*?\)")+);', text, re.S):
        yield m.group(1), "".join(re.findall(r'R"\((.*?)\)"', m.group(2), re.S))


def shorter(code):
    lines = (re.sub(r"\s*//.*", "", line).strip() for line in code.split("\n"))
    return "\n".join(line for line in lines if line)


def main():
    exe = bytearray(open(EXE, "rb").read())
    changed = skipped = 0
    for name, code in embedded():
        # The first declaration of each text tells them apart, whatever was changed further on
        first = next(line for line in code.split("\n") if line.strip() and not line.strip().startswith("//"))
        found = [m.start() for m in re.finditer(re.escape(first.encode()), exe)]
        if len(found) != 1:
            print(f"{name}: found {len(found)} times in the program, left alone")
            continue
        # What comes before that line (blanks, comments) stays as it is, so the next run finds the text again
        start = found[0]
        end = exe.index(b"\0", start)
        new = shorter(code[code.index(first):]).encode()
        if len(new) > end - start:
            print(f"{name}: {len(new) - (end - start)} characters too long, left as it was: build the game to try it")
            skipped += 1
            continue
        new = new + b" " * (end - start - len(new))
        if exe[start:end] != new:
            exe[start:end] = new
            changed += 1
    open(EXE, "wb").write(exe)

    world = open(WORLD, "rb").read().replace(b"\r\n", b"\n")
    with zipfile.ZipFile(ARCHIVE) as old:
        same = old.read(ENTRY).replace(b"\r\n", b"\n") == world
        if not same:
            with zipfile.ZipFile(ARCHIVE + ".new", "w") as new_zip:
                for info in old.infolist():
                    new_zip.writestr(info, world if info.filename == ENTRY else old.read(info.filename))
    if not same:
        os.replace(ARCHIVE + ".new", ARCHIVE)
    print(f"{changed} embedded shaders replaced; world shader {'unchanged' if same else 'replaced'}")
    return 1 if skipped else 0


if __name__ == "__main__":
    sys.exit(main())
