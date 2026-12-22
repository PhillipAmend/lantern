#!/usr/bin/env python3
"""LANTERN manual: inline the screenshots (docs/manual/img/*.png) -> build/manual/lantern-manual.html"""
import base64, re
from pathlib import Path
here = Path(__file__).resolve().parent
src = (here / "manual.src.html").read_text()
def img(m):
    data = (here / "img" / f"{m.group(1)}.png").read_bytes()
    return "data:image/png;base64," + base64.b64encode(data).decode()
out = re.sub(r"\{\{img (\w+)\}\}", img, src)
dst = here.parents[1] / "build/manual"
dst.mkdir(parents=True, exist_ok=True)
(dst / "lantern-manual.html").write_text(out)
print(dst / "lantern-manual.html", len(out) // 1024, "KiB")
