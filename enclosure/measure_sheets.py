"""Measurement sheets: what is known (green) and what still needs measuring (orange letters)."""
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Circle, FancyArrowPatch, Polygon

OK, ASK, INK, BG = "#1c7c3c", "#d9620a", "#222222", "#f6f5f1"

def dim(ax, p0, p1, text, known, off=(0, 0), ext=None, fs=11):
    c = OK if known else ASK
    if ext:
        for a, b in ext:
            ax.plot([a[0], b[0]], [a[1], b[1]], color=c, lw=0.7, zorder=8)
    ax.add_patch(FancyArrowPatch(p0, p1, arrowstyle="<|-|>", mutation_scale=11, color=c, lw=1.3, zorder=9, shrinkA=0, shrinkB=0))
    mx, my = (p0[0] + p1[0]) / 2 + off[0], (p0[1] + p1[1]) / 2 + off[1]
    if known:
        ax.text(mx, my, text, ha="center", va="center", fontsize=fs, color=c, weight="bold", zorder=10,
                bbox=dict(fc=BG, ec="none", pad=1.5))
    else:
        ax.text(mx, my, text, ha="center", va="center", fontsize=fs + 3, color="white", weight="bold", zorder=10,
                bbox=dict(boxstyle="circle,pad=0.28", fc=ASK, ec="none"))

def sheet(title, sub, w=15, h=9.6):
    fig, ax = plt.subplots(figsize=(w, h), dpi=140)
    fig.patch.set_facecolor(BG); ax.set_aspect("equal"); ax.axis("off")
    fig._t = (title, sub)
    return fig, ax

def titles(fig, ax, xc, ytop):
    ax.text(xc, ytop, fig._t[0], ha="center", va="bottom", fontsize=17, weight="bold", color=INK)
    ax.text(xc, ytop - 5.5, fig._t[1], ha="center", va="bottom", fontsize=11, color="#555")

def legend(ax, x, y, rows, fs=10.5, dy=6.6):
    for i, (k, t) in enumerate(rows):
        ax.text(x, y - i * dy, k, ha="center", va="center", fontsize=fs + 1.5, color="white", weight="bold",
                bbox=dict(boxstyle="circle,pad=0.25", fc=ASK, ec="none"))
        ax.text(x + 5, y - i * dy, t, ha="left", va="center", fontsize=fs, color=INK)

# ================================================================= ESP32 sheet
fig, ax = sheet("Sheet 1: ESP32 on its carrier board",
                "Green = I have it.   Orange letter = please measure.   All in mm.")
L, W = 77.3, 62.9
# ---- top view
ax.text(L / 2, W + 17, "From above", ha="center", fontsize=12.5, weight="bold", color=INK)
ax.add_patch(Rectangle((0, 0), L, W, fc="#1b1c20", ec="#000", lw=1.2))
for y0 in (5.0, W - 5.0 - 7.5):
    ax.add_patch(Rectangle((2.5, y0), 72.3, 7.5, fc="#2e9c55", ec="#1b5e33"))
    for i in range(19):
        ax.add_patch(Circle((4.4 + i * 3.81, y0 + 3.75), 1.2, fc="#d7d9dc", ec="#55585e", lw=0.4))
ax.add_patch(Rectangle((9, 17.5), 55.5, 28, fc="#2a2c33", ec="#000"))
ax.add_patch(Rectangle((11, 22.5), 18, 16, fc="#b9bcc2", ec="#6b6e75")); ax.text(20, 30.5, "ESP32", ha="center", va="center", fontsize=9, color="#333", weight="bold")
ax.add_patch(Rectangle((58.5, 27.5), 6, 7.8, fc="#cfd2d8", ec="#6b6e75")); ax.text(54.5, 31.4, "USB", ha="right", va="center", fontsize=8.5, color="#ddd")
holes = [(3.2, 3.2), (L - 3.2, 3.2), (3.2, W - 3.2), (L - 3.2, W - 3.2)]
for hx, hy in holes:
    ax.add_patch(Circle((hx, hy), 1.65, fc=BG, ec="#888", lw=0.8))
ax.text(-3, -3.5, "4 corner holes, about 3.3 mm (same as the test plate)", ha="left", va="top", fontsize=9.5, color=OK, weight="bold")
dim(ax, (0, W + 9), (L, W + 9), "77.3", True, ext=[((0, W), (0, W + 11)), ((L, W), (L, W + 11))])
dim(ax, (-9, 0), (-9, W), "62.9", True, ext=[((0, 0), (-11, 0)), ((0, W), (-11, W))])
# A: holes long way (outer edge to outer edge), B: short way
dim(ax, (3.2 - 1.65, -12), (L - 3.2 + 1.65, -12), "A", False, ext=[((1.55, 3.2), (1.55, -14)), ((L - 1.55, 3.2), (L - 1.55, -14))])
dim(ax, (L + 20, 3.2 - 1.65), (L + 20, W - 3.2 + 1.65), "B", False, ext=[((L - 3.2, 1.55), (L + 22, 1.55)), ((L - 3.2, W - 1.55), (L + 22, W - 1.55))])
# C: long edge to USB centre ; D: USB mouth set-back from the short edge
dim(ax, (L + 9, 0), (L + 9, 31.4), "C", False, ext=[((64.5, 31.4), (L + 11, 31.4)), ((L, 0), (L + 11, 0))])
dim(ax, (64.5, 40.5), (L, 40.5), "D", False, off=(0, 4.6), ext=[((64.5, 35.3), (64.5, 42)), ((L, 35.3), (L, 42))])

# ---- side view
sx, sy = 128, 14
ax.text(sx + L / 2, W + 17, "From the side, lying on the desk", ha="center", fontsize=12.5, weight="bold", color=INK)
ax.plot([sx - 16, sx + L + 30], [sy, sy], color="#666", lw=2.2); ax.text(sx - 16, sy - 3.2, "desk", ha="left", fontsize=9.5, color="#666")
for i in range(19):
    ax.add_patch(Rectangle((sx + 4 + i * 3.81, sy), 0.7, 2.2, fc="#aaa", ec="none"))
ax.add_patch(Rectangle((sx, sy + 2.2), L, 1.6, fc="#1b1c20", ec="#000"))
ax.add_patch(Rectangle((sx + 2.5, sy + 3.8), 72.3, 10, fc="#2e9c55", ec="#1b5e33", alpha=0.45))
ax.add_patch(Rectangle((sx + 12, sy + 3.8), 50, 8.5, fc="#111", ec="#000"))
ax.add_patch(Rectangle((sx + 9, sy + 12.3), 55.5, 1.6, fc="#2a2c33", ec="#000"))
ax.add_patch(Rectangle((sx + 11, sy + 13.9), 18, 3.2, fc="#b9bcc2", ec="#6b6e75"))
ax.add_patch(Rectangle((sx + 58.5, sy + 13.9), 6, 2.8, fc="#cfd2d8", ec="#6b6e75")); ax.text(sx + 61.5, sy + 19.2, "USB", ha="center", fontsize=8.5, color=INK)
top = sy + 17.1
dim(ax, (sx - 9, sy), (sx - 9, top), "E", False, ext=[((sx + 11, top), (sx - 11, top))])
dim(ax, (sx + L + 10, sy), (sx + L + 10, sy + 15.3), "F", False, ext=[((sx + 64.5, sy + 15.3), (sx + L + 12, sy + 15.3))])
dim(ax, (sx + L + 22, sy), (sx + L + 22, sy + 3.8), "G", False, off=(5, 0), ext=[((sx + L, sy + 3.8), (sx + L + 24, sy + 3.8))])
ax.text(sx + L / 2, sy + 30, "The depth rod at the end of the\ncallipers is the easy way for E, F, G", ha="center", fontsize=9.5, color="#555", style="italic")

legend(ax, -8, -25, [
    ("A", "Corner holes, long way: one small inside jaw\nin each hole, spread them apart, read the display"),
    ("B", "Corner holes, short way: same method"),
    ("C", "From the long edge of the carrier to the middle of the USB socket"),
    ("D", "From the short edge of the carrier to the mouth of the USB socket (my guess: 11)"),
])
legend(ax, 128, -25, [
    ("E", "Desk to the highest point of the whole stack"),
    ("F", "Desk to the middle of the USB socket"),
    ("G", "Desk to the top surface of the big carrier board"),
])
titles(fig, ax, 109, W + 32)
ax.set_xlim(-18, 236); ax.set_ylim(-54, W + 42)
fig.savefig("out/sheet1_esp32.png", bbox_inches="tight", facecolor=BG, pad_inches=0.2)

# ================================================================= breakout sheet
fig, ax = sheet("Sheet 2: DE-15 breakout board",
                "Green = I have it.   Orange letter = please measure.   All in mm.   Same for both boards unless you see a difference.")
Wb, Db = 31.0, 37.2
# ---- top view (connector pointing left)
ax.text(8, 50, "From above", ha="center", fontsize=12.5, weight="bold", color=INK)
ax.add_patch(Rectangle((0, 0), Db, Wb, fc="#1d7a45", ec="#0f4526", lw=1.2))
for y0 in (4.2, Wb - 4.2 - 7):
    ax.add_patch(Rectangle((3.5, y0), 30.5, 7, fc="#58c77f", ec="#1b5e33"))
    for i in range(8):
        ax.add_patch(Circle((5.4 + i * 3.81, y0 + 3.5), 1.2, fc="#d7d9dc", ec="#55585e", lw=0.4))
ax.add_patch(Rectangle((-5.6, 7), 5.6, 17, fc="#2f55b5", ec="#1c3373"))            # connector body behind the flange
ax.add_patch(Rectangle((-6.4, Wb / 2 - 15.4), 0.8, 30.8, fc="#cfd2d8", ec="#6b6e75"))  # flange
ax.add_patch(Rectangle((-12.3, Wb / 2 - 8.4), 5.9, 16.8, fc="#b9bcc2", ec="#6b6e75"))  # shell
ax.annotate("", xy=(19, Wb / 2 + 24), xytext=(19, Wb / 2 + 15.2), arrowprops=dict(arrowstyle="-|>", color="#777", lw=1.2))
ax.text(22, Wb / 2 + 22.5, "wires leave sideways", fontsize=9, color="#666", va="center")
dim(ax, (0, -8), (Db, -8), "37.2", True, ext=[((0, 0), (0, -10)), ((Db, 0), (Db, -10))])
dim(ax, (-12.3, -17), (Db, -17), "49.5", True, ext=[((-12.3, 7), (-12.3, -19)), ((Db, -8), (Db, -19))])
dim(ax, (-21, Wb / 2 - 15.4), (-21, Wb / 2 + 15.4), "30.8", True, ext=[((-6.4, Wb / 2 - 15.4), (-23, Wb / 2 - 15.4)), ((-6.4, Wb / 2 + 15.4), (-23, Wb / 2 + 15.4))])
dim(ax, (Db + 10, 0), (Db + 10, Wb), "H", False, ext=[((Db, 0), (Db + 12, 0)), ((Db, Wb), (Db + 12, Wb))])
ax.text(-21, Wb / 2 - 21, "metal flange", ha="center", fontsize=9, color=OK)

# ---- side view
sx, sy = 86, 6
ax.text(sx + 12, 50, "From the side", ha="center", fontsize=12.5, weight="bold", color=INK)
pcb_y = sy + 8
ax.add_patch(Rectangle((sx, pcb_y - 3.6), Db, 3.6, fc="#333", ec="#111", alpha=0.55, hatch="...")); ax.text(sx + Db / 2, pcb_y - 6.2, "foam: take it off", ha="center", fontsize=9, color="#555")
ax.add_patch(Rectangle((sx, pcb_y), Db, 1.6, fc="#1d7a45", ec="#0f4526"))
ax.add_patch(Rectangle((sx + 3.5, pcb_y + 1.6), 30.5, 10, fc="#58c77f", ec="#1b5e33"))
ax.add_patch(Rectangle((sx - 5.6, pcb_y - 3.4), 5.6, 8.4, fc="#2f55b5", ec="#1c3373"))
fl_top = pcb_y + 0.8 + 6.25
ax.add_patch(Rectangle((sx - 6.4, fl_top - 12.5), 0.8, 12.5, fc="#cfd2d8", ec="#6b6e75"))
ax.add_patch(Rectangle((sx - 12.3, pcb_y + 0.8 - 4.1), 5.9, 8.2, fc="#b9bcc2", ec="#6b6e75"))
dim(ax, (sx - 19, pcb_y + 1.6), (sx - 19, fl_top), "J", False, off=(-5, 0), ext=[((sx - 6.4, fl_top), (sx - 21, fl_top)), ((sx, pcb_y + 1.6), (sx - 21, pcb_y + 1.6))])
dim(ax, (sx + Db + 9, pcb_y + 1.6), (sx + Db + 9, pcb_y + 11.6), "K", False, off=(5, 0), ext=[((sx + 34, pcb_y + 11.6), (sx + Db + 11, pcb_y + 11.6)), ((sx + Db, pcb_y + 1.6), (sx + Db + 11, pcb_y + 1.6))])
ax.text(sx + Db / 2, pcb_y + 17, "top surface of the green board\nis the reference for J and K", ha="center", fontsize=9, color="#555", style="italic")

# ---- front view
fx, fy = 172, 18
ax.text(fx, 50, "From the front", ha="center", fontsize=12.5, weight="bold", color=INK)
ax.add_patch(Rectangle((fx - 15.4, fy - 6.25), 30.8, 12.5, fc="#cfd2d8", ec="#6b6e75", lw=1.1))
ax.add_patch(Polygon([(fx - 8.4, fy + 4.1), (fx + 8.4, fy + 4.1), (fx + 7.0, fy - 4.1), (fx - 7.0, fy - 4.1)], closed=True, fc="#2f55b5", ec="#6b6e75", lw=1.4, joinstyle="round"))
for s in (-1, 1):
    ax.add_patch(Circle((fx + s * 12.5, fy), 1.5, fc=BG, ec="#6b6e75"))
dim(ax, (fx - 12.5, fy - 12), (fx + 12.5, fy - 12), "25.0", True, ext=[((fx - 12.5, fy), (fx - 12.5, fy - 14)), ((fx + 12.5, fy), (fx + 12.5, fy - 14))])
dim(ax, (fx + 22, fy - 6.25), (fx + 22, fy + 6.25), "12.5", True, off=(6.5, 0), ext=[((fx + 15.4, fy - 6.25), (fx + 24, fy - 6.25)), ((fx + 15.4, fy + 6.25), (fx + 24, fy + 6.25))])
ax.text(fx, fy + 11, "standard sizes, confirmed by the test plate?", ha="center", fontsize=9, color=OK)

legend(ax, -22, -31, [
    ("H", "Width of the green board itself (my guess: 31)"),
    ("J", "How far the top edge of the metal flange stands above the top surface of the green board"),
    ("K", "Height of the green screw terminals above the top surface of the green board"),
])
titles(fig, ax, 88, 66)
ax.set_xlim(-32, 208); ax.set_ylim(-52, 76)
fig.savefig("out/sheet2_breakout.png", bbox_inches="tight", facecolor=BG, pad_inches=0.2)
print("ok")
