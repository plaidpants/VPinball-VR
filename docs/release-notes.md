**Free Play Pinball** runs Visual Pinball X tables directly on Meta Quest headsets, without a PC. Free, open source and unofficial.

This is a **beta**, only tested on a Quest 3S. Quest 3 and PICO headsets are not tested yet: reports are welcome.

## New in 0.2-beta

- Smoother play: finding what a ball touches is much faster on tables with detailed 3D parts, which could stutter (The Simpsons Pinball Party for instance), and sounds no longer use more and more threads
- Text fields of the menu: the keyboard now shows when renaming a table, point and click to place the cursor, and keys to move it
- Table names are sorted without regard to upper or lower case
- **Experimental:** guided setup for X-Arcade controllers with the Arcade2TV-XR adapter (*VR Settings*). It is not tested yet with the real device: reports are welcome

This version updates 0.1-beta and keeps its tables and settings.

## Install

1. Download the `.apk` file below
2. Install it with [SideQuest](https://sidequestvr.com) or `adb install -r <file>.apk` (developer mode must be enabled on the headset)
3. Start it from *Library > Unknown Sources*

It is installed next to other versions of Visual Pinball and does not share their tables. To move them from another version which has *Export all tables* in its **+** menu, export them there, then use *Import exported tables* here. This needs free space for two more copies of the tables, until the exported file is deleted.

## Add tables

**No table nor ROM is included.** Add your own `.vpx` or `.vpxz` files with the **+** button. The table downloader can also use a list for which you enter the link. Only use tables and ROMs you have the right to use.

## Known limits

- Large or very detailed tables can run below the refresh rate of the headset: the resolution is lowered automatically to compensate
- Some table scripts do not work in the standalone version of Visual Pinball
- Backglasses rebuilt from the desktop picture of a table do not always look right
- If lights are too bright, lower *Bloom Strength* and *Maximum Light* in the graphic settings

## Problems

Please [report them here](https://github.com/plaidpants/FreePlayPinball/issues), with the headset and the name and version of the table, not to the Visual Pinball team nor to Sgt.Bilko.

## Credits and license

Based on [Visual Pinball X](https://github.com/vpinball/vpinball) by the Visual Pinball development team, and on the [VR port by Sgt.Bilko](https://github.com/SgtBilko76/VPinball-VR). See [LICENSE](https://github.com/plaidpants/FreePlayPinball/blob/quest-playable/LICENSE): not to be sold nor used commercially. The source code of this release is attached below.
