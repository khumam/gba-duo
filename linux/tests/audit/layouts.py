"""Render initial layout trees without evaluating any pack code, for unpaired local packs."""
import csv
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

repo, out = map(Path, sys.argv[1:])
with (out.parent / "audit/matrix.tsv").open() as stream:
    rows = list(csv.DictReader(stream, delimiter="\t"))
tested = {r["pack"] for r in rows if r["pack"] != "base"}
fixture = next(r["rom"] for r in rows if r["code"] == "BPRE" and r["pack"] == "base")
rom = next(p for p in (repo / "ROMs").rglob("*") if p.name == fixture)
example = Path(__file__).resolve().parents[3] / "docs-packs/examples/classic"
with (out / "matrix.tsv").open("w") as stream:
    writer = csv.DictWriter(stream, fieldnames=list(rows[0]), delimiter="\t")
    writer.writeheader()
    for source in sorted(repo.glob("*/manifest.json")):
        m = json.loads(source.read_text())
        if m["id"] in tested:
            continue
        case = out / m["id"]
        case.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["./audit-cartridge", rom, example, tmp, case], timeout=30, check=True,
                           stdout=subprocess.DEVNULL, env=dict(os.environ, SDL_VIDEO_DRIVER="dummy",
                           SDL_AUDIO_DRIVER="dummy", AUDIT_LAYOUT_ONLY=str(source.parent)))
        writer.writerow(dict(case=m["id"], pack=m["id"], folder=source.parent.name, version=m["version"],
                             status="LAYOUT", hits=(case / "pass").read_text()))
