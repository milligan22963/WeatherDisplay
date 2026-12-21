# Hardware

The adapter board and the case. Both are **work in progress**: the board (revision "Iface 1.0") has been
sent to a fabricator but not yet built and tested here, and the case is a first draft. Check the status
in the main README before ordering or printing anything.

| Folder | What it is |
|---|---|
| `pcb/` | KiCad project for the adapter board: header P4 sensors, speaker, battery connector (see `firmware/pins.h` for what each pin does). |
| `pcb/fabrication/` | What was sent to JLCPCB on 2026-12-08: the gerber and drill zip, the parts list (`*-jlcpcb-bom.csv`) and the part positions (`*-jlcpcb-cpl.csv`). Kept as a record of that order, not regenerated. |
| `case/` | OpenSCAD source for the stand (`weatherstand.scad`) and its back (`weatherstand_back.scad`), with the exported `.stl` files so you can print without OpenSCAD. |

## Tools and assembly

KiCad 9 for `pcb/` (earlier versions will not open the files), OpenSCAD for `case/` (optional, since the STLs are
included), a slicer and printer, and a soldering iron. The BOM and position files cover only the resistors and the
capacitor, so JLCPCB assembles those; the JST connectors are hand-soldered to keep the cost down.

## Case

The STL files are exported from the `.scad` files. To rebuild them after editing a design, install
OpenSCAD and run `make case` from the top of the repository. Re-exporting can change an STL's bytes without
changing its shape, so only commit one when the design changed. Slicer project files (`.3mf`) are not kept:
they carry printer settings and account details, and they can be made from the STL.

## PCB

Open `pcb/WeatherDisplay.kicad_pro` in KiCad. Gerbers are written to `pcb/gerber/` (ignored by git); the
copy in `pcb/fabrication/` is the one that was ordered. KiCad's local files (`*.kicad_prl`, backups, the
footprint cache, `report.txt`) are ignored too.

## Licence

Everything in this folder (the board, the case and the fabrication files) is released under
[Creative Commons Attribution-ShareAlike 4.0](LICENSE) (CC BY-SA 4.0): you may build, sell and modify it,
giving credit, and share your changes under the same terms. The firmware and tools outside this folder stay
MIT. The board uses footprints from KiCad's standard libraries, which place no conditions on the design;
see [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).
