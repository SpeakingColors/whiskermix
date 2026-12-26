#!/usr/bin/python3
"""A stand-in for the desktop's system tray, for tests: waits for WhiskerMix to sign up, reads its icon and menu as Plasma does, and can
click. Usage: tray_host.py OUT.png [open|quit ...]   Needs python3-gi and python3-pil."""
import sys, time
from gi.repository import Gio, GLib
X = """<node><interface name='org.kde.StatusNotifierWatcher'><method name='RegisterStatusNotifierItem'><arg type='s' direction='in'/></method>
<property name='IsStatusNotifierHostRegistered' type='b' access='read'/><property name='ProtocolVersion' type='i' access='read'/></interface></node>"""
bus = Gio.bus_get_sync(Gio.BusType.SESSION); loop = GLib.MainLoop(); found = []
def called(c, sender, path, iface, method, args, inv): found.append(sender); inv.return_value(None); loop.quit()
bus.register_object('/StatusNotifierWatcher', Gio.DBusNodeInfo.new_for_xml(X).interfaces[0], called, None, None)
Gio.bus_own_name_on_connection(bus, 'org.kde.StatusNotifierWatcher', 0, None, None)
GLib.timeout_add_seconds(15, loop.quit); loop.run()
if not found: sys.exit('no icon signed up at the tray')
def ask(path, iface, method, args): return bus.call_sync(found[0], path, iface, method, args, None, 0, 4000).unpack()
p = ask('/StatusNotifierItem', 'org.freedesktop.DBus.Properties', 'GetAll', GLib.Variant('(s)', ('org.kde.StatusNotifierItem',)))[0]
print('item:', p['Id'], p['Status'], p['Menu'], 'sizes', [i[0] for i in p['IconPixmap']], 'tooltip', p['ToolTip'][2:])
from PIL import Image
w, h, d = max(p['IconPixmap'], key=lambda i: i[0]); d = bytes(d)
im = Image.frombytes('RGBA', (w, h), bytes(b for i in range(0, len(d), 4) for b in (d[i + 1], d[i + 2], d[i + 3], d[i]))); im.save(sys.argv[1])
if len({c for _, c in im.getcolors(1 << 20)}) < 20 or im.getpixel((0, 0))[3] != 0: sys.exit('the icon is empty or a square')
menu = ask(p['Menu'], 'com.canonical.dbusmenu', 'GetLayout', GLib.Variant('(iias)', (0, -1, [])))[1]
print('menu:', [m[1].get('label', m[1].get('type')) for m in menu[2]])
for what in sys.argv[2:]:
    if what == 'open': ask('/StatusNotifierItem', 'org.kde.StatusNotifierItem', 'Activate', GLib.Variant('(ii)', (0, 0)))
    if what == 'quit': ask(p['Menu'], 'com.canonical.dbusmenu', 'Event', GLib.Variant('(isvu)', (3, 'clicked', GLib.Variant('s', ''), 0)))
    time.sleep(1); print('clicked', what)
