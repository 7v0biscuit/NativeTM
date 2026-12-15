# Fonts used by the NativeTM menu

The menu embeds these fonts into the player at build time
(`src/launcher/CMakeLists.txt`). Each is used unmodified and is licensed under
the SIL Open Font License 1.1; the licence text for each sits next to it.

| File | Font | Used for | Licence |
| --- | --- | --- | --- |
| `BlackOpsOne-Regular.ttf` | Black Ops One, by James Grieshaber and Eben Sorkin | The NativeTM name, game titles and panel titles | `BlackOpsOne-OFL.txt` |
| `Anton-Regular.ttf` | Anton, by Vernon Adams | Category names, menu items, the clock | `Anton-OFL.txt` |
| `BarlowCondensed-Medium.ttf` | Barlow Condensed Medium, by Jeremy Tribby | Details, hints and the status line | `BarlowCondensed-OFL.txt` |

`third_party/stb/stb_truetype.h` (public domain or MIT, at your choice) reads
them.
