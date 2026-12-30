#!/usr/bin/env python3
"""Adds WhiskerMix's own icons to the built-in icon font (assets/fonts/NotoEmoji-SemiBold.ttf) and to the mockup. Needs fonttools and brotli.
U+E087 = studio monitor (big), U+E088 = desk monitors (small pair). Own drawings. Running it again replaces them."""
import base64, io, math, os, re
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.subset import Subsetter, Options
from fontTools.ttLib import TTFont
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); F = os.path.join(R, 'assets/fonts/NotoEmoji-SemiBold.ttf')
def circle(p, x, y, r, hole):
    n = 12; k = r / math.cos(math.pi / n); a = [2 * math.pi * i / n * (1 if hole else -1) for i in range(n)]; h = math.pi / n * (1 if hole else -1)
    p.moveTo((round(x + r), round(y)))
    for i in range(n): e = a[(i + 1) % n]; p.qCurveTo((round(x + k * math.cos(a[i] + h)), round(y + k * math.sin(a[i] + h))), (round(x + r * math.cos(e)), round(y + r * math.sin(e))))
    p.closePath()
def box(p, x0, y0, x1, y1, r):   # filled, round corners
    p.moveTo((x0, y0 + r)); p.lineTo((x0, y1 - r)); p.qCurveTo((x0, y1), (x0 + r, y1)); p.lineTo((x1 - r, y1)); p.qCurveTo((x1, y1), (x1, y1 - r)); p.lineTo((x1, y0 + r)); p.qCurveTo((x1, y0), (x1 - r, y0)); p.lineTo((x0 + r, y0)); p.qCurveTo((x0, y0), (x0, y0 + r)); p.closePath()
def big():
    p = TTGlyphPen(None); box(p, 180, -347, 1520, 1797, 130)
    circle(p, 850, 300, 500, True); circle(p, 850, 300, 335, False); circle(p, 850, 300, 130, True)
    circle(p, 850, 1300, 270, True); circle(p, 850, 1300, 115, False); return p.glyph(), 1700
def small():
    p = TTGlyphPen(None)
    for x in (120, 1400):
        box(p, x, -40, x + 1000, 1400, 240); c = x + 500; circle(p, c, 400, 325, True); circle(p, c, 400, 160, False); circle(p, c, 1030, 175, True)
    box(p, 60, -347, 2460, -190, 60); return p.glyph(), 2520
f = TTFont(F); cmap = f.getBestCmap(); order = f.getGlyphOrder()
for u, name, make in ((0xE087, 'wmMonitor', big), (0xE088, 'wmDesk', small)):
    g, w = make()
    if name not in order: order = order + [name]
    f.setGlyphOrder(order); f['glyf'].glyphs[name] = g; f['glyf'].glyphOrder = order; g.recalcBounds(f['glyf']); f['hmtx'][name] = (w, g.xMin)
    if 'vmtx' in f: f['vmtx'][name] = (2400, 100)
    for t in f['cmap'].tables:
        if t.isUnicode() and t.format != 14: t.cmap[u] = name
f.save(F)
s = TTFont(F); o = Options(); o.flavor = 'woff2'; o.layout_features = []; o.notdef_outline = False; q = Subsetter(o); q.populate(unicodes=[0xE087, 0xE088]); q.subset(s); s.flavor = 'woff2'; b = io.BytesIO(); s.save(b)
C = os.path.join(R, 'tools/mockup/common.css'); css = re.sub(r"@font-face\{font-family:'WM Icons'.*?\}\n", '', open(C, encoding='utf-8').read(), flags=re.S)
open(C, 'w', encoding='utf-8').write("@font-face{font-family:'WM Icons';src:url(data:font/woff2;base64,%s) format('woff2');unicode-range:U+E087-E088}\n" % base64.b64encode(b.getvalue()).decode() + css.replace("'IBM Plex Sans',system-ui", "'IBM Plex Sans','WM Icons',system-ui").replace("'WM Icons','WM Icons'", "'WM Icons'"))
print('icons added,', len(b.getvalue()), 'bytes for the mockup')
