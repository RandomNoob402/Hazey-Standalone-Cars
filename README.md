# Hazey Standalone Cars

Extra cars for PC, game version 1.0.2.1. They do not replace a car, and no game file on your disk is changed. Offline / single player only.

Looking for my cars that replace a car from the game? Those are at [Hazey Car Loader](https://github.com/RandomNoob402/Hazey-Car-Loader).

## Cars

| Car | Version | Drives and sounds like | Spawn code | Download |
|---|---|---|---|---|
| BMW M3 CS Touring | 0.2 (test version) | Jugular | `0x09B2D002D0E18DE2` | [Download (7 MB)](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/cars/BMW%20M3%20CS%20Touring%20ADD-ON%200.2%20%28by%20hazey%29.zip) |
| BMW M5 Touring (G99) | 0.1 (test version) | Jugular | `0x237FB1DF01D48B3F` | [Download (7 MB)](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/cars/BMW%20M5%20Touring%20ADD-ON%200.1%20%28by%20hazey%29.zip) |

You can use both cars together. The loader is already inside each car.

## What you need

- LARP or VODKA (a launcher that loads .dll mods from its `mods` folder). Tested in LARP, not yet in VODKA
- A trainer that can spawn a car, for example VISE Menu or Menyoo

## How to use

1. Close the game and make a copy of your save
2. Unzip the car and put its `mods` folder in the folder of your launcher. Already have another car of mine? Put it on top and let Windows replace the loader files
3. Start the game. The first start takes a few seconds longer
4. Spawn the car: in VISE Menu it is in the list of add-on vehicles, in Menyoo you run the script from the zip or use the spawn code

Do you own the car in the game and want to remove it? Sell it and save first. The README in the zip has all steps.

## The loader

Only want the loader, for example for cars made for s21carloader? [Download the loader (1 MB)](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/loader/Hazey%20Add-on%20Loader%20%28by%20hazey%29.zip). Its source code is in [loader/source](loader/source).

- It adds the cars in memory and does not write to the game's files.
- It has a .dll and an .exe (`hazeybuild.exe`). A virus scanner can warn about mod loaders.
- Do not use it together with s21carloader or LNcarLoader. Remove their loader .dll, your cars can stay.

## Problems?

Open an issue and tell me:
- what happens exactly, with a screenshot
- which car, which launcher and which trainer
- add `mods\hazeyloader\build.txt` and `mods\hazeyloader\hazeyloader.log`

## Credits

- **BMW M5 Touring model:** ["2025 BMW M5 G99 Touring"](https://sketchfab.com/3d-models/2025-bmw-m5-g99-touring-2a9a46b0d2a34dd4947be27ce6c98d3d) by [Ddiaz Design](https://sketchfab.com/ddiaz-design), [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/), changed by hazey. Shared under the same licence
- **BMW M3 CS Touring model:** from Sketchfab, most likely by OUTPISTON. The exact author and licence are not confirmed. Is it yours? Open an issue
- **Loader:** based on [s21carloader](https://github.com/Parricidium/s21carloader) by S21, MIT licence, see [loader/LICENSES.txt](loader/LICENSES.txt)

The cars are free, for personal and non-commercial use. Do not sell them.

Made by hazey.
