# Testing the BlueBridge app

The app, the plugin and the Pico firmware belong together: install all three.

1. Copy `psp/out/PSP/GAME/BlueBridge` to `PSP/GAME/`, and
   `psp/out/SEPLUGINS/bluebridge.prx` to `SEPLUGINS/`. The old
   `PSP/GAME/BlueBridgeTest` folder can be deleted.
2. Flash `pico/build/bluebridge-picow.uf2`.
3. Start **BlueBridge** from the Game menu.

| Test | Expected |
|---|---|
| Menu | The icon and, after a moment, the bridge background |
| Test the controller | Every button lights up, the sticks move, L2 and R2 fill as far as they are pressed |
| Test without a controller | The PSP's own buttons and stick are shown |
| Hold Circle for 1 second | Back to the start screen |
| Button mapping | A change works in a game, and is still there after a restart. The app itself always uses the normal buttons |
| PS1 games, DualShock mode off | A PS1 game starts with the stick as the D-pad; L3 + R3 switches |
| Sleep on, hold Select + Start for 2 s | The PSP goes to sleep, from the XMB, a PSP game and a PS1 game. The controller turns off too. After waking the PSP with its power switch and turning the controller on, it works again within a few seconds |
| The same with Nothing chosen, or with L + R too | Nothing |
| Screen off chosen, hold Select + Start for 2 s | The game pauses, the screen, the sound and the controller go off. Turning the controller on brings everything back where it was. Try the XMB, a PSP game with music and a PS1 game |
| Leave that on for 15 minutes | It doesn't go to sleep by itself, and still wakes |
| In that standby, press a button on the PSP | It wakes too |
| In that standby, use the power switch | Real sleep; after waking the game goes on |
| Paired controllers | All of them are listed. A name may only appear after that controller has connected once with the new firmware |
| Remove one that is off | It goes from the list |
| Remove the one in use | It disconnects; the PSP's own buttons still work |
| Pair it again | It comes back in the list |
| Battery | The level is at the top of every screen, on the start screen and in Paired controllers. A DualSense reports it in steps of 10% |
| Turn the controller off and on | Status, Disconnected: how often, when, why (turned off, signal lost) and the battery level then |
| No controller for 5 minutes | The Pico's LED flashes briefly every 3 seconds, the app still says it found the Pico, and a controller that is turned on works at once |

If the Pico stops, **Status** shows how long it has been on and why it last
started, and `SEPLUGINS/bluebridge.log` has the same in a line that starts with
`Pico:` (reason 0 power on, 1 stopped responding, 2 error, 3 crash).

`Froze: 10012345 C0 770/s 10023456` means that core 0 stopped at the first
address, called from about the last one, with 770 controller reports a second.
The first is 00000000 if its interrupts were off. Look an address up with
`arm-none-eabi-addr2line -fe pico/build/bluebridge-picow.elf 0x10012345`, using
the same build that is on the Pico.

A line in the log that starts with `Controller disconnected` has the Bluetooth
reason: 13, 14 and 15 are the controller turning off, 08 and 22 a lost signal,
16 the Pico.

The settings are in `SEPLUGINS/bluebridge.cfg`. Deleting it puts everything
back to normal.

`psp/app/preview/preview.sh` runs the screens on a PC without a PSP.
`python3 psp/app/art/make_art.py` makes the pictures again after a change.
