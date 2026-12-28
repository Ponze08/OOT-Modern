"""Has the sources compiled again whose object is older than a file they include.

MSBuild does this by itself, with the list of files that every source read when it was compiled (CL.read.*.tlog).
But when an antivirus stops a compile in the middle (error C1083), that list stays cut at the file that could not be
opened. From then on the source keeps its old object when a header changes: classes with the old size, hooks with the
old numbers, crashes without an apparent reason. This script follows the #include lines of the files instead, and
deletes the objects that are older than something they include, so that the next build makes them again.

usage: python -I scripts/check-dependencies.py [--config Release|Debug] [--list]
  --list  only show the old objects, each with the newest file it includes
Called by scripts/build.ps1 before compiling and before every new attempt.
"""
import os
import re
import sys
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(os.path.dirname(HERE), "Shipwright")
BUILD = os.path.join(SOURCE, "build", "x64")
INCLUDE = re.compile(rb'^[ \t]*#[ \t]*include[ \t]*[<"]([^>"\r\n]+)[>"]', re.M)


def is_project(path):
    """Files of the game and its libraries; downloaded packages never change after they are installed."""
    low = path.lower()
    return low.startswith(SOURCE.lower()) and "\\vcpkg\\" not in low and "\\_deps\\" not in low


class Files:
    """Dates and includes of the source files, each read once."""

    def __init__(self):
        self.dates = {}
        self.names = {}

    def date(self, path):
        if path not in self.dates:
            try:
                self.dates[path] = os.path.getmtime(path)
            except OSError:
                self.dates[path] = None
        return self.dates[path]

    def includes(self, path):
        if path not in self.names:
            try:
                with open(path, "rb") as fh:
                    self.names[path] = [n.decode("latin1").replace("/", "\\") for n in INCLUDE.findall(fh.read())]
            except OSError:
                self.names[path] = []
        return self.names[path]


def projects():
    """Compiled projects of the build tree: folders named <project>.dir next to <project>.vcxproj."""
    for folder, names, _ in os.walk(BUILD):
        for name in [n for n in names if n.endswith(".dir")]:
            project = os.path.join(folder, name[:-len(".dir")] + ".vcxproj")
            if os.path.exists(project):
                yield project
        # Only folders that can hold projects of ours: the packages alone are tens of thousands of files
        names[:] = [n for n in names if not n.endswith(".dir") and n not in ("vcpkg", "_deps", "assets", "CMakeFiles")]


def read_project(path, config):
    """([(source, object)], include folders) of a Visual Studio project."""
    with open(path, encoding="utf-8-sig") as fh:
        text = fh.read()
    out = os.path.join(os.path.dirname(path), os.path.splitext(os.path.basename(path))[0] + ".dir", config)
    sources = []
    for m in re.finditer(r'<ClCompile Include="([^"]+)"\s*(/>|>(.*?)</ClCompile>)', text, re.S):
        body = m.group(3) or ""
        if "<ExcludedFromBuild" in body or not is_project(m.group(1)):
            continue
        name = os.path.splitext(os.path.basename(m.group(1)))[0] + ".obj"
        named = re.search(r"<ObjectFileName>\$\(IntDir\)/?([^<]+)</ObjectFileName>", body)
        sources.append((m.group(1), os.path.join(out, named.group(1).replace("/", "\\") if named else name)))
    folders = []
    for group in re.findall(r"<AdditionalIncludeDirectories>([^<]*)<", text):
        for folder in group.split(";"):
            folder = os.path.normpath(folder) if folder and "%(" not in folder else ""
            if folder and is_project(folder + "\\") and folder not in folders:
                folders.append(folder)
    return sources, folders


def newest_include(sources, folders, files, pool):
    """{source: (date, path) of the newest project file it reads, directly or through its headers}"""
    found = {}  # (folder of the includer, name) -> path or None
    graph = {}

    def resolve(folder, name):
        key = (folder, name)
        if key not in found:
            shared = ("", name)
            path = os.path.normpath(os.path.join(folder, name))
            if files.date(path) is not None:
                found[key] = path
            else:
                if shared not in found:
                    tries = (os.path.normpath(os.path.join(f, name)) for f in folders)
                    found[shared] = next((p for p in tries if files.date(p) is not None), None)
                found[key] = found[shared]
        return found[key]

    level = list(sources)
    while level:  # one level of includes at a time, so that the files are read in parallel
        list(pool.map(files.includes, level))
        following = []
        for path in level:
            folder = os.path.dirname(path)
            targets = [t for t in (resolve(folder, n) for n in files.includes(path)) if t and is_project(t)]
            graph[path] = targets
            following += targets
        level = [p for p in dict.fromkeys(following) if p not in graph]

    result = {}
    for source in sources:
        seen, todo = {source}, [source]
        while todo:
            for target in graph[todo.pop()]:
                if target not in seen:
                    seen.add(target)
                    todo.append(target)
        result[source] = max((files.date(p) or 0, p) for p in seen)
    return result


def main():
    args = sys.argv[1:]
    config = args[args.index("--config") + 1] if "--config" in args else "Release"
    show = "--list" in args
    files, old = Files(), 0
    start = len(SOURCE) + 1
    with ThreadPoolExecutor(16) as pool:
        for project in projects():
            pairs, folders = read_project(project, config)
            newest = newest_include([s for s, _ in pairs], folders, files, pool)
            for source, obj in pairs:
                try:
                    made = os.path.getmtime(obj)
                except OSError:
                    continue  # not compiled yet
                date, path = newest[source]
                if date <= made:
                    continue
                old += 1
                if show:
                    day = "%Y-%m-%d %H:%M"
                    print(f"{source[start:]}: made {time.strftime(day, time.localtime(made))}, "
                          f"{path[start:]} changed {time.strftime(day, time.localtime(date))}")
                else:
                    os.remove(obj)
    print(f"{old} objects older than the files they include" + ("" if show or not old else ": to be compiled again"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
