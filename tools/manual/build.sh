#!/usr/bin/env bash
# Build the user manual: docs/manual/ShackBoard-Manual.pdf
#
#   tools/manual/build.sh             everything: pictures, PDF, checks, page previews
#   tools/manual/build.sh --pdf       PDF, checks and previews only (after a change to the words; pictures as they are)
#
# What it does, in order:
#   1. builds the standalone demo of the setup page (firmware/webdev/build_standalone.py)
#   2. draws the pictures of the panel from the firmware's own demo frames  -> docs/manual/img/board/
#   3. takes the screenshots of the demo setup page, with numbered callouts -> docs/manual/img/shots/
#   4. prints docs/manual/manual.html to PDF with headless Chrome (two or more passes, for the page numbers)
#   5. checks the PDF text for cross-references that did not resolve; the build fails if it finds one
#   6. writes a PNG of every page for proof-reading                         -> $MANUAL_PREVIEW (default below)
#
# It never talks to a real board: the screenshots come from the demo, so no private Wi-Fi name or address can
# appear in the manual.
#
# Needs: Google Chrome (or CHROME=/path/to/chrome), Node 22 or newer, python3. The first run makes a Python
# virtual environment in tools/manual/.venv and installs pymupdf into it (this needs the internet once).
# To use another Python that already has pymupdf: MANUAL_PYTHON=/path/to/python tools/manual/build.sh
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
here="$root/tools/manual"
man="$root/docs/manual"
out="$here/.out"
preview="${MANUAL_PREVIEW:-$out/pages}"
mkdir -p "$out"
export MANUAL_TMP="${MANUAL_TMP:-$out/tmp}"
mkdir -p "$MANUAL_TMP"

if [ -z "${MANUAL_PYTHON:-}" ]; then
  if [ ! -x "$here/.venv/bin/python" ]; then
    echo "build.sh: making tools/manual/.venv with pymupdf"
    python3 -m venv "$here/.venv"
    "$here/.venv/bin/python" -m pip install --quiet pymupdf
  fi
  export MANUAL_PYTHON="$here/.venv/bin/python"
fi

if [ "${1:-}" != "--pdf" ]; then
  python3 "$root/firmware/webdev/build_standalone.py"
  python3 "$here/led.py" "$man/img/board"
  python3 "$here/led.py" "$man/img/board" --hero clock     # the cover picture, at print resolution
  rm -f "$man/img/shots/"*.png
  node "$here/shots.mjs" "$root/firmware/webdev/dist/setup-demo.html" "$man/img/shots"
fi

node "$here/pdf.mjs" "$man/manual.html" "$man/ShackBoard-Manual.pdf"
"$MANUAL_PYTHON" "$here/pages.py" check "$man/ShackBoard-Manual.pdf"
"$MANUAL_PYTHON" "$here/pages.py" png "$man/ShackBoard-Manual.pdf" "$preview"
echo "build.sh: done. PDF: $man/ShackBoard-Manual.pdf   page previews: $preview"
