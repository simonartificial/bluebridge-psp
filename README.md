# BlueBridge

Play your PSP with a modern Bluetooth controller. A Raspberry Pi Pico W
connects to the controller over Bluetooth and passes its input to the PSP
through the PSP's USB port. No soldering and no changes to the PSP's hardware.

```
Bluetooth controller  ~~~>  Pico W  --- USB cable --->  PSP
```

- Works in the PSP menu (XMB), PSP games, PS1 games and homebrew.
- PS1 games see a DualShock: both sticks, L2, R2, L3 and R3.
- An app on the PSP tests the controller, changes the buttons, shows the
  battery and manages paired controllers.
- The controller can put the PSP to sleep, or into a standby that the
  controller can also end.

> **Next: PSwitchP**, a Switch-like cradle for the PSP. Put the PSP in it to play
> on the TV with a controller, and take it out to play on the go as always. No
> physical modification of the PSP. Help build and test it:
> **[ko-fi.com/ngager](https://ko-fi.com/ngager)**

**BlueBridge needs the ARK-4 custom firmware.** It doesn't support others.

![The BlueBridge app](docs/images/app-home.png)
![Testing a controller](docs/images/app-test.png)

[What you need](#what-you-need) ·
[Install](#install) ·
[Use](#use) ·
[FAQ](#faq) ·
[If it doesn't work](#if-it-doesnt-work) ·
[Build it yourself](#build-it-yourself) ·
[PSwitchP and next steps](#pswitchp-and-next-steps) ·
[Licence](#licence)

## What you need

### Hardware

| Item | Notes |
|---|---|
| A PSP with a mini-USB port | Tested on a PSP-2000. See [Which PSPs work?](#which-psps-work) |
| Memory stick | For the plugin and the app |
| Raspberry Pi **Pico W** or **Pico WH** | The "W" matters: it has the Bluetooth. See [Which Raspberry Pi works?](#which-raspberry-pi-works) |
| A Bluetooth controller | See [Which controllers work?](#which-controllers-work) |
| Powered micro-USB OTG Y-cable | Micro-USB plug for the Pico, a USB-A socket, and a lead for power |
| USB-A to mini-USB cable | It must carry data: some cheap ones only charge |
| 5 V USB power | A phone charger is the safest choice. Some power banks switch off because the Pico uses so little |
| Micro-USB data cable | To put the firmware on the Pico from a computer |

### Software

- **ARK-4** custom firmware, installed and working on the PSP. BlueBridge was
  tested with it on official firmware 6.60. See the
  [ARK-4 project](https://github.com/PSP-Archive/ARK-4) for how to install it.
- The BlueBridge files, from the
  [newest release](https://github.com/simonartificial/bluebridge-psp/releases/latest):

  | File | What it is |
  |---|---|
  | `bluebridge-picow.uf2` | The firmware for the Pico |
  | `bluebridge-psp.zip` | The plugin and the app for the PSP |

Use both from the same release: they belong together.

## Install

### 1. The Pico

1. Hold the **BOOTSEL** button on the Pico while you plug it into the computer.
   A drive called `RPI-RP2` appears.
2. Copy `bluebridge-picow.uf2` to that drive.
3. The Pico restarts by itself and the drive disappears. That is normal, even
   if the computer complains that the drive wasn't ejected.

After a few seconds the Pico's light should flash briefly every 3 seconds. You
can unplug it now.

### 2. The PSP

1. Turn off **Settings > System Settings > USB Auto Connect**. Otherwise the
   PSP opens USB mode each time the Pico is plugged in.
2. Connect the PSP to the computer and open **Settings > USB Connection**.
3. Unzip `bluebridge-psp.zip`. Copy its `PSP` and `SEPLUGINS` folders to the
   memory stick, and let them merge with the folders that are already there.
4. Open `SEPLUGINS/PLUGINS.TXT` on the memory stick with a text editor, or
   create it if it doesn't exist. Add these lines and keep the ones that are
   already there:

   ```
   vsh, ms0:/SEPLUGINS/bluebridge.prx, on
   game, ms0:/SEPLUGINS/bluebridge.prx, on
   pops, flash0:/kd/usb.prx, on
   pops, ms0:/SEPLUGINS/bluebridge.prx, on
   ```

   They are for the PSP menu, for games, and for PS1 games. Keep the last two
   in this order: the PSP doesn't load its USB driver for PS1 games by itself.
5. Leave USB mode, then turn the PSP off completely (hold the power switch for
   a few seconds) and on again.

### 3. Connect everything

1. Plug the Y-cable's micro-USB plug into the Pico.
2. Plug the USB-A to mini-USB cable into the Y-cable's socket and into the PSP.
3. Connect the Y-cable's power lead to the charger.

### 4. Pair the controller

Put the controller in pairing mode near the Pico:

| Controller | Pairing mode |
|---|---|
| DualSense (PS5) | Hold **Create** and **PS** until the light bar flashes |
| DualShock 4 (PS4) | Hold **Share** and **PS** until the light bar flashes |
| Switch Pro | Hold the pairing button until the lights move |
| 8BitDo | Turn it on in the mode you want (for example Start + Y), then hold **Pair** for 3 seconds until the lights blink quickly. It pairs separately in each mode |
| Xbox Wireless | Turn it on, then hold the pair button for 3 seconds |

When the Pico's light stays on, the controller and the PSP are both connected.
You only pair once: from then on, just turn the controller on.

### Update

Repeat step 1 and copy the PSP files again. `PLUGINS.TXT`, your settings and
the paired controllers are kept.

### Remove

Take the four lines out of `PLUGINS.TXT`, restart the PSP, and delete
`SEPLUGINS/bluebridge.prx`, `SEPLUGINS/bluebridge.cfg`,
`SEPLUGINS/bluebridge.log` and `PSP/GAME/BlueBridge`.

## Use

### The Pico's light

| Light | Meaning |
|---|---|
| On for a few seconds after power-up | Starting |
| A short flash every 3 seconds | Running, no controller connected |
| Blinking on and off | Controller connected, PSP not found |
| On | Controller and PSP both connected |
| Off all the time | No power |

### Buttons

Buttons go by position, so the bottom one is Cross on every controller. The
PSP's own buttons keep working.

| Controller | PSP games | PS1 games |
|---|---|---|
| D-pad, face buttons, L1, R1, Select, Start | The same on the PSP | The same |
| L2, R2 | L, R | L2, R2 |
| Left stick | The PSP's stick | Left stick |
| Right stick | Not used | Right stick |
| L3, R3 | Not used | L3, R3 |
| PS / Home | HOME | HOME |

You can change what each button does in the app.

### PS1 games

PS1 games start in **DualShock mode**. Some older games don't work with that.
Hold **L3 + R3** (press both sticks) for 1 second to switch to the usual mode,
where the left stick works as the D-pad. Hold them again to switch back. The
controller rumbles twice for DualShock mode and once for the usual mode.

The app sets which mode games start in.

### The BlueBridge app

Open **BlueBridge** in the PSP's Game menu.

| Screen | What it does |
|---|---|
| Test the controller | Shows every button, stick and trigger as you use it. Hold Circle for 1 second to go back |
| Button mapping | Changes what each button does |
| PS1 games | DualShock mode at the start: on or off |
| Sleep | What holding Select + Start does (below) |
| Paired controllers | Lists them, with the battery of the one in use, and removes them |
| Status | Details for finding problems |

The top of every screen shows whether the Pico and a controller are connected.

### Sleep and standby

Choose in the app what holding **Select + Start** for 2 seconds does. It is off
until you turn it on. Both kinds also turn the controller off.

| Choice | What happens | To continue |
|---|---|---|
| Nothing | - | - |
| Sleep | The PSP's own sleep mode, which uses very little power | Use the PSP's power switch, then turn the controller on |
| Screen off | The game pauses and the screen turns off, but the PSP stays on | Turn the controller on, or press a button on the PSP |

**Screen off** is meant for a PSP in a cradle. It uses more power than sleep, so
keep the PSP on its charger.

## FAQ

### Which controllers work?

The Pico uses the [Bluepad32](https://github.com/ricardoquesada/bluepad32)
library (version 4.2.0), so the controllers it supports should work.
BlueBridge itself was only tested with those marked "Tested".

| Controller | |
|---|---|
| Sony DualSense (PS5) | **Tested** |
| 8BitDo | **Tested**: the SN30 Pro in X-input mode (turn it on with Start + X) and Switch mode (Start + Y), and one other model. Bluepad32 also lists Ultimate, Pro 2, Lite, Lite 2, M30, Zero 2, NES30 and Arcade Stick |
| Sony DualShock 4 (PS4) | Should work |
| Nintendo Switch Pro | Should work |
| Nintendo Joy-Con | Should work, but each one counts as a separate controller |
| Nintendo Wii U Pro, Wii Remote | Should work. The Wii Remote has few buttons |
| Xbox Wireless with Bluetooth (models 1708 and 1914), Xbox Adaptive | **Tested** with one Xbox Wireless controller. Update the controller's firmware first |
| Steam Controller, Stadia | Should work after their official Bluetooth firmware update |
| Android gamepads, SteelSeries Nimbus and others | Many should work |
| Sony DualShock 3 (PS3) | Needs [extra steps on a computer](https://bluepad32.readthedocs.io/en/latest/pair_ds3/) to pair |

See Bluepad32's
[full list](https://bluepad32.readthedocs.io/en/latest/supported_gamepads/) for
the details of each one.

These **don't work**:

- **Xbox 360** controllers: their wireless isn't Bluetooth.
- Early **Xbox One** controllers without Bluetooth.
- Controllers that use their own USB receiver (2.4 GHz), and wired controllers.

### Which Raspberry Pi works?

| Board | Works? |
|---|---|
| **Pico W**, **Pico WH** | **Yes.** They are the same board; the WH has its pins already soldered. BlueBridge doesn't use the pins |
| Pico 2 W | Not with this version. Bluepad32 supports it, but the BlueBridge firmware is only made for the Pico W |
| Pico, Pico H, Pico 2 | No, they have no Bluetooth |
| Raspberry Pi Zero, 3, 4, 5 | No. These are full computers and can't run this firmware |
| "Pico W" copies | Only if they have the same wireless chip as the original (Infineon CYW43439). Some use another one, and those won't work |

### Does it work with other custom firmware?

No. This version is made for **ARK-4**. PRO, ME, LME, Infinity on its own and
Adrenaline (PS Vita) haven't been tested, and BlueBridge uses functions of
ARK-4. An unmodified PSP can't load plugins at all.

### Which PSPs work?

It was only tested on a **PSP-2000** with firmware 6.60. The PSP-1000, 3000 and
Street (E1000) also have a mini-USB port and may work. The PSP Go has a
different port, so the cable doesn't fit, and it wasn't tested. A PS Vita can't
work this way.

### Can I use more than one controller?

You can pair up to 16, but only one controls the PSP: the one that was
connected last. If it disconnects, one that is still connected takes over.

### How do I pair another controller?

Turn the other controllers off first, because the Pico only looks for new ones
while none is connected. Then put the new one in pairing mode. The paired ones
are kept.

### Do games rumble?

No. The PSP doesn't have rumble, and PS1 rumble isn't passed on. The controller
only rumbles when a PS1 game switches mode.

### Can I use the right stick in PSP games?

No, because the PSP has only one stick. It works in PS1 games.

### Can I wake the PSP with the controller?

From **Screen off**, yes. From real sleep, or when the PSP is off, no: the PSP
doesn't listen to its USB port then.

### Does it still work with USB mode, or a camera?

Yes. While you copy files in USB mode, or a game uses a USB accessory such as
the camera, BlueBridge steps aside and the controller doesn't work.

### Can I play on a TV?

BlueBridge doesn't send the picture anywhere, but the PSP-2000 and 3000 have
their own video cable. It uses another socket, so both should fit. This wasn't
tested.

### Is there a delay?

You shouldn't notice one, but the total delay from the controller to a game
hasn't been measured.

## If it doesn't work

Start with the Pico's light and the **Status** screen in the app.

| Problem | Try this |
|---|---|
| Light always off | Another charger, or another power bank if you use one. Check the Y-cable's power lead |
| Short flash every 3 seconds, and the controller doesn't connect | Pair it again with the other controllers turned off |
| Blinking on and off | The Pico doesn't find the PSP. Check that the mini-USB cable carries data, and that the four lines are in `PLUGINS.TXT` |
| Works in the menu but not in PS1 games | Check the two `pops` lines and their order |
| The PSP opens USB mode by itself | Turn off **USB Auto Connect** in System Settings |
| The controller keeps disconnecting | Check its battery in the app. **Status** shows why it last disconnected |
| A PS1 game ignores the controller | Hold L3 + R3 for 1 second |
| The app says the plugin is an older version | Copy `bluebridge.prx` to `SEPLUGINS` again and restart the PSP |
| The PSP won't start any more | Hold **Start** while turning it on, so ARK-4 loads no plugins. Or remove the lines from `PLUGINS.TXT` on a computer |

To keep BlueBridge off once, hold **L** while the PSP menu or a game starts.

If you report a problem, include `SEPLUGINS/bluebridge.log` from the memory
stick and what the **Status** screen shows.

## Build it yourself

You don't need this to use BlueBridge.

- **PSP:** install [pspdev](https://github.com/pspdev/pspdev), then run
  `make -C psp`. The files for the memory stick are in `psp/out/`.
- **Pico:** install CMake, Ninja and the Arm GNU toolchain, then run
  `git submodule update --init` and `pico/build.sh`. The firmware is in
  `pico/build/`.
- [The build on GitHub](.github/workflows/build.yml) shows the exact versions.
- `docs/` has the test procedures, and `protocol/` what the Pico and the PSP
  send each other.

## PSwitchP and next steps

BlueBridge is the first part of a bigger idea: **PSwitchP**, a cradle that lets
you use a PSP like a Nintendo Switch.

- **At home:** put the PSP in the cradle, which connects it to the TV, and play
  from the sofa with a Bluetooth controller.
- **On the go:** take it out and keep using your PSP as always.
- **No physical modification:** no soldering, and nothing to open or change on
  the PSP.

The controller part works today, and so does the **Screen off** standby, which
lets the controller wake the PSP. The cradle itself and the TV connection still
have to be built and tested.

Donations help pay for the parts to build and test PSwitchP, and for hardware to
test BlueBridge on:

- **Other PSPs:** the PSP-1000, 3000, Street (E1000) and Go. Only the PSP-2000
  has been tested.
- **More controllers:** such as the DualShock 4 and Switch Pro. Only the
  DualSense, an Xbox Wireless controller and two 8BitDo pads have been tested.
- **Other boards:** such as the Pico 2 W, which needs its own firmware.

These are plans, not promises, and BlueBridge stays free either way.

**Support it at [ko-fi.com/ngager](https://ko-fi.com/ngager).** Thank you!

## Licence

BlueBridge is free to use, change and share, also in things you sell
([MIT licence](LICENSE)). If you build something from its code, keep the
copyright notice and the licence text with it. A mention of BlueBridge with a
link to this page is appreciated too.

Some parts come from others and keep their own licences: see
[licenses](licenses/README.md). The Bluetooth software in the Pico firmware may
only be used on Raspberry Pi hardware such as the Pico W.

## Thanks

- [Bluepad32](https://github.com/ricardoquesada/bluepad32) by Ricardo Quesada,
  and [BTstack](https://github.com/bluekitchen/btstack) by BlueKitchen
- [ARK-4](https://github.com/PSP-Archive/ARK-4)
- [pspdev](https://github.com/pspdev), and PSPLink and RemoteJoy, which showed
  how to use the PSP as a USB device
- [TinyUSB](https://github.com/hathach/tinyusb) and the
  [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
- [POPS-Analog](https://github.com/ste2425/POPS-Analog) by ste2425, for how the
  PS1 emulator handles its controller
- [Pixelarticons](https://pixelarticons.com) (MIT) and the
  [Spleen](https://github.com/fcambus/spleen) font (BSD), used in the app
