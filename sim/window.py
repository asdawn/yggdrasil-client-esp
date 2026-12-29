"""Desktop display, hit testing and keyboard matrix for the six physical buttons."""

import tkinter as tk

from PIL import Image, ImageDraw, ImageTk

KEYS = {
    "up": 1,
    "w": 1,
    "down": 2,
    "s": 2,
    "left": 4,
    "a": 4,
    "right": 8,
    "d": 8,
    "z": 16,
    "return": 16,
    "x": 32,
    "escape": 32,
}
BG = "#121d2c"


class Shell:
    """Draw the case once per key change, independently of the emulated LCD."""

    def __init__(self, scale):
        self.lcd = 160 * scale, 128 * scale
        self.width, self.height = self.lcd[0] + 424, self.lcd[1] + 170
        w, y = self.width, self.height // 2 - 22
        self.buttons = {
            1: (110, y - 44),
            2: (110, y + 44),
            4: (66, y),
            8: (154, y),
            16: (w - 73, y - 25),
            32: (w - 145, y + 25),
        }

    def hit(self, x, y):
        for key, (cx, cy) in self.buttons.items():
            if key < 16 and max(abs(x - cx), abs(y - cy)) <= 22:
                return key
            if key >= 16 and (x - cx) ** 2 + (y - cy) ** 2 <= 35**2:
                return key
        return 0

    def draw(self, keys):
        w, h = self.width, self.height
        image = Image.new("RGB", (w * 2, h * 2), BG)
        draw = ImageDraw.Draw(image)

        def box(left, top, right, bottom, radius, color):
            draw.rounded_rectangle(
                (2 * left, 2 * top, 2 * right, 2 * bottom), radius * 2, fill=color
            )

        def disc(x, y, r, color):
            draw.ellipse((2 * (x - r), 2 * (y - r), 2 * (x + r), 2 * (y + r)), fill=color)

        def triangle(points, color):
            draw.polygon([(2 * x, 2 * y) for x, y in points], fill=color)

        box(13, 24, w - 13, h - 24, 76, "#0a131f")
        box(13, 12, w - 13, h - 32, 76, "#087880")
        box(13, 8, w - 13, h - 42, 73, "#9dffe4")
        box(15, 13, w - 15, h - 45, 70, "#46c6b7")
        box(19, 14, w - 19, h - 54, 66, "#61d6c2")
        box(182, 25, w - 182, h - 59, 29, "#b1f8dc")
        box(182, 23, w - 182, h - 62, 29, "#22515b")
        box(184, 25, w - 184, h - 64, 28, "#243348")
        box(205, 56, w - 205, h - 86, 6, "#0b1424")
        for x in range(w // 2 - 14, w // 2 + 16, 7):
            disc(x, h - 75, 1, "#6b8797")
        # Cat emblem on the upper edge
        cx = w // 2
        for side in (-1, 1):
            triangle([(cx + side * 10, 32), (cx + side * 10, 40), (cx + side * 2, 38)], "#8fe6cf")
        box(cx - 10, 36, cx + 10, 47, 5, "#8fe6cf")
        for offset in (-4, 4):
            disc(cx + offset, 41, 1.5, BG)
        disc(w - 213, 41, 4, "#0d2230")
        disc(w - 213, 41, 2.5, "#9efa73")
        x, y = 110, h // 2 - 22
        disc(x, y, 78, "#8de8cc")
        disc(x, y - 3, 78, "#33aa9f")
        for dy, color, r in ((5, "#142035", 24), (-2, "#536782", 22), (0, "#354961", 22)):
            box(x - r, y - 65 + dy, x + r, y + 65 + dy, 9, color)
            box(x - 65, y - r + dy, x + 65, y + r + dy, 9, color)
        disc(x, y, 17, "#25354d")
        disc(x, y + 2, 14, "#31435a")
        for key, (u, v) in self.buttons.items():
            down = keys & key
            if key < 16:
                dx, dy = (u - x) // 44, (v - y) // 44
                if down:
                    box(u - 18, v - 18, u + 18, v + 18, 5, "#202e43")
                triangle(
                    [
                        (u + 10 * dx, v + 10 * dy),
                        (u - 5 * dx + 9 * dy, v - 5 * dy + 9 * dx),
                        (u - 5 * dx - 9 * dy, v - 5 * dy - 9 * dx),
                    ],
                    "#ffdb75" if down else "#95b0c9",
                )
                continue
            disc(u, v + 3, 39, "#96f0cd")
            disc(u, v, 39, "#29968f")
            disc(u, v + 2, 33, "#803f42" if key == 32 else "#97672f")
            v += 2 if down else -5
            disc(u, v, 32, "#ffb494" if key == 32 else "#fff4b1")
            disc(u, v + 2, 31, "#ff7368" if key == 32 else "#ffca52")
        for i in range(5):
            x = w - 150 + 19 * i
            for j in range(-1, 2):
                disc(x, h - 87 + 12 * j, 3, "#258d8a")
        return image.resize((w, h), Image.Resampling.LANCZOS)


class Window:
    def __init__(self, root, device, scale):
        self.root = root
        self.device = device
        self.shell = Shell(scale)
        root.title("小喵机模拟器  ·  遗迹传说")
        root.resizable(False, False)
        w, h = self.shell.width, self.shell.height
        self.canvas = tk.Canvas(root, width=w, height=h, highlightthickness=0, bg=BG)
        self.canvas.pack()
        self.case = self.canvas.create_image(0, 0, anchor="nw")
        self.lcd = self.canvas.create_image(212, 63, anchor="nw")
        self.labels = {
            key: self.canvas.create_text(
                0,
                0,
                text=label,
                font=("Helvetica", -25, "bold"),
                fill="#563039" if key == 32 else "#643f25",
            )
            for key, label in ((16, "A"), (32, "B"))
        }
        self.canvas.create_text(
            w // 2,
            h - 11,
            text="WASD / ↑↓←→   移动       Z / Enter   A       X / Esc   B       长按 B   菜单",
            font=("TkDefaultFont", -13),
            fill="#c0d8e4",
        )
        self.held = {}
        self.pending = {}
        self.mask, self.drawn = 0, -1
        root.bind("<KeyPress>", self.press)
        root.bind("<KeyRelease>", self.release)
        root.bind("<FocusOut>", self.blur)
        self.canvas.bind("<ButtonPress-1>", self.pointer)
        self.canvas.bind("<ButtonRelease-1>", lambda _: self.set_key("mouse", 0))
        self.frame()

    def set_key(self, name, value):
        if value:
            self.held[name] = value
        else:
            self.held.pop(name, None)
        mask = 0
        for bit in self.held.values():
            mask |= bit
        if mask != self.mask:
            self.mask = mask
            self.device.step(mask)

    def press(self, event):
        name = event.keysym.lower()
        if name in self.pending:
            self.root.after_cancel(self.pending.pop(name))
        if name in KEYS:
            self.set_key(name, KEYS[name])

    def release(self, event):
        # X11 can send artificial release/press pairs during keyboard auto-repeat.
        name = event.keysym.lower()

        def finish():
            self.pending.pop(name, None)
            self.set_key(name, 0)

        if name in self.held and name not in self.pending:
            self.pending[name] = self.root.after_idle(finish)

    def pointer(self, event):
        self.set_key("mouse", self.shell.hit(event.x, event.y))

    def blur(self, event):
        self.held.clear()
        self.set_key("mouse", 0)

    def frame(self):
        if self.drawn != self.mask:
            self.drawn = self.mask
            self.skin = ImageTk.PhotoImage(self.shell.draw(self.mask))
            self.canvas.itemconfigure(self.case, image=self.skin)
            for key, label in self.labels.items():
                x, y = self.shell.buttons[key]
                self.canvas.coords(label, x, y + (3 if self.mask & key else -4))
        self.device.step(self.mask)
        picture = self.device.picture()
        if picture:
            self.picture = ImageTk.PhotoImage(
                picture.resize(self.shell.lcd, Image.Resampling.NEAREST)
            )
            self.canvas.itemconfigure(self.lcd, image=self.picture)
        self.root.after(16, self.frame)


def run(device, scale):
    try:
        root = tk.Tk()
    except tk.TclError as exc:
        raise SystemExit(f"无法打开图形窗口。无桌面环境可用 --verify 验证。\n{exc}") from exc
    Window(root, device, scale)
    root.mainloop()
