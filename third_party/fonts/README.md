# Fonts used by the NativeTM menu

The menu embeds these fonts into the player at build time
(`src/launcher/CMakeLists.txt`). Each is used unmodified and is licensed under
the SIL Open Font License 1.1; the licence text for each sits next to it.

| File | Font | Used for | Licence |
| --- | --- | --- | --- |
| `Bangers-Regular.ttf` | Bangers, by Vernon Adams | The NativeTM name, titles and menu items, as in OpenKai2 | `Bangers-OFL.txt` |
| `Inter-SemiBold.ttf` | Inter SemiBold, by Rasmus Andersson | Category names, the clock and key hints | `Inter-OFL.txt` |
| `Inter-Regular.ttf` | Inter, by Rasmus Andersson | Details, descriptions and the status line | `Inter-OFL.txt` |

`third_party/stb/stb_truetype.h` (public domain or MIT, at your choice) reads
them.
