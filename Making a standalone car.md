# Making a standalone car for Hazey Standalone Loader

This guide is for people who make cars. It explains what a car package looks like, how to test it and how to share it.

The loader reads the same car format as **s21carloader** by S21 (`s21car.json`). A car you make for one usually works in the other.

Game version 1.0.2.1, offline / single player only.

## The short version

1. Pick a car of the game as the base (the "donor").
2. Convert your 3D model to the model format of GTA VI, on the skeleton of that donor.
3. Give the car its own name and make the package: a folder with `s21car.json` and the car files.
4. Test it with `hazeybuild.exe`, then in the game.
5. Zip the `mods` folder and share it.

Step 2 is by far the most work. The loader does not convert models: it only adds a finished car to the game. The order of that work is in [From 3D model to GTA VI: the core steps](From%203D%20model%20to%20GTA%20VI%20-%20core%20steps.md).

## What you need

- Your own copy of the game, version 1.0.2.1
- A 3D model you are allowed to use. Check the licence first.
- A tool that writes GTA VI vehicle models. [vicerpf](https://github.com/0x000NULL/vicerpf) (free, open source) can read and write the game's archives and has commands for cars. Read its documentation for what it can do.
- Hazey Standalone Loader: https://github.com/RandomNoob402/Hazey-Standalone-Cars

## 1. Pick a donor

Your car borrows things from a car of the game: how it drives, its sound, its seats, its wheels and its collision, unless you make your own.

Pick a donor with the same number of doors, the same type of body and about the same wheelbase. A big difference in wheelbase means that wheels, doors and the driver end up in the wrong place.

## 2. The files

```
mods\
  mycar.dll                  the on/off switch (see step 4)
  mycar\
    s21car.json              describes the car
    mycar_hi.zft             model from close by
    mycar_mid.zft            model from further away
    mycar.zft                far model, damage and skeleton
    mycar.s21reg             the car's records for the game's vehicle list
    mycar.s21models          the car's lines for the game's model list
    *.s21diff                sheets that start from a sheet of the donor
```

The name (`mycar`) may only have letters, numbers and `_`, 40 characters at most. It has to be the same for the folder, the .dll and `"name"` in `s21car.json`. Choose a name that no other car uses.

All files of the car sit directly in its folder, without subfolders. The .zft files are the plain resource data, without the 16-byte `RSC8` header.

## 3. s21car.json

A shortened example. A real car has one block in `grafts` for every file it adds.

```json
{
 "name": "mycar",
 "title": "2025 My Car (your name)",
 "model": "0123456789abcdef",
 "sound": "jugular",
 "content": false,
 "grafts": [
  {
   "file": "levels.rpf",
   "archive": "d72cf7de897d3609",
   "name": "0123456789abcdef",
   "ty": 3,
   "like": "910b1f8191b0be04",
   "h32": 1234567890,
   "virt": 786432,
   "path": "mycar.zft"
  }
 ],
 "register": "mycar.s21reg",
 "parts": [ { "kind": "models", "path": "mycar.s21models" } ],
 "patches": []
}
```

**The car**

| Field | Meaning |
|---|---|
| `name` | the name of the car, the same as the folder |
| `title` | the name players see. Only for Hazey Standalone Loader |
| `model` | the model number, 16 hex digits. Also the spawn code. Only for Hazey Standalone Loader |
| `sound` | the car whose engine sound is used, for example `jugular`. Only for Hazey Standalone Loader |
| `content` | `false` leaves the car out of the game's car content list. Use it when the car has no sheets under its own name there |
| `register` | the file with the car's records |
| `parts` | the car's lines for lists that all cars share: `models`, `walk`, `tints`, `rig`, `rims`, `handling` |
| `patches` | optional texture patches (`.s21patch`) |

Without `title` and `model` the car still works, but it is not put in the list of VISE Menu and gets no Menyoo script or "Copy spawn code" button. Without `sound` you can get a plain spare engine sound.

**Each file in `grafts`**

| Field | Meaning |
|---|---|
| `file` | the archive of the game, such as `levels.rpf` or `packs.rpf` |
| `archive` | the archive inside it, as a 16-digit hash |
| `name` | the hash of the new entry |
| `ty` | the file type: 3 = vehicle model, 11 = sheet, 17 = ray tracing shape |
| `like` | the hash of the donor's entry that this one copies its settings from |
| `h32` | the 32-bit hash of the new entry |
| `virt` | the size in memory that the archive lists for this entry |
| `path` | your file |
| `needs` | optional: other entries that must be loaded with this one |
| `from`, `from_archive` | optional: the entry a `.s21diff` starts from, if that is not `like` |

**The hashes**

- `model`, `name` and `like`: MurmurHash3 x64 128 with seed 0, the lowest 64 bits, on the name in lower case.
- `h32` and other 32-bit names: joaat (Jenkins one-at-a-time), on the name in lower case.

Check your hash function with these:

| Name | 64 bits | joaat |
|---|---|---|
| `jugular` | `910b1f8191b0be04` | 4086055493 |
| `jugular_hi` | `d99054a258b1d7d4` | 611429204 |

## 4. The switch

`mycar.dll` is an empty DLL. The loader only looks if it is there. Players who use the app get one from the app, but add it for people who install by hand.

```c
#include <windows.h>
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p) { (void)h; (void)r; (void)p; return TRUE; }
```

```
gcc -O2 -shared -static -s -o mycar.dll switch.c
```

The app never takes a .dll out of a zip. If your .dll does more than this, tell players to install your car by hand.

## 5. Do not share files of the game

Do not put a sheet or texture of the game in your zip. Share only what you changed:

- **`.s21diff`** (`S21DIFF1`): a sheet of the donor with your changes. The original comes from the player's own game.
- **`.s21patch`** (`S21PTCH1`): the same for a texture.

Layout of `S21DIFF1`, little endian:

```
"S21DIFF1"                       8 bytes
u64   size of the original entry
u64   FNV-1a 64 of the original entry
u32   number of changes
u32   0
per change:  u32 offset, u32 length, the new bytes
```

The size stays the same as the original. The exact layout of the other files is in the source code of the builder: `source/builder/src` in the zip of any of my cars (`main.rs`, `reg.rs`, `vc.rs`).

## 6. Test without the game

Put your car in an empty test folder, `C:\test\mods\mycar`, and run the builder on it. You find `hazeybuild.exe` in the app, in `files\engine`.

```
hazeybuild.exe --force --cars mycar --out C:\test\cache C:\test\mods "D:\path\to\game"
```

The last line has to start with `done in`. If something is wrong, it says which file. It only reads the game.

"Done" means that the package fits together. It does not mean that the car cannot crash.

## 7. Test in the game

1. Make a copy of your save.
2. Add the zip in the app and turn the car on.
3. Spawn it more than ten times. Some mistakes only crash now and then.
4. Check: doors, windows, glass, lights, indicators, mirrors, wheels, wipers, damage, driver position, the car from far away, and day and night.
5. Test it together with another add-on car.

If it does not work, look at `mods\hazeyloader\build.txt` and `mods\hazeyloader\hazeyloader.log`.

### Optional custom sound in Hazey Standalone Loader 0.7

Keep `sound` as the donor engine and set `model` to the 16-digit hexadecimal model hash. Package one car per ZIP. Put a `SOUND/` folder beside `mods/` with these files together in one directory.

| Files | Requirements |
|---|---|
| `idle.wav`, `low.wav`, `mid.wav`, `high.wav` | All four loops, up to 20 seconds each |
| `dsg1.wav`, `dsg2.wav`, `down1.wav`, `down2.wav` | Optional set of four shift sounds, up to 200 ms each |
| `rpm.txt` | Optional. Defaults to `850,2100,3500,5300,5550`. Use four loop speeds followed by the reference RPM, all increasing, up to 25000. |

Export mono 48 kHz 16-bit PCM WAV files with a standard 44-byte header. The app generates the engine script and uses its own shift player. Leave scripts and plugins out of the ZIP.

## 8. Share it

```
My Car 1.0.zip
  README.txt        first line: name and version, for example "MY CAR 1.0"
  preview.jpg       photo for the app
  info.txt          optional: credits, shown behind "More" in the app
  mods\
    mycar.dll
    mycar\...
```

- The app reads the version from the first line of `README.txt`.
- Do not put a loader in the zip. Link to the page of the loader, so players always get the newest one.
- Name the maker of the 3D model, the link and the licence. Some licences do not allow changes or selling.
- Tell players to sell the car in the game before they remove it. A save with a car that is gone can end on a black screen.

## Credits

The car format, the patch format and the builder are by S21: https://github.com/Parricidium/s21carloader (MIT licence).
Hazey Standalone Loader by hazey.
