"""
Z906 WiFi bridge enclosure, parametric (CadQuery).  Version 0.5, from measured boards and test prints.  Closed connector openings, ESP32 carrier screwed to its pads.

    python3 z906_case.py             # STEP + STL into ./out
    python3 z906_case.py --preview   # also preview PNGs (use xvfb-run when there is no display)

Looking from above, front (USB) at the bottom:

    [console DE-15 socket board] [ESP32 carrier, crosswise] [amp DE-15 plug board]
          socket out the left end       USB out the front        plug out the right end

z = 0 is the inside surface of the floor.  The DE-15 boards rest on their foam on the floor;
the ESP32 carrier sits on four corner pads and is held down by four pillars under the lid.
"""
import sys
from pathlib import Path
import cadquery as cq

# ---------------------------------------------------------------- measured (mm)
CARRIER_L, CARRIER_W, CARRIER_T = 77.3, 62.9, 1.6   # DT-Y6593 carrier; long axis runs front to back
STACK_TOP = 18.1          # highest point above the carrier's underside   (20 from the desk, tape measure)
USB_Z = 16.1              # USB socket centre above the carrier's underside (18 from the desk, tape measure)
USB_X = 1.0               # USB centre, offset from the carrier centre line toward the amp side (from photos)
USB_SETBACK = 12.5        # USB mouth behind the carrier's front edge (from photo)
BRK_W = 30.8                       # DE-15 breakout board (and foam) width
# front face of the metal flange to the back edge of the board.  The two boards differ:
# console socket board 37.2 by calliper incl. the insert tips, about 36 seen in the test print; amp plug board 49.5 by calliper.
BOARD_LEN = {"console": 36.0, "amp": 48.6}
STOP = {"console": 37.4, "amp": 49.9}     # where the back stop sits: just behind the longest plausible board
FLANGE_W, FLANGE_H = 30.8, 12.5
CONN_Z = {"console": 11.5, "amp": 11.5}   # connector centre above the underside of the foam (console checked in a test print)
# ---------------------------------------------------------------- design
WALL, FLOOR, LID_T, PANEL_T = 2.4, 2.0, 2.4, 1.6
PAD_Z = 6.0               # carrier underside above the floor (wires pass underneath)
GAP = 8.0                 # between a back stop and the carrier (wire bend room)
RIB_T = 1.6
FIT = 0.3
INNER_H = 28.0
DSUB_W, DSUB_H = 20.6, 11.6        # opening for the D-shell (test plate: fits)
INSERT_PITCH, INSERT_D = 25.0, 3.5 # the flange's threaded inserts poke through the wall (3.3 fitted in the flat test plate)
RIB_H = 5.5
USB_SLOT_W, USB_SLOT_H, USB_SLOT_X = 13.0, 11.0, USB_X   # plug body measured 10.3 wide; slot centred on the socket
HOLE_INSET = 1.13 + 3.2 / 2       # carrier corner holes: 1.13 from each board edge to the hole edge (calliper), hole taken as 3.2
PILOT_D, PAD = 2.6, 6.0           # M3 screw cuts its own thread in the pad
FENCE_FIT = 0.5
CORNER_R = 4.0

POCKET = WALL - PANEL_T
# x = 0 is the centre line of the ESP32 carrier; the case is longer on the amp side
XI = {n: CARRIER_W / 2 + GAP + RIB_T + STOP[n] - POCKET for n in STOP}   # inside face of each end wall
XL, XR = -(XI["console"] + WALL), XI["amp"] + WALL
INNER_W = CARRIER_L + 2 * FIT
OUT_L, OUT_W = XR - XL, INNER_W + 2 * WALL
YI = INNER_W / 2
SIDES = (("console", -1), ("amp", 1))
CARRIER_HOLES = [(sx * (CARRIER_W / 2 - HOLE_INSET), sy * (CARRIER_L / 2 - HOLE_INSET)) for sx in (-1, 1) for sy in (-1, 1)]
BOSSES = [(s * (XI[n] - 3.2), sy * (YI - 3.2)) for n, s in SIDES for sy in (-1, 1)]


def bx(x0, x1, y0, y1, z0, z1):
    return cq.Workplane("XY").box(abs(x1 - x0), abs(y1 - y0), abs(z1 - z0), centered=False).translate(
        (min(x0, x1), min(y0, y1), min(z0, z1)))


def tray():
    body = bx(XL, XR, -OUT_W / 2, OUT_W / 2, -FLOOR, INNER_H).edges("|Z").fillet(CORNER_R)
    body = body.edges("<Z").chamfer(0.6)
    body = body.cut(bx(-XI["console"], XI["amp"], -YI, YI, 0, INNER_H + 1).edges("|Z").fillet(CORNER_R - WALL))
    for name, s in SIDES:
        zc, xi = CONN_Z[name], XI[name]
        # pocket for the flange (thins the wall to PANEL_T), then the same closed openings as the test plate
        body = body.cut(bx(s * (xi - 0.1), s * (xi + POCKET), -FLANGE_W / 2 - 0.6, FLANGE_W / 2 + 0.6, 0, INNER_H + 1))
        d = bx(s * (xi - 0.1), s * (xi + WALL + 0.1), -DSUB_W / 2, DSUB_W / 2, zc - DSUB_H / 2, zc + DSUB_H / 2)
        body = body.cut(d.edges("|X").fillet(2.5))
        for sy in (-1, 1):
            hole = cq.Workplane("YZ").circle(INSERT_D / 2).extrude(WALL + 0.4).translate((min(s * (xi - 0.2), s * (xi + WALL + 0.2)), sy * INSERT_PITCH / 2, zc))
            body = body.cut(hole)
        # back stop behind the board and two side guides near its back corners
        xr = xi + POCKET - STOP[name]
        body = body.union(bx(s * (xr - RIB_T), s * xr, -10, 10, -0.1, RIB_H))
        for sy in (-1, 1):
            body = body.union(bx(s * (xr + 2.5), s * (xr + 8.5), sy * (BRK_W / 2 + 0.5), sy * (BRK_W / 2 + 2.1), -0.1, 5))
    # USB slot in the front wall
    zu = PAD_Z + USB_Z
    body = body.cut(bx(USB_SLOT_X - USB_SLOT_W / 2, USB_SLOT_X + USB_SLOT_W / 2, -OUT_W / 2 - 0.1, -YI + 0.1, zu - USB_SLOT_H / 2, INNER_H + 1))
    # carrier: corner pads with a fence on the outside
    for sx in (-1, 1):
        for sy in (-1, 1):
            xe = sx * CARRIER_W / 2
            body = body.union(bx(xe - sx * PAD, xe + sx * FENCE_FIT, sy * YI, sy * (YI - FIT - PAD), -0.1, PAD_Z))
            body = body.union(bx(xe + sx * FENCE_FIT, xe + sx * (FENCE_FIT + 1.8), sy * YI, sy * (YI - 5), -0.1, PAD_Z + CARRIER_T + 1.5))
    for hx, hy in CARRIER_HOLES:
        body = body.cut(cq.Workplane("XY").circle(PILOT_D / 2).extrude(PAD_Z + 1.2).translate((hx, hy, -1.2)))
        # room for the screw head next to the wall and the fence
        body = body.cut(cq.Workplane("XY").circle(3.5).extrude(INNER_H).translate((hx, hy, PAD_Z + CARRIER_T)))
    # lid screw bosses
    for px, py in BOSSES:
        body = body.union(cq.Workplane("XY").circle(3.4).extrude(INNER_H + 0.1).translate((px, py, -0.1)))
        body = body.cut(cq.Workplane("XY").circle(1.3).extrude(12).translate((px, py, INNER_H - 12)))
    return body


def lid():
    z0 = INNER_H
    plate = bx(XL, XR, -OUT_W / 2, OUT_W / 2, z0, z0 + LID_T).edges("|Z").fillet(CORNER_R).edges(">Z").chamfer(0.6)
    a, b = -XI["console"], XI["amp"]
    lip = bx(a + 0.25, b - 0.25, -YI + 0.25, YI - 0.25, z0 - 1.5, z0).cut(bx(a + 1.75, b - 1.75, -YI + 1.75, YI - 1.75, z0 - 2, z0 + 1))
    for px, py in BOSSES:
        lip = lip.cut(cq.Workplane("XY").circle(4.0).extrude(3).translate((px, py, z0 - 2.5)))
    plate = plate.union(lip)
    for px, py in BOSSES:
        plate = plate.cut(cq.Workplane("XY").circle(1.7).extrude(LID_T + 4).translate((px, py, z0 - 2)))
        plate = plate.cut(cq.Workplane("XY").circle(3.1).extrude(1.5).translate((px, py, z0 + LID_T - 1.4)))
    for text, x, y, size in (("CONSOLE", XL + 25, 0, 6.5), ("AMP", XR - 16, 0, 6.5),
                             ("Z906 WiFi", (XL + XR) / 2, 9, 9), ("USB 5V", USB_SLOT_X, -OUT_W / 2 + 8, 5)):
        t = cq.Workplane("XY").workplane(offset=z0 + LID_T - 0.4).center(x, y).text(text, size, 0.6, kind="bold")
        plate = plate.cut(t)
    return plate


def dummies():
    """Stand-ins for the boards and plugs: for the preview and the collision check."""
    out = []
    for name, s in SIDES:
        zc = CONN_Z[name]
        xf = s * (XI[name] + POCKET)                 # front face of the flange
        xb = xf - s * BOARD_LEN[name]                # back edge of the board
        top = zc - FLANGE_H / 2                      # board top surface taken level with the flange's lower edge
        body_c = "blue" if name == "console" else "dark"
        out += [("foam", bx(xb, xf - s * 1.0, -BRK_W / 2, BRK_W / 2, 0, top - 1.6)),
                ("pcb", bx(xb, xf - s * 1.0, -BRK_W / 2, BRK_W / 2, top - 1.6, top)),
                ("metal", bx(xf, xf - s * 0.8, -FLANGE_W / 2, FLANGE_W / 2, zc - FLANGE_H / 2, zc + FLANGE_H / 2)),
                (body_c, bx(xf - s * 0.8, xb + s * 33.5, -15, 15, top, zc + 4.5)),
                ("metal", bx(xf, xf + s * 6.0, -8.4, 8.4, zc - 4.1, zc + 4.1))]
        for sy in (-1, 1):
            out.append(("green", bx(xb + s * 2.5, xb + s * 33, sy * 4.5, sy * 12, top, top + 10)))
            out.append(("metal", cq.Workplane("YZ").circle(1.55).extrude(2.6).translate((xf if s > 0 else xf - 2.6, sy * 12.5, zc))))
    z = PAD_Z
    y0 = -YI + FIT
    out += [("black", bx(-CARRIER_W / 2, CARRIER_W / 2, y0, y0 + CARRIER_L, z, z + CARRIER_T)),
            ("black", bx(-13, 13, y0 + USB_SETBACK, y0 + USB_SETBACK + 52, z + CARRIER_T + 11, z + CARRIER_T + 12.6)),
            ("dark", bx(-13, 13, y0 + USB_SETBACK + 2, y0 + USB_SETBACK + 50, z + CARRIER_T, z + CARRIER_T + 11)),
            ("metal", bx(-8, 8, y0 + USB_SETBACK + 33, y0 + USB_SETBACK + 51, z + CARRIER_T + 12.6, z + STACK_TOP)),
            ("metal", bx(USB_X - 4, USB_X + 4, y0 + USB_SETBACK, y0 + USB_SETBACK + 5.5, z + USB_Z - 1.4, z + USB_Z + 1.4)),
            ("plug", bx(USB_X - 5.15, USB_X + 5.15, y0 + USB_SETBACK - 1, -OUT_W / 2 - 9, z + USB_Z - 3.6, z + USB_Z + 3.6))]
    for hx, hy in CARRIER_HOLES:
        out.append(("metal", cq.Workplane("XY").circle(2.8).extrude(2.2).translate((hx, hy, z + CARRIER_T))))
    for sx in (-1, 1):
        x1 = sx * (CARRIER_W / 2 - 5.3)
        out.append(("green", bx(x1, x1 - sx * 7.5, y0 + 5, y0 + CARRIER_L - 2.5, z + CARRIER_T, z + CARRIER_T + 10)))
    return out


COLORS = {"pcb": (0.1, 0.45, 0.25), "green": (0.3, 0.72, 0.45), "metal": (0.78, 0.78, 0.8), "black": (0.1, 0.1, 0.12),
          "dark": (0.2, 0.2, 0.23), "foam": (0.18, 0.18, 0.18), "blue": (0.18, 0.33, 0.7), "plug": (0.25, 0.25, 0.27)}
CASE = cq.Color(0.87, 0.87, 0.84)


def assembly(lid_lift=None):
    a = cq.Assembly()
    a.add(tray(), name="tray", color=CASE)
    for i, (c, p) in enumerate(dummies()):
        a.add(p, name=f"d{i}", color=cq.Color(*COLORS[c]))
    if lid_lift is not None:
        a.add(lid(), name="lid", loc=cq.Location((0, 0, lid_lift)), color=CASE)
    return a


def test_slice(name="amp"):
    """One connector end of the tray, cut low: checks pocket, opening, insert seats, height and back stop."""
    sgn = dict(SIDES)[name]
    xr = XI[name] + POCKET - STOP[name]
    return tray().intersect(bx(sgn * (xr - RIB_T - 3), sgn * (XI[name] + WALL + 1), -24, 24, -FLOOR - 1, CONN_Z[name] + DSUB_H / 2 + 4))


def test_frame():
    """The ESP32 seat: four corner pads with their screw holes, front wall with the USB slot, cut low elsewhere."""
    t = tray()
    low = t.intersect(bx(-CARRIER_W / 2 - 6, CARRIER_W / 2 + 6, -OUT_W / 2 - 1, OUT_W / 2 + 1, -FLOOR - 1, PAD_Z + CARRIER_T + 1.5))
    low = low.cut(bx(-CARRIER_W / 2 + 8, CARRIER_W / 2 - 8, -YI + 8, YI - 8, -FLOOR - 1, 1))
    front = t.intersect(bx(USB_SLOT_X - 14, USB_SLOT_X + 14, -OUT_W / 2 - 1, -YI + 0.01, -FLOOR - 1, INNER_H + 1))
    return low.union(front)


if __name__ == "__main__":
    out = Path(__file__).parent / "out"
    out.mkdir(exist_ok=True)
    t, l = tray(), lid()
    for name, part in (("tray", t), ("lid", l), ("test_amp_end", test_slice("amp")), ("test_esp32_seat", test_frame())):
        if name == "lid":
            part_stl = part.translate((0, 0, -INNER_H - LID_T)).rotate((0, 0, 0), (1, 0, 0), 180)   # print top face down
        else:
            part_stl = part.translate((0, 0, FLOOR))
        cq.exporters.export(part_stl, str(out / f"z906_case_{name}.stl"), tolerance=0.03)
        cq.exporters.export(part, str(out / f"z906_case_{name}.step"))
        bb = part.val().BoundingBox()
        print(f"{name:20s} {bb.xlen:6.1f} x {bb.ylen:5.1f} x {bb.zlen:5.1f} mm   {part.val().Volume() / 1000:6.1f} cm3")
    print(f"outer size with lid: {OUT_L:.1f} x {OUT_W:.1f} x {FLOOR + INNER_H + LID_T:.1f} mm")
    # collision check: nothing in the case may overlap a board
    worst = 0.0
    for c, d in dummies():
        for pname, part in (("tray", t), ("lid", l)):
            v = part.intersect(d).val().Volume() if part.intersect(d).vals() else 0.0
            if v > 0.5:
                print(f"  OVERLAP {pname} x {c}: {v:.1f} mm3")
            worst = max(worst, v)
    print(f"collision check: worst overlap {worst:.2f} mm3")
    if "--preview" in sys.argv:
        from cadquery.vis import show
        show(assembly(lid_lift=34), width=1700, height=1050, screenshot=str(out / "preview_open.png"), interact=False, zoom=1.3, roll=-18, elevation=-60)
        show(assembly(lid_lift=None), width=1700, height=1050, screenshot=str(out / "preview_top.png"), interact=False, zoom=1.45, roll=0, elevation=0)
        show(assembly(lid_lift=0), width=1700, height=1050, screenshot=str(out / "preview_closed.png"), interact=False, zoom=1.3, roll=-18, elevation=-60)
