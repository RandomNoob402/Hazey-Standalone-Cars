HAZEY STANDALONE LOADER 0.7.2 (test version)
Made by hazey

Adds standalone cars to your launcher and turns them on and off. For PC, game version 1.0.2.1, offline / single player only.
Standalone cars do not replace a car, and the files of the game are not changed.

CUSTOM SOUND
Works with LARP and VODKA, game version 1.0.2.1. You need VISE in your launcher: next to vodka.exe or larp.exe, or in bin-test. The app finds it by itself. Re-import the S65 standalone ZIP once if it was added with an older loader. No manual SOUND installation needed. Move any manually installed S65W222Gear.asi and S65W222_V12.luau aside first.
Only cars with a complete sound pack get an active checkbox. Sound starts on for compatible cars. Uncheck Custom sound for stock audio. Turning off or removing a car unloads its custom files. A car without VISE still works with stock sound. Close the game first.

FOR CAR MAKERS
Include one car per ZIP. Place idle.wav, low.wav, mid.wav and high.wav together in SOUND/ beside mods/. Subfolders are supported. Optional shift set: dsg1.wav, dsg2.wav, down1.wav and down2.wav. Use mono PCM 16-bit 48000 Hz WAV with a standard 44-byte header. Maximum 20 seconds per loop and 200 ms per shift. Optional rpm.txt next to the WAVs: 850,2100,3500,5300,5550 (four loop speeds and reference RPM, increasing). Set model in s21car.json to the 16-digit hex model hash. Only the supplied HazeyGear.asi and loader-generated Luau are used. Custom programs inside the ZIP are ignored.

HOW TO USE
1. Unzip this app somewhere, for example on your desktop. It comes without cars.
2. Close the game and the launcher. Make a copy of your save.
3. Open "Hazey Standalone Loader.cmd".
4. Pick your launcher folder: the one with larp.exe or vodka.exe in it. You only do this once.
5. Drag a car zip into the window. You do not need to unzip it.
6. Wait until the car says "On and ready to spawn", then start the game.
7. Spawn it: in VISE Menu it is under INSTALLED ADD-ONS in the vehicle spawner (click "Refresh Installed Add-ons" if it is not there), in ViceMenu under Spawn, Vehicles, Add-on cars. In Menyoo, run the script hazey_ + the name of the car. For other trainers, click "Copy spawn code".

You can also put car zips in the "cars" folder next to this app. They show up when you open it, turned off.

WHICH CARS
- all standalone cars made by hazey
- most cars made for s21carloader
- not: cars with an lncar.json, and not my cars that replace a car of the game. Those go in the other app, Hazey Car Loader.

ALREADY INSTALLED A STANDALONE CAR BY HAND?
Just open the app. It finds the cars and the loader that are already in your "mods" folder.

NEW VERSION OF A CAR?
Drag the new zip into the window. It replaces the old one and stays on or off as it was.

TURNING A CAR OFF
Do you own the car in the game? Sell it there and save first. A save with a car that is gone can end on a black screen.
Only spawned it with a trainer? Then you can just turn it off.

PROBLEMS?
The app shows what is wrong and usually has a button to fix it.
The car does not appear in the game? Close the game and open this app again: it tells you when the loader could not do its work, and why.
Need help? Click "Help and tools", then "Copy report for help", and paste it in your message.

IS IT SAFE?
- It works in mods and, for custom audio, in the scripts and plugins folders of VISE, and it remembers your folder in its own folder.
- It does not use the internet. "Read the code on GitHub" only opens that page in your browser.
- Only car data and validated WAV packs are imported. Programs from car ZIPs are ignored.
- A virus scanner can warn about mod loaders, because they change the game in memory.

READ THE CODE YOURSELF
Open these files with Notepad. Above every part it says what it does.
  Hazey Standalone Loader.cmd   starts the app
  files\loader.ps1              all work on files: adding, on, off, removing
  files\window.ps1              the window and the buttons
  files\window.xaml, card.xaml  what the window looks like
The optional custom shift player is files\engine\HazeyGear.asi. It is specific to the offline game build 1.0.2.1.
The original three loader components have source code on GitHub:
  files\engine\hazeyloader.dll  adds the cars to the game, in memory
  files\engine\hazeybuild.exe   prepares the cars for the game
  files\engine\car_switch.dll   only the on/off switch of a car, it does nothing itself
https://github.com/RandomNoob402/Hazey-Standalone-Cars

NEW IN 0.7.2
Custom sound also works with VODKA and is no longer tied to one version of VISE.

NEW IN 0.7.1
The checkbox depends on the included WAV files. Choose sound even with the car off or VISE unavailable. Pending sound activates when you enable the car or reopen the app with VISE ready. Select the launcher folder containing bin-test.

NEW IN 0.7
Custom sound checkbox for cars with WAV packs. Tested with the S65 standalone ZIP and simulated shifts. In-game verification pending.

NEW IN 0.6
- Cars of other makers were refused with "This car is not complete" while nothing was missing. They can be added now.
- A car you installed by hand keeps the .dll of its maker when you turn it off and on.

NEW IN 0.5
- Made for Larp More Better 0.9 too. That launcher runs and reads the game in another way, so the cars did not spawn there
  ("Invalid vehicle model").

NEW IN 0.4
- The cars are always in the list of VISE Menu, also when the launcher loads VISE later.

NEW IN 0.2
- Works together with other mods that change the same place in the game. In 0.1 the cars then stayed away without a message.
- Works when a launcher gives the game another name in memory.
- You get a message when the cars cannot be added, and why.
- Menyoo gets a script for every car that is on.

Tested with LARP. Players use it with VODKA and Larp More Better; I cannot test those myself, so tell me if a car does not spawn there.

CREDITS
App by hazey. The loader is based on s21carloader by S21 (MIT licence, see LICENSES.txt).
The credits of each car are behind "More" on the car.
