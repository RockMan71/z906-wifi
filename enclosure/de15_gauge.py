"""Flat test plate for the DE-15 opening in the case end wall (1.6 mm thick, as the wall will be)."""
import cadquery as cq
T, W, H = 1.6, 46.0, 24.0
DSUB_W, DSUB_H, R = 20.6, 11.6, 2.5      # opening for the D-shell (rear mounting)
PITCH, HOLE = 25.0, 3.3                  # jack-screw holes, 4-40 UNC clearance
plate = cq.Workplane("XY").box(W, H, T, centered=(True, True, False)).edges("|Z").fillet(3)
cut = cq.Workplane("XY").box(DSUB_W, DSUB_H, T, centered=(True, True, False)).edges("|Z").fillet(R)
plate = plate.cut(cut).faces(">Z").workplane().pushPoints([(-PITCH / 2, 0), (PITCH / 2, 0)]).hole(HOLE)
cq.exporters.export(plate, "out/z906_de15_test_plate.stl", tolerance=0.02)
cq.exporters.export(plate, "out/z906_de15_test_plate.step")
bb = plate.val().BoundingBox()
print(f"{bb.xlen:.1f} x {bb.ylen:.1f} x {bb.zlen:.1f} mm, volume {plate.val().Volume()/1000:.2f} cm3")
