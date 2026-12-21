"""BlueBridge wire protocol in Python.

Mirror of protocol/bluebridge_protocol.h. Keep the two in sync.
"""
import struct
from dataclasses import dataclass

USB_VID = 0x054C
USB_PID = 0x01CB
USB_INTERFACE = 0
EP_OUT = 0x02
EP_IN = 0x81

MAGIC = 0xBB
PROTOCOL_VERSION = 1
PACKET_SIZE = 16
SEND_RATE_HZ = 250
TIMEOUT_US = 100_000

FLAG_ECHO = 0x01
MODE_PS1_ANALOG = 0x01
MODE_WANT_PADS = 0x02

# Paired controllers (only the Pico has them)
MAGIC_PAD = 0xBC
MAGIC_COMMAND = 0xBD
MAGIC_INFO = 0xBE
INFO_TEXT = 28
MAX_PADS = 16
PAD_NAME = 32
NO_PAD = 0xFF
PAD_CONNECTED = 0x01
PAD_IN_USE = 0x02
CMD_FORGET = 1
CMD_TURN_OFF = 2

BUTTONS = [
    "SOUTH", "EAST", "WEST", "NORTH", "L1", "R1", "L2", "R2", "L3", "R3",
    "SELECT", "START", "HOME", "UP", "DOWN", "LEFT", "RIGHT",
]
BTN = {name: 1 << i for i, name in enumerate(BUTTONS)}

_INPUT = struct.Struct("<BBHIBBBBBBBB")
_STATUS = struct.Struct("<BBHIIHBB")
_PAD = struct.Struct(f"<BBBBBBBB6sBx{PAD_NAME}s")
_COMMAND = struct.Struct("<BBBBB6s5x")
_INFO = struct.Struct(f"<BBBBII{INFO_TEXT}sBBBxI")
assert _INFO.size == 48
assert _PAD.size == 48 and _COMMAND.size == PACKET_SIZE
assert _INPUT.size == PACKET_SIZE and _STATUS.size == PACKET_SIZE


@dataclass
class InputState:
    buttons: int = 0
    lx: int = 128
    ly: int = 128
    rx: int = 128
    ry: int = 128
    lt: int = 0
    rt: int = 0


def pack_input(seq: int, state: InputState, flags: int = 0) -> bytes:
    def clamp(v: int) -> int:
        return max(0, min(255, int(v)))

    return _INPUT.pack(
        MAGIC, PROTOCOL_VERSION, seq & 0xFFFF, state.buttons & 0xFFFFFFFF,
        clamp(state.lx), clamp(state.ly), clamp(state.rx), clamp(state.ry),
        clamp(state.lt), clamp(state.rt), flags & 0xFF, 0,
    )


def unpack_input(data: bytes) -> InputState | None:
    """Parse an input packet (the seq and flags are ignored)."""
    if len(data) != PACKET_SIZE:
        return None
    (magic, version, _seq, buttons, lx, ly, rx, ry, lt, rt,
     _flags, _res) = _INPUT.unpack(data)
    if magic != MAGIC or version != PROTOCOL_VERSION:
        return None
    return InputState(buttons, lx, ly, rx, ry, lt, rt)


@dataclass
class Status:
    echo_seq: int
    received: int
    lost: int
    invalid: int
    mode: int


def unpack_status(data: bytes) -> Status | None:
    if len(data) != PACKET_SIZE:
        return None
    magic, version, echo_seq, received, lost, invalid, mode, _res = _STATUS.unpack(data)
    if magic != MAGIC or version != PROTOCOL_VERSION:
        return None
    return Status(echo_seq, received, lost, invalid, mode)


def pack_pad(list_id: int, count: int, index: int, done_id: int, type_: int,
             flags: int, addr: bytes, name: str, battery: int = 0) -> bytes:
    text = name.encode("ascii", "replace")[:PAD_NAME - 1]
    return _PAD.pack(MAGIC_PAD, PROTOCOL_VERSION, list_id, count, index,
                     done_id, type_, flags, addr, battery, text)


def pack_info(reason: int, restarts: int, uptime_s: int, pc: int = 0,
              text: str = "", drops: int = 0, drop_reason: int = 0,
              drop_battery: int = 0, drop_age_s: int = 0) -> bytes:
    data = text.encode("ascii", "replace")[:INFO_TEXT - 1]
    return _INFO.pack(MAGIC_INFO, PROTOCOL_VERSION, reason, restarts,
                      uptime_s, pc, data, drops, drop_reason, drop_battery,
                      drop_age_s)


def unpack_command(data: bytes) -> tuple[int, int, int, bytes] | None:
    """Parse a command: (id, command, type, address)."""
    if len(data) != PACKET_SIZE:
        return None
    magic, version, id_, command, type_, addr = _COMMAND.unpack(data)
    if magic != MAGIC_COMMAND or version != PROTOCOL_VERSION:
        return None
    return id_, command, type_, addr


def button_names(buttons: int) -> str:
    return " ".join(n for n in BUTTONS if buttons & BTN[n]) or "-"
