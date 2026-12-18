# Third-party notices

The original EntryNav2Info code is MIT-licensed; see `LICENSE`. The notices below
cover the bundled third-party font assets.

This project contains the following third-party font assets.

## Noto Sans CJK SC

- Used as `assets/hud/en2-cn.ttf` (a character subset of Noto Sans CJK SC Regular).
- Copyright © 2014–2021 Adobe (http://www.adobe.com/).
- Licensed under the SIL Open Font License, Version 1.1.
- License text: `assets/licenses/NotoSansCJK-OFL.txt` (repository) or
  `licenses/NotoSansCJK-OFL.txt` (install package).
- Project: https://github.com/notofonts/noto-cjk

## DejaVu Sans Condensed Bold

- Used as `assets/hud/en2-num.ttf`.
- Copyright © 2003 Bitstream, Inc. All Rights Reserved.
- DejaVu changes are in the public domain.
- Licensed under the Bitstream Vera font license.
- License text: `assets/licenses/DejaVu-LICENSE.txt` (repository) or
  `licenses/DejaVu-LICENSE.txt` (install package).
- Project: https://dejavu-fonts.github.io/

## BMW head-unit libraries

The release packages do **not** contain BMW libraries or binaries. The build
scripts expect the builder to supply their own copies of:

- `libAppFramework.A.so`
- `libCoreFramework.A.so`
- `libfreetype.so.6` / `libz.so.1` (for linking only)
- `libvmostclient.so.1` / `vmostd` (loaded at runtime for OPTION-key observation)

Those files remain the property of their respective owners. This project is
not affiliated with, endorsed by, or supported by BMW AG.
