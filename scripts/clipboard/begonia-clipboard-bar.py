#!/usr/bin/env python3
"""
Gboard-style mobile clipboard history strip for postmarketOS (xiaomi-begonia).

- Watches Wayland clipboard continuously via `wl-paste --type text --watch cliphist store`.
- Automatically appears right above `plasma-keyboard` whenever
  `org.kde.kwin.VirtualKeyboard.visible` becomes true (and hides when closed).
- Uses Gtk4LayerShell with KeyboardMode.NONE so tapping a chip NEVER steals focus.
- Tapping a chip copies that entry back to the active clipboard and sends
  Ctrl+V (`paste`) — or Ctrl+Shift+V (`paste_shift`) in terminals — via
  /run/edge-back.fifo (`begonia-edge-back` persistent uinput device).
"""
import configparser, os, subprocess, threading, time
import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Gdk', '4.0')
gi.require_version('Gio', '2.0')
gi.require_version('Gtk4LayerShell', '1.0')
from gi.repository import Gtk, Gdk, Gio, GLib, Gtk4LayerShell

FIFO_PATH = '/run/edge-back.fifo'
CONF_PATH = os.path.expanduser('~/.config/begonia-clipboard.conf')
MAX_ITEMS = 12
TERMINAL_HINTS = ('qmlkonsole', 'konsole', 'foot', 'kitty', 'alacritty', 'kgx', 'terminal')

CSS = b'''
window {
    background: transparent;
}
.bar {
    background: rgba(24, 26, 30, 0.94);
    border: 1px solid rgba(255, 255, 255, 0.14);
    border-radius: 16px;
    padding: 4px 6px;
    margin: 0px 8px;
}
button.chip {
    background: rgba(255, 255, 255, 0.10);
    color: #f2f5f4;
    border: 1px solid rgba(255, 255, 255, 0.08);
    border-radius: 12px;
    padding: 5px 11px;
    margin: 0px 3px;
    font-family: "Noto Sans";
    font-size: 11px;
    min-height: 28px;
}
button.chip:active {
    background: rgba(102, 204, 153, 0.45);
}
button.iconbtn {
    background: rgba(255, 255, 255, 0.08);
    color: #cfd6d4;
    border: none;
    border-radius: 11px;
    padding: 4px 9px;
    margin-left: 3px;
    font-size: 12px;
    min-height: 28px;
    min-width: 28px;
}
button.iconbtn:active {
    background: rgba(255, 90, 90, 0.45);
}
label.empty {
    color: rgba(255, 255, 255, 0.55);
    font-size: 11px;
    padding: 0px 8px;
}
'''

CTX_XML = '''
<node>
  <interface name="org.begonia.ClipboardBar">
    <method name="SetActiveClass">
      <arg type="s" name="cls" direction="in"/>
    </method>
    <method name="Refresh"/>
    <method name="Toggle"/>
  </interface>
</node>
'''

def load_margin_bottom():
    cfg = configparser.ConfigParser()
    if os.path.exists(CONF_PATH):
        try:
            cfg.read(CONF_PATH)
            return cfg.getint('bar', 'margin_bottom', fallback=310)
        except Exception:
            pass
    return 310

def haptic_tick():
    try:
        subprocess.Popen(['fbcli', '-E', 'button-released', '-t', '1'],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except Exception:
        pass

def emit_paste(active_cls):
    cmd = 'paste_shift' if any(h in active_cls.lower() for h in TERMINAL_HINTS) else 'paste'
    try:
        with open(FIFO_PATH, 'w') as f:
            f.write(cmd + '\n')
    except Exception:
        pass

def get_cliphist_items():
    try:
        out = subprocess.check_output(['cliphist', 'list'], stderr=subprocess.DEVNULL, timeout=2)
        lines = [l for l in out.decode('utf-8', errors='replace').splitlines() if '\t' in l]
        items = []
        seen = set()
        for line in lines:
            cid, preview = line.split('\t', 1)
            text = ' '.join(preview.split())
            if not text or text in seen:
                continue
            if text.startswith('[[ binary data'):
                continue
            seen.add(text)
            label = text if len(text) <= 24 else (text[:23] + '…')
            items.append((cid, label))
            if len(items) >= MAX_ITEMS:
                break
        return items
    except Exception:
        return []

class ClipboardBar(Gtk.Application):
    def __init__(self):
        super().__init__(application_id='org.begonia.ClipboardBar')
        self.win = None
        self.chip_box = None
        self.active_cls = ''
        self.kbd_visible = False
        self.dismissed_for_session = False
        self.watcher_proc = None
        self.margin_bottom = load_margin_bottom()

    def on_dbus_call(self, conn, sender, obj_path, iface, method, params, inv):
        if method == 'SetActiveClass':
            (cls,) = params.unpack()
            self.active_cls = cls or ''
        elif method == 'Refresh':
            GLib.idle_add(self.refresh_chips)
        elif method == 'Toggle':
            def _tog():
                if self.win.get_visible():
                    self.dismissed_for_session = True
                    self.win.set_visible(False)
                else:
                    self.dismissed_for_session = False
                    self.refresh_chips()
                    self.win.set_visible(True)
                return False
            GLib.idle_add(_tog)
        inv.return_value(None)

    def start_watcher(self):
        def _run():
            while True:
                try:
                    self.watcher_proc = subprocess.Popen(
                        ['wl-paste', '--type', 'text', '--watch', 'sh', '-c',
                         'cliphist store && gdbus call --session --dest org.begonia.ClipboardBar '
                         '--object-path /org/begonia/ClipboardBar '
                         '--method org.begonia.ClipboardBar.Refresh >/dev/null 2>&1 || true'],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
                    )
                    self.watcher_proc.wait()
                except Exception:
                    pass
                time.sleep(2.0)
        threading.Thread(target=_run, daemon=True).start()

    def query_kbd_visible(self):
        try:
            conn = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            res = conn.call_sync(
                'org.kde.KWin', '/VirtualKeyboard',
                'org.freedesktop.DBus.Properties', 'Get',
                GLib.Variant('(ss)', ('org.kde.kwin.VirtualKeyboard', 'visible')),
                GLib.VariantType('(v)'), Gio.DBusCallFlags.NONE, 1000, None
            )
            return bool(res.unpack()[0])
        except Exception:
            return False

    def on_kbd_changed(self, conn, sender, path, iface, sig, params):
        vis = self.query_kbd_visible()
        self.apply_kbd_state(vis)

    def apply_kbd_state(self, vis):
        if vis != self.kbd_visible:
            self.kbd_visible = vis
            if vis:
                self.dismissed_for_session = False
                self.refresh_chips()
            else:
                self.dismissed_for_session = False
        should_show = self.kbd_visible and not self.dismissed_for_session and bool(self.has_items)
        if self.win is not None:
            self.win.set_visible(should_show)

    def on_chip_clicked(self, btn, cid):
        haptic_tick()
        def _do_paste():
            try:
                raw = subprocess.check_output(['cliphist', 'decode', cid], timeout=2)
                p = subprocess.Popen(['wl-copy'], stdin=subprocess.PIPE)
                p.communicate(input=raw, timeout=2)
                time.sleep(0.06)
                emit_paste(self.active_cls)
            except Exception:
                pass
        threading.Thread(target=_do_paste, daemon=True).start()

    def on_clear_clicked(self, btn):
        haptic_tick()
        try:
            subprocess.call(['cliphist', 'wipe'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except Exception:
            pass
        self.refresh_chips()

    def on_close_clicked(self, btn):
        self.dismissed_for_session = True
        self.win.set_visible(False)

    def refresh_chips(self):
        child = self.chip_box.get_first_child()
        while child is not None:
            nxt = child.get_next_sibling()
            self.chip_box.remove(child)
            child = nxt

        items = get_cliphist_items()
        self.has_items = bool(items)
        if not items:
            lbl = Gtk.Label(label='Área de transferência vazia')
            lbl.add_css_class('empty')
            self.chip_box.append(lbl)
        else:
            for cid, label in items:
                b = Gtk.Button(label=label)
                b.add_css_class('chip')
                b.set_focus_on_click(False)
                b.set_can_focus(False)
                b.connect('clicked', self.on_chip_clicked, cid)
                self.chip_box.append(b)

        if self.win is not None:
            self.win.set_visible(self.kbd_visible and not self.dismissed_for_session and self.has_items)
        return False

    def do_activate(self):
        self.hold()
        self.has_items = False

        conn = self.get_dbus_connection()
        if conn is not None:
            node = Gio.DBusNodeInfo.new_for_xml(CTX_XML)
            conn.register_object('/org/begonia/ClipboardBar', node.interfaces[0],
                                 self.on_dbus_call, None, None)
            conn.signal_subscribe(
                'org.kde.KWin', 'org.kde.kwin.VirtualKeyboard', 'visibleChanged',
                '/VirtualKeyboard', None, Gio.DBusSignalFlags.NONE,
                self.on_kbd_changed
            )

        css = Gtk.CssProvider()
        css.load_from_data(CSS)
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )

        self.win = Gtk.ApplicationWindow(application=self)
        self.win.set_decorated(False)
        self.win.set_resizable(False)
        self.win.set_can_focus(False)

        Gtk4LayerShell.init_for_window(self.win)
        Gtk4LayerShell.set_layer(self.win, Gtk4LayerShell.Layer.OVERLAY)
        Gtk4LayerShell.set_namespace(self.win, 'begonia-clipboard-bar')
        Gtk4LayerShell.set_exclusive_zone(self.win, 0)
        Gtk4LayerShell.set_keyboard_mode(self.win, Gtk4LayerShell.KeyboardMode.NONE)
        Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.LEFT, True)
        Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.RIGHT, True)
        Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.BOTTOM, True)
        Gtk4LayerShell.set_margin(self.win, Gtk4LayerShell.Edge.BOTTOM, self.margin_bottom)

        outer = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        outer.add_css_class('bar')
        outer.set_hexpand(True)

        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.NEVER)
        scroll.set_hexpand(True)
        scroll.set_kinetic_scrolling(True)

        self.chip_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=0)
        scroll.set_child(self.chip_box)
        outer.append(scroll)

        btn_clr = Gtk.Button(label='Limpar')
        btn_clr.add_css_class('iconbtn')
        btn_clr.set_can_focus(False)
        btn_clr.connect('clicked', self.on_clear_clicked)
        outer.append(btn_clr)

        btn_x = Gtk.Button(label='×')
        btn_x.add_css_class('iconbtn')
        btn_x.set_can_focus(False)
        btn_x.connect('clicked', self.on_close_clicked)
        outer.append(btn_x)

        self.win.set_child(outer)
        self.refresh_chips()
        self.apply_kbd_state(self.query_kbd_visible())
        self.start_watcher()

if __name__ == '__main__':
    ClipboardBar().run(None)
