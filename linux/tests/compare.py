"""Check SDL captures against the Android LibraryActivity mdpi renders."""
from pathlib import Path
import sys
from PIL import Image, ImageChops, ImageStat


def compare(mode, landmarks):
    reference = Path(__file__).parent / "android" / (mode + ".png")
    android = Image.open(reference).convert("RGB")
    linux = Image.open(Path(sys.argv[1]) / (mode + ".bmp")).convert("RGB")
    if android.size != linux.size:
        raise AssertionError(f"{mode}: expected {android.size}, got {linux.size}")
    for label, pixel in landmarks.items():
        if android.getpixel(pixel) != linux.getpixel(pixel):
            raise AssertionError(f"{mode}: {label} differs at {pixel}")
    # Skia and FreeType rasterize text and fractional strokes differently.
    difference = ImageChops.difference(android, linux)
    error = sum(ImageStat.Stat(difference).mean) / 3
    print(f"{mode}: mean absolute RGB error {error:.2f} / 255")
    if error > 4:
        raise AssertionError(f"{mode}: compare {reference} with the SDL render")


compare("list", {
    "list border": (264, 72), "selected row": (267, 210),
    "row right edge": (684, 230), "play button": (35, 460), "cartridge": (40, 230),
})
compare("shelf", {
    "platform": (32, 480), "code": (105, 475),
    "play button": (645, 472), "pointer": (480, 70),
})
compare("settings", {
    "back": (38, 28), "focus": (100, 130), "folders tile": (49, 130),
    "scraping": (300, 240), "footer": (4, 530),
})
compare("game-settings", {
    "HUD": (35, 90), "shader": (210, 147), "color tile": (52, 245),
    "cover": (450, 330), "cheats": (500, 450),
})

# Real Android activity captures, same platform, locale and preview resolution.
for page in ("controller", "mapping", "hotkeys", "touchLayout", "cover",
             "scraping", "providers", "artwork", "steam", "mirror", "cheats",
             "shader", "folders", "about", "ra"):
    compare(page, {"back": (38, 28)})
