"""Keyboard controller for BlueBridge, for Windows (standard library only).

A terminal in WSL can't see key releases or several keys held together,
so this script reads the real keyboard state on Windows and sends it, 250
times a second, over UDP to `bluebridge.py remote` running in WSL (which
forwards it to the PSP). With WSL in mirrored networking mode, 127.0.0.1
reaches WSL.

  Windows:  python winkeys.py
  WSL:      python3 bluebridge.py remote

The keys are read wherever you type, even in other windows. F9 pauses and
resumes sending. Ctrl-C quits.

Keys: arrows = D-pad; K L J I = Cross Circle Square Triangle;
Q E = L R (1 3 = L2 R2); N M = Select Start; P = HOME;
W A S D = left stick; T F G H = right stick.
"""
import ctypes
import socket
import sys
import time

import bbproto as bb

if sys.platform != "win32":
    sys.exit("winkeys.py runs on Windows. In WSL use: bluebridge.py remote")

user32 = ctypes.windll.user32

VK_F9 = 0x78
VK = {"LEFT": 0x25, "UP": 0x26, "RIGHT": 0x27, "DOWN": 0x28}

BUTTON_KEYS = {
    VK["UP"]: "UP", VK["DOWN"]: "DOWN", VK["LEFT"]: "LEFT", VK["RIGHT"]: "RIGHT",
    ord("K"): "SOUTH", ord("L"): "EAST", ord("J"): "WEST", ord("I"): "NORTH",
    ord("Q"): "L1", ord("E"): "R1", ord("1"): "L2", ord("3"): "R2",
    ord("N"): "SELECT", ord("M"): "START", ord("P"): "HOME",
}
# key -> (axis, value when held)
STICK_KEYS = {
    ord("W"): ("ly", 0), ord("S"): ("ly", 255), ord("A"): ("lx", 0), ord("D"): ("lx", 255),
    ord("T"): ("ry", 0), ord("G"): ("ry", 255), ord("F"): ("rx", 0), ord("H"): ("rx", 255),
}

DEST = ("127.0.0.1", 47800)
RATE_HZ = 250


def held(vk: int) -> bool:
    return bool(user32.GetAsyncKeyState(vk) & 0x8000)


def read_state() -> bb.InputState:
    s = bb.InputState()
    for vk, name in BUTTON_KEYS.items():
        if held(vk):
            s.buttons |= bb.BTN[name]
    for vk, (axis, value) in STICK_KEYS.items():
        if held(vk):
            setattr(s, axis, value)
    if s.buttons & bb.BTN["L2"]:
        s.lt = 255
    if s.buttons & bb.BTN["R2"]:
        s.rt = 255
    return s


def main() -> None:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    print(__doc__.split("\n\n")[0])
    print(f"Sending to {DEST[0]}:{DEST[1]}. F9 pauses. Ctrl-C quits.\n")
    sending = True
    f9_was_down = False
    last_line = ""
    seq = 0
    period = 1.0 / RATE_HZ
    next_t = time.perf_counter()
    try:
        while True:
            f9 = held(VK_F9)
            if f9 and not f9_was_down:
                sending = not sending
            f9_was_down = f9

            state = read_state() if sending else bb.InputState()
            sock.sendto(bb.pack_input(seq, state), DEST)
            seq = (seq + 1) & 0xFFFF

            line = (f"{'SENDING' if sending else 'PAUSED '}  "
                    f"buttons: {bb.button_names(state.buttons):40s} "
                    f"L {state.lx:3d},{state.ly:3d}  R {state.rx:3d},{state.ry:3d}")
            if line != last_line:
                print("\r" + line, end="", flush=True)
                last_line = line

            next_t += period
            delay = next_t - time.perf_counter()
            if delay > 0:
                time.sleep(delay)
            else:
                next_t = time.perf_counter()
    except KeyboardInterrupt:
        sock.sendto(bb.pack_input(seq, bb.InputState()), DEST)   # release all
        print("\nStopped.")


if __name__ == "__main__":
    main()
