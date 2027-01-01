# Hazey Standalone Cars

Extra cars for PC, game version 1.0.2.1. They do not replace a car, and no game file on your disk is changed. Offline / single player only.

Looking for my cars that replace a car from the game? Those are at [Hazey Car Loader](https://github.com/RandomNoob402/Hazey-Car-Loader).

## Hazey Car Loader 2.0 Preview

[Download the combined loader](https://github.com/RandomNoob402/Hazey-Car-Loader/raw/main/preview-2.0/Hazey%20Car%20Loader%202.0%20Preview.zip) to manage standalone cars and replacers in one window. [Setup and test status](https://github.com/RandomNoob402/Hazey-Car-Loader/tree/main/preview-2.0). Replacers change game files. This preview has only been tested with simulated launcher folders.

![Hazey Standalone Loader](screenshot.png)

## Hazey Standalone Loader

An app that adds my standalone cars and turns them on and off.

**[Download Hazey Standalone Loader 0.7.2 (test version, 1 MB)](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/Hazey%20Standalone%20Loader%20%28by%20hazey%29.zip)**

1. Unzip it and open `Hazey Standalone Loader.cmd`
2. Pick your launcher folder, the one with `larp.exe` or `vodka.exe` in it
3. Drag a car zip into the window
4. Wait until it says "On and ready to spawn", then start the game

It also finds cars you installed by hand. More help is in the [README](app/README.txt).

## Cars

| Car | Version | Drives and sounds like | Spawn code | Download |
|---|---|---|---|---|
| BMW M3 CS Touring | 0.6 (test version) | Jugular | `0x09B2D002D0E18DE2` | [Download (7 MB)](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/cars/BMW%20M3%20CS%20Touring%20ADD-ON%200.6%20%28by%20hazey%29.zip) |
| BMW M5 Touring (G99) | 0.6 (test version) | Jugular with optional M5 engine and gear sound | `0x237FB1DF01D48B3F` | [Download (9 MB)](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/cars/BMW%20M5%20Touring%20ADD-ON%200.6%20%28by%20hazey%29.zip) · [0.5 without sound](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/cars/BMW%20M5%20Touring%20ADD-ON%200.5%20%28by%20hazey%29.zip) |
| Mercedes-AMG S65 W222 | 1.0 (test version) | Schafter V12 with optional V12 + DSG sound 3.1 | `0x333933EF5F5740D8` | [Download (9 MB)](https://github.com/RandomNoob402/Hazey-Standalone-Cars/raw/main/cars/Mercedes-AMG%20S65%20W222%20-%20STANDALONE%20MET%20SOUND%203.1%20%28by%20hazey%29.zip) |

All three cars passed a loader build together. Only the BMW packages include the loader.

### Custom sound in 0.7.2 (LARP and VODKA)

Close the game and launcher. Back up your save and `mods`. If you installed the standalone S65 audio manually, first move `scripts/S65W222_V12.luau` and `plugins/S65W222Gear.asi` out of the folder with VISE to avoid hearing it twice.

Drag the S65 ZIP into the 0.7.2 app, even if you imported it with an older version. Skip the manual SOUND step in the S65 ZIP. The app enables the included V12 and DSG sounds automatically on compatible setups. The M5 Touring 0.6 works the same way: add its ZIP in the app.

- Uncheck **Custom sound** on the car card to hear the donor engine. The app remembers your choice.
- With the game and launcher closed, the checkbox is available for any car with a complete sound pack. You can save your choice even when the car is off or VISE is unavailable.
- If you see **Sound pending**, enable the car or reopen the app once VISE is ready. Select the folder with `vodka.exe` or `larp.exe`, or the folder containing `bin-test`.
- Custom sound needs game version 1.0.2.1 and [VISE](https://github.com/letilav0/VISE) in your launcher: next to `vodka.exe` or `larp.exe`, or in `bin-test`. The app finds it by itself. Any VISE version that can play engine sounds is fine. Without VISE the car still works, with the donor sound.
- The app ignores scripts and plugins from car ZIPs.
- Tested with the S65 ZIP, multiple cars and simulated shifts. In-game audio testing is pending.

This standalone S65 has not been road-tested in the game yet. See the included README for test notes and removal instructions.

## What you need

- LARP or VODKA (a launcher that loads .dll mods from its `mods` folder). Tested in LARP. I cannot test VODKA myself, players use it there
- A trainer that can spawn a car, for example VISE Menu or Menyoo

## Install a car without the app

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

## Make your own car

Do you make cars? [Read how to make a standalone car](Making%20a%20standalone%20car.md) that works with this loader.

New to it? Start with [the core steps from 3D model to GTA VI](From%203D%20model%20to%20GTA%20VI%20-%20core%20steps.md).

## Read the code

Nothing is hidden. All code is on this page:

| What | Where |
|---|---|
| All work on files: adding, on, off, removing | [app/files/loader.ps1](app/files/loader.ps1) |
| Optional engine and gear sounds | [sound.ps1](app/files/sound.ps1), [HazeyGear.c](loader/source/HazeyGear.c) |
| The window and the buttons | [app/files/window.ps1](app/files/window.ps1), [window.xaml](app/files/window.xaml), [card.xaml](app/files/card.xaml) |
| `hazeyloader.dll`: adds the cars to the game, in memory | [loader/source/hazeyloader.c](loader/source/hazeyloader.c) |
| `car_switch.dll`: the on/off switch of a car, does nothing itself | [loader/source/car_switch.c](loader/source/car_switch.c) |
| `hazeybuild.exe`: prepares the cars for the game | [loader/source/builder](loader/source/builder) |

The app scripts can be opened in Notepad. Build instructions for the compiled components are in [loader/source/BUILD.txt](loader/source/BUILD.txt).

## Problems?

**Can't find the car in the menu?** VISE Menu: vehicle spawner, block INSTALLED ADD-ONS at the top; click "Refresh Installed Add-ons" if it is empty. ViceMenu (ViceHook 0.35 or newer): Spawn, Vehicles, Add-on cars. Or use the spawn code from the table.

**"There is no car for this app in this zip"?** You have the other app, Hazey Car Loader. For these cars you need the Hazey Standalone Loader on this page.

**The car does not appear, and the trainer says it worked?** In the first versions the loader gave up without a message when another mod had changed the same place in the game. Get the newest version of the app or of the car. Now it works together with such a mod, or tells you on the screen what is wrong.

**"Invalid vehicle model" on Larp More Better 0.9?** That launcher runs and reads the game in another way. Get app 0.5, M3 0.6 or M5 0.5 or newer: those are made for it too.

Open an issue and tell me:
- what happens exactly, with a screenshot
- which car, which launcher and which trainer
- in the app: click "Help and tools", then "Copy report for help", and paste it. Without the app: add `mods\hazeyloader\build.txt` and `mods\hazeyloader\hazeyloader.log`

## Credits

- **Mercedes-AMG S65 W222 model** by [Black Snow](https://sketchfab.com/3d-models/mersedes-benz-s65-w222-f42d9d13b0404b5b9a2302a4c590a94d), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), adapted by hazey. Audio redistribution rights are unverified.
- **BMW M5 Touring model:** ["2025 BMW M5 G99 Touring"](https://sketchfab.com/3d-models/2025-bmw-m5-g99-touring-2a9a46b0d2a34dd4947be27ce6c98d3d) by [Ddiaz Design](https://sketchfab.com/ddiaz-design), [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/), changed by hazey. Shared under the same licence
- **BMW M3 CS Touring model:** from Sketchfab, most likely by OUTPISTON. The exact author and licence are not confirmed. Is it yours? Open an issue
- **Loader:** based on [s21carloader](https://github.com/Parricidium/s21carloader) by S21, MIT licence, see [loader/LICENSES.txt](loader/LICENSES.txt)

The cars are free, for personal and non-commercial use. Do not sell them.

Made by hazey.
