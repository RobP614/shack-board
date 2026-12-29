#!/usr/bin/env bash
# Make the two files Lulu wants for a coil-bound US Letter copy of the manual, in docs/manual/lulu/ (not committed):
#   ShackBoard-Manual-Lulu-interior.pdf   the manual with 0.125 in bleed, even page count
#   ShackBoard-Manual-Lulu-cover.pdf      wraparound cover, 17.25 x 11.25 in, from docs/manual/cover.html
# Run tools/manual/build.sh first if the manual has changed: this starts from docs/manual/ShackBoard-Manual.pdf.
# It needs the same Chrome, Node and Python as build.sh (MANUAL_PYTHON overrides tools/manual/.venv).
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
here="$root/tools/manual"
man="$root/docs/manual"
lulu="$man/lulu"
py="${MANUAL_PYTHON:-$here/.venv/bin/python}"
[ -x "$py" ] || { echo "lulu.sh: no Python with pymupdf; run tools/manual/build.sh --pdf first" >&2; exit 1; }
export MANUAL_TMP="${MANUAL_TMP:-$here/.out/tmp}"
mkdir -p "$lulu" "$MANUAL_TMP"

src="$man/ShackBoard-Manual.pdf"
interior="$lulu/ShackBoard-Manual-Lulu-interior.pdf"
cover="$lulu/ShackBoard-Manual-Lulu-cover.pdf"

"$py" "$here/lulu.py" interior "$src" "$interior"
node "$here/cover-pdf.mjs" "$man/cover.html" "$cover"
"$py" "$here/lulu.py" check "$src" "$interior" "$cover" "$lulu/preview"
