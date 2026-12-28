"""Repairs the CMake/Visual Studio build tree after the project folder has been moved or renamed.

CMake refuses a build tree created in another folder ("The current CMakeCache.txt directory ... is different"),
and MSBuild would recompile everything because its tracking files (*.tlog) hold absolute paths. This script replaces
the old project folder with the current one in the generated text files of the build tree and keeps their dates, so
the next build only compiles what really changed. Sources, archives, objects and the vcpkg copy are not touched.

usage: python -I scripts/relocate-build.py [--check]
  --check  only say whether the build tree belongs to another folder (exit code 3 when it does)
Called by scripts/build.ps1 before configuring; it does nothing when the folder has not moved.
"""
import os
import re
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SOURCE = os.path.join(ROOT, "Shipwright")
BUILD = os.path.join(SOURCE, "build", "x64")
CACHE = os.path.join(BUILD, "CMakeCache.txt")

# Generated text files that hold absolute paths; everything else (objects, archives, logs) is left alone.
EXTENSIONS = {".tlog", ".vcxproj", ".filters", ".sln", ".recipe", ".lastbuildstate", ".cmake", ".depend", ".stamp",
              ".list", ".txt", ".json", ".rule", ".user"}


def old_root():
    """Project folder the build tree was generated in, or None when there is no build tree."""
    if not os.path.exists(CACHE):
        return None
    with open(CACHE, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            if line.startswith("CMAKE_HOME_DIRECTORY:INTERNAL="):
                home = line.split("=", 1)[1].strip().rstrip("/\\")
                return os.path.dirname(home.replace("/", "\\"))
    return None


def path_pattern(old):
    """The old folder in any case and with any separator (/, \\ or the escaped \\\\)."""
    parts = [re.escape(p) for p in re.split(r"[\\/]+", old) if p]
    return re.compile(r"(\\\\|\\|/)".join(parts) + r"(?![A-Za-z0-9_\-. ])", re.IGNORECASE)


def relocate_text(text, pattern, new):
    parts = [p for p in re.split(r"[\\/]+", new) if p]

    def replace(match):
        found = match.group(0)
        path = (match.group(1) or "\\").join(parts)
        if found.upper() == found:
            return path.upper()  # MSBuild tracking files are upper case
        return found[0] + path[1:] if found[0].lower() == path[0].lower() else path  # keep the drive letter's case

    return pattern.subn(replace, text)


def relocate_file(path, old, new, pattern8, pattern16):
    with open(path, "rb") as fh:
        data = fh.read()
    if data[:2] == b"\xff\xfe":
        text, count = relocate_text(data[2:].decode("utf-16-le", "surrogatepass"), pattern16, new)
        out = b"\xff\xfe" + text.encode("utf-16-le", "surrogatepass")
    else:
        # Bytes seen as Latin-1 survive the round trip whatever the encoding of the file is
        text, count = relocate_text(data.decode("latin-1"), pattern8, new.encode("utf-8").decode("latin-1"))
        out = text.encode("latin-1")
    if count == 0:
        return 0
    stat = os.stat(path)
    with open(path, "wb") as fh:
        fh.write(out)
    os.utime(path, ns=(stat.st_atime_ns, stat.st_mtime_ns))
    return count


def candidates():
    for folder, dirs, files in os.walk(BUILD):
        if folder == BUILD:
            dirs[:] = [d for d in dirs if d != "vcpkg"]
        dirs[:] = [d for d in dirs if d != ".git" and not d.endswith("-src")]
        for name in files:
            if os.path.splitext(name)[1].lower() in EXTENSIONS:
                yield os.path.join(folder, name)


def main():
    old = old_root()
    new = ROOT
    if old is None:
        print("No build tree yet: nothing to repair.")
        return 0
    if os.path.normcase(old) == os.path.normcase(new):
        print("The build tree belongs to this folder: nothing to repair.")
        return 0
    if "--check" in sys.argv[1:]:
        print(f"The build tree was generated in {old}")
        return 3
    print(f"Project folder moved:\n  from {old}\n  to   {new}")
    pattern16 = path_pattern(old)
    pattern8 = path_pattern(old.encode("utf-8").decode("latin-1"))
    # The main cache goes last: if this stops half way, the next run starts again.
    files = [p for p in candidates() if os.path.normcase(p) != os.path.normcase(CACHE)]
    changed = replaced = 0
    failed = []

    def work(path):
        try:
            return path, relocate_file(path, old, new, pattern8, pattern16), None
        except OSError as error:
            return path, 0, error

    # Reading many small files is dominated by the antivirus, not by the disk or the CPU
    with ThreadPoolExecutor(max_workers=16) as pool:
        for path, count, error in pool.map(work, files):
            changed += count > 0
            replaced += count
            if error is not None:
                failed.append((path, error))
    if failed:
        for path, error in failed[:10]:
            print(f"  could not update {path}: {error}")
        print("Build tree only partly repaired; close programs using it and run this again.")
        return 1
    relocate_file(CACHE, old, new, pattern8, pattern16)
    print(f"Build tree repaired: {replaced} paths in {changed + 1} of {len(files) + 1} files.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
