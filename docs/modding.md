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

The game ids are `tm1`, `tm2`, `tm3`, `tm4` and `smallbrawl`. Functions in
code a game unpacks while running are named `ovl_<id>_func_<address>`. Their
mods go in the same folder.

## Rules and tips

- A mod can only replace functions the game has. The build stops with the
  mod's file name if it names one it doesn't, or if two mods replace the same
  one.
- Addresses are written in capitals, as in the recompiled code.
- `rt_log_once("text %08X", value)` prints a line once, which helps check
  that a mod runs.
- A mod that breaks the build shows the compiler's message in the player's
  output. Remove or fix the file and launch again.
