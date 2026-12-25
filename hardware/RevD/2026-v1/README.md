# Stanchion Omniwheel System · 2026 v1

**[Download the JLCPCB bare-board ZIP](Stanchion-2026-v1-JLCPCB.zip)** using GitHub’s download button. Upload this one ZIP intact to [JLCPCB](https://jlcpcb.com/). It contains seven RS-274X Gerbers and two Excellon drill files. Parts and assembly are separate.

## Order settings

| Option | Selection |
| --- | --- |
| Board | Single PCB, one design, FR-4, 2 layers |
| Size | 70 × 50 mm |
| Thickness / outer copper | 1.6 mm nominal / 1 oz per side |
| Solder mask / silkscreen | Green / white on both sides to match the previews |
| Surface finish | ENIG for a gold stanchion and pads, or lead-free HASL for silver-colored metal |
| Silkscreen | High precision if available. The smaller labels are 0.8 mm high with 0.1016 mm strokes. |
| PCB assembly / stencil | Both off |

Open the [Gerber Viewer during ordering](https://jlcpcb.com/help/article/how-do-i-place-an-order) and check both sides. Confirm one rectangular outline, four unplated Ø2.70 mm mounting holes, two plated Ø2.70 mm battery holes and **two horizontal 2.00 × 0.80 mm plated slots** for the XT60PW-M tabs. The slots are centered at (64.56, 29.35) and (64.56, 42.85) mm, measured from the lower left in the top view. If a viewer shows only round holes for the tabs, ask JLCPCB to confirm the plated routes before production.

Check the five probe pads along the left edge of the top view and the four mask openings that form the metal stanchion on the back. The finish colors in the previews are illustrative. Small text may lose detail with standard silkscreen. See JLCPCB’s [silkscreen guidance](https://jlcpcb.com/blog/character-design-specifications) and [surface finishes](https://jlcpcb.com/help/article/jlcpcb-surface-finish).

| Component side | Back, viewed from below |
| --- | --- |
| [![Top copper, mask, holes and legend](top.png)](top.png) | [![Bottom artwork, exposed stanchion and mounting holes](bottom.png)](bottom.png) |

## Source and verification

[Stanchion-RevD in Fusion](https://mynyu2655.autodesk360.com/g/projects/D20220325510439631/data/dXJuOmFkc2sud2lwcHJvZDpmcy5mb2xkZXI6Y28uS0VwcEoyZUxUZE9tUERNaThzcEpHZw/dXJuOmFkc2sud2lwcHJvZDpkbS5saW5lYWdlOldHV2syeUljUWVtNFZkTlczb2JLR2c) · electronics v44 · [2D PCB v43](Fusion/Stanchion-RevD.brd) · [schematic v19](Fusion/Stanchion-RevD.sch). The XML snapshots preserve the Fusion Electronics geometry. Use the linked Fusion project for 3D models.

- Fusion reported zero DRC errors and zero airwires. The schematic and board agree on 89 pad connections across 26 nets. The exported copper connectivity was checked against those assignments.
- The archive contains 98 plated round drills including one via, two plated slots and four unplated holes. Both copper layers, both mask layers and the back ink match Fusion. The manufacturing file clips front ink around the mask openings, including the XT60 pad outlines. The minimum measured gaps to openings are about 0.16 mm on the front and 0.35 mm on the back.
- This is a fabrication check. Confirm module fit, converter orientation and operation on a prototype before ordering a batch.
- **Firmware compatibility** — D0/A0 senses motor voltage through R2 and R3. Driver 1 direction uses D5. Earlier sketches that assign direction to D0 are incompatible with this board. Use the matching firmware with voltage sensing and restart lockout.

## Repeat this export

1. Save the current 2D PCB in Fusion, refill the pours and run DRC. Check for airwires. Save again if needed.
2. In **Manufacturing → CAM Processor**, load [Stanchion-2L.cam](Fusion/Stanchion-2L.cam). Choose **Process Job** and write to an empty folder. See [Autodesk’s CAM instructions](https://help.autodesk.com/cloudhelp/ENU/Fusion-ECAD/files/ECD-CAM-PROCESSOR-DO.htm).
3. From this directory, run the following with Python 3.9 or newer, specifying the CAM output folder and an unused ZIP filename.

   ```sh
   python3 package_jlc.py /path/to/CAM-output check-2026-v1.zip
   ```

4. Inspect the new ZIP in a Gerber viewer before ordering. The script is specific to this revision. Recheck the drill tools, board outline and slot assumptions before adapting it to a different design.

The script uses Fusion’s combined drill export because the split job duplicated the retention slots. It separates the four corner holes, keeps the slots only in the plated file and removes duplicate mounting circles from the outline. The ZIP follows [JLCPCB’s layer naming guide](https://jlcpcb.com/help/article/gerber-files-preparation). No BOM, pick-and-place file or solder paste layers are required for this order.
