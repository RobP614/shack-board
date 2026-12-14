"""PDF helpers for the manual build (needs pymupdf: see tools/manual/build.sh).

  pages.py map PDF            print {"target-id": page-number, ...} as JSON: the page each in-document link points
                              to, read from the PDF's link annotations. Used by pdf.mjs to fill in page numbers.
  pages.py check PDF          read the PDF's text and fail (exit 1) if a cross-reference did not resolve: an empty
                              reference such as "See ." or "(see )", a "[MISSING REFERENCE" marker, an unknown page
                              "??", or a reference to "page" with no number.
  pages.py png PDF OUT_DIR    write one PNG per page (page-01.png ...) for proof-reading.
  pages.py text PDF           print the text of every page, for a read-through.

The printed page number equals the PDF page index + 1 (the cover is page 1 and carries no number).
"""
import json
import pathlib
import re
import sys

import pymupdf


def link_map(doc):
    pages = {}
    for page in doc:
        for link in page.get_links():
            name = link.get('nameddest') or link.get('name')
            if not name:
                continue
            name = name.lstrip('#')
            target = link.get('page')
            if target is None or target < 0:
                continue
            if name in pages and pages[name] != target + 1:
                raise SystemExit('pages.py: two different pages for #%s' % name)
            pages[name] = target + 1
    return dict(sorted(pages.items()))


# Each pattern is something a reader would see if a cross-reference had not been filled in.
BROKEN = [
    (r'\b[Ss]ee\s*[.;)]', 'an empty "see" reference'),
    (r'\(\s*[Ss]ee\s*\)', 'an empty "(see )" reference'),
    (r'\(\s*\)', 'empty parentheses'),
    (r'\[(MISSING|UNLABELLED|EMPTY)\b', 'a cross-reference marked as broken by manual.js'),
    (r'\?\?', 'an unknown page number'),
    (r'\bon page(?!\s*[0-9])', '"on page" with no number'),
    (r'(?<!this )(?<!the )(?<!each )(?<!that )(?<!a )(?<!same )\b(section|chapter|Figure|Table)\s*[.,;:)]', 'a reference with no number'),
    (r'\b[Ff]ollow\s*[.,;:)]', 'an empty "follow" reference'),
    (r'\b(in|to)\s+[.,;:)](\s|$)', 'a sentence that ends where a reference should be'),
]


def check(doc):
    bad = []
    for i, page in enumerate(doc):
        text = page.get_text()
        flat = re.sub(r'\s+', ' ', text)
        for pattern, what in BROKEN:
            for m in re.finditer(pattern, flat):
                a, b = max(0, m.start() - 50), min(len(flat), m.end() + 30)
                bad.append('page %d: %s: "...%s..."' % (i + 1, what, flat[a:b]))
    return bad


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    cmd, doc = argv[1], pymupdf.open(argv[2])
    if cmd == 'map':
        print(json.dumps(link_map(doc)))
    elif cmd == 'check':
        bad = check(doc)
        if bad:
            print('pages.py: unresolved cross-references in %s:' % argv[2], file=sys.stderr)
            for b in bad:
                print('  - ' + b, file=sys.stderr)
            raise SystemExit(1)
        print('pages.py: cross-reference check passed (%d pages)' % len(doc))
    elif cmd == 'png':
        out = pathlib.Path(argv[3])
        out.mkdir(parents=True, exist_ok=True)
        for old in out.glob('page-*.png'):
            old.unlink()
        for i, page in enumerate(doc):
            page.get_pixmap(dpi=110).save(str(out / ('page-%02d.png' % (i + 1))))
        print('pages.py: wrote %d page pictures to %s' % (len(doc), out))
    elif cmd == 'text':
        for i, page in enumerate(doc):
            print('\n===== page %d =====' % (i + 1))
            print(page.get_text())
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main(sys.argv)
