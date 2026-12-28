"""OOT Modern control schemes: apply/restore round trip on an isolated data folder (Windows).

Boots the game four times in runtime/_qa/input-schemes (Classic -> Controller -> Mouse & keyboard -> Classic)
through scripts/qa/qa_run.py and checks the saved configuration after each run:
- the Controller run holds the modern pad layout and keeps the keyboard untouched,
- the Mouse & keyboard run holds the keyboard layout and gives the pad back exactly,
- the final Classic run gives back every mapping and option of the first run, with no backup left.
usage: python -I scripts/qa/qa_input_schemes.py
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
NAME = "input-schemes"
DATA = os.path.join(ROOT, "runtime", "_qa", NAME)
OPTIONS = ["EnableMouse", "AutoCaptureMouse", "DisableThirdPersonMouse", "FreeLook", "Controls",
           "FirstPersonCameraSensitivity", "DisableFirstPersonAutoCenterView", "CustomOcarina", "Mods"]


def run(scheme):
    cvars = {"gSettings.Modern.Input.Scheme": scheme, "gSettings.EnableMultiViewports": 0}
    res = subprocess.run([sys.executable, "-I", os.path.join(HERE, "qa_run.py"), NAME, "960", "540", "1", "20",
                          json.dumps(cvars)], capture_output=True, text=True)
    print("\n".join(line for line in res.stdout.splitlines() if "exit code" in line or "log error" in line))
    with open(os.path.join(DATA, "shipofharkinian.json"), encoding="utf-8") as fh:
        settings = json.load(fh)["CVars"]["gSettings"]
    return settings


def ids(settings, kinds):
    """Mapping ids of port 1 whose id matches one of the device kinds (KB/MOUSE/WHEEL or SDL)."""
    port = settings.get("Controllers", {}).get("Port1", {})
    found = set()
    for group in ("Buttons", "LeftStick", "RightStick"):
        for key, value in port.get(group, {}).items():
            if key.endswith("MappingIds"):
                for mapping in value.split(","):
                    if mapping and any(k in mapping for k in kinds):
                        found.add(mapping)
    return found


def options(settings):
    return {k: settings.get(k) for k in OPTIONS}


def check(label, ok):
    print(("PASS " if ok else "FAIL ") + label)
    return ok


def main():
    results = []
    classic = run(0)
    pad0, kb0, opt0 = ids(classic, ["SDL"]), ids(classic, ["KB", "MOUSE", "WHEEL"]), options(classic)

    pad = run(2)
    pad2 = ids(pad, ["SDL"])
    results.append(check("controller: A on SDL A, B on SDL B and X", {"P0-B32768-SDLB0", "P0-B16384-SDLB1",
                                                                       "P0-B16384-SDLB2"} <= pad2))
    results.append(check("controller: items on LB / Y / RB, C-Up on R3",
                         {"P0-B2-SDLB9", "P0-B4-SDLB3", "P0-B1-SDLB10", "P0-B8-SDLB8"} <= pad2))
    results.append(check("controller: right stick is the camera, no C buttons on it",
                         {"P0-S1-D0-SDLA2-ADN", "P0-S1-D2-SDLA3-ADN"} <= pad2
                         and not any(m.startswith("P0-B1-SDLA2") for m in pad2)))
    results.append(check("controller: keyboard untouched", ids(pad, ["KB", "MOUSE", "WHEEL"]) == kb0))
    results.append(check("controller: free look on", pad.get("FreeLook", {}).get("Enabled") == 1))

    mk = run(1)
    kb1 = ids(mk, ["KB", "MOUSE", "WHEEL"])
    results.append(check("mouse & keyboard: pad mappings given back", ids(mk, ["SDL"]) == pad0))
    results.append(check("mouse & keyboard: WASD, E/Space, 1 2 3, Tab",
                         {"P0-S0-D2-KB17", "P0-S0-D0-KB30", "P0-B32768-KB18", "P0-B32768-KB57", "P0-B2-KB2",
                          "P0-B4-KB3", "P0-B1-KB4", "P0-B4096-KB15"} <= kb1))
    results.append(check("mouse & keyboard: mouse enabled", mk.get("EnableMouse") == 1))

    back = run(0)
    results.append(check("classic: pad mappings identical", ids(back, ["SDL"]) == pad0))
    results.append(check("classic: keyboard mappings identical", ids(back, ["KB", "MOUSE", "WHEEL"]) == kb0))
    results.append(check("classic: options identical", options(back) == opt0))
    results.append(check("classic: no backup left", "InputBackup" not in back.get("Modern", {})))
    print("ALL PASS" if all(results) else "SOME CHECKS FAILED")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
