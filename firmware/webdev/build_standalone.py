#!/usr/bin/env python3
"""Inline style.css, mock-api.js, schema.json, frames.json (if present) and app.js into one
self-contained HTML file: firmware/webdev/dist/setup-demo.html"""
import json, pathlib, re

here = pathlib.Path(__file__).resolve().parent
data = here.parent / "data"
out = here / "dist" / "setup-demo.html"

def safe_js(s: str) -> str:
    return s.replace("</script", "<\\/script")

page = (data / "index.html").read_text()
css = (data / "style.css").read_text()
app = (data / "app.js").read_text()
mock = (here / "mock-api.js").read_text()
schema = json.dumps(json.loads((here / "schema.json").read_text()), separators=(",", ":"))
frames_path = here / "frames.json"
frames = json.dumps(json.loads(frames_path.read_text()), separators=(",", ":")) if frames_path.exists() else "null"

page = re.sub(r'<link rel="stylesheet" href="style.css">', lambda m: "<style>\n" + css + "\n</style>", page)
page = page.replace("(mock board)", "")
scripts = (
    "<script>window.__MOCK_SCHEMA__=" + safe_js(schema) + ";window.__MOCK_FRAMES__=" + safe_js(frames) + ";</script>\n"
    "<script>\n" + safe_js(mock) + "\n</script>\n"
    "<script>\n" + safe_js(app) + "\n</script>"
)
page = page.replace('<script src="app.js"></script>', scripts)
page = page.replace("<title>Shack Board Setup</title>", "<title>Shack Board Setup (demo)</title>\n"
    '<meta name="claude:search" content="Demo of the setup page for a 64 by 32 LED ham radio shack display. '
    'Shows a live LED-dot preview of the board and tabs for station, location, screens, display, alerts and system settings, '
    'running against sample data with no board connected. Dark, large-print, phone-first settings app.">')
out.parent.mkdir(exist_ok=True)
out.write_text(page)
print(f"wrote {out} ({out.stat().st_size} bytes)")
