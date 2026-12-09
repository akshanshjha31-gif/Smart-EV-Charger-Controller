"""pytest fixtures for driving the host simulator (tests/host_simulator/sim_main.c).

The simulator runs the unmodified application core. Each firmware command produces
response lines ending with a line that starts with "OK" or "ERR"; each "#" meta-command
ends with "#OK"/"#ERR". Asynchronous lines (e.g. "FAULT code=...") arrive before that
terminator and are returned with the response.
"""
from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_SIM = ROOT / "build" / "host" / "tests" / ("host_sim.exe" if os.name == "nt" else "host_sim")
SIM_PATH = Path(os.environ.get("HOST_SIM", DEFAULT_SIM))

TERMINATORS = ("OK", "ERR", "#OK", "#ERR")


class Sim:
    """One running simulator process."""

    def __init__(self, *args: str) -> None:
        if not SIM_PATH.exists():
            pytest.skip(f"host simulator not built: {SIM_PATH}")
        self.proc = subprocess.Popen(
            [str(SIM_PATH), *args],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,  # universal newlines: the firmware's \r\n arrives as \n
            bufsize=1,
        )
        self.boot = self._read_until(lambda l: l.startswith("INFO ready"))

    def _readline(self) -> str:
        line = self.proc.stdout.readline()
        if line == "":
            raise RuntimeError("simulator exited unexpectedly")
        return line.rstrip("\r\n")

    def _read_until(self, done) -> list[str]:
        lines = []
        while True:
            line = self._readline()
            lines.append(line)
            if done(line):
                return lines

    def send(self, text: str) -> list[str]:
        """Send one line; return all output up to and including the terminator line."""
        self.proc.stdin.write(text + "\n")
        self.proc.stdin.flush()
        return self._read_until(lambda l: l.split(" ", 1)[0] in TERMINATORS)

    # ---- convenience -------------------------------------------------------------
    def cmd(self, text: str) -> str:
        """Send a command and return only its final (OK/ERR) line."""
        return self.send(text)[-1]

    def tick(self, ms: int) -> list[str]:
        return self.send(f"#TICK {ms}")

    def contactor(self) -> str:
        return re.search(r"contactor=(\w+)", self.send("#CONTACTOR")[-1]).group(1)

    def status(self) -> dict[str, str]:
        """Parse STATUS into a flat key=value dict (later keys win)."""
        out: dict[str, str] = {}
        for line in self.send("STATUS"):
            for key, val in re.findall(r"(\w+)=(\S+)", line):
                out[key] = val
        return out

    def state(self) -> str:
        return self.status()["state"]

    def start_charging(self) -> None:
        assert self.cmd("CONNECT").startswith("OK state=CONNECTED")
        assert self.cmd("READY").startswith("OK state=READY")
        assert self.cmd("START") == "OK state=CHARGING contactor=ON"

    def close(self) -> None:
        if self.proc.poll() is None:
            try:
                self.proc.stdin.write("#QUIT\n")
                self.proc.stdin.flush()
            except OSError:
                pass
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()


@pytest.fixture
def sim():
    s = Sim()
    yield s
    s.close()


@pytest.fixture
def make_sim():
    """Factory for simulators with custom arguments (e.g. --flash FILE)."""
    sims: list[Sim] = []

    def _make(*args: str) -> Sim:
        s = Sim(*args)
        sims.append(s)
        return s

    yield _make
    for s in sims:
        s.close()
