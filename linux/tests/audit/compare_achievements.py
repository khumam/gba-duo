"""Compare native Android and SDL menu and achievement captures without scaling."""
from pathlib import Path
import argparse
from PIL import Image, ImageChops, ImageStat


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("android", "linux", "out"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--strict",action="store_true",help="Fail above 0.2%% pixels with channel error over 40")
    args = parser.parse_args()
    failures = []
    args.out.mkdir(parents=True, exist_ok=True)
    page = ['<!doctype html><meta charset="utf-8"><title>GBADuo</title>',
            '<style>body{font:16px system-ui;background:#181426;color:white}'
            'section{display:flex}a{width:50%}img{width:100%}</style>',
            '<h1>GBADuo · Android / Linux</h1>960 × 540 · RGB · offline fixtures']
    metrics = ["view\tmean_absolute_error_255\tpct_max_channel_error_gt_24\tpct_max_channel_error_gt_40"]
    for name in ("quick-menu", "save-slots", "load-slots", "achievements", "achievement-dialog", "achievement-popup", "exit-dialog"):
        android = Image.open(args.android / f"{name}.png").convert("RGB")
        linux = Image.open(args.linux / f"{name}.bmp").convert("RGB")
        if android.size != linux.size or android.size != (960, 540):
            raise ValueError(f"Unexpected sizes {android.size} / {linux.size}")
        diff = ImageChops.difference(android, linux)
        mean = sum(ImageStat.Stat(diff).mean) / 3
        r, g, b = diff.split()
        hist = ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()
        pct = 100 * sum(hist[25:]) / sum(hist)
        strict = 100 * sum(hist[41:]) / sum(hist)
        if strict > .2:
            failures.append(name)
        metrics.append(f"{name}\t{mean:.3f}\t{pct:.3f}\t{strict:.4f}")
        page.append(f"<h2>{name}</h2>MAE {mean:.3f} / 255 · Δ &gt; 24 on {pct:.3f}% · Δ &gt; 40 on {strict:.4f}% of pixels<section>")
        for platform, frame in (("Android", android), ("Linux", linux)):
            path = f"{platform}-{name}.png"
            frame.save(args.out / path)
            page.append(f'<a href="{path}"><img alt="{platform} {name}" src="{path}"></a>')
        page.append("</section>")
    (args.out / "index.html").write_text("\n".join(page), encoding="utf-8")
    (args.out / "metrics.tsv").write_text("\n".join(metrics) + "\n")
    print("\n".join(metrics))
    if args.strict and failures:
        raise SystemExit("Strict comparison failed for " + ", ".join(failures))


if __name__ == "__main__":
    main()
