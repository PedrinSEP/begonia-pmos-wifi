#!/usr/bin/env python3
"""
Gboard-style expandable mobile clipboard drawer for postmarketOS (xiaomi-begonia).

- Collapsed strip (above virtual keyboard, full width):
  * Tap the latest copied item -> copies + pastes immediately (Ctrl+V / Ctrl+Shift+V)
  * Tap "▾ (N)" -> expands a tall, full-width vertical list with the last 12 items!
  * Tap "×" -> hides for the current typing session.
- Expanded drawer:
  * Full-width readable multi-line rows (no squinting / no broken horizontal scroll!)
  * Vertical touch scrolling + "Limpar" button + "▴" collapse button.
- Always uses Gtk4LayerShell KeyboardMode.NONE (never steals focus).
"""
import configparser, os, subprocess, threading, time
import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Gdk', '4.0')
gi.require_version('Gio', '2.0')
gi.require_version('Gtk4LayerShell', '1.0')
from gi.repository import Gtk, Gdk, Gio, GLib, Pango, Gtk4LayerShell

FIFO_PATH = '/run/edge-back.fifo'
CONF_PATH = os.path.expanduser('~/.config/begonia-clipboard.conf')
MAX_ITEMS = 12
TERMINAL_HINTS = ('qmlkonsole', 'konsole', 'foot', 'kitty', 'alacritty', 'kgx', 'terminal')

CSS = b'''
window {
    background: transparent;
}
.shell {
    background: rgba(22, 24, 28, 0.96);
    border: 1px solid rgba(255, 255, 255, 0.16);
    border-radius: 18px;
    padding: 6px 8px;
    margin: 0px 8px;
}
button.latest {
    background: rgba(255, 255, 255, 0.11);
    color: #f4f7f6;
    border: 1px solid rgba(255, 255, 255, 0.08);
    border-radius: 13px;
    padding: 8px 12px;
    font-family: "Noto Sans";
    font-size: 13px;
    min-height: 38px;
}
button.latest:active {
    background: rgba(90, 200, 145, 0.45);
}
button.row {
    background: rgba(255, 255, 255, 0.08);
    color: #f4f7f6;
    border: 1px solid rgba(255, 255, 255, 0.06);
    border-radius: 12px;
    padding: 9px 12px;
    margin: 3px 0px;
    font-family: "Noto Sans";
    font-size: 13px;
    min-height: 44px;
}
button.row:active {
    background: rgba(90, 200, 145, 0.45);
}
button.numkey {
    background: rgba(255, 255, 255, 0.09);
    color: #f4f7f6;
    border: 1px solid rgba(255, 255, 255, 0.07);
    border-radius: 10px;
    padding: 4px 0px;
    font-family: "Noto Sans";
    font-size: 15px;
    font-weight: 600;
    min-height: 36px;
}
button.numkey:active {
    background: rgba(110, 195, 155, 0.50);
}
button.iconbtn {
    background: rgba(255, 255, 255, 0.10);
    color: #e4eae8;
    border: none;
    border-radius: 12px;
    padding: 6px 11px;
    font-family: "Noto Sans";
    font-size: 13px;
    font-weight: 600;
    min-height: 38px;
}
button.iconbtn:active {
    background: rgba(120, 170, 255, 0.4);
}
button.danger {
    background: rgba(220, 75, 75, 0.22);
    color: #ffd6d6;
    border: 1px solid rgba(220, 75, 75, 0.35);
    border-radius: 12px;
    padding: 6px 12px;
    font-family: "Noto Sans";
    font-size: 12px;
    min-height: 36px;
}
label.hdr {
    color: rgba(255, 255, 255, 0.78);
    font-family: "Noto Sans";
    font-size: 12px;
    font-weight: 600;
    padding-left: 4px;
}
label.empty {
    color: rgba(255, 255, 255, 0.55);
    font-family: "Noto Sans";
    font-size: 12px;
    padding: 6px 8px;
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
            return cfg.getint('bar', 'margin_bottom', fallback=365)
        except Exception:
            pass
    return 365

def emit_key(digit):
    try:
        with open(FIFO_PATH, 'w') as f:
            f.write(f'key:{digit}\n')
    except Exception:
        pass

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
            short = text if len(text) <= 95 else (text[:94] + '…')
            items.append((cid, short))
            if len(items) >= MAX_ITEMS:
                break
        return items
    except Exception:
        return []

class ClipboardBar(Gtk.Application):
    def __init__(self):
        super().__init__(application_id='org.begonia.ClipboardBar')
        self.win = None
        self.root_box = None
        self.top_row = None
        self.drawer_revealer = None
        self.list_box = None
        self.latest_btn = None
        self.latest_lbl = None
        self.more_btn = None
        self.latest_cid = None
        self.active_cls = ''
        self.kbd_visible = False
        self.expanded = False
        self.dismissed_for_session = False
        self.items = []
        self.watcher_proc = None
        self.margin_bottom = load_margin_bottom()

    def get_panel_width(self):
        disp = Gdk.Display.get_default()
        if disp is not None:
            mons = disp.get_monitors()
            if mons.get_n_items() > 0:
                geo = mons.get_item(0).get_geometry()
                if geo.width > 200:
                    return int(geo.width) - 16
        return 524

    def on_dbus_call(self, conn, sender, obj_path, iface, method, params, inv):
        if method == 'SetActiveClass':
            (cls,) = params.unpack()
            self.active_cls = cls or ''
        elif method == 'Refresh':
            GLib.idle_add(self.refresh_items)
        elif method == 'Toggle':
            def _tog():
                if self.win.get_visible():
                    self.dismissed_for_session = True
                    self.expanded = False
                    self.apply_visibility()
                else:
                    self.dismissed_for_session = False
                    self.refresh_items()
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
        if vis != self.kbd_visible:
            self.kbd_visible = vis
            self.dismissed_for_session = False
            if vis:
                self.refresh_items()
            else:
                self.expanded = False
        self.apply_visibility()

    def apply_visibility(self):
        if self.win is None:
            return
        self.drawer_revealer.set_reveal_child(self.expanded)
        self.more_btn.set_label(('▴ Fechar' if self.expanded else f'▾ {len(self.items)}'))
        should_show = self.kbd_visible and not self.dismissed_for_session
        self.top_row.set_visible(bool(self.items))
        self.win.set_visible(should_show)

    def paste_cid(self, cid):
        if not cid:
            return
        haptic_tick()
        self.expanded = False
        self.apply_visibility()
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

    def on_latest_clicked(self, btn):
        self.paste_cid(self.latest_cid)

    def on_num_clicked(self, btn, digit):
        haptic_tick()
        emit_key(digit)

    def on_more_clicked(self, btn):
        haptic_tick()
        self.expanded = not self.expanded
        self.apply_visibility()

    def on_clear_clicked(self, btn):
        haptic_tick()
        try:
            subprocess.call(['cliphist', 'wipe'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except Exception:
            pass
        self.expanded = False
        self.refresh_items()

    def on_close_clicked(self, btn):
        self.expanded = False
        self.dismissed_for_session = True
        self.apply_visibility()

    def refresh_items(self):
        self.items = get_cliphist_items()
        if self.items:
            self.latest_cid, latest_txt = self.items[0]
            self.latest_lbl.set_text(latest_txt)
            self.latest_btn.set_sensitive(True)
        else:
            self.latest_cid = None
            self.latest_lbl.set_text('Área de transferência vazia')
            self.latest_btn.set_sensitive(False)

        child = self.list_box.get_first_child()
        while child is not None:
            nxt = child.get_next_sibling()
            self.list_box.remove(child)
            child = nxt

        for cid, txt in self.items:
            b = Gtk.Button()
            b.add_css_class('row')
            b.set_hexpand(True)
            b.set_can_focus(False)
            b.set_focus_on_click(False)
            lbl = Gtk.Label(label=txt)
            lbl.set_xalign(0.0)
            lbl.set_wrap(True)
            lbl.set_wrap_mode(Pango.WrapMode.WORD_CHAR)
            lbl.set_lines(2)
            lbl.set_ellipsize(Pango.EllipsizeMode.END)
            b.set_child(lbl)
            b.connect('clicked', lambda _btn, c=cid: self.paste_cid(c))
            self.list_box.append(b)

        self.apply_visibility()
        return False

    def do_activate(self):
        self.hold()
        panel_w = self.get_panel_width()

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

        self.root_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.root_box.add_css_class('shell')
        self.root_box.set_size_request(panel_w, -1)
        self.root_box.set_hexpand(True)

        # Expandable vertical drawer (above the quick-paste strip)
        self.drawer_revealer = Gtk.Revealer()
        self.drawer_revealer.set_transition_type(Gtk.RevealerTransitionType.SLIDE_UP)
        self.drawer_revealer.set_transition_duration(140)
        self.drawer_revealer.set_reveal_child(False)

        drawer_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        hdr = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        hdr_lbl = Gtk.Label(label='Área de transferência (toque para colar)')
        hdr_lbl.add_css_class('hdr')
        hdr_lbl.set_hexpand(True)
        hdr_lbl.set_xalign(0.0)
        hdr.append(hdr_lbl)

        btn_clr = Gtk.Button(label='Limpar tudo')
        btn_clr.add_css_class('danger')
        btn_clr.set_can_focus(False)
        btn_clr.connect('clicked', self.on_clear_clicked)
        hdr.append(btn_clr)
        drawer_box.append(hdr)

        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scroll.set_min_content_height(210)
        scroll.set_max_content_height(260)
        scroll.set_propagate_natural_height(True)
        scroll.set_kinetic_scrolling(True)

        self.list_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        scroll.set_child(self.list_box)
        drawer_box.append(scroll)
        self.drawer_revealer.set_child(drawer_box)
        self.root_box.append(self.drawer_revealer)

        # Always-readable single-row quick-paste bar
        self.top_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        self.top_row.set_hexpand(True)

        self.latest_btn = Gtk.Button()
        self.latest_btn.add_css_class('latest')
        self.latest_btn.set_hexpand(True)
        self.latest_btn.set_can_focus(False)
        self.latest_btn.set_focus_on_click(False)
        self.latest_lbl = Gtk.Label(label='…')
        self.latest_lbl.set_xalign(0.0)
        self.latest_lbl.set_ellipsize(Pango.EllipsizeMode.END)
        self.latest_lbl.set_single_line_mode(True)
        self.latest_btn.set_child(self.latest_lbl)
        self.latest_btn.connect('clicked', self.on_latest_clicked)
        self.top_row.append(self.latest_btn)

        self.more_btn = Gtk.Button(label='▾ 0')
        self.more_btn.add_css_class('iconbtn')
        self.more_btn.set_can_focus(False)
        self.more_btn.connect('clicked', self.on_more_clicked)
        self.top_row.append(self.more_btn)

        btn_x = Gtk.Button(label='×')
        btn_x.add_css_class('iconbtn')
        btn_x.set_can_focus(False)
        btn_x.connect('clicked', self.on_close_clicked)
        self.top_row.append(btn_x)

        self.root_box.append(self.top_row)

        # Gboard-style permanent 1-0 number row right above the virtual keyboard
        num_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        num_row.set_homogeneous(True)
        num_row.set_hexpand(True)
        for d in '1234567890':
            nb = Gtk.Button(label=d)
            nb.add_css_class('numkey')
            nb.set_can_focus(False)
            nb.set_focus_on_click(False)
            nb.connect('clicked', self.on_num_clicked, d)
            num_row.append(nb)
        self.root_box.append(num_row)

        self.win.set_child(self.root_box)

        self.kbd_visible = self.query_kbd_visible()
        self.refresh_items()
        self.start_watcher()

if __name__ == '__main__':
    ClipboardBar().run(None)
