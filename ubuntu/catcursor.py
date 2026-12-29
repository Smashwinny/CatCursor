import argparse
import ctypes
import os
import signal
import time
from collections import deque

import cairo
import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GdkX11", "3.0")
from gi.repository import Gtk, Gdk, GLib, GdkX11
from motion import ROOT, Motion, paint


class Layer(Gtk.Window):
    def __init__(self, name):
        super().__init__(type=Gtk.WindowType.POPUP)
        self.set_title(name)
        self.set_app_paintable(True)
        self.set_visual(self.get_screen().get_rgba_visual())
        self.set_accept_focus(False)
        self.set_keep_above(True)
        self.set_default_size(300, 300)
        self.connect("draw", self.draw_frame)
        self.realize()
        self.get_window().set_pass_through(True)
        self.input_shape_combine_region(cairo.Region())

    def present_frame(self, data):
        self.data = data
        if len(data) <= 5:
            self.hide()
            return
        self.move(data[1] - 150, data[2] - 190)
        self.show()
        self.queue_draw()

    def draw_frame(self, _, ctx):
        ctx.set_operator(cairo.OPERATOR_CLEAR)
        ctx.paint()
        ctx.set_operator(cairo.OPERATOR_OVER)
        paint(ctx, self.data)
        return True


class Desktop:
    def __init__(self, options):
        self.options = options
        self.motion = Motion()
        self.pet = Layer("CatCursor")
        self.ball = Layer("CatCursor Yarn")
        self.pointer = Gdk.Display.get_default().get_default_seat().get_pointer()
        self.buttons = ctypes.CDLL(str(ROOT / "tmp/buttons.so"))
        fd = self.buttons.listen_buttons()
        if fd < 0:
            raise RuntimeError("无法监听 XInput2 鼠标事件")
        self.events = deque()
        self.start = None
        self.dragging = False
        self.sleeping = False
        self.last = time.monotonic()
        self.position = None
        GLib.io_add_watch(fd, GLib.PRIORITY_DEFAULT, GLib.IO_IN, self.on_button)
        GLib.timeout_add(20, self.tick)

    def on_button(self, *_):
        while button := self.buttons.next_button():
            if button == 1:
                self.start = self.pointer.get_position()[1:]
            elif button == -1:
                self.start = None
                if self.dragging:
                    self.events.append(("drop", 0, 0))
                    self.dragging = False
            if button in (1, 2, 3):
                self.events.append((("", "left", "both", "right")[button], 0, 0))
            elif button in (4, 5, 6, 7):
                self.events.append(("scroll", {6: -48, 7: 48}.get(button, 0),
                                    {4: -48, 5: 48}.get(button, 0)))
        return True

    def tick(self):
        try:
            self.update()
        except Exception:
            Gtk.main_quit()
            raise
        return True

    def update(self):
        now = time.monotonic()
        screen, x, y = self.pointer.get_position()
        if self.start and not self.dragging:
            if (x-self.start[0])**2 + (y-self.start[1])**2 > 36:
                self.dragging = True
                self.events.append(("drag", 0, 0))
        interval = .1 if self.sleeping else .04 if getattr(self, "state", "") in ("idle", "sit") else 0
        if not self.events and (x, y) == self.position and now-self.last < interval:
            return
        self.position = x, y
        width, height = screen.get_root_window().get_geometry()[2:4]
        action, dx, dy = self.events.popleft() if self.events else ("", 0, 0)
        state, pet, ball = self.motion.frame(now*1000, min(.05, now-self.last), x, y,
                                             width, height, self.options.coat,
                                             self.options.size, action, dx, dy)
        self.last = now
        self.sleeping = bool(pet[3])
        self.pet.present_frame(pet)
        self.ball.present_frame(ball)
        if self.options.trace and state != getattr(self, "state", None):
            print(state, flush=True)
        self.state = state


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="CatCursor for Ubuntu X11")
    parser.add_argument("--coat", choices=["black", "orange"], default="black")
    parser.add_argument("--size", type=float, default=.9, help="0.5 – 1.4")
    parser.add_argument("--seconds", type=int, default=0, help="到时自动退出")
    parser.add_argument("--trace", action="store_true", help="打印动作切换")
    args = parser.parse_args()
    if not .5 <= args.size <= 1.4:
        parser.error("大小应在 0.5 到 1.4 之间")
    if os.getenv("XDG_SESSION_TYPE") == "wayland" or not isinstance(
            Gdk.Display.get_default(), GdkX11.X11Display):
        parser.error("请使用 Ubuntu on Xorg 会话")
    if not Gdk.Screen.get_default().is_composited():
        parser.error("需要支持透明窗口的桌面合成器")
    desktop = Desktop(args)
    if args.seconds > 0:
        GLib.timeout_add_seconds(args.seconds, Gtk.main_quit)
    GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGINT, Gtk.main_quit)
    Gtk.main()
