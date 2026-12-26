# Free Play Pinball

An unofficial version of [Visual Pinball X](https://github.com/vpinball/vpinball) which runs directly on **Meta Quest** headsets, without a PC. It is free and open source.

It is based on the [VR port by Sgt.Bilko](https://github.com/SgtBilko76/VPinball-VR), with a focus on speed and on tables which were not made for VR. It is not made, endorsed nor supported by the Visual Pinball team, Sgt.Bilko, Meta or any pinball manufacturer: please [report problems here](https://github.com/plaidpants/FreePlayPinball/issues), not to them.

**Status: beta.** Only tested on a Quest 3S. It should also run on Quest 3 and PICO headsets, which are not tested yet.

## Install

1. Download the APK from the [releases](https://github.com/plaidpants/FreePlayPinball/releases)
2. Install it with [SideQuest](https://sidequestvr.com) or `adb install -r <file>.apk` (developer mode must be enabled on the headset)
3. Start it from *Library > Unknown Sources*
4. Add tables with the **+** button. **No table nor ROM is included**: only use the ones you have the right to use

## Features

- Resolution and refresh rate adjusted while playing to stay smooth, table shaders and parts optimized for the headset
- Backglass rebuilt from the desktop picture of tables not designed for VR, in a standard cabinet
- Tables can be brightened with a room light, or toned down with the bloom and maximum light settings
- Volume levelled between tables
- Mixed reality (passthrough), VR room switching, adjustable table position, angle, size and distance
- Standard score displays for tables without their own 3D display
- **Table downloader**: pick tables from a link you provide (an Internet Archive item or your own list of files), what each table needs is installed with it. No link is included: only use tables and ROMs you have the right to use
- **X-Arcade Arcade2TV-XR** (experimental): plug its dongle in the headset, in pinball mode (purple light), then follow the instructions which place the table on the real controls
- **Export and import of all tables** in one file, with ROMs, scores and pictures, to move them to another version or headset (**+** menu)
- Search and filters in the table list, table pictures taken while playing

## Controls

![Controller mapping](docs/controls.webp)

## License and credits

Visual Pinball X is made by the Visual Pinball development team, and the VR port this is based on by Sgt.Bilko. See [LICENSE](LICENSE): parts of the code are under the GPLv3+, others under a license which forbids selling or commercial use. The source code of each release is in this repository.

Everything below is the upstream Visual Pinball documentation.

*An open source pinball table editor and simulator.*

This project was started by Randy Davis, open sourced in 2010 and continued by the Visual Pinball development team. This is the official repository.

## Features

- Simulates pinball table physics and renders the table with DirectX, OpenGL or [bgfx](https://bkaradzic.github.io/bgfx/overview.html)
- Simple editor to (re-)create any kind of pinball table
- Live editing of most content within the rendered viewport
- Table logic (and game rules) can be controlled via Visual Basic Script
- Over 1050 real/unique pinball machines from ~100 manufacturers, plus over 550 original creations were rebuilt/designed using the Visual Pinball X editor (over 3000 if one counts all released tables, incl. MODs and different variants), and even more when including its predecessor versions (Visual Pinball 9.X)
- Emulation of real pinball machines via [PinMAME](https://github.com/vpinball/pinmame) is possible via Visual Basic Script (Visual PinMAME), or via the libPinMAME-API/plugin
- Supports configurable camera views (e.g. to allow for correct display in virtual pinball cabinets)
- Support for Tablet/Touch input, Joypads, or specialized pinball controllers
- Support for Stereo3D output
- Support for Head tracking via BAM
- Support for VR/XR HMD rendering (including [PUP](https://www.nailbuster.com/wikipinup), [B2S](https://github.com/vpinball/b2s-backglass) backglass and DMD output support)
- Support for WCG/HDR rendering (for now only via the BGFX (D3D11/12) build)
- Support for Windows (x86), Linux (x86/Arm, incl. RaspberryPi and RK3588), macOS, iOS/tvOS, Android (the latter builds are also available via the respective app stores for free)
- Plugin system to drive/fuel all kinds of displays (DMD, backglass, etc), add custom/dynamically-changed content (PUP, Serum, etc), direct output framework (DOF), sensors, and much more (WIP)

## Download

All releases are available on the [releases page](https://github.com/vpinball/vpinball/releases).

## Documentation

Documentation is currently sparse. Check the [docs](docs) directory for various guides and references.

An [unofficial wiki](https://github.com/dekay/vpinball-wiki) is currently being developed. Community contributions, suggestions, and help are welcome to improve the resource for all users.

## How to build

Build instructions are available in the [make directory README](make/README.md).

## Participate

Read through our [contribution](CONTRIBUTING.md) rules carefully before opening PRs, please.
