#!/usr/bin/env python3
"""Builds the interactive mockup: docs/mockups/*.dc.html (single pages) and docs/mockup/index.html (all pages in one file).
Mixer, Settings and Routing are written here and follow the app's own positions. FX, MIDI hub and Pulse 16 are the approved design pages in pages/; they only get the shared header.
Usage: python3 tools/mockup/build.py"""
import json, os, re
H = os.path.dirname(os.path.abspath(__file__)); R = os.path.join(H, '..', '..'); rd = lambda *p: open(os.path.join(*p), encoding='utf-8').read()
TABS = [('Mixer', 'WhiskerMix', 275, 61), ('Routing', 'WhiskerRouting', 339, 73), ('MIDI hub', 'WhiskerMIDI', 415, 78), ('Pulse 16', 'WhiskerPulse', 496, 78), ('FX', 'WhiskerFX', 577, 42), ('Settings', 'WhiskerSettings', 624, 76)]
LOGO = '<svg width="36" height="34" viewBox="-232 -22 464 440" aria-label="cat logo" style="position:absolute;left:0;top:3px"><path d="M-210 0 L-81 74 Q0 40 81 74 L210 0 L208 185 C200 300 105 365 0 395 C-105 365 -200 300 -208 185 Z" fill="#0E0D0C" stroke="#F4EFE6" stroke-width="22" stroke-linejoin="round"></path><path d="M153 164 C105 153 50 193 33 243 C88 255 144 223 153 164 Z M-153 164 C-105 153 -50 193 -33 243 C-88 255 -144 223 -153 164 Z" fill="#F4EFE6"></path></svg>'
def header(page):   # 40 px high, as in the app (src/app/MockFrame.h); x is counted from the left edge of the content, 54 px into the window
    o = '<div class="wmhead" style="position:relative;width:974px;height:40px;flex:none">' + LOGO + '<span style="position:absolute;left:47px;top:7px;font-size:15px;line-height:1;font-weight:700;letter-spacing:.1em">WHISKERMIX</span><span style="position:absolute;left:47px;top:27px;font-size:8.5px;line-height:1;font-weight:600;letter-spacing:.06em;color:#B9B6AE;white-space:nowrap">studio hub · mixer + MIDI hub</span>'
    o += '<nav aria-label="WhiskerMix sections" style="position:absolute;left:216px;top:0;width:436px;height:40px;box-sizing:border-box;background:#1F2125;border:1px solid #4A4E57;border-radius:8px"></nav>'
    for t, f, x, w in TABS: o += '<a href="%s.dc.html"%s style="position:absolute;left:%dpx;top:5px;width:%dpx;height:30px;border-radius:6px;display:flex;align-items:center;justify-content:center;text-decoration:none;font-size:10px;font-weight:700;background:%s;color:%s">%s</a>' % (f, ' aria-current="page"' if f == page else '', x - 54, w, '#01FCDC' if f == page else 'transparent', '#1E1F23' if f == page else '#B9B6AE', t)
    pill = 'position:absolute;top:5px;height:30px;border-radius:15px;border:1px solid #6A6F7A;background:transparent;color:#CFCCC4;font-family:inherit;font-size:9.5px;cursor:pointer;padding:0'; rnd = 'position:absolute;top:4px;width:32px;height:32px;border-radius:50%;border:1px solid #4A4E57;background:#3D4048;color:#ECEAE4;font-family:inherit;cursor:pointer;padding:0'
    o += '<button type="button" title="Keeps the window above the others" onclick="var s=this.style,v=s.background===\'rgb(1, 252, 220)\';s.background=v?\'transparent\':\'#01FCDC\';s.color=v?\'#CFCCC4\':\'#111\'" style="%s;left:728px;width:90px">Stay on top</button><button type="button" title="Window size: pick a size, or drag an edge; the shape is kept" style="%s;left:827px;width:59px">⤡ 100%%</button><button type="button" title="What this page does" style="%s;left:904px;font-size:12px;font-weight:700">i</button><button type="button" title="Gear menu" style="%s;left:942px;font-size:13px">⚙</button></div>' % (pill, pill, rnd, rnd)
    return o
def spacebar():     # workspace, quick slots, save, load, undo, redo: second line of the app's header
    b = 'position:absolute;top:0;height:28px;border-radius:5px;border:1px solid #4A4E57;background:%s;color:#ECEAE4;font:600 %spx \'IBM Plex Sans\',system-ui,sans-serif;cursor:pointer;padding:0'
    o = '<div style="position:absolute;left:20px;top:64px;width:700px;height:28px"><button type="button" title="Which workspace is open" style="%s;left:0;width:187px;border-color:#01FCDC;font-weight:400">💾 Workspace: Studio main ▾</button>' % (b % ('#1F2125', 10))
    for i in range(5): o += '<button type="button" title="Quick workspace %d" onclick="[].forEach.call(this.parentNode.querySelectorAll(\'.q\'),function(x){x.style.background=\'#1F2125\';x.style.color=\'#ECEAE4\'});this.style.background=\'#01FCDC\';this.style.color=\'#111\'" class="q" style="%s;left:%dpx;width:26px;font-weight:400">%d</button>' % (i + 1, b % ('#1F2125', 9.5), 190 + 29 * i, i + 1)
    for t, x, w, tip, c in (('Save', 335, 48, 'Save the workspace to a file', '#3D4048'), ('Load...', 387, 59, 'Open a workspace file', '#3D4048'), ('↶', 448, 30, 'Undo', '#1F2125'), ('↷', 481, 30, 'Redo', '#1F2125')): o += '<button type="button" title="%s" style="%s;left:%dpx;width:%dpx">%s</button>' % (tip, b % (c, 9.5), x, w, t)
    return o + '</div>'
WOOD = re.search(r'background:url\((data:image/[^)]+)\)', rd(H, 'pages', 'WhiskerFX.html')).group(1)
cheek = lambda side: '<div aria-hidden="true" class="wood-cheek" style="width:34px;flex:none;align-self:stretch;background:url(%s) center/100%% 100%% no-repeat;box-shadow:inset 0 0 0 1px rgba(0,0,0,.45)"></div>' % WOOD
FONTS = '<link href="https://fonts.googleapis.com/css2?family=IBM+Plex+Sans:wght@400;600;700&family=IBM+Plex+Mono:wght@500&display=swap" rel="stylesheet">'
def page(name, title, js, space=True):
    return '<!doctype html><html lang="en"><head><meta charset="utf-8"><title>WhiskerMix · %s</title>%s<style>%s</style></head><body><x-dc style="display:block"><div style="display:flex;width:max-content;background:#0B0B0C">%s<div class="win" id="win"><div style="position:absolute;left:20px;top:18px">%s</div>%s</div>%s</div></x-dc><script>(function(){"use strict";\n%s\n%s})();</script></body></html>' % (title, FONTS, rd(H, 'common.css'), cheek('l'), header(name), spacebar() if space else '', cheek('r'), rd(H, 'common.js'), rd(H, js))
P = {'WhiskerMix': page('WhiskerMix', 'Mixer', 'mixer.js'), 'WhiskerSettings': page('WhiskerSettings', 'Settings', 'settings.js', False), 'WhiskerRouting': page('WhiskerRouting', 'Routing', 'routing.js')}
for n in ('WhiskerFX', 'WhiskerPulse', 'WhiskerMIDI'):   # the first line of the old header goes, the shared one comes in
    s = rd(H, 'pages', n + '.html'); a = s.index('<div style="display: flex; align-items: center; gap: 10px; height: 40px">'); b = a; d = 0
    for m in re.finditer(r'<div\b|</div>', s[a:]):
        d += 1 if m.group() != '</div>' else -1
        if d == 0: b = a + m.end(); break
    P[n] = s[:a] + header(n) + s[b:]
ix = os.path.join(R, 'docs', 'mockup', 'index.html'); s = rd(ix); k = 'type="application/json">'; a = s.index(k) + len(k); b = s.index('</script>', a); D = json.loads(s[a:b])
order = ['WhiskerMix', 'WhiskerSettings', 'WhiskerFX', 'WhiskerPulse', 'WhiskerMIDI', 'WhiskerRouting']; D['pages'] = {n: P[n].replace(FONTS, '') for n in order}
open(ix, 'w', encoding='utf-8').write(s[:a] + json.dumps(D, ensure_ascii=False).replace('<', '\\u003c') + s[b:])
for n in order:
    out = P[n] if FONTS in P[n] else P[n].replace('<style>', FONTS + '<style>', 1)
    out = re.sub(r'<script>(?=\(function\(\)\{ ?/\* 0)', '<script>', out); open(os.path.join(R, 'docs', 'mockups', n + '.dc.html'), 'w', encoding='utf-8').write(out)
print('built', {n: len(P[n]) for n in order})
