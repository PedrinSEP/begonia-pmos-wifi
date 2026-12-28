#!/usr/bin/env python3
import os, select, struct, subprocess, threading, time
import cairo
import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Gdk', '4.0')
gi.require_version('Gio', '2.0')
gi.require_version('Gtk4LayerShell', '1.0')
from gi.repository import Gtk, Gdk, Gio, GLib, Gtk4LayerShell

TOUCH_DEV = '/dev/input/by-path/platform-11019000.spi-cs-0-event'
FIFO_PATH = '/run/edge-back.fifo'

PHYS_W = 1080.0
PHYS_H = 2340.0
EDGE_PX = 60.0
ACTIVATE_DX = 18.0
COMMIT_DX = 145.0
MAX_DX = 280.0

# Logical size of the compact edge-pinned pill overlay
BOX_W = 72
BOX_H = 200

EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
ABS_MT_SLOT = 0x2f
ABS_MT_POSITION_X = 0x35
ABS_MT_POSITION_Y = 0x36
ABS_MT_TRACKING_ID = 0x39
BTN_TOUCH = 0x14a
INPUT_EVENT_FMT = '<qqHHi'
INPUT_EVENT_SZ = 24

DIALOG_CAPTION_HINTS = (
    'open file', 'abrir arquivo', 'choose', 'escolher', 'selecionar',
    'select file', 'save as', 'salvar como', 'flutter picker', 'picker',
    'permissão', 'permission'
)

BACK_CTX_XML = '''
<node>
  <interface name="org.begonia.BackContext">
    <method name="Update">
      <arg type="s" name="cls" direction="in"/>
      <arg type="s" name="cap" direction="in"/>
      <arg type="b" name="is_dialog" direction="in"/>
      <arg type="b" name="is_modal" direction="in"/>
    </method>
  </interface>
</node>
'''

def emit_key(cmd):
    try:
        with open(FIFO_PATH, 'w') as f:
            f.write(cmd + '\n')
    except Exception:
        pass

def haptic_tick():
    try:
        subprocess.Popen(['fbcli', '-E', 'button-released', '-t', '1'],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except Exception:
        pass

class BackOverlay(Gtk.Application):
    def __init__(self):
        super().__init__(application_id='org.begonia.AndroidBackOverlay')
        self.side = None
        self.applied_side = None
        self.y_frac = 0.5
        self.progress = 0.0
        self.committed = False
        self.releasing = False
        self.alpha = 0.0
        self.win = None
        self.area = None
        self.tick_id = None
        self.lock = threading.Lock()
        self.active_cls = ''
        self.active_cap = ''
        self.active_is_dialog = False
        self.active_is_modal = False

    def choose_action(self):
        cls = self.active_cls.lower()
        cap = self.active_cap.lower()
        if self.active_is_modal or self.active_is_dialog:
            return 'esc'
        if any(h in cls for h in ('xdg-desktop-portal', 'kdialog', 'zenity', 'filechooser', 'polkit')):
            return 'esc'
        if any(h in cap for h in DIALOG_CAPTION_HINTS):
            return 'esc'
        return 'back'

    def on_dbus_call(self, conn, sender, obj_path, iface, method, params, inv):
        if method == 'Update':
            cls, cap, is_dlg, is_mod = params.unpack()
            with self.lock:
                self.active_cls = cls or ''
                self.active_cap = cap or ''
                self.active_is_dialog = bool(is_dlg)
                self.active_is_modal = bool(is_mod)
            inv.return_value(None)

    def get_monitor_height(self):
        disp = Gdk.Display.get_default()
        if disp is not None:
            mons = disp.get_monitors()
            if mons.get_n_items() > 0:
                geo = mons.get_item(0).get_geometry()
                if geo.height > 200:
                    return float(geo.height)
        # Fallback for 1080x2340 @ scale 2
        return 1170.0

    def apply_position(self, side, y_frac):
        # Pin directly to the exact left or right physical edge of the screen
        if side != self.applied_side:
            if side == 'right':
                Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.LEFT, False)
                Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.RIGHT, True)
            else:
                Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.RIGHT, False)
                Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.LEFT, True)
            self.applied_side = side

        mon_h = self.get_monitor_height()
        cy = max(BOX_H * 0.5 + 32.0, min(mon_h - BOX_H * 0.5 - 24.0, y_frac * mon_h))
        top_margin = int(round(cy - BOX_H * 0.5))
        Gtk4LayerShell.set_margin(self.win, Gtk4LayerShell.Edge.TOP, top_margin)

    def do_activate(self):
        self.hold()
        conn = self.get_dbus_connection()
        if conn is not None:
            node = Gio.DBusNodeInfo.new_for_xml(BACK_CTX_XML)
            conn.register_object('/org/begonia/BackContext', node.interfaces[0],
                                 self.on_dbus_call, None, None)

        self.win = Gtk.ApplicationWindow(application=self)
        self.win.set_decorated(False)
        self.win.set_resizable(False)
        self.win.set_default_size(BOX_W, BOX_H)

        css = Gtk.CssProvider()
        css.load_from_data(b'window, drawingarea { background: transparent; }')
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )

        Gtk4LayerShell.init_for_window(self.win)
        Gtk4LayerShell.set_layer(self.win, Gtk4LayerShell.Layer.OVERLAY)
        Gtk4LayerShell.set_namespace(self.win, 'begonia-back-gesture')
        Gtk4LayerShell.set_exclusive_zone(self.win, -1)
        Gtk4LayerShell.set_keyboard_mode(self.win, Gtk4LayerShell.KeyboardMode.NONE)
        Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.TOP, True)
        Gtk4LayerShell.set_anchor(self.win, Gtk4LayerShell.Edge.LEFT, True)
        self.applied_side = 'left'

        self.area = Gtk.DrawingArea()
        self.area.set_content_width(BOX_W)
        self.area.set_content_height(BOX_H)
        self.area.set_draw_func(self.on_draw)
        self.win.set_child(self.area)

        self.win.connect('realize', self.on_realize)
        self.win.connect('map', self.on_realize)
        self.win.set_visible(False)

        t = threading.Thread(target=self.touch_loop, daemon=True)
        t.start()

    def on_realize(self, widget):
        surf = self.win.get_surface()
        if surf is not None:
            surf.set_input_region(cairo.Region())

    def ensure_anim(self):
        if self.tick_id is None:
            self.tick_id = GLib.timeout_add(16, self.on_anim_tick)

    def on_anim_tick(self):
        with self.lock:
            releasing = self.releasing
            if releasing:
                self.alpha = max(0.0, self.alpha - 0.14)
                self.progress = max(0.0, self.progress - 0.12)
                done = (self.alpha <= 0.01)
            else:
                self.alpha = min(1.0, self.alpha + 0.25)
                done = False
            side = self.side
            y_frac = self.y_frac
            if done:
                self.side = None
                self.releasing = False
                self.committed = False
                self.progress = 0.0
                self.alpha = 0.0
                self.win.set_visible(False)
                self.tick_id = None
                return False

        if side:
            self.apply_position(side, y_frac)
        if not self.win.get_visible():
            self.win.set_visible(True)
            self.on_realize(self.win)
        self.area.queue_draw()
        return True

    def on_draw(self, area, cr, width, height):
        with self.lock:
            side = self.side
            p = self.progress
            committed = self.committed
            alpha = self.alpha

        if not side or alpha <= 0.01 or p <= 0.01:
            return

        e = 1.0 - (1.0 - p) ** 2.2
        cy = height * 0.5
        pill_h = min(height - 12.0, 132.0 + 26.0 * e)
        pull_w = min(width - 6.0, (44.0 if committed else 36.0) * e + 10.0 * p)

        cr.save()
        if side == 'right':
            cr.translate(width, 0)
            cr.scale(-1.0, 1.0)

        half = pill_h * 0.5
        cr.new_path()
        cr.move_to(0, cy - half)
        cr.curve_to(0, cy - half * 0.52, pull_w, cy - half * 0.42, pull_w, cy)
        cr.curve_to(pull_w, cy + half * 0.42, 0, cy + half * 0.52, 0, cy + half)
        cr.close_path()

        if committed:
            cr.set_source_rgba(0.95, 0.97, 0.96, 0.92 * alpha)
        else:
            cr.set_source_rgba(0.11, 0.12, 0.14, 0.78 * alpha)
        cr.fill_preserve()
        cr.set_source_rgba(0.0, 0.0, 0.0, 0.12 * alpha) if committed else cr.set_source_rgba(1.0, 1.0, 1.0, 0.25 * alpha)
        cr.set_line_width(1.2)
        cr.stroke()

        ax = pull_w * (0.48 if committed else 0.44)
        s = (7.5 + 2.2 * e) * (1.08 if committed else 1.0)
        cr.set_line_width(2.8)
        cr.set_line_cap(cairo.LINE_CAP_ROUND)
        cr.set_line_join(cairo.LINE_JOIN_ROUND)
        cr.set_source_rgba(0.08, 0.09, 0.10, 0.98 * alpha) if committed else cr.set_source_rgba(1.0, 1.0, 1.0, min(1.0, 0.55 + 0.45 * e) * alpha)
        cr.move_to(ax + s * 0.55, cy - s)
        cr.line_to(ax - s * 0.45, cy)
        cr.line_to(ax + s * 0.55, cy + s)
        cr.stroke()
        cr.restore()

    def touch_loop(self):
        while True:
            try:
                fd = os.open(TOUCH_DEV, os.O_RDONLY | os.O_NONBLOCK)
            except Exception:
                time.sleep(2.0)
                continue

            slot = 0
            cur_x = cur_y = start_x = start_y = 0.0
            down = tracking = active = canceled = committed = False
            side = None

            try:
                while True:
                    r, _, _ = select.select([fd], [], [], 1.0)
                    if not r:
                        continue
                    data = os.read(fd, INPUT_EVENT_SZ * 64)
                    if not data:
                        break
                    for off in range(0, len(data) - (len(data) % INPUT_EVENT_SZ), INPUT_EVENT_SZ):
                        _, _, et, code, val = struct.unpack_from(INPUT_EVENT_FMT, data, off)
                        if et == EV_ABS:
                            if code == ABS_MT_SLOT:
                                slot = val
                            elif slot == 0:
                                if code == ABS_MT_POSITION_X:
                                    cur_x = float(val)
                                elif code == ABS_MT_POSITION_Y:
                                    cur_y = float(val)
                                elif code == ABS_MT_TRACKING_ID:
                                    if val >= 0:
                                        tracking = down = True
                                        start_x = -1.0
                                        active = canceled = committed = False
                                        side = None
                                    else:
                                        tracking = down = False
                        elif et == EV_KEY and code == BTN_TOUCH and val == 0:
                            down = False
                        elif et == EV_SYN and code == 0:
                            if down and tracking:
                                if start_x < 0:
                                    start_x = cur_x
                                    start_y = cur_y
                                    if start_x <= EDGE_PX:
                                        side = 'left'
                                    elif start_x >= PHYS_W - EDGE_PX:
                                        side = 'right'
                                    else:
                                        canceled = True
                                elif side and not canceled:
                                    dx = (cur_x - start_x) if side == 'left' else (start_x - cur_x)
                                    dy = abs(cur_y - start_y)
                                    if not active and dx >= ACTIVATE_DX:
                                        if dy > dx * 1.4:
                                            canceled = True
                                        else:
                                            active = True
                                    if active:
                                        p = max(0.0, min(1.0, dx / MAX_DX))
                                        now_commit = (dx >= COMMIT_DX)
                                        if now_commit and not committed:
                                            haptic_tick()
                                        committed = now_commit
                                        def _upd(s=side, yf=cur_y/PHYS_H, pr=p, cm=committed):
                                            with self.lock:
                                                self.side = s
                                                self.y_frac = yf
                                                self.progress = pr
                                                self.committed = cm
                                                self.releasing = False
                                            self.ensure_anim()
                                            return False
                                        GLib.idle_add(_upd)
                            elif not down and (active or committed):
                                do_fire = committed
                                active = committed = False
                                side = None
                                def _rel(fire=do_fire):
                                    with self.lock:
                                        self.releasing = True
                                        action = self.choose_action()
                                    self.ensure_anim()
                                    if fire:
                                        emit_key(action)
                                    return False
                                GLib.idle_add(_rel)
            except Exception:
                pass
            finally:
                os.close(fd)
            time.sleep(0.5)

if __name__ == '__main__':
    app = BackOverlay()
    app.run(None)
