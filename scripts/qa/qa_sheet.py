"""Contact sheet of a QA tour: python -I scripts/qa/qa_sheet.py <tag> [stop ...] -> runtime/_qa/sheet-<tag>-<n>.png
Each row is one stop (captures after entering, scaled down); four stops per sheet."""
import glob
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))


def main():
    tag, stops = sys.argv[1], sys.argv[2:]
    dirs = sorted(glob.glob(os.path.join(ROOT, "runtime", "_qa", f"tour-{tag}-*")))
    if stops:
        dirs = [d for d in dirs if os.path.basename(d)[len(f"tour-{tag}-"):] in stops]
    rows = []
    for d in dirs:
        shots = sorted(glob.glob(os.path.join(d, "qa-*-step*.png")))[1:]  # skip the warp screen
        if shots:
            rows.append((os.path.basename(d), shots))
    cell_w, cell_h = 480, 270
    for page in range(0, len(rows), 4):
        chunk = rows[page:page + 4]
        cols = max(len(s) for _, s in chunk)
        sheet = Image.new("RGB", (cell_w * cols, (cell_h + 18) * len(chunk)), (20, 20, 20))
        draw = ImageDraw.Draw(sheet)
        for r, (name, shots) in enumerate(chunk):
            y = r * (cell_h + 18)
            draw.text((4, y + 2), name, fill=(255, 255, 255))
            for c, path in enumerate(shots):
                sheet.paste(Image.open(path).convert("RGB").resize((cell_w, cell_h)), (c * cell_w, y + 18))
        out = os.path.join(ROOT, "runtime", "_qa", f"sheet-{tag}-{page // 4}.png")
        sheet.save(out)
        print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
