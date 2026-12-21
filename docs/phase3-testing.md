# Phase 3: the Pico talks to the PSP

The Pico reads the Bluetooth controller and sends its input to the PSP over
USB. The PC is only needed to flash the Pico.

You need the Pico, the powered micro-USB OTG Y-cable, the USB-A to mini-USB
data cable, a USB power bank, a controller, and the PSP with the plugin from
phase 1 or 4.

## Flash the bridge firmware

There are two firmware files, because the Pico's USB port can't serve the
PSP and the PC at the same time:

| File | Use |
|---|---|
| `bluebridge-picow.uf2` | The bridge: sends the controller to the PSP |
| `bluebridge-picow-serial.uf2` | Phase 2: prints the controller to the PC, no PSP |

Flash `bluebridge-picow.uf2` as in phase 2: hold **BOOTSEL** while plugging
the Pico into the PC, then copy the file to the `RPI-RP2` drive. Pairings
are kept when switching between the two.

The bridge firmware doesn't show up as a USB device on the PC, so `picoterm`
can't see it. To flash something else, use BOOTSEL again.

## Check the Pico alone

Leave the Pico powered from the PC or a charger, and connect the controller
(press PS if it is already paired). The LED should blink slowly: controller
connected, no PSP.

| LED | Meaning |
|---|---|
| On at power-up, for a few seconds | Starting |
| A short flash every 3 seconds | Running, no controller |
| Off all the time | No power, or the firmware has stopped |
| Blinking slowly | Controller connected, PSP not found |
| On | Controller connected and PSP found |

## Connect the PSP

1. Unplug the Pico from the PC.
2. Plug the Y-cable's micro-USB plug into the Pico.
3. Plug the PSP's USB cable into the Y-cable's USB-A socket, and the
   mini-USB end into the PSP.
4. Start **BlueBridge Test** on the PSP.
5. Plug the Y-cable's power lead into the power bank.
6. Press PS on the controller.

The LED should go from blinking to on within about a second of the PSP being
found. Some power banks switch off when little power is drawn; if the LED
goes out after a while, try another power bank or a charger.

## What to check

| Test | Expected |
|---|---|
| Test app | Attached, and about 250 packets per second |
| Buttons and sticks | The app shows each one as it is pressed |
| Lost and invalid packets | Stay at 0, or nearly |
| Turn the controller off | Its buttons are released, the PSP's own work. LED: a short flash every 3 seconds |
| Controller on again | Works again without touching anything else |
| Quit the app and start it again | The LED blinks, then comes back on by itself. Note how long it takes |
| Unplug the PSP and plug it back in | Same |
| Unplug the power bank and plug it back in | Same, after pressing PS |
| XMB USB Connection mode (plugin installed) | The LED blinks; it comes back on after leaving USB mode |

A PSP that restarts its USB should be found again in under a second or so:
TinyUSB waits half a second for the connection to settle. If the PSP stops
answering, the Pico restarts its USB side after 1 s (4 s if it happens while
the PSP is being set up).

## If it doesn't work

- **LED only flashes every 3 seconds:** the controller isn't connected. Check it with the serial
  firmware (phase 2).
- **LED keeps blinking:** the Pico doesn't find the PSP. Check that the test
  app or the plugin is running, that the PSP cable carries data (phase 1 used
  it with the PC), and that the Y-cable is a real OTG cable.
- **More detail:** the bridge prints its log on the UART, GP0 (TX) and GP1
  (RX), at 921600 baud. With a Raspberry Pi Debug Probe or a 3.3 V USB serial
  adapter, `picoterm.py` shows it. Never connect a 5 V adapter. The same keys
  work as in phase 2, plus `i` to print the input. Every 5 seconds it shows
  `BB PSP: packets/s, button, echo, lost, invalid`; `button` is the time from
  a button arriving over Bluetooth until the PSP has accepted it.

## Report back

Which tests passed, the packet counts from the app, and how long the
PSP takes to come back after quitting the app.
