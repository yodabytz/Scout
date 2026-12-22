"""Regenerate the offline picker artwork from emoji-test.txt, CLDR English annotations and Twemoji's 72x72 directory."""
import argparse
import io
import json
import re
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw


def illustration(key, artwork, sources):
    for candidate in (key, "-".join(cp for cp in key.split("-") if cp != "fe0f")):
        path = artwork / (candidate + ".png")
        if path.is_file():
            return Image.open(path).convert("RGBA")
    if key.startswith(("1faf9", "1fafa")):
        thumb = Image.open(artwork / ("1f44d" + key[5:] + ".png")).convert("RGBA")
        turn = Image.Transpose.ROTATE_90 if key.startswith("1faf9") else Image.Transpose.ROTATE_270
        return thumb.transpose(turn)
    if key == "1faeb":
        face = Image.open(artwork / "1f610.png").convert("RGBA")
        ImageDraw.Draw(face).line([(30,4), (26,16), (34,20), (29,29), (38,34), (32,43),
                                   (39,49), (34,60), (38,68)], fill="#8f602e", width=3)
        return face
    png = subprocess.check_output(["rsvg-convert", "-w", "72", "-h", "72", sources / (key + ".svg")])
    return Image.open(io.BytesIO(png)).convert("RGBA")


def generate(unicode_file, cldr_file, artwork):
    output = Path(__file__).resolve().parents[1] / "assets" / "emoji"
    keywords = json.loads(cldr_file.read_text(encoding="utf-8"))["annotations"]["annotations"]
    rows = []
    sheets = []
    for line in unicode_file.read_text(encoding="utf-8").splitlines():
        if line.startswith("# group: "):
            group = line.removeprefix("# group: ")
        elif line.startswith("# subgroup: "):
            subgroup = line.removeprefix("# subgroup: ").replace("-", " ")
        match = re.fullmatch(r"([0-9A-F ]+); (?:fully-qualified|component)\s+# (\S+) E[0-9.]+ (.+)", line)
        if not match:
            continue
        codepoints, emoji, name = match.groups()
        key = "-".join(format(int(cp, 16), "x") for cp in codepoints.split())
        image = illustration(key, artwork, output / "source").resize((48, 48), Image.Resampling.LANCZOS)
        index = len(rows)
        if index % 256 == 0:
            sheets.append(Image.new("RGBA", (768, 768)))
        sheets[-1].paste(image, (index % 16 * 48, index % 256 // 16 * 48))
        tags = keywords.get(emoji, keywords.get(emoji.replace("\ufe0f", ""), {})).get("default", [])
        rows.append("\t".join([group, emoji, name, subgroup + " " + " ".join(tags), str(index)]))
    (output / "catalog.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")
    for index, sheet in enumerate(sheets):
        sheet.save(output / f"page-{index}.png", optimize=True)
    sheets[0].crop((0, 0, 48, 48)).save(output / "grinning.png")
    resources = ["LICENSE.txt", "LICENSE-GRAPHICS.txt", "NOTICE.txt", "catalog.tsv", "grinning.png",
                 *(f"page-{i}.png" for i in range(len(sheets)))]
    (output / "emoji.qrc").write_text('<RCC>\n    <qresource prefix="/emoji">\n' +
                                      "".join(f"        <file>{f}</file>\n" for f in sorted(resources)) +
                                      "    </qresource>\n</RCC>\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("unicode_file", "cldr_file", "artwork"):
        parser.add_argument(argument, type=Path)
    args = parser.parse_args()
    generate(args.unicode_file, args.cldr_file, args.artwork)
