# Mods

There are four kinds of mod, and a game can use all of them at once.
Vehicles can also be [brought in from the other games](#vehicles-from-the-other-games).

- **Stats mods** change vehicles and weapons with a text file, in all five
  games.
- **File mods** swap files on the disc: images, sounds, music, movies and
  level data. No programming or rebuilding.
- **Code mods** replace functions in the game's program.
- **[Texture packs](#texture-packs)** draw your own pictures in place of the
  game's textures, at up to eight times their size.

The game ids are `tm1`, `tm2`, `tm3`, `tm4` and `smallbrawl`.

**Online matches use the original game.** Stats, file and code mods are off
in them, direct matches and ranked alike, and a match doesn't start when the
two players' programs differ. You can bring
[an imported vehicle](#online-matches), and your texture pack stays on,
because it only changes what you see.

# Stats mods

The first time you start a game, NativeTM writes
`mods/<game>/stats.toml` in the player's data folder. It lists every number
you can change, with the game's own values:

```toml
[sweet_tooth]
#armor = 115
#top_speed = 90
```

Remove the `#` in front of a line, change the number and start the game again.
Nothing is rebuilt. Lines that still start with `#` leave the game as it is.

Each game keeps different numbers, so each file lists only what that game has.
The most common ones:

| Vehicle stat | What it does |
|---|---|
| `armor` | Health the vehicle starts with |
| `top_speed`, `acceleration`, `braking`, `steering` | How it drives |
| `grip`, `grip_front`, `grip_back` | How well it holds the road in turns |
| `engine_power`, `engine_drag` | Power pushes it forward, drag holds it back. The two together set its top speed (Twisted Metal III and 4) |
| `weight` | How hard it is to push around (Small Brawl) |
| `ram_damage` | Damage it does by ramming. The game caps it, so raising it does little (Small Brawl) |
| `ram_damage_given`, `ram_damage_taken` | Damage it does, and takes, when cars ram each other (Twisted Metal III and 4) |
| `special_damage`, `special_speed` | Damage and speed of one shot of its special weapon |

| Under `[weapons]` | What it does |
|---|---|
| A weapon's name, or its name with `_damage` | Damage of one hit |
| `_speed` | How fast the shot flies |
| `_blast` | Damage of the explosion around it (Twisted Metal III) |

## What differs between games

**Twisted Metal**
- `special_cost` is the energy one special uses, out of 20: lower means more
  shots. `special_recharge` is the time until energy goes up by one: lower is
  faster.
- `fire_wall` is the damage of one lick of flame. Thumper's special uses it too.

**Twisted Metal 2**
- `special_damage` covers Sweet Tooth, Warthog, Mr. Grimm, Spectre, Roadkill,
  Axel and Minion (for each missile, where it fires several).
- `napalm` is the damage when it lands; the burning after it is separate.
- The other specials, the ricochet bomb and the remote bomb work their damage
  out as they go, so they have no number here.

**Twisted Metal III**
- Axel's armor is different when the computer drives it: `armor_computer`.
- Auger's, Hammerhead's and Darkside's specials have no number here.
- `burning` is the damage of being on fire, a few times a second.

**Twisted Metal 4**
- `special_start` and `special_max` are how many specials a vehicle starts with
  and can hold, `special_recharge` is the time until it gets another, and
  `special_delay` the time between shots.
- `[custom_weapons]` are the ones on a custom car, `[blasts]` the damage of
  explosions and `[ammo_limits]` how many of each weapon a vehicle can carry.
- `gravity`, under `[driving]`, changes how every vehicle falls and jumps.

**Twisted Metal: Small Brawl**
- Head to Head gives every vehicle half as much armor again.
- Darkside's, Outlaw's, Mime's, Slam's and Piecemeal's specials do more damage
  the longer they last, so they have no number here. Hammerhead's number is for
  an uncharged hit.
- A ricochet bomb set above 100 drops to 100 after its first bounce.
- `[boss_trapper]` and `[boss_piecemeal]` are the bosses.

## Seeing your changes: the Mods page

**Mods** in the NativeTM menu has a tab for each game. At the top are its
numbers, replaced files and code mods, with how many you have; press one to
open it. Below them is each vehicle, turning on the spot with its numbers down
the right side. Point at one with the mouse or pick
it with the arrow keys.

- Everything comes from your own disc, with your mods on top: models and
  textures from `mods/<game>/files`, numbers from `mods/<game>/stats.toml`.
- Leave the page open while you edit. When you save a stats file, a texture or
  a model, the page shows it within a second. A changed number is yellow and
  shows the original next to it.

Each game has its own colour, ground and kind of meter, and every vehicle says
which game it is from. All five games have pictures. The bosses, Dark Tooth and
Twisted Metal 4's custom cars have no bio on the disc.

Press a vehicle for its menu:

- **Change its numbers** puts them under your keys, on the card. Up and down
  pick one, left and right change it, Q and W (L1 and R1) go ten steps, and
  Tab (Triangle) puts it back as on the disc. Clicking a number works too: the
  left half lowers it, the right half raises it. Every change is written to
  the game's `stats.toml` straight away; the rest of the file stays as it was.
- **Read about the driver** turns through the disc's pages about them.
- **Play its sounds** plays the next of the sounds the vehicle keeps for
  itself: engine, special and so on. Twisted Metal and Twisted Metal 2 keep
  every sound in one bank for all vehicles, so theirs aren't listed.
- **Save its model, textures and sounds** writes `vehicle.obj` (opens in
  Blender and most 3D programs), its textures and bio as PNG and its sounds as
  WAV, in `vehicles/<game>/<vehicle>` in NativeTM's data folder. They come from
  your disc, so keep them to yourself.

## Vehicles from the other games

Every game takes any vehicle from any of the other four, as many as you like.
You need both games' discs.

1. On the Mods page, turn to the game it is from and press the vehicle.
2. Choose the **Drive it in** line of the game you want, such as **Drive it in
   Twisted Metal 2**.
3. Start that game and pick any car: yours is the imported one.

Imported vehicles are listed first on that game's own tab. Press one to
say who drives it: player 1, player 2, the computer or nobody. A player drives
one at a time. Those given to the computer are shared out over its cars. **Take
it out of the game** removes it. None of this changes your discs or the game's
own cars.

Boss vehicles, like Minion and Dark Tooth, are different: give one to the computer
and the game's bosses drive it, never its ordinary drivers. A boss keeps its own
name, armor and attacks. You can drive any of them yourself.

**Any rival**, on the same page, lets the computer pick from every vehicle of
every game whose disc you've added, the game's own included. It draws eight new
ones each time you start the game, all different. Bosses get a boss's vehicle
from any of the games, and nobody else does. What you and a second player drive
is still up to you, and changes you made to an imported vehicle's numbers or
special count when the computer draws it.

An imported vehicle brings its look, its size next to the other cars of its game
and its numbers: armor, top speed, acceleration, braking and steering in
the first Twisted Metal, those and grip in 2, armor, engine power and ramming in III, those and grip in 4, and armor, top
speed, acceleration, grip, ramming and weight in Small Brawl. The games count
these differently, so it keeps its standing: one with a fifth more armor than the middle car of its
own game gets a fifth more than the middle car here. It is never better than the
game's best car or worse than its worst, bosses aside. A number its own game
doesn't have is the middle one. **Change its numbers** works as it does for the
game's own cars.

In Twisted Metal III it handles like the same driver's car there, or like
Roadkill if there is none. In Twisted Metal 4 it handles like the car whose
special it fires. Its name shows on screen in both. In Small Brawl it has the
width and height, for bumping into things, of the car whose special it fires,
and that car's name. In the first Twisted Metal it also keeps the name of the car
it replaces, and that car's headlights.

It also fires a special of its own, whichever car you picked. The game it drives
in does the firing, so it is one of that game's specials: the driver's own if
the game has the same driver, otherwise the nearest one. In the first Twisted
Metal:

| Fires | Vehicles |
| --- | --- |
| Crimson Fury | Twister, Club Kid, Quatro |
| Hammerhead | Axel, Mr. Slam, Slam, Auger, Crusher, Super Auger, Super Axel, Super Slamm |
| Mr. Grimm | Capt. Grimm, Primeval |
| Outlaw | Outlaw 2, Orbital, Moon Buggy, R/C Car |
| Pit Viper | Grasshopper, Flower Power, Goggle Eyes |
| Road Kill | Roadkill, Pizza Boy, Meter Maid, the custom cars |
| Spectre | Shadow, Mr. Zombie |
| Sweet Tooth | Dark Tooth, Trash Man, Piecemeal, Boss Piecemeal |
| Thumper | Firestarter, Drag Queen, Super Thumper |
| Warthog | Minion, Calypso, Gen. Warthog, Microblast |
| Yellow Jacket | Mime, The Joneses, Trapper, Boss Trapper |

In Twisted Metal 2:

| Fires | Vehicles |
| --- | --- |
| Sweet Tooth's napalm | Yellow Jacket, Trash Man, Piecemeal, Trapper |
| Outlaw 2's lightning | Outlaw, Orbital, Moon Buggy |
| Warthog's rockets | Quatro, Gen. Warthog, Microblast, The Joneses |
| Mr. Grimm's soul | Flower Power, Capt. Grimm, Mr. Zombie |
| Grasshopper's leap | Hammerhead, Darkside (III and Small Brawl), Super Slamm |
| Thumper's flames | Firestarter, Super Thumper |
| Spectre's homing missile | Pit Viper, Goggle Eyes, Drag Queen, Shadow |
| Roadkill's blades | Crimson Fury, Darkside (Twisted Metal), Pizza Boy, Meter Maid, R/C Car, the custom cars |
| Twister's whirlwind | Club Kid, Mime |
| Axel's shockwave | Auger, Crusher, Super Auger, Super Axel, Slam |
| Minion's missiles | Primeval, Calypso |

In Twisted Metal III:

| Fires | Vehicles |
| --- | --- |
| Auger | Super Auger |
| Axel | Mr. Slam, Slam, Crusher, Super Axel, Super Slamm |
| Club Kid | Twister, Mime |
| Flower Power | Grasshopper |
| Hammerhead | Darkside (Twisted Metal and Small Brawl) |
| Firestarter | Pit Viper |
| Mr. Grimm | Shadow, Capt. Grimm, Mr. Zombie |
| Outlaw | Outlaw 2, Orbital, Moon Buggy |
| Roadkill | Road Kill, Pizza Boy, Meter Maid, R/C Car, the custom cars |
| Spectre | Crimson Fury, Goggle Eyes, Drag Queen |
| Sweet Tooth | Yellow Jacket, Dark Tooth, Trash Man, Piecemeal, Trapper |
| Thumper | Super Thumper |
| Warthog | Minion, Calypso, Quatro, Gen. Warthog, Microblast, The Joneses |

In Twisted Metal 4:

| Fires | Vehicles |
| --- | --- |
| Calypso | Darkside, Primeval |
| Drag Queen | Grasshopper, Firestarter |
| Gen. Warthog | Warthog |
| Goggle Eyes | Pit Viper, Flower Power |
| Meter Maid | Crimson Fury |
| Moon Buggy | Hammerhead, Auger |
| Mr. Zombie | Mr. Grimm, Spectre, Shadow |
| Pizza Boy | Road Kill, Roadkill |
| Quatro | Club Kid, Mime |
| RC Car | Outlaw, Outlaw 2 |
| Super Axel | Axel, Mr. Slam, Slam |
| Super Thumper | Thumper |
| Sweet Tooth | Yellow Jacket, Dark Tooth, Piecemeal, Boss Piecemeal |
| The Joneses | Twister, Trapper, Boss Trapper |

In Small Brawl:

| Fires | Vehicles |
| --- | --- |
| Axel | Super Axel |
| Crimson Fury | Road Kill, Roadkill, Pizza Boy, Meter Maid, the custom cars |
| Hammerhead | Grasshopper |
| Mime | Pit Viper, Club Kid, Quatro |
| Mr. Grimm | Flower Power, Capt. Grimm |
| Outlaw | Outlaw 2, Orbital, Moon Buggy, R/C Car |
| Piecemeal | Auger, Super Auger, Crusher, Boss Piecemeal |
| Shadow | Mr. Zombie |
| Slam | Mr. Slam, Super Slamm |
| Spectre | Goggle Eyes |
| Sweet Tooth | Yellow Jacket, Dark Tooth |
| Thumper | Firestarter, Drag Queen, Super Thumper |
| Trapper | Trash Man, Boss Trapper |
| Twister | The Joneses |
| Warthog | Minion, Primeval, Calypso, Gen. Warthog, Microblast |

To give it another, press the vehicle and choose **Special**. Some of these are
only roughly like the original. How much a shot hurts keeps its standing among
its own game's specials, within half to one and a half times what that special
does in the game it drives in. In Twisted Metal 2 the lightning, leap, flames and
whirlwind have no such number, and in Twisted Metal III and Small Brawl every car that fires a special does the
same damage with it. The specials of Hammerhead, Mr. Slam and Shadow in Twisted Metal 2 only
work from their own cars.

In Twisted Metal III, 4 and Small Brawl it also brings its own engine sound, if it
comes from one of those three. The first two games play no engine sounds during a
match, so their vehicles have none to bring. The special it fires keeps the sound
it has in the game it drives in, and so do the engines of imported bosses in
Twisted Metal III and Small Brawl.

On car select you see your imported vehicle and its name, whichever car you
move to. The driver's portrait in the first three games, the car info pages and the
bars in Small Brawl are still those of the car you picked.

### Online matches

Set a vehicle to be driven by player 1 and you drive it in online matches of
that game too, ranked or not. The other player can bring one as well.

- You both need the disc of the game a vehicle comes from. Each PC makes the
  vehicles from its own discs, and nothing from a disc is ever sent. If one of
  you doesn't have the disc, that vehicle stays behind and its player drives
  the car they pick.
- It has the numbers and the special it gets when you import it. What you
  changed yourself stays offline, and so do stats, file and code mods.
- Before the match starts, both PCs check that they made exactly the same
  vehicles. If they didn't, you both drive the game's own cars.
- In a direct match with computer drivers, **Any rival** works too: whoever
  hosts decides, and the computer picks from the games you both have.

To keep imported vehicles out of your matches, turn off **Imported vehicles
online** in Settings, System. They are then off for both of you.

### The files

The lists are `mods/tm1/imports.txt`, `mods/tm2/imports.txt`, `mods/tm3/imports.txt`,
`mods/tm4/imports.txt` and `mods/smallbrawl/imports.txt` in NativeTM's data folder. The line
`computer = any` in one is **Any rival**. NativeTM builds
the vehicles from your discs each time the game starts.

## Good to know

- A change applies to every vehicle of that kind, computer drivers included.
- Any whole number the game can hold is allowed. The game wasn't made for
  extreme ones, so a very fast car may drive through walls.
- What changed, and any line that couldn't be used, is printed when the game
  starts.
- Delete the file to get a fresh one.
- A build from source takes the file as `--stats <file>`.

# Texture packs

A texture pack is a folder of PNG pictures, each named for the texture it
replaces. Put it in `mods/<game>/textures/` in the player's data folder and
the game uses it the next time it starts. Packs are drawn by the Direct3D 12
and Vulkan renderers; the software renderer always shows the original.

**Making one.** Start the game with `--dump-textures <folder>` (from a build,
or in the player's settings file) and play through the parts you want to
change. Each texture is saved once, the first time it is drawn, as a 256 x 256
PNG. Copy the ones you want into the pack folder, keep their names, and draw
over them. You can save them bigger: 512, 1024 or 2048 pixels square, and the
extra detail shows at higher resolutions. With Look set to *Modern* the
pictures are drawn sharp, so a pack that keeps a page as it is draws exactly
like the game; with *Smooth* they are filtered. Pixels with less than half
alpha are left undrawn, so you can cut shapes out.

**What a texture is.** The PlayStation keeps textures in pages of 256 x 256
texels, and a page usually holds several textures side by side: parts of a
car, letters, a sign. A dumped picture is the whole page, as it looks with
one palette. Change the parts you want and leave the rest.

- A page drawn with a different palette is a different texture, with its own
  file. That is how one car body comes in several colours.
- The name is worked out from the page's contents. When the game loads
  something new into part of a page, that page gets a new name, and it shows
  as the original until your pack has that version too. Dump again after the
  part of the game where it changes.
- Pictures the game draws itself while it runs, like movies, change every
  frame, so they can't be replaced.

# File mods

Put your files in `mods/<game>/files/` in the player's data folder, under the
same path they have on the disc. For example, `mods/tm4/files/DATA/TITLE.TIM`
replaces `DATA/TITLE.TIM`. The next launch uses them; your disc image is never
changed.

1. Copy the originals off your disc:

   ```bash
   NativeTM --extract tm4-files "Twisted Metal 4 (USA).cue"
   ```
2. Edit a file, keeping its format. Many images are `.TIM`, the PlayStation's
   picture format, and sound banks are `.VAB` (`.VH` and `.VB` in Small Brawl).
   Tools for both are easy to find.
3. Put the edited file in the `files` folder, under its original path.

A build from source takes the folder as `--file-mods <dir>`.

- **Bigger files work.** One that doesn't fit where the original was is placed
  after the end of the disc, and the game is told where it went. The game still
  has to fit it in the console's memory, so keep images at their original width,
  height and colour depth.
- **Movies and streamed music** (`.STR` and similar) are stored in a special
  form. `--extract` writes those as raw 2352-byte sectors, and a replacement has
  to be in that form too.
- **What was used** is printed when the game starts: each file replaced, and why
  any was skipped (no such file on the disc, for example).
- **The game's program** (and `SYSTEM.CNF`) can be replaced too. The player then
  converts yours, which takes as long as the first launch. For small changes a
  code mod is easier.

Files from your disc are the game's own, so don't share or commit them, edited
or not. Share files you made yourself.

# Code mods

NativeTM turns each game's machine code into C on your PC. A code mod is a
small C file that replaces one or more of those functions with your own
version. The rest of the game stays as it was.

The recompiled code, and any mod copied from it, is made from your own disc.
It is the game's code, so don't share it or commit it here. Share what your
mod changes instead, for example as a patch or a written description.

## Reading the recompiled code

The player keeps each game's code in its data folder, under `<game>/src/`.
A build from source keeps it in `generated/<game>/`. Each function is named
after its address, such as `func_8005E3A0`, and reads like ordinary C:

```c
void func_8005E3A0(CPUContext* ctx) {
    ctx->sp = ctx->sp - 24;
    mem_write32(ctx->sp + 20, ctx->ra);
    if (ctx->a0 != 0) {
        ctx->v0 = mem_read32(ctx->a0 + 8);
    } else {
        ctx->v0 = 0xFFFFFFFFu;
    }
    ...
}
```

- `ctx->a0` to `ctx->a3` are the function's arguments, and `ctx->v0` is what
  it returns. Every register uses its MIPS name: `t0`, `s0`, `sp`, `ra` and so on.
- `mem_read8/16/32(address)` and `mem_write8/16/32(address, value)` read and
  write the console's memory.
- Calls to other functions are plain C calls, such as `func_80012345(ctx);`.
- Loops are `do`/`while` or `for`, and branches are `if`/`else` wherever the
  original code nests. A few `goto`s remain where it doesn't.

## Making a mod

1. Copy the function into a new mod file:

   ```bash
   nativetm-recomp new-mod generated/tm1 func_8005E3A0 my_mod.c
   ```

   With the player, point it at the game's `src` folder in the data folder
   instead of `generated/tm1`. You can also give the address, as `0x8005E3A0`.
2. Edit the copy. To run the game's unchanged version from your mod, call
   `original_func_8005E3A0(ctx)`. For example, this mod doubles what the
   function returns:

   ```c
   #include "recomp.h"

   void func_8005E3A0(CPUContext* ctx) {
       original_func_8005E3A0(ctx);
       ctx->v0 = ctx->v0 * 2;
   }
   ```

   One file can replace several functions, and can hold helper functions of
   its own (make those `static`).
3. Put the file in the game's mods folder:
   - **Player:** `mods/<game>/` in the player's data folder, for example
     `mods/tm1/my_mod.c`. The next launch rebuilds the game with it. The
     game also rebuilds whenever a mod is added, changed or removed.
   - **Build from source:** any folder, passed to the recompiler:

     ```bash
     build/tools/recomp/nativetm-recomp recompile games/tm1/config.toml --mods mods/tm1
     ```

     Then build the game as usual.

Functions in code a game unpacks while running are named `ovl_<id>_func_<address>`,
and those in Twisted Metal 4's modules `unit_<module>_func_<address>`. Their mods
go in the same folder. Where a game kept the names of its functions, as
Twisted Metal 4 did, they are in comments above them.

Some games come with a file of their own that NativeTM builds in under your
mods, named in the game's `[logic]` setting (`games/tm1/logic.c` to
`games/tm4/logic.c` and `games/smallbrawl/logic.c` keep each game's logic
right at 60 updates a second). If
your mod replaces one of the same functions, its `original_` call runs that
file's version, which then runs the game's.

## Rules and tips

- A mod can only replace functions the game has. The build stops with the
  mod's file name if it names one it doesn't.
- Several mods can change the same function. They stack in file name order:
  the last one is what the game calls, and `original_func_...` in each is the
  mod before it. A mod that never calls its original cuts off those before it.
- `mem_use_extra(1)` gives a mod 6 MB of memory the console didn't have, at
  `0x80200000` to `0x807FFFFF`. The game's own code doesn't use it.
- Addresses are written in capitals, as in the recompiled code.
- `rt_log_once("text %08X", value)` prints a line once, which helps check
  that a mod runs.
- A mod that breaks the build shows the compiler's message in the player's
  output. Remove or fix the file and launch again.
