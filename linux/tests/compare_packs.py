"""Compare pack pages with Android's PackScreenshotTest at hdpi."""
from pathlib import Path
import sys
import json
from base64 import b64encode
from PIL import Image, ImageChops, ImageStat

references = Path(__file__).resolve().parents[2] / "app/src/test/screenshots"
names = {"pack-catalog": "Katalog", "pack-browser": "Carousel", "widgets": "Field guide", "classic": "Classic", "party-css-party": "Party",
         "party-css-detail": "Detail", "party-css-bag": "Bag"}
captures = []
failed = []
for page, name in names.items():
    folder = Path(__file__).parent / "android" if page == "widgets" or page.startswith("pack-") else references
    android = Image.open(folder / f"{page}.png").convert("RGB")
    linux = Image.open(Path(sys.argv[1]) / f"{page}.bmp").convert("RGB")
    if android.size != linux.size:
        raise AssertionError(f"{page}: expected {android.size}, got {linux.size}")
    difference = ImageChops.difference(android, linux)
    error = sum(ImageStat.Stat(difference).mean) / 3
    red, green, blue = difference.split()
    worst = ImageChops.lighter(red, ImageChops.lighter(green, blue))
    changed = sum(worst.histogram()[41:]) / (linux.width * linux.height)
    print(f"{page}: mean RGB error {error:.2f}/255, pixels over Android channel threshold {changed:.2%}")
    if "--strict" in sys.argv and changed > 0.002:
        failed.append(page)
    if error > 4:
        failed.append(page)
    if "--report" in sys.argv:
        path = Path(sys.argv[1]).resolve().parent / f"{page}.png"
        if ImageChops.difference(linux, Image.open(path).convert("RGB")).getbbox():
            raise AssertionError(f"Stale capture {path}")
        captures.append(dict(name=name, aspect=f"{linux.width}/{linux.height}", mean=f"{error:.2f}".replace(".", ","),
                             ratio=f"{changed:.2%}".replace(".", ","),
                             android=b64encode((folder / f"{page}.png").read_bytes()).decode(),
                             linux=b64encode(path.read_bytes()).decode()))

if captures:
    template = Path(__file__).with_name("pack_compare.html").read_text()
    output = Path(sys.argv[1]).resolve().parent / "companion-comparison.html"
    output.write_text(template.replace("/*CAPTURES*/[]", json.dumps(captures)))

if failed:
    raise AssertionError(f"Above comparison tolerance: {', '.join(sorted(set(failed)))}")
