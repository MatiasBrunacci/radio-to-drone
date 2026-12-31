"""Windows MIDI transport for the upstream FM-1 installer and test tools."""
import ctypes as c
from ctypes import wintypes as w
from queue import Empty, Queue
from time import monotonic, sleep

WORD_PTR = c.c_size_t
CALLBACK = c.WINFUNCTYPE(None, c.c_void_p, w.UINT, WORD_PTR, WORD_PTR, WORD_PTR)


class InCaps(c.Structure):
    _fields_ = [("manufacturer", w.WORD), ("product", w.WORD), ("version", w.UINT),
                ("name", w.WCHAR * 32), ("support", w.DWORD)]


class OutCaps(c.Structure):
    _fields_ = InCaps._fields_[:-1] + [
        ("technology", w.WORD), ("voices", w.WORD), ("notes", w.WORD),
        ("mask", w.WORD), ("support", w.DWORD),
    ]


class Header(c.Structure):
    _fields_ = [
        ("data", c.c_void_p), ("size", w.DWORD), ("recorded", w.DWORD),
        ("user", WORD_PTR), ("flags", w.DWORD), ("next", c.c_void_p),
        ("reserved", WORD_PTR), ("offset", w.DWORD), ("extra", WORD_PTR * 8),
    ]


class WindowsMidi:
    def __init__(self):
        self.mm = c.WinDLL("winmm")

    def call(self, name, *args):
        code = getattr(self.mm, name)(*args)
        if code:
            raise OSError(f"{name} failed (WinMM {code}).")

    def ports(self, direction):
        caps = InCaps if direction == "In" else OutCaps
        result = {}
        prefix = f"midi{direction}"
        for i in range(getattr(self.mm, prefix + "GetNumDevs")()):
            desc = caps()
            if not getattr(self.mm, prefix + "GetDevCapsW")(WORD_PTR(i), c.byref(desc), c.sizeof(desc)):
                result[desc.name] = i
        return result

    def input_names(self):
        return list(self.ports("In"))

    def output_names(self):
        return list(self.ports("Out"))

    def open(self, in_name, out_name):
        return Link(self, in_name, out_name)


class Link:
    def __init__(self, backend, in_name, out_name):
        self.backend = backend
        self.name = in_name
        self.inp = c.c_void_p()
        self.out = c.c_void_p()
        self.queue = Queue()
        self.buffers = []
        self.headers = {}
        self.callback = CALLBACK(self.receive)
        try:
            backend.call("midiInOpen", c.byref(self.inp), backend.ports("In")[in_name],
                         c.cast(self.callback, c.c_void_p), WORD_PTR(0), 0x30000)
            for _ in range(128):
                buf = c.create_string_buffer(2048)
                header = Header(c.addressof(buf), len(buf))
                self.buffers.append(buf)
                self.header_call("midiInPrepareHeader", self.inp, header)
                self.headers[c.addressof(header)] = header
                self.header_call("midiInAddBuffer", self.inp, header)
            backend.call("midiInStart", self.inp)
            backend.call("midiOutOpen", c.byref(self.out), backend.ports("Out")[out_name], WORD_PTR(0), WORD_PTR(0), 0)
        except (KeyError, OSError):
            self.close()
            raise

    def receive(self, _handle, msg, _instance, address, _stamp):
        if msg in (0x3C4, 0x3C6):  # MIM_LONGDATA / MIM_LONGERROR
            h = Header.from_address(address)
            payload = c.string_at(h.data, h.recorded) if msg == 0x3C4 and h.recorded else None
            self.queue.put((address, payload))

    def header_call(self, method, port, header):
        self.backend.call(method, port, c.byref(header), c.sizeof(header))

    @property
    def lost(self):
        return self.name not in self.backend.input_names()

    def send(self, packet):
        data = c.create_string_buffer(packet)
        header = Header(c.addressof(data), len(packet))
        try:
            self.header_call("midiOutPrepareHeader", self.out, header)
            try:
                self.header_call("midiOutLongMsg", self.out, header)
                end = monotonic() + 2
                while not header.flags & 1:
                    if monotonic() >= end:
                        self.backend.call("midiOutReset", self.out)
                        return False
                    sleep(.001)
            finally:
                self.header_call("midiOutUnprepareHeader", self.out, header)
        except OSError:
            return False
        return True

    def read(self, timeout):
        deadline = monotonic() + max(timeout, 0)
        while True:
            try:
                address, payload = self.queue.get(timeout=max(0, deadline - monotonic()))
            except Empty:
                return None
            self.header_call("midiInAddBuffer", self.inp, self.headers[address])
            if payload:
                return payload

    def drain(self):
        while self.read(0) is not None:
            pass

    def close(self):
        mm = self.backend.mm
        if self.inp:
            mm.midiInStop(self.inp)
            mm.midiInReset(self.inp)
            for header in self.headers.values():
                mm.midiInUnprepareHeader(self.inp, c.byref(header), c.sizeof(header))
            mm.midiInClose(self.inp)
            self.inp = c.c_void_p()
        if self.out:
            mm.midiOutReset(self.out)
            mm.midiOutClose(self.out)
            self.out = c.c_void_p()
