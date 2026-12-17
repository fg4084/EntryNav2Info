# EntryNav2Info

**English** | [中文](README.zh-CN.md)

![EntryNav2Info English UI](docs/screenshots/entrynav2info-en.png)

EntryNav2Info adds a full-screen vehicle information center to BMW EntryNav2 / EntryEvo (iDrive ID5) head units. It consists of a small HMI plugin that subscribes to the car's CDS signals and a standalone Wayland HUD that renders a single 1280×480 page in an EVA orange-red style.

The screenshot above uses demo values, not live vehicle data.

> **Naming note:** The public project name is EntryNav2Info. For compatibility with existing car installations, the on-car plugin identifier, install paths, and HMI menu label remain `En2Info`, `/opt/en2info`, and `EN2 INFO`.

## Features

- Full-screen 1280×480 single-page layout with no page switching.
- Coolant and oil temperature, G-force radar, speed and gear, throttle/brake/steering inputs, engine power and torque, and an RPM bar with shift/redline zones.
- Max/average-style "peaks since start" readouts for many values.
- Chinese and English HUD pages. Both languages are contained in every package; the default is selected by `/opt/en2info/lang`.
- Data is read from the head unit's native CDS signals; no OBD adapter is required.
- Does not modify original HMI binaries, vehicle coding, or CarPlay files.
- HUD uses a separate full-screen Wayland surface and detaches cleanly so the normal iDrive/CarPlay screen is restored.

## Requirements

- BMW EntryNav2 / EntryEvo head unit with the Wayland + IVI LayerManager stack used by iDrive ID5.
- Root SSH access to the head unit. **This project does not provide a root or SSH exploit.**
- A 1280×480 display (the tested car configuration).
- The installer needs temporary read-write access to `/`; it restores read-only mode afterwards.

Tested on a 2017 F33 425i with EntryNav2, iDrive `EntryEvo_ID5_2211_Release`, 1280×480.

## Packages

| Package | Default HUD language |
|---|---|
| [EntryNav2Info-car-en.tar.gz](release/EntryNav2Info-car-en.tar.gz) | English |
| [EntryNav2Info-car-zh.tar.gz](release/EntryNav2Info-car-zh.tar.gz) | Chinese |

Both packages contain both language backgrounds and fonts. The only UI difference is the default selected by `/opt/en2info/lang`.

## Install

1. Copy the package to the head unit (for example to `/tmp`):

   ```sh
   scp EntryNav2Info-car-en.tar.gz root@<head-unit>:/tmp/
   ```

2. Log in as root and run the installer:

   ```sh
   cd /tmp
   tar -xzf EntryNav2Info-car-en.tar.gz
   cd EntryNav2Info-car-en
   sh install.sh
   ```

3. Restart the head unit.

4. Open `EN2 INFO` in the iDrive Media menu and select `Start Info HUD`.

The HMI menu labels stay English because the HMI text database is ASCII-only. The info page itself is localized.

### Exit HUD

Press the iDrive BACK button. Leaving the `EN2 INFO` state stops the HUD automatically;
no separate Stop action is needed in normal use. The in-menu `Stop Info HUD` action is a fallback
and is usually not reachable because the HUD covers the menu.

### Language

Edit `/opt/en2info/lang` (`zh` or `en`) and restart the HUD (or reboot the head unit). Both backgrounds are included, so no files need to be copied for a language switch. The HUD also accepts a manual override:

```sh
/opt/en2info/en2-hud --lang en
```

### Uninstall

```sh
cd /tmp/EntryNav2Info-car-en
sh uninstall.sh
```

Then restart the head unit. The uninstaller removes `/opt/hmi/data/ro/Plugins/En2Info` and `/opt/en2info`.

## Testing status

![EntryNav2Info running on the test car (Chinese UI, CarPlay connected)](docs/screenshots/entrynav2info-real-car.jpg)

Real-car test: HUD running with live CDS data while CarPlay was connected.

Verified on the test vehicle:

- The `EN2 INFO` row and the `Start Info HUD` / `Stop Info HUD` actions are present in the iDrive Media menu; Start opens the HUD.
- Returning to the desktop with the iDrive BACK button removes the HUD again.
- With CarPlay connected, the HUD displays correctly; CarPlay navigation and music audio continue to work. CarPlay files and settings were not changed.
- The EntryNav2Info plugin auto-loads with the HMI after a reboot, subscribes to the CDS properties and publishes `/tmp/en2info.state`.
- A manually started HUD (over SSH) displayed live data on the full-screen layer and exited cleanly. The layer's render order returned to its original state.

Remaining validation:

- The English page was rendered and checked on the host; only the Chinese page was displayed on the car during testing.

## Architecture

```text
CDS signals
    │
    ▼
EntryNav2Info HMI plugin  (libEn2Info.so)
    │  mmap-friendly binary state
    ▼
/tmp/en2info.state
    │
    ▼
en2-hud  ──  wl_compositor + wl_shm + ivi_application
              └─ LayerManager full-screen layer 0x80000000
```

- **Plugin**: C++98, built against the head unit's existing BMW framework libraries. It subscribes to 17 CDS properties and writes a versioned `En2State` structure to `/tmp/en2info.state`. The state is published with an odd/even sequence counter so readers can take consistent snapshots.
- **HUD**: a small C program that reads the state file, draws 1280×480 ARGB8888 frames, and implements the Wayland wire protocol directly (no `libwayland` dependency). It creates an IVI surface and asks `LayerManagerControl` to place it on layer `0x80000000`. On exit it removes itself from the render order and hides the surface.
- **Rendering**: FreeType text, static backgrounds generated with Python/Pillow, and a small font subset for the Chinese characters used by the HUD.
- **UI**: single page; a refresh of roughly 5 frames per second is used while the HUD is active.

### CDS properties

`engine.RPMSpeed`, `engine.torque`, `engine.temperature`, `driving.acceleratorPedal`, `driving.gear`, `driving.speedActual`, `driving.speedDisplayed`, `driving.acceleration`, `driving.brakeContact`, `driving.steeringWheel`, `driving.DSCActive`, `controls.startStopStatus`, `driving.keyPosition`, `vehicle.time`, `engine.status`, `driving.shiftIndicator`, `hmi.graphicalContext`.

The plugin also reads `hmi.graphicalContext` so it can stop the HUD when the HMI leaves the `EN2 INFO` state.

## Repository layout

```text
plugin/              HMI plugin source, descriptor, manifest, text/image DBs, prebuilt libEn2Info.so
hud/                 HUD source, prebuilt en2-hud for ARMv7
assets/hud/          zh/en backgrounds and fonts
docs/screenshots/    UI previews generated with demo data
package/             installer/uninstaller and per-package readmes
release/             ready-to-install tar.gz packages
```

The packages are self-contained. The source tree includes the prebuilt ARM binaries so the current build can be inspected or used directly.

## Build from source

The release packages are the recommended way to install. Building requires files that are **not** included in this repository:

- an old ARMhf sysroot (Ubuntu 12.04 / eglibc 2.15 with libstdc++ 4.6 headers and libraries);
- `libAppFramework.A.so` and `libCoreFramework.A.so` copied from your own head unit;
- old FreeType 2.4 headers plus the head unit's `libfreetype.so.6` and `libz.so.1` for linking;
- the BMW plugin ABI declarations are included in `plugin/bmw_framework.hpp`.

Environment variables used by the scripts: `SYS`, `CAR`, and (for the HUD) `FTINC`. For the host-only HUD render:

```sh
cd hud
HOST=1 ./build.sh
./en2-hud-host --demo --lang en --assets ../assets/hud --dump /tmp/en.bgra
```

The HUD reads `/tmp/en2info.state` by default. `--lang zh|en` or `/opt/en2info/lang` selects the language. The plugin build uses Python/Pillow to regenerate its text and image databases; DejaVu Sans Condensed Bold is expected on the build machine for the icon.

## Notes and disclaimers

- This is an unofficial community project and is not affiliated with, endorsed by, or supported by BMW AG.
- Modifying the head unit may affect its warranty. Use at your own risk; keep a known-good SSH recovery path before installing.
- No BMW libraries, vehicle firmware, or credentials are distributed here.
- Fonts retain their own licenses: see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and `assets/licenses/`.

## License

The original EntryNav2Info code is released under the MIT License. See [LICENSE](LICENSE).
The bundled fonts keep their own licenses (see above).
