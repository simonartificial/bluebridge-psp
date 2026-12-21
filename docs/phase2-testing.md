# Phase 2: the Pico reads the controller

The Pico W pairs with a Bluetooth controller and prints its buttons and
sticks over its USB serial port. Only the Pico and a micro-USB cable are
needed. The PSP isn't involved.

## Get the firmware

This test uses the serial firmware, `bluebridge-picow-serial.uf2`. (The other
file, `bluebridge-picow.uf2`, is the bridge for the PSP: see
`phase3-testing.md`.)

Either take `bluebridge-picow-serial.uf2` from the `bluebridge-picow` artifact of
the latest GitHub Actions run, or build it in WSL.

To build locally, install the tools once:

```sh
sudo apt install cmake ninja-build build-essential pkg-config \
  libusb-1.0-0-dev gcc-arm-none-eabi libnewlib-arm-none-eabi \
  libstdc++-arm-none-eabi-newlib
cd ~/projects/ngager/bluebridge-psp
git submodule update --init      # Bluepad32 (not recursive)
```

Then build (the first build downloads the Pico SDK and builds `picotool`,
which takes a few minutes):

```sh
pico/build.sh
```

The script works around Pico SDK 2.1.1's `pioasm` not compiling with
GCC 15 (missing `<cstdint>`).

The firmware is `pico/build/bluebridge-picow-serial.uf2`. From Windows it's at
`\\wsl.localhost\Ubuntu\home\simon\projects\ngager\bluebridge-psp\pico\build\`.

## Flash the Pico

1. Hold the **BOOTSEL** button on the Pico while plugging it into the
   laptop. A drive called `RPI-RP2` appears in Windows.
2. Copy `bluebridge-picow-serial.uf2` onto it. The Pico reboots straight away and
   the drive disappears.

The Pico's LED is on while it starts, then turns off once Bluetooth is
ready.

## Watch the serial output in WSL

One-time setup, so WSL can open the serial port:

```sh
sudo usermod -aG dialout $USER
```

Then close all WSL windows and run `wsl --shutdown` in PowerShell, so the
group change takes effect.

The running Pico appears as USB device `2e8a:000a`. In an administrator
PowerShell, the first time only:

```powershell
usbipd bind --hardware-id 2e8a:000a
```

Then, in a normal PowerShell (leave it running):

```powershell
usbipd attach --wsl --auto-attach --hardware-id 2e8a:000a
```

In WSL:

```sh
python3 ~/projects/ngager/bluebridge-psp/pc-tools/picoterm.py
```

Press `?` for the Pico's commands. Ctrl-] quits picoterm.

## Pair a controller

Put the controller in pairing mode:

| Controller | Pairing mode |
|---|---|
| DualSense (PS5) | Hold **Create** and **PS** until the light bar flashes quickly |
| DualShock 4 (PS4) | Hold **Share** and **PS** until the light bar flashes quickly |
| Xbox Wireless (Bluetooth models) | Hold the **pair** button on top until the Xbox button flashes quickly |
| Switch Pro | Hold the **sync** button on top |

The Pico should print `BB controller ready: <name>` and its LED turns on.
A paired controller reconnects by itself later: just press its PS / Xbox
button. To pair a different controller, press `f` in picoterm (forget
pairings) first.

## What to check

| Test | Expected |
|---|---|
| Pairing | `BB controller ready: ...`, LED on |
| Each button | One `IN btn=...` line per press, with the right name. Cross = SOUTH, Circle = EAST, Square = WEST, Triangle = NORTH; PS / Xbox button = HOME |
| D-pad | UP / DOWN / LEFT / RIGHT |
| Sticks | `L=` and `R=` go from 0 to 255 on each axis, about 128 at rest. Up and left are 0 (1 on a DualSense) |
| Triggers | `LT=` / `RT=` go from 0 to 255 (L2 / R2 also appear as buttons when pressed) |
| Report rate | `BB rate: N reports/s` every 5 s while connected. About 770 with a DualSense; far less means something is slowing the Bluetooth link |
| Turn the controller off | `BB disconnected`, `BB controller none`, LED off |
| Reconnect | Press the PS / Xbox button: it reconnects without pairing mode |
| Pico reboot | Unplug and replug the Pico: picoterm reconnects and the controller reconnects |

`v` shows small stick movements too (useful for checking the centre and
any drift).

## Report back

The picoterm output for pairing, a few buttons, the sticks and the
`BB rate` lines, and which controller you used.
