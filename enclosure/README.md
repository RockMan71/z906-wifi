# Enclosure

A 3D-printed case for the bridge as built from three off-the-shelf boards:

- a DE-15 (VGA-style) **socket** breakout board with screw terminals, for the console's cable
- an ESP32 dev board on a screw-terminal carrier (marked DT-Y6593, 77.3 × 62.9 mm)
- a DE-15 **plug** breakout board with screw terminals, for a short extension cable to the subwoofer

The boards sit in a row: console connector out one end, amp connector out the other, USB power at the front.
Outside size 172.6 × 82.7 × 32.4 mm.

**Status: v0.5, printed once and assembled.** It fits the boards it was measured from. Breakout boards
differ between sellers, so measure yours before printing (see below).

## Files

| File | What it is |
|---|---|
| `z906_case.py` | Parametric model ([CadQuery](https://cadquery.readthedocs.io)). All measurements are at the top. |
| `stl/z906_case_tray_v0.5.stl` | Tray, ready to print as it is. |
| `stl/z906_case_lid_v0.5.stl` | Lid, already turned top face down. Labels are engraved. |
| `stl/de15_test_plate.stl` | Small flat plate with the connector opening, to check your connectors first. |
| `de15_gauge.py` | Source of the test plate. |
| `measure_sheets.py` | Draws the two measurement sheets used to collect the board dimensions. |

## Printing

PLA, 0.2 mm layers, no supports. The top edge of each connector opening prints as a short bridge.
Keep the box away from the subwoofer's heatsink.

## Hardware

- 4 × M3 × 8 screws for the ESP32 carrier. They cut their own thread in the corner pads.
- 4 × M3 × 10 screws for the lid.
- No hex posts: the threaded inserts in the connector flanges reach through the 1.6 mm wall, and the
  cables' thumbscrews screw straight into them.

## Assembly

1. Wire the three boards on the desk (see `docs/wiring.md`). Leave about a centimetre of slack.
2. Hold a breakout board at a slight angle, connector end down, and push the connector through its
   opening until the flange sits against the wall. Let the back of the board drop in front of the rib.
3. Do the same with the other breakout board.
4. Set the ESP32 carrier on its four pads and screw it down.
5. Power it by USB and check the status page before closing the lid: the three sense voltages and
   the error counters show whether every wire is in the right place.

## Adapting it to other boards

Open `z906_case.py` and change the values in the "measured" block:

- `CARRIER_L`, `CARRIER_W`, `HOLE_INSET`: carrier outline and corner holes
- `STACK_TOP`, `USB_Z`, `USB_X`: height of the ESP32 stack and position of its USB socket
- `BOARD_LEN`, `STOP`: flange face to back edge of each breakout board (the two can differ)
- `CONN_Z`: connector centre above the underside of the board (including any foam pad left on it)

Then run:

```
pip install cadquery
python3 z906_case.py            # writes STEP and STL files into ./out
python3 z906_case.py --preview  # also writes preview images
```

The script ends with a collision check between the case and simplified stand-ins for the boards.
It also writes two small test pieces (`test_amp_end`, `test_esp32_seat`): print those before the full tray.
