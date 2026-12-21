# Phase 1: testing the PSP side with the PC

The PC pretends to be the Pico and sends controller packets to the PSP over
the normal mini-USB cable. The PSP app shows what arrives.

## One-time setup

On Windows, install usbipd-win (it passes USB devices through to WSL),
then open a new PowerShell window so the `usbipd` command is found:

```powershell
winget install --exact dorssel.usbipd-win
```

In WSL:

```sh
sudo apt install python3-usb
sudo cp ~/projects/ngager/bluebridge-psp/pc-tools/99-bluebridge.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
```

(Without the udev rule, run the PC tool with `sudo`.)

## Build

Either take the `bluebridge-psp-test` artifact from the latest GitHub
Actions run, or build in WSL:

```sh
source ~/pspdev/env.sh
make -C ~/projects/ngager/bluebridge-psp/psp
```

The files for the memory stick end up in `psp/out/`.

## Copy to the PSP

1. On the PSP, open USB mode. On Windows the memory stick appears as `E:`.
2. In WSL:

   ```sh
   sudo mkdir -p /mnt/psp && sudo mount -t drvfs E: /mnt/psp
   cp -r ~/projects/ngager/bluebridge-psp/psp/out/PSP/GAME/BlueBridge /mnt/psp/PSP/GAME/
   sudo umount /mnt/psp
   ```

3. Leave USB mode on the PSP.

Don't add BlueBridge to `SEPLUGINS/PLUGINS.TXT` yet. The app loads the
plugin itself.

## Run

1. Unplug the USB cable. On the PSP, start **BlueBridge Test** from
   Game → Memory Stick.
2. The second line should say `USB setup : ready` in green.
   If it shows an error code instead, stop there and note the code.
3. Plug the PSP into the laptop. In an administrator PowerShell, the first
   time only:

   ```powershell
   usbipd list                                   # look for 054c:01cb
   usbipd bind --hardware-id 054c:01cb
   ```

   Then, in a normal PowerShell (leave it running):

   ```powershell
   usbipd attach --wsl --auto-attach --hardware-id 054c:01cb
   ```

4. The PSP should now show `Host : attached`.
5. In WSL:

   ```sh
   cd ~/projects/ngager/bluebridge-psp/pc-tools
   python3 bluebridge.py list
   python3 bluebridge.py pattern
   ```

## What to check

| Test | How | Expected |
|---|---|---|
| Device appears | `bluebridge.py list` | Found PSP, interface 0, endpoints `0x81` and `0x02` |
| Packets arrive | `bluebridge.py pattern` | Status: `Input from: The controller`. Test the controller: buttons light up in turn, both sticks circle |
| Rate | Status screen | about 250/s |
| Nothing lost | Status screen and PC output | 0 lost, 0 invalid (some `lost` right after start is fine) |
| Fallback | Press Ctrl-C on the PC | `The PSP's own buttons` within 100 ms |
| Cable pulled | Unplug and replug while `pattern` runs | Fallback, then the count at `Pico or PC` goes up and packets resume |
| Latency | `bluebridge.py latency` | Round trip numbers. usbipd adds its own delay, so treat them as an upper bound |
| Keyboard | `bluebridge.py keys` | Keys light up the matching buttons |

Square on the Status screen resets the counters. HOME quits the app.

## Report back

A photo of the PSP screen and the PC output from `pattern` and `latency`. If
something fails, include any error codes shown on the PSP.
