"""Integration tests: the full application core running in the host simulator.

Test IDs (TC-xx) match docs/test_plan.md. Virtual time is advanced with #TICK; the
physical output level is checked independently with #CONTACTOR.
"""
from __future__ import annotations

import random
import re
import struct
import zlib

import pytest

CONTROL_PERIOD_MS = 10
FAULT_TARGET_MS = 20  # NFR-07 software fault-response target


# ------------------------------------------------------------------ startup (TC-01, TC-02)

def test_TC01_TC02_startup_idle_contactor_off(sim):
    st = sim.status()
    assert st["state"] == "IDLE"
    assert st["contactor"] == "OFF"
    assert st["fault"] == "NONE"
    assert st["valid"] == "1"           # first safety evaluation already ran
    assert sim.contactor() == "OFF"      # physical level (sim pin started ON on purpose)


# ------------------------------------------------------------------ normal flow (TC-03..TC-06)

def test_TC03_start_from_idle_rejected(sim):
    assert sim.cmd("START") == "ERR rejected reason=not_ready state=IDLE"
    assert sim.contactor() == "OFF"


def test_TC04_TC05_TC06_full_session(sim):
    sim.start_charging()
    assert sim.contactor() == "ON"
    sim.tick(1000)
    st = sim.status()
    assert st["state"] == "CHARGING"
    assert st["session"] == "ACTIVE"
    assert st["current_ma"] == "16000"   # simulated EV draws the offered current
    assert st["elapsed_ms"] == "1000"

    assert sim.cmd("STOP") == "OK state=COMPLETED contactor=OFF"
    assert sim.contactor() == "OFF"
    st = sim.status()
    assert st["completed"] == "1" and st["total"] == "1"
    assert st["last_end"] == "USER_STOP"

    # New session from COMPLETED, then leave via DISCONNECT.
    assert sim.cmd("READY") == "OK state=READY contactor=OFF"
    assert sim.cmd("DISCONNECT") == "OK state=IDLE contactor=OFF"


def test_disconnect_while_charging_ends_session(sim):
    sim.start_charging()
    sim.tick(100)
    assert sim.cmd("DISCONNECT") == "OK state=IDLE contactor=OFF"
    st = sim.status()
    assert st["last_end"] == "DISCONNECTED"
    assert st["completed"] == "0" and st["total"] == "1"


# ------------------------------------------------------------------ faults (TC-07..TC-11)

@pytest.mark.parametrize("inject,code", [
    ("OVERCURRENT", "0x01"),
    ("OVERTEMP", "0x02"),
    ("OVERVOLTAGE", "0x03"),
    ("EMERGENCY_STOP", "0x04"),
])
def test_TC07_TC10_injected_fault_forces_contactor_off(sim, inject, code):
    sim.start_charging()
    assert sim.cmd(f"INJECT {inject}") == f"OK injected={inject}"

    # Step 1 ms at a time and record when the physical output goes OFF.
    latency = None
    for ms in range(1, FAULT_TARGET_MS + 1):
        out = sim.tick(1)
        if out[-1].endswith("contactor=OFF"):
            latency = ms
            assert f"FAULT code={code} name={inject}" in out
            assert "state=FAULT contactor=OFF" in out
            break
    assert latency is not None and latency <= CONTROL_PERIOD_MS
    st = sim.status()
    assert st["state"] == "FAULT"
    assert st["fault"].startswith(code)
    assert st["last_end"] == "FAULT"


@pytest.mark.parametrize("inject", ["OVERCURRENT", "OVERTEMP", "OVERVOLTAGE", "EMERGENCY_STOP"])
def test_TC11_clear_rejected_while_cause_present_then_recovers(sim, inject):
    sim.cmd(f"INJECT {inject}")
    sim.tick(CONTROL_PERIOD_MS)
    assert sim.state() == "FAULT"
    assert sim.cmd("CLEAR_FAULT") == "ERR rejected reason=fault_cause_active state=FAULT"
    sim.tick(1000)
    assert sim.cmd("CLEAR_FAULT").startswith("ERR")          # latched: still present
    sim.cmd("INJECT CLEAR")
    sim.tick(CONTROL_PERIOD_MS)
    assert sim.cmd("CLEAR_FAULT") == "OK state=IDLE contactor=OFF"
    sim.start_charging()                                       # full sequence works again


def test_fault_latched_even_if_cause_disappears(sim):
    sim.start_charging()
    sim.cmd("INJECT OVERVOLTAGE")
    sim.tick(CONTROL_PERIOD_MS)
    sim.cmd("INJECT CLEAR")
    sim.tick(1000)
    assert sim.state() == "FAULT"
    assert sim.contactor() == "OFF"


@pytest.mark.parametrize("command", ["CONNECT", "READY", "START", "STOP", "DISCONNECT",
                                     "SET_CURRENT 10", "CONFIG_LOAD", "HEARTBEAT"])
def test_no_command_bypasses_a_fault(sim, command):
    sim.start_charging()
    sim.cmd("INJECT EMERGENCY_STOP")
    sim.tick(CONTROL_PERIOD_MS)
    sim.cmd(command)
    sim.tick(CONTROL_PERIOD_MS)
    assert sim.state() == "FAULT"
    assert sim.contactor() == "OFF"


def test_fault_and_start_in_same_cycle_keep_contactor_off(sim):
    sim.cmd("CONNECT")
    sim.cmd("READY")
    sim.cmd("INJECT OVERCURRENT")
    # START arrives before the next periodic cycle; its control step evaluates
    # the sensors first, so the fault wins.
    out = sim.send("START")
    assert "FAULT code=0x01 name=OVERCURRENT" in out
    assert out[-1] == "ERR rejected reason=fault_active state=FAULT"
    assert sim.contactor() == "OFF"


def test_overtemp_hysteresis_blocks_clear_until_cooled(sim):
    # Inject overtemp, then let temperature fall back to nominal via CLEAR (25 degC is
    # below trip - hysteresis, so recovery is allowed afterwards).
    sim.cmd("INJECT OVERTEMP")
    sim.tick(CONTROL_PERIOD_MS)
    assert "OVERTEMP" in sim.status()["fault"]
    sim.cmd("INJECT CLEAR")
    sim.tick(CONTROL_PERIOD_MS)
    assert sim.cmd("CLEAR_FAULT").startswith("OK")


def test_internal_fault_on_sensor_failure(sim):
    sim.start_charging()
    sim.send("#SENSOR_FAIL 1")
    out = sim.tick(CONTROL_PERIOD_MS)
    assert "FAULT code=0x07 name=INTERNAL" in out
    assert sim.contactor() == "OFF"
    assert sim.cmd("CLEAR_FAULT").startswith("ERR")
    sim.send("#SENSOR_FAIL 0")
    sim.tick(CONTROL_PERIOD_MS)
    assert sim.cmd("CLEAR_FAULT").startswith("OK")


def test_internal_fault_on_late_control_cycle(sim):
    sim.start_charging()
    sim.send("#STALL 100")                      # loop did not run for 100 ms
    out = sim.tick(1)
    assert "FAULT code=0x07 name=INTERNAL" in out
    assert sim.status()["late"] == "1"


# ------------------------------------------------------------------ UART input (TC-12..TC-14)

@pytest.mark.parametrize("line,reason", [
    ("CHARGE", "unknown_command"),
    ("STAT", "unknown_command"),
    ("START NOW", "extra_argument"),
    ("SET_CURRENT", "missing_argument"),
    ("INJECT FIRE", "bad_argument"),
    ("SET_CURRENT ten", "bad_number"),
    ("SET_CURRENT -6", "bad_number"),
])
def test_TC12_malformed_commands_rejected(sim, line, reason):
    assert sim.cmd(line) == f"ERR {reason}"
    assert sim.status()["cmd_errors"] == "1"


def test_TC13_overlong_command_rejected_and_firmware_survives(sim):
    assert sim.cmd("X" * 5000) == "ERR line_too_long"
    assert sim.cmd("S" * 48 + "S") == "ERR line_too_long"     # 49 chars: one over
    exact = "SET_CURRENT" + " " * 35 + "20"
    assert len(exact) == 48
    assert sim.cmd(exact) == "OK current_limit=20A"           # exactly at the limit
    st = sim.status()
    assert st["state"] == "IDLE" and st["cmd_errors"] == "2"


def test_blank_lines_ignored(sim):
    sim.proc.stdin.write("\n\n   \n")
    sim.proc.stdin.flush()
    assert sim.status()["commands"] == "1"    # only STATUS counted


@pytest.mark.parametrize("value", ["0", "5", "33", "99999"])
def test_TC14_invalid_current_limit_rejected(sim, value):
    assert sim.cmd(f"SET_CURRENT {value}") == "ERR out_of_range min=6A max=32A"
    assert sim.status()["current_limit"] == "16A"


@pytest.mark.parametrize("value", ["6", "32"])
def test_current_limit_boundaries_accepted(sim, value):
    assert sim.cmd(f"SET_CURRENT {value}") == f"OK current_limit={value}A"


def test_current_change_while_charging_applies(sim):
    sim.start_charging()
    sim.cmd("SET_CURRENT 10")
    sim.tick(CONTROL_PERIOD_MS)
    assert sim.status()["current_ma"] == "10000"


# ------------------------------------------------------------------ comm timeout (TC-15)

def test_TC15_comm_timeout_trips_after_configured_time(sim):
    sim.start_charging()
    out = sim.tick(29_990)
    assert out[-1].endswith("contactor=ON")
    out = sim.tick(20)
    assert "FAULT code=0x05 name=COMM_TIMEOUT" in out
    assert sim.contactor() == "OFF"
    # Cause disappears once out of CHARGING; recovery allowed.
    assert sim.cmd("CLEAR_FAULT") == "OK state=IDLE contactor=OFF"


def test_heartbeat_keeps_session_alive(sim):
    sim.start_charging()
    for _ in range(5):
        sim.tick(20_000)
        assert sim.cmd("HEARTBEAT") == "OK heartbeat armed=1"
    assert sim.state() == "CHARGING"


def test_other_commands_do_not_refresh_comm_timeout(sim):
    sim.start_charging()
    for _ in range(4):
        sim.tick(8_000)
        sim.cmd("STATUS")
        sim.cmd("SET_CURRENT 16")
    assert sim.state() == "FAULT"           # 32 s > 30 s without HEARTBEAT


def test_no_comm_timeout_outside_charging(sim):
    sim.cmd("CONNECT")
    sim.tick(100_000)
    assert sim.state() == "CONNECTED"
    assert sim.cmd("HEARTBEAT") == "OK heartbeat armed=0"


# ------------------------------------------------------------------ configuration (TC-16, TC-17)

def _record(version=1, max_a=32, limit_a=16, oc=36000, ov=253000, ot=700, hyst=50, comm=30000):
    body = struct.pack("<IHBBiihhI", 0x31435645, version, max_a, limit_a, oc, ov, ot, hyst, comm)
    return body + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)


def test_config_save_and_reload_across_restart(make_sim, tmp_path):
    flash = str(tmp_path / "flash.bin")
    s = make_sim("--flash", flash)
    assert "INFO config=empty source=defaults" in s.boot
    s.cmd("SET_CURRENT 24")
    assert s.cmd("CONFIG_SAVE") == "OK config_saved=ok"
    assert s.cmd("CONFIG_SAVE") == "OK config_saved=unchanged"   # no needless erase
    s.close()

    s2 = make_sim("--flash", flash)
    assert "INFO config=ok source=stored" in s2.boot
    assert s2.status()["current_limit"] == "24A"


def test_python_record_matches_firmware_layout(make_sim, tmp_path):
    flash = tmp_path / "flash.bin"
    flash.write_bytes(_record(limit_a=20).ljust(1024, b"\xff"))
    s = make_sim("--flash", str(flash))
    assert "INFO config=ok source=stored" in s.boot
    assert s.status()["current_limit"] == "20A"


def test_TC16_corrupted_record_at_boot_uses_defaults_and_faults(make_sim, tmp_path):
    rec = bytearray(_record(limit_a=20))
    rec[10] ^= 0x40                                   # corrupt one bit of oc_trip
    flash = tmp_path / "flash.bin"
    flash.write_bytes(bytes(rec).ljust(1024, b"\xff"))
    s = make_sim("--flash", str(flash))
    assert "INFO config=bad_crc source=defaults" in s.boot
    assert "FAULT code=0x06 name=CONFIG_CRC" in s.boot
    st = s.status()
    assert st["state"] == "FAULT" and st["current_limit"] == "16A"   # safe defaults
    assert s.cmd("CLEAR_FAULT") == "OK state=IDLE contactor=OFF"      # acknowledged


def test_TC17_wrong_version_rejected_at_boot(make_sim, tmp_path):
    flash = tmp_path / "flash.bin"
    flash.write_bytes(_record(version=2).ljust(1024, b"\xff"))
    s = make_sim("--flash", str(flash))
    assert "INFO config=bad_version source=defaults" in s.boot
    assert s.state() == "FAULT"


def test_config_load_of_corrupt_record_keeps_active_config(make_sim, tmp_path):
    flash = tmp_path / "flash.bin"
    s = make_sim("--flash", str(flash))
    s.cmd("SET_CURRENT 12")
    data = bytearray(flash.read_bytes()) if flash.exists() else bytearray(b"\xff" * 1024)
    data[0:28] = bytearray(_record(limit_a=30))
    data[27] ^= 0xFF                                   # break the CRC
    flash.write_bytes(bytes(data))
    s.close()
    s = make_sim("--flash", str(flash))                # boots into FAULT (0x06) ...
    s.cmd("CLEAR_FAULT")
    s.cmd("SET_CURRENT 12")
    assert s.cmd("CONFIG_LOAD") == "ERR config_load=bad_crc"
    st = s.status()
    assert st["current_limit"] == "12A" and st["state"] == "IDLE"   # unchanged, no new fault


def test_config_commands_rejected_while_charging(make_sim, tmp_path):
    s = make_sim("--flash", str(tmp_path / "f.bin"))
    s.start_charging()
    assert s.cmd("CONFIG_SAVE") == "ERR busy_charging"
    assert s.cmd("CONFIG_LOAD") == "ERR busy_charging"
    assert s.contactor() == "ON"


# ------------------------------------------------------------------ sessions & time (TC-18, TC-20)

def test_TC18_session_counters(sim):
    for _ in range(3):
        sim.start_charging()
        sim.tick(500)
        sim.cmd("STOP")
        sim.cmd("DISCONNECT")
    st = sim.status()
    assert st["completed"] == "3" and st["total"] == "3"
    assert st["elapsed_ms"] == "500"


def test_TC20_tick_rollover_during_session(make_sim):
    s = make_sim("--start-ms", str(2**32 - 2000))    # wraps 2 s into the session
    s.start_charging()
    out = s.tick(5000)
    assert re.search(r"now=3000\b", out[-1])         # 2^32 - 2000 + 5000 wraps to 3000
    st = s.status()
    assert st["state"] == "CHARGING"
    assert st["elapsed_ms"] == "5000"
    assert st["late"] == "0" and st["max_gap_ms"] == "10"
    s.tick(25_100)                                    # comm timeout still works after wrap
    assert s.state() == "FAULT"


# ------------------------------------------------------------------ history & stress (TC-19, TC-21, TC-22)

def test_TC19_fault_history_overflow(sim):
    for _ in range(20):
        sim.cmd("INJECT EMERGENCY_STOP")
        sim.tick(CONTROL_PERIOD_MS)
        sim.cmd("INJECT CLEAR")
        sim.tick(CONTROL_PERIOD_MS)
        assert sim.cmd("CLEAR_FAULT").startswith("OK")
    out = sim.send("FAULTS")
    assert "events=20 history=16/16" in out[0]
    entries = [l for l in out if l.strip().startswith("[")]
    assert len(entries) == 16
    times = [int(re.search(r"t=(\d+)", e).group(1)) for e in entries]
    assert times == sorted(times)                     # oldest first, newest last


def test_TC22_repeated_fault_injection(sim):
    kinds = ["OVERCURRENT", "OVERTEMP", "OVERVOLTAGE", "EMERGENCY_STOP"]
    for i in range(100):
        sim.start_charging()
        sim.cmd(f"INJECT {kinds[i % 4]}")
        sim.tick(CONTROL_PERIOD_MS)
        assert sim.contactor() == "OFF"
        sim.cmd("INJECT CLEAR")
        sim.tick(CONTROL_PERIOD_MS)
        assert sim.cmd("CLEAR_FAULT") == "OK state=IDLE contactor=OFF"
    st = sim.status()
    assert st["fault_events"] == "100" and st["total"] == "100" and st["completed"] == "0"


def test_TC21_random_mixed_commands_never_violate_invariants(sim):
    rng = random.Random(20261209)
    commands = ["CONNECT", "DISCONNECT", "READY", "START", "STOP", "CLEAR_FAULT", "HEARTBEAT",
                "SET_CURRENT 6", "SET_CURRENT 32", "SET_CURRENT 40", "INJECT OVERCURRENT",
                "INJECT OVERTEMP", "INJECT OVERVOLTAGE", "INJECT EMERGENCY_STOP",
                "INJECT CLEAR", "INJECT CLEAR", "INJECT CLEAR", "BOGUS", "#TICK 7", "#TICK 25"]
    for step in range(1500):
        c = rng.choice(commands)
        sim.send(c)
        st = sim.status()
        phys = sim.contactor()
        ctx = f"step {step} after {c!r}: {st}"
        assert st["state"] in {"IDLE", "CONNECTED", "READY", "CHARGING", "COMPLETED", "FAULT"}, ctx
        assert (phys == "ON") == (st["state"] == "CHARGING"), ctx
        assert st["contactor"] == phys, ctx
        if st["fault"] != "NONE":
            assert st["state"] == "FAULT", ctx           # latched fault => FAULT state
