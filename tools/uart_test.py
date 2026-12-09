#!/usr/bin/env python3
"""Hardware-in-the-loop smoke test over the board's UART (USART1, 115200 8N1).

Usage:
    python tools/uart_test.py COM5            # Windows
    python tools/uart_test.py /dev/ttyUSB0    # Linux

Runs a short scripted session against the real firmware and prints PASS/FAIL per step,
then the firmware's own timing statistics (control-cycle execution time and fault
response measured with the DWT cycle counter). Watch PB12 / the on-board LED during the
run to confirm the physical contactor output.

Requires: pip install pyserial
"""
from __future__ import annotations

import argparse
import re
import sys
import time

try:
    import serial  # pyserial
except ImportError:  # pragma: no cover
    sys.exit("pyserial is required: pip install pyserial")

TERMINATORS = ("OK", "ERR")


class Board:
    def __init__(self, port: str, baud: int = 115200) -> None:
        self.ser = serial.Serial(port, baud, timeout=0.2)
        time.sleep(0.2)
        self.ser.reset_input_buffer()

    def send(self, line: str, timeout: float = 2.0) -> list[str]:
        self.ser.write((line + "\r\n").encode("ascii"))
        out: list[str] = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            raw = self.ser.readline()
            if not raw:
                continue
            text = raw.decode("ascii", errors="replace").strip()
            if not text:
                continue
            out.append(text)
            if text.split(" ", 1)[0] in TERMINATORS:
                return out
        raise TimeoutError(f"no OK/ERR after {line!r}; got {out}")

    def cmd(self, line: str) -> str:
        return self.send(line)[-1]

    def status(self) -> dict[str, str]:
        d: dict[str, str] = {}
        for l in self.send("STATUS"):
            d.update(re.findall(r"(\w+)=(\S+)", l))
        return d

    def read_async(self, seconds: float) -> list[str]:
        end = time.monotonic() + seconds
        lines = []
        while time.monotonic() < end:
            raw = self.ser.readline()
            if raw.strip():
                lines.append(raw.decode("ascii", errors="replace").strip())
        return lines


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("--baud", type=int, default=115200)
    args = ap.parse_args()

    b = Board(args.port, args.baud)
    results: list[tuple[str, bool, str]] = []

    def check(name: str, cond: bool, detail: str = "") -> None:
        results.append((name, cond, detail))
        print(f"{'PASS' if cond else 'FAIL'}  {name}  {detail}")

    # Bring the board to a known state.
    b.cmd("INJECT CLEAR")
    time.sleep(0.05)
    b.cmd("CLEAR_FAULT")
    b.cmd("DISCONNECT")

    st = b.status()
    check("TC-01 idle at start", st.get("state") == "IDLE", st.get("state", "?"))
    check("TC-02 contactor off", st.get("contactor") == "OFF")
    check("TC-03 START from IDLE rejected", b.cmd("START").startswith("ERR rejected reason=not_ready"))
    check("TC-04 CONNECT", b.cmd("CONNECT") == "OK state=CONNECTED contactor=OFF")
    check("TC-04 READY", b.cmd("READY") == "OK state=READY contactor=OFF")
    check("TC-05 START", b.cmd("START") == "OK state=CHARGING contactor=ON")
    time.sleep(1.0)
    check("TC-18 session running", b.status().get("session") == "ACTIVE")
    check("TC-06 STOP", b.cmd("STOP") == "OK state=COMPLETED contactor=OFF")

    for inject, code in [("OVERCURRENT", "0x01"), ("OVERTEMP", "0x02"),
                         ("OVERVOLTAGE", "0x03"), ("EMERGENCY_STOP", "0x04")]:
        b.cmd("READY")
        b.cmd("START")
        b.cmd(f"INJECT {inject}")
        lines = b.read_async(0.1)
        check(f"{inject} -> FAULT", any(f"FAULT code={code}" in l for l in lines), str(lines))
        st = b.status()
        check(f"{inject} contactor OFF", st.get("contactor") == "OFF" and st.get("state") == "FAULT")
        check(f"{inject} clear blocked", b.cmd("CLEAR_FAULT").startswith("ERR"))
        b.cmd("INJECT CLEAR")
        time.sleep(0.05)
        check(f"{inject} clear after recovery", b.cmd("CLEAR_FAULT") == "OK state=IDLE contactor=OFF")
        b.cmd("CONNECT")

    check("TC-12 malformed", b.cmd("CHARGE") == "ERR unknown_command")
    check("TC-13 overlong", b.cmd("X" * 300) == "ERR line_too_long")
    check("TC-14 bad current", b.cmd("SET_CURRENT 99").startswith("ERR out_of_range"))
    b.cmd("DISCONNECT")

    st = b.status()
    print("\nFirmware-measured timing (DWT):")
    for key in ("cycles", "late", "max_gap_ms", "exec_max_us", "fault_resp_max_us"):
        print(f"  {key:18} {st.get(key, '?')}")

    failed = [r for r in results if not r[1]]
    print(f"\n{len(results) - len(failed)}/{len(results)} checks passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
