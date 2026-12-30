# From 3D model to GTA VI: the core steps

A short overview of how a 3D model becomes a car in GTA VI. It shows the order of the work, not every detail.

The idea: you do not build a car from nothing. You take a car of the game (the "donor") and put your own model on its skeleton.

## 1. Choose the model and the donor

- Use a model that you are allowed to change and share. Note the maker, the link and the licence.
- Pick a donor with the same number of doors, the same body type and about the same wheelbase.

## 2. Read the donor

Take the donor's models from your own game with a tool such as [vicerpf](https://github.com/0x000NULL/vicerpf). You need to know:

- its three models: close by (`_hi`), further away (`_mid`) and far
- its bones: doors, bonnet, boot, wheels, lamps, mirrors, seats
- its materials: paint, glass, chrome, rubber, lamps

## 3. Fit your model

- Scale it to the real size, in metres.
- Put the wheels of your model exactly on the wheels of the donor.
- Check the width, the height above the road and the place of the driver.

## 4. Split it into parts

Cut the model into the parts that move: doors, bonnet, boot, bumpers, windows, wipers, steering wheel. Connect each part to the right bone, with its turning point in the right place.

## 5. Assign the materials

Give each surface a material that the donor already has. Paint has to be the paint material, or players cannot change the colour. Check that the glass is see-through from both sides.

## 6. Make the lamps

Headlights, tail lights, brake lights, indicators and number plate lights are separate surfaces. Each one is connected to its own lamp, so the game can turn it on and off.

## 7. Make the simpler versions

Make lighter versions for `_mid` and far. The shape and colours have to stay the same, or you see the car change while you drive towards it.

## 8. Write the game files

Write your model back in the format of the donor's files. The result is three `.zft` files. Read them back and compare them with your model before you go on.

## 9. Make it a car of its own

Give it its own name and make the package with `s21car.json`. See [Making a standalone car](Making%20a%20standalone%20car.md).

## 10. Test

First run the builder without the game. Then test in the game: spawn it many times, open everything, turn on all lamps, crash it, look at it from far away, by day and by night.

## Where the time goes

Steps 4, 5 and 6 are the most work. Start with only the body and one colour. When that spawns and drives, add the lamps and the details one by one, and test after each step. Then you always know which change caused a problem.
