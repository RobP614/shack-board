"""Print-shop files for Lulu, coil-bound US Letter (needs pymupdf; run through tools/manual/lulu.sh).

  lulu.py interior MANUAL_PDF OUT_PDF   each page centred at 100% on 8.75 x 11.25 in (0.125 in white bleed), as
                                        vector, plus one blank page if needed to make the page count even.
  lulu.py check MANUAL_PDF INTERIOR COVER PREVIEW_DIR
                                        check sizes, text, fonts and safe areas; write preview PNGs.
"""
import pathlib
import sys

import pymupdf

BLEED = 9.0                                   # 0.125 in, in points
PAGE = (630.0, 810.0)                         # 8.75 x 11.25 in
COVER = (1242.0, 810.0)                       # 17.25 x 11.25 in
CENTRE = 621.0                                # the coil, 8.625 in from the left of the cover sheet


def interior(src_path, out_path):
    src, out = pymupdf.open(src_path), pymupdf.open()
    for i, page in enumerate(src):
        if abs(page.rect.width - 612) > 0.1 or abs(page.rect.height - 792) > 0.1:
            raise SystemExit('lulu.py: page %d of %s is not US Letter' % (i + 1, src_path))
        new = out.new_page(width=PAGE[0], height=PAGE[1])
        new.show_pdf_page(pymupdf.Rect(BLEED, BLEED, BLEED + 612, BLEED + 792), src, i)
    if len(out) % 2:
        out.new_page(width=PAGE[0], height=PAGE[1])
    out.save(out_path, garbage=3, deflate=True)
    print('lulu.py: wrote %s (%d pages)' % (out_path, len(out)))


def ppi(page):
    return [min(i['width'] / (i['bbox'][2] - i['bbox'][0]), i['height'] / (i['bbox'][3] - i['bbox'][1])) * 72
            for i in page.get_image_info()]


def boxes(page):
    """Bounding boxes of everything inked: text, pictures and drawn lines (white fills left out)."""
    found = [pymupdf.Rect(b[:4]) for b in page.get_text('blocks')]
    found += [pymupdf.Rect(i['bbox']) for i in page.get_image_info()]
    found += [d['rect'] for d in page.get_drawings() if not (d['type'] == 'f' and d['fill'] == (1.0, 1.0, 1.0))]
    return found


def check(manual_path, interior_path, cover_path, preview):
    manual, inner, cover = pymupdf.open(manual_path), pymupdf.open(interior_path), pymupdf.open(cover_path)
    bad = []
    for name, doc, size in (('interior', inner, PAGE), ('cover', cover, COVER)):
        sizes = sorted({(round(p.rect.width / 72, 3), round(p.rect.height / 72, 3)) for p in doc})
        print('%s: %d page(s), %s in' % (name, len(doc), sizes))
        if sizes != [(size[0] / 72, size[1] / 72)]:
            bad.append(name + ': wrong page size')
        fonts = {f[0]: f for p in doc for f in p.get_fonts(full=True)}
        loose = [f[3] for x, f in fonts.items() if f[2] != 'Type3' and not doc.extract_font(x)[3]]
        print('%s: %d fonts, not embedded: %s' % (name, len(fonts), loose or 'none'))
        if loose:
            bad.append(name + ': fonts not embedded')
    if len(cover) != 1:
        bad.append('cover: not exactly one page')
    changed = [i + 1 for i, p in enumerate(manual) if p.get_text().split() != inner[i].get_text().split()]
    print('interior: pages whose text differs from the manual: %s' % (changed or 'none'))
    if changed or len(inner) % 2 or any(inner[i].get_text().strip() or inner[i].get_image_info()
                                        for i in range(len(manual), len(inner))):
        bad.append('interior: text or page count is wrong')
    print('hero picture: interior page 1 %.0f PPI, cover %.0f PPI' % (min(ppi(inner[0])), min(ppi(cover[0]))))
    if min(ppi(inner[0]) + ppi(cover[0])) < 300:
        bad.append('hero picture below 300 PPI')

    front, back = [], []
    for r in boxes(cover[0]):
        (front if r.x0 >= CENTRE else back).append(r)
    for name, found, left, right in (('back', back, BLEED, CENTRE), ('front', front, CENTRE, COVER[0] - BLEED)):
        u = pymupdf.Rect(found[0])
        for r in found[1:]:
            u |= r
        edges = {'top': u.y0 - BLEED, 'bottom': COVER[1] - BLEED - u.y1,
                 'left': u.x0 - left, 'right': right - u.x1}
        coil = CENTRE - u.x1 if name == 'back' else u.x0 - CENTRE
        outer = [v for k, v in edges.items() if k != ('right' if name == 'back' else 'left')]
        print('cover %s: distance to trim (in) %s; to centre line %.3f; ink x %.3f-%.3f, y %.3f-%.3f'
              % (name, ', '.join('%s %.3f' % (k, v / 72) for k, v in edges.items()), coil / 72,
                 u.x0 / 72, u.x1 / 72, u.y0 / 72, u.y1 / 72))
        if min(outer) < 0.85 * 72 - 0.75 or coil < 72 - 0.75:
            bad.append('cover %s: outside the safe area' % name)

    out = pathlib.Path(preview)
    out.mkdir(parents=True, exist_ok=True)
    cover[0].get_pixmap(dpi=80).save(str(out / 'cover.png'))
    for n in (1, 17, len(inner)):
        inner[n - 1].get_pixmap(dpi=80).save(str(out / ('interior-%03d.png' % n)))
    if bad:
        raise SystemExit('lulu.py: FAILED\n  - ' + '\n  - '.join(bad))
    print('lulu.py: checks passed; previews in %s' % out)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'interior':
        interior(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 6 and sys.argv[1] == 'check':
        check(*sys.argv[2:])
    else:
        raise SystemExit(__doc__)
