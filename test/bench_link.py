"""PC side of the command protocol (docs/PROTOCOL.md). Works with the board (ST-LINK VCP,
e.g. /dev/ttyACM0) and with the host simulator (a pseudo-terminal)."""
import re
import struct
import time
import zlib

import numpy as np
import serial


class BenchError(RuntimeError):
    pass


def _kv(line):
    return {k: v for k, v in re.findall(r"(\w+)=(\S+)", line)}


class Bench:
    def __init__(self, port, baud=115200, timeout=5.0):
        self.ser = serial.Serial(port, baud, timeout=timeout)
        self.sync()
        self.info = self.get_info()

    def close(self):
        self.ser.close()

    # ------------------------------------------------------------ low level
    def _readline(self):
        raw = self.ser.readline()
        if not raw.endswith(b"\n"):
            raise BenchError(f"timeout waiting for a line (got {raw!r})")
        return raw.decode("ascii", "replace").strip()

    def _read_exact(self, n):
        buf = bytearray()
        deadline = time.monotonic() + max(5.0, n / 5000.0)
        while len(buf) < n:
            chunk = self.ser.read(n - len(buf))
            if chunk:
                buf += chunk
            elif time.monotonic() > deadline:
                raise BenchError(f"timeout: {len(buf)} of {n} payload bytes")
        return bytes(buf)

    def _final(self):
        """Read lines until OK/ERR. Comment lines (#) and boot messages are skipped."""
        while True:
            line = self._readline()
            if line.startswith("OK"):
                return line
            if line.startswith("ERR"):
                raise BenchError(line)
            if line.startswith("BIN"):
                raise BenchError("unexpected BIN")

    def _bin(self):
        while True:
            line = self._readline()
            if line.startswith("ERR"):
                raise BenchError(line)
            m = re.match(r"BIN (\d+) ([0-9a-f]{8})$", line)
            if m:
                break
        n, crc = int(m.group(1)), int(m.group(2), 16)
        data = self._read_exact(n)
        if zlib.crc32(data) != crc:
            raise BenchError("CRC mismatch on BIN payload")
        return data

    def sync(self):
        """Skip the boot banner and get in step: PING until an OK comes back."""
        self.ser.reset_input_buffer()
        self.ser.write(b"\n")
        for _ in range(5):
            self.ser.write(b"PING\n")
            try:
                line = self._final()
                if "g474-fmac-filter-bench" in line:
                    self.ser.reset_input_buffer()
                    return
            except BenchError:
                pass
        raise BenchError("no PING reply: wrong port, board not running, or no firmware")

    def cmd(self, line):
        self.ser.write(line.encode("ascii") + b"\n")
        return self._final()

    # ------------------------------------------------------------ commands
    def get_info(self):
        kv = _kv(self.cmd("INFO"))
        return {k: int(v) for k, v in kv.items()}

    def set_filter(self, name):
        return _kv(self.cmd(f"FILTER {name}"))

    def set_taps(self, taps, r=0, clip=1):
        taps = [int(t) for t in taps]
        return _kv(self.cmd(f"TAPS {r} {clip} " + " ".join(str(t) for t in taps)))

    def get_taps(self):
        line = self.cmd("GETTAPS")
        kv = _kv(line)
        nums = [int(v) for v in line.split()[4:]]
        assert len(nums) == int(kv["p"])
        return dict(taps=nums, r=int(kv["r"]), clip=int(kv["clip"]))

    def set_iir(self, b, a, r=0, clip=1):
        b = [int(v) for v in b]
        a = [int(v) for v in a]
        return _kv(self.cmd(f"IIR {r} {clip} {len(b)} {len(a)} " + " ".join(str(v) for v in b + a)))

    def get_iir(self):
        line = self.cmd("GETIIR")
        kv = _kv(line)
        nums = [int(v) for v in line.split()[5:]]
        p, q = int(kv["p"]), int(kv["q"])
        assert len(nums) == p + q
        return dict(b=nums[:p], a=nums[p:], r=int(kv["r"]), clip=int(kv["clip"]))

    def tone(self, k, length, amp, mid=2048):
        return int(_kv(self.cmd(f"TONE {k} {length} {amp} {mid}"))["f_mhz"]) / 1000.0

    def dc(self, code):
        self.cmd(f"DC {int(code)}")

    def capture(self, n, skip=4):
        self.ser.write(f"CAP {n} {skip}\n".encode())
        data = self._bin()
        kv = _kv(self._final())
        a = np.frombuffer(data, dtype="<i2").astype(np.int64)
        return a[:n], a[n:], int(kv["miss"])

    def xfer(self, x):
        x = np.asarray(x, dtype=np.int64)
        assert x.min() >= -32768 and x.max() <= 32767
        payload = x.astype("<i2").tobytes()
        self.ser.write(f"XFER {len(x)}\n".encode())
        while True:
            line = self._readline()
            if line.startswith("ERR"):
                raise BenchError(line)
            if line.startswith("READY"):
                break
        self.ser.write(payload + struct.pack("<I", zlib.crc32(payload)))
        data = self._bin()
        self._final()
        return np.frombuffer(data, dtype="<i2").astype(np.int64)

    def lms(self, x, d, taps, shift, engine="FMAC"):
        """Block LMS on the device. Returns (e, w, info)."""
        x = np.asarray(x, dtype=np.int64)
        d = np.asarray(d, dtype=np.int64)
        payload = x.astype("<i2").tobytes() + d.astype("<i2").tobytes()
        self.ser.write(f"LMS {len(x)} {taps} {shift} {engine}\n".encode())
        while True:
            line = self._readline()
            if line.startswith("ERR"):
                raise BenchError(line)
            if line.startswith("READY"):
                break
        self.ser.write(payload + struct.pack("<I", zlib.crc32(payload)))
        data = self._bin()
        kv = _kv(self._final())
        w = np.array([int(v) for v in kv["w"].split(",")], dtype=np.int64)
        info = dict(cyc_total=int(kv["cyc_total"]), cyc_filter=int(kv["cyc_filter"]))
        return np.frombuffer(data, dtype="<i2").astype(np.int64), w, info

    def bench(self, n):
        return {k: int(v) for k, v in _kv(self.cmd(f"BENCH {n}")).items()}

    def set_mode(self, mode):
        return _kv(self.cmd(f"MODE {mode}"))["mode"]

    def set_out(self, on):
        return _kv(self.cmd("OUT ON" if on else "OUT OFF"))["out"]

    def out_code(self):
        return int(_kv(self.cmd("OUTCODE"))["code"])

    def stats(self):
        return {k: int(v, 0) for k, v in _kv(self.cmd("STAT")).items()}

    def stat_reset(self):
        self.cmd("STATRESET")
