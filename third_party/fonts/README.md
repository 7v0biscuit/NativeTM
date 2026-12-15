# Fonts used by the NativeTM menu

The menu embeds these fonts into the player at build time
(`src/launcher/CMakeLists.txt`). Each is used unmodified and is licensed under
the SIL Open Font License 1.1; the licence text for each sits next to it.

| File | Font | Used for | Licence |
| --- | --- | --- | --- |
| `Kanit-BlackItalic.ttf` | Kanit Black Italic, by Cadson Demak | The NativeTM name, game titles and panel titles | `Kanit-OFL.txt` |
| `ChakraPetch-BoldItalic.ttf` | Chakra Petch Bold Italic, by Cadson Demak | Category names, menu items, the clock | `ChakraPetch-OFL.txt` |
| `BarlowCondensed-Medium.ttf` | Barlow Condensed Medium, by Jeremy Tribby | Details, hints and the status line | `BarlowCondensed-OFL.txt` |

`third_party/stb/stb_truetype.h` (public domain or MIT, at your choice) reads
them.
