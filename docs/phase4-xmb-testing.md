# Early phase 4 test: control the XMB and games from the PC

The plugin now feeds the external input into the PSP's own controller
input (sceCtrl). The goal of this test is to navigate the XMB, start a
game, play it and quit it with HOME, all from `bluebridge.py keys` on the
PC. No Pico is needed.

Build as in phase 1 (`make -C psp`). `psp/out/` now has two parts:

- `PSP/GAME/BlueBridge/`: the app, with its own copy of the plugin
- `SEPLUGINS/bluebridge.prx`: the plugin, for ARK-4 to load

## Before you start: how to turn BlueBridge off

- XMB **USB Connection** mode works normally: BlueBridge steps aside and
  comes back afterwards.
- **Hold Start** while switching the PSP on: ARK-4 loads no plugins for
  that boot. (Holding L while the XMB or a game starts also keeps
  BlueBridge off; note that ARK-4 uses L at power on for DC-ARK.)
- If the PSP ever fails to start with the plugin enabled, holding L may
  not help (the crash could come before BlueBridge checks it). Then turn
  the plugin off from ARK-4's recovery menu, or take out the memory stick
  and remove the line from `SEPLUGINS/PLUGINS.TXT` on the PC. Check how to
  open ARK-4's recovery menu on your setup before step 3.

## Step 1: the app (plugin not in PLUGINS.TXT yet)

1. Copy `psp/out/PSP/GAME/BlueBridge` to `PSP/GAME/` on the memory
   stick, as in phase 1.
2. Start **BlueBridge** and open **Status**. `PSP input` should say `On` in
   green. If it shows an error instead, stop and note it. Either way the app saves
   `hookdump.txt` next to its EBOOT (`PSP/GAME/BlueBridge/`): the
   addresses and first instructions of the hooked functions, for
   debugging.
3. Attach the PSP to WSL as in phase 1 and run
   `python3 pc-tools/bluebridge.py keys`.
4. Press keys: they should move around the app, and light up on the
   **Test the controller** screen.
5. Press `p` (HOME). The PSP's "Quit the game?" screen should open. Choose
   Yes with the arrow keys and `k` (Cross).

## Step 2: in games

1. Copy `psp/out/SEPLUGINS/bluebridge.prx` to `SEPLUGINS/` on the memory
   stick.
2. Add this line to ARK-4's `PLUGINS.TXT`. On this PSP it is
   `PSP/SAVEDATA/ARK_01234/PLUGINS.TXT` (next to ARK-4's own files), not
   `SEPLUGINS/PLUGINS.TXT`. Back it up first.

   ```
   game, ms0:/SEPLUGINS/bluebridge.prx, on
   ```

3. Start a game normally, with the PSP's own buttons. Keep
   `bluebridge.py keys` running: it waits and connects by itself when the
   game starts (the PSP's USB device restarts with every game).
4. Play with the keys. Press `p` (HOME) and quit the game.

## Step 3: in the XMB

1. Add a second line to the same `PLUGINS.TXT`:

   ```
   vsh, ms0:/SEPLUGINS/bluebridge.prx, on
   ```

2. Restart the PSP (or ARK-4's "restart VSH").
3. With `bluebridge.py keys` running: move through the XMB with the arrow
   keys, open a game with `k` (Cross), go back with `l` (Circle).
4. Start a game, quit it with `p` (HOME), and check the XMB is controllable
   again afterwards.

## Step 4: in PS1 games

ARK-4's `game` lines don't cover PS1 games. Add these to the same
`PLUGINS.TXT`, in this order (the PSP doesn't load its USB driver in PS1
mode, and BlueBridge needs it):

```
pops, flash0:/kd/usb.prx, on
pops, ms0:/SEPLUGINS/bluebridge.prx, on
```

L2 and R2 reach the game as the PS1 pad's own L2 and R2, whatever the
game's Assign Buttons setting.

Each game starts in **analog mode**: it sees a DualShock with both sticks, L3
and R3. Hold **L3 + R3** for a second to switch to **digital mode**, where the
left stick acts as the D-pad, for older games that don't support analog. Hold
them again to switch back. **PS1 games** in the BlueBridge app sets which of
the two a game starts in. The controller rumbles twice for analog and once
for digital, but not when a game starts. Without a controller, PS1 games
work as they do without BlueBridge.

Keep Assign Buttons on Type 1 so the real D-pad works normally. If `bluebridge.log` says `PS1 L2/R2: ... not
found`, the PS1 emulator is a different version from the one supported, and
L2 and R2 act as L and R. Tested on 2026-12-21 (PSP-2000, 6.60) with Spyro:
analog mode from the start, switching and rumble work.

## If the PSP opens USB mode when the Pico is plugged in

Turn off **USB Auto Connect** in the PSP's System Settings. To copy files from
a PC, open USB Connection in the Settings menu yourself.

## Keyboard control from Windows (recommended)

`bluebridge.py keys` runs in a terminal, which can't see key releases or
several keys held at once: each press holds for 0.25 s (menus can move
twice), holding a key repeats, and only one key works at a time. For real
holds and combinations, read the keyboard on Windows instead:

1. In WSL: `python3 pc-tools/bluebridge.py remote` (connects to the PSP
   and waits for the keyboard).
2. In PowerShell:

   ```powershell
   cd \\wsl.localhost\Ubuntu\home\simon\projects\ngager\bluebridge-psp\pc-tools
   & "$env:USERPROFILE\miniforge3\python.exe" winkeys.py
   ```

The keys are read wherever you type, also in other windows: **F9** pauses
and resumes. If winkeys stops, `remote` releases all buttons after 0.2 s.
Same keys as the table below, plus L2/R2 also set the analog triggers.

## Keys (bluebridge.py keys)

| Key | PSP |
|---|---|
| Arrows | D-pad |
| `k` `l` `j` `i` | Cross, Circle, Square, Triangle |
| `q` `e` (or `1` `3`) | L, R |
| `n` `m` | Select, Start |
| `p` | HOME |
| `w` `a` `s` `d` | analog stick |

## What to check

| Test | Expected |
|---|---|
| Hook in the app | Status: `PSP input` is `On` |
| Buttons in the app | The keys move around the app |
| HOME in the app | Quit screen opens; quitting works |
| In a game | Keys control the game; the PSP's own buttons still work too |
| HOME in a game | Quit screen opens; back to the XMB |
| In the XMB | Arrow keys move, `k` opens, `l` goes back |
| Game → XMB → game | The PC tool reconnects by itself every time |
| Screen stays on | While you press keys, the PSP doesn't dim |
| Hold L at start | BlueBridge off: keys do nothing, USB Connection mode works |

## Results so far (2026-11-29, PSP-2000, ARK-4 `ARK_01234` without
`sctrlHENHijackFunction`)

- App (then the test app): hook installed with the plugin's own trampoline (ARK-4 had
  already hooked all four sceCtrl read functions). Buttons and stick
  work. HOME opens the quit screen through `sceCtrlSetButtonEmulation`
  (found with the 6.60 NID `0x5130DAE3`).
- In a game (`game` line in PLUGINS.TXT): keys control the game, HOME →
  quit works, the PC tool reconnects when the game starts.
- XMB (`vsh` line): works. Navigating, starting a game and quitting it
  with HOME all work from the PC.
- `bluebridge.py keys` limits seen (double moves, repeat while held, one
  key at a time) are the terminal's: use winkeys.py + `remote`.
- USB disconnects and reconnects on every game start and quit: expected
  (kernel reboot), the PC tool reconnects by itself.
- Recovery: holding R at power on opens ARK-4's recovery menu (checked).
  Holding Start at power on disables plugins for that boot.
- XMB USB Connection mode works with BlueBridge running: it steps aside
  when USB mode starts its storage driver and comes back when USB mode
  ends (PC tool reconnects). About 1 s after the XMB starts, something
  (likely ARK-4's USB charging) starts the USB bus on its own; BlueBridge
  shares the bus instead of yielding to that.
- The plugin logs to `SEPLUGINS/bluebridge.log` (read it from the PC in
  USB mode).
- Homebrew that handles HOME itself (the OoT port unhides it with
  `sceCtrlSetButtonIntercept`): the pad's HOME opens the port's own menu,
  like the PSP's HOME. BlueBridge passes HOME to user mode whenever
  `sceCtrlGetButtonIntercept(HOME)` says it isn't hidden (6.60 NID
  `0x1809B9FC`). Normal games still get the quit screen.

## Report back

What worked, what didn't, and any error on the app's Status screen. If a game
or the XMB crashes, which one and at what moment.
