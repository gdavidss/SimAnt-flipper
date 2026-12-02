#!/usr/bin/env python3
"""Drive the Flipper over protobuf RPC: send keys, grab screenshots.

  flip.py [--port P] STEP...
  STEP: up|down|left|right|ok|back[:long]   press a key (short by default)
        wait:MS                              sleep
        shot:FILE.png                        save current screen (4x)
        launch:/ext/apps/Games/anthill.fap   (CLI, runs before the RPC steps)
"""
import sys, time, serial, glob
from PIL import Image

KEYS = dict(up=0, down=1, right=2, left=3, ok=4, back=5)
PRESS, RELEASE, SHORT, LONG = 0, 1, 2, 3


def varint(n):
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        out.append(b | (0x80 if n else 0))
        if not n:
            return bytes(out)


def field(num, wt, payload):
    key = varint((num << 3) | wt)
    if wt == 0:
        return key + varint(payload)
    return key + varint(len(payload)) + payload


class Rpc:
    def __init__(self, port):
        self.s = serial.Serial(port, 230400, timeout=0.05)
        self.cid = 1
        self.buf = bytearray()
        self.frame = None

    def cli(self, line, wait=0.5):
        self.s.write(line.encode() + b"\r")
        time.sleep(wait)
        return self.s.read(20000)

    def start(self):
        self.s.write(b"\r")
        time.sleep(0.2)
        self.s.read(20000)
        self.s.write(b"start_rpc_session\r")
        time.sleep(0.3)
        self.s.read(20000)
        self.send(field(20, 2, b""))  # gui_start_screen_stream_request

    def send(self, content):
        msg = field(1, 0, self.cid) + content
        self.cid += 1
        self.s.write(varint(len(msg)) + msg)

    def key(self, name, kind=SHORT):
        k = KEYS[name]
        evs = [PRESS, kind, RELEASE] if kind == SHORT else [PRESS, LONG, RELEASE]
        for t in evs:
            self.send(field(23, 2, field(1, 0, k) + field(2, 0, t)))
            time.sleep(0.03 if kind == SHORT else 0.3)

    def pump(self, secs):
        end = time.time() + secs
        while time.time() < end:
            self.buf += self.s.read(4096)
            while True:
                n, i = 0, 0
                shift = 0
                while i < len(self.buf):
                    b = self.buf[i]
                    n |= (b & 0x7F) << shift
                    shift += 7
                    i += 1
                    if not b & 0x80:
                        break
                else:
                    break
                if len(self.buf) < i + n:
                    break
                self.parse(bytes(self.buf[i : i + n]))
                del self.buf[: i + n]

    def parse(self, m):
        i = 0
        while i < len(m):
            key, i = self._v(m, i)
            num, wt = key >> 3, key & 7
            if wt == 0:
                _, i = self._v(m, i)
            elif wt == 2:
                ln, i = self._v(m, i)
                if num == 22:  # gui_screen_frame -> ScreenFrame.data
                    sub = m[i : i + ln]
                    j = 0
                    while j < len(sub):
                        k2, j = self._v(sub, j)
                        if k2 & 7 == 2:
                            l2, j = self._v(sub, j)
                            if k2 >> 3 == 1:
                                self.frame = sub[j : j + l2]
                            j += l2
                        else:
                            _, j = self._v(sub, j)
                i += ln
            else:
                return

    @staticmethod
    def _v(m, i):
        n = shift = 0
        while True:
            b = m[i]
            i += 1
            n |= (b & 0x7F) << shift
            shift += 7
            if not b & 0x80:
                return n, i

    def shot(self, path, scale=4):
        self.frame = None
        self.pump(0.6)
        if not self.frame:
            print("no frame", file=sys.stderr)
            return
        img = Image.new("1", (128, 64), 1)
        for y in range(64):
            for x in range(128):
                if self.frame[(y // 8) * 128 + x] >> (y % 8) & 1:
                    img.putpixel((x, y), 0)
        img = img.convert("L").resize((128 * scale, 64 * scale), Image.NEAREST)
        # Flipper orange-ish backdrop so it reads like the device
        rgb = Image.merge("RGB", [img.point(lambda v: 255 if v else 0),
                                   img.point(lambda v: 140 if v else 0),
                                   img.point(lambda v: 0 if v else 0)])
        rgb.save(path)
        print("saved", path)


def main():
    args = sys.argv[1:]
    port = None
    if args and args[0] == "--port":
        port = args[1]
        args = args[2:]
    port = port or (glob.glob("/dev/cu.usbmodemflip_*") or [None])[0]
    r = Rpc(port)
    launches = [a for a in args if a.startswith("launch:")]
    for a in launches:
        r.s.write(b"\r")
        time.sleep(0.2)
        print(r.cli('loader open "%s"' % a.split(":", 1)[1], 1.5).decode(errors="ignore")[-200:])
    r.start()
    r.pump(0.3)
    for a in args:
        if a.startswith("launch:"):
            continue
        if a.startswith("wait:"):
            r.pump(int(a[5:]) / 1000)
        elif a.startswith("shot:"):
            r.shot(a[5:])
        else:
            name, _, kind = a.partition(":")
            r.key(name, LONG if kind == "long" else SHORT)
            r.pump(0.12)
    r.s.close()


if __name__ == "__main__":
    main()
