# MSO-19 for Linux
# tests/pty_test.py - Pseudo-terminal instrument integration tests
#
# Author: Paul Duke
# Copyright (c) 2026 Paul Duke
# SPDX-License-Identifier: MIT
# See LICENSE in the repository root.

import errno
import os
import pty
import select
import subprocess
import time

STATUS = bytes.fromhex("40 4c 44 53 7e 42 40 7e")
BUFFER = bytes.fromhex("40 4c 44 53 7e 41 40 7e")

def frame(fd, length=8):
    data = bytearray()
    deadline = time.monotonic() + 4
    while len(data) < length:
        remaining = deadline - time.monotonic()
        assert remaining > 0 and select.select([fd], [], [], remaining)[0], data
        data.extend(os.read(fd, length-len(data)))
    return bytes(data)

def run(label, command, response, code, output, capture=None):
    master, slave = pty.openpty()
    proc = subprocess.Popen(["./tests/transport", os.ttyname(slave), command],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        assert frame(master) == STATUS
        if response is not None:
            os.write(master, response)
        if capture is not None:
            assert frame(master) == BUFFER
            # Send fragmented data to exercise partial reads.
            for i in range(0, len(capture), 59):
                os.write(master, capture[i:i+59])
                time.sleep(.001)
        stdout, stderr = proc.communicate(timeout=3)
        assert (proc.returncode, stdout.strip()) == (code, output), (stdout, stderr, proc.returncode)
        assert not select.select([master], [], [], 0)[0], "unexpected extra TX"
        print("PASS:", label)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        os.close(master)
        os.close(slave)

run("vendor zero-data status frame", "status", b"\x21", 0, "status 21")
run("status timeout", "status", None, 1, f"errno {errno.ETIMEDOUT}")
run("reject data as status", "status", b"\x40", 1, f"errno {errno.EPROTO}")
run("idle capture refuses without writing buffer command", "buffer", b"\x21", 1, f"errno {errno.EAGAIN}")
data = bytearray()
for j in range(1024):
    d = j & 255
    data.extend([0x40 | (j & 63), 0x40 | ((d & 3) << 4) | (j >> 6), 0x40 | (d >> 2)])
run("fragmented full capture", "buffer", b"\x36", 0, "capture OK", data)
run("truncated capture", "buffer", b"\x36", 1, f"errno {errno.ETIMEDOUT}", data[:100])
bad = bytearray(data)
bad[20] = 0x21
run("malformed capture", "buffer", b"\x36", 1, f"errno {errno.EPROTO}", bad)

RESET = bytes.fromhex("40 4c 44 53 7e 4f 40 5e 50 4e 50 7e")
CLOCK = bytes.fromhex("40 4c 44 53 7e 49 43 3a 46 7e")
DAC = bytes.fromhex("40 4c 44 53 7e 4c 41 5d 58 4e 30 7e")
LOGIC = bytes.fromhex("40 4c 44 53 7e 2c 4f 3d 3f 4e 30 7e")
CONFIG = bytes.fromhex("40 4c 44 53 7e 43 40 44 42 45 40 36 3f 47 40 48 40 4b 44 7e")
ARM = bytes.fromhex("40 4c 44 53 7e 2e 51 2e 52 2e 50 7e")
FORCE = bytes.fromhex("40 4c 44 53 7e 2e 58 2e 50 7e")

def forced_test(label, failure=None, dac=344, dac_frame=DAC):
    master, slave = pty.openpty()
    proc = subprocess.Popen(["./tests/transport", os.ttyname(slave), "capture", str(dac)],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        assert frame(master) == STATUS
        os.write(master, b"\x24" if failure == "busy" else b"\x21")
        if failure != "busy":
            assert frame(master, len(RESET)) == RESET
            assert frame(master) == STATUS
            os.write(master, b"\x34" if failure in ("reset","reset-transient") else b"\x40" if failure=="reset-malformed" else b"\x21")
            if failure == "reset":
                # Persistent recognizable non-idle state must fail without
                # any further configuration or arm writes.
                deadline=time.monotonic()+3
                while proc.poll() is None:
                    assert time.monotonic()<deadline
                    if select.select([master],[],[],.05)[0]:
                        assert frame(master)==STATUS
                        os.write(master,b"\x34")
            if failure == "reset-transient":
                assert frame(master)==STATUS
                os.write(master,b"\x35")
                assert frame(master)==STATUS
                os.write(master,b"\x31")
            if failure not in ("reset","reset-malformed"):
                for expected in (CLOCK, dac_frame, LOGIC, CONFIG, ARM, FORCE):
                    assert frame(master, len(expected)) == expected
                assert frame(master) == STATUS
                if failure != "timeout":
                    os.write(master, b"\x34")
                    assert frame(master) == STATUS
                    os.write(master, b"\x36")
                    assert frame(master) == BUFFER
                    for i in range(0, len(data), 59):
                        os.write(master, data[i:i+59])
                        time.sleep(.001)
        stdout, stderr = proc.communicate(timeout=3)
        expected = {"busy": errno.EBUSY, "reset": errno.EPROTO, "reset-malformed": errno.EPROTO, "timeout": errno.ETIMEDOUT}
        pair = (1, f"errno {expected[failure]}") if failure in expected else (0, "capture OK")
        assert (proc.returncode, stdout.strip()) == pair, (stdout, stderr)
        assert not select.select([master], [], [], 0)[0], "unexpected extra TX"
        print("PASS:", label)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        os.close(master)
        os.close(slave)

forced_test("forced capture: exact reset/configure/arm/force/poll/buffer")
forced_test("forced capture rejects initially armed instrument", "busy")
forced_test("forced capture stops on persistent non-idle reset status", "reset")
forced_test("forced capture tolerates briefly unsettled reset before idle", "reset-transient")
forced_test("forced capture rejects malformed reset reply without configuration", "reset-malformed")
forced_test("forced capture times out waiting for status", "timeout")

# DAC 512 (high=2, low=0) changes only the two DAC words.
dac512 = bytes.fromhex("40 4c 44 53 7e 4c 42 4d 40 4e 30 7e")
forced_test("DAC override 512 uses correct register bytes", dac=512, dac_frame=dac512)
for args in (["--dac","-1","capture"], ["--dac","1024","capture"], ["--dac","0x20","capture"], ["--dac","1.2","capture"], ["--dac","12","status"], ["--stats","info"], ["--dac"], ["--dac","1","--dac","2","capture"]):
    p = subprocess.run(["./mso19ctl"] + args, capture_output=True)
    assert p.returncode == 2, (args, p.returncode, p.stderr)
print("PASS: invalid DAC/command arguments rejected before hardware access")

expected = "DAC=512 n=1024 min=0 max=1023 mean=511.500 median=511.5 first=0 mean_skip_first=512.000 digital_or=0xFF digital_and=0x00"
assert subprocess.check_output(["./tests/stats"], text=True).strip() == expected
print("PASS: statistics formatter on 1024 known samples")

# New centered position: 503 = 0x01f7. Configuration must occur only once.
CENTERED = bytes.fromhex("40 4c 44 53 7e 43 40 44 42 45 40 36 3f 37 37 48 41 4b 44 7e")
DC = bytes.fromhex("40 4c 44 53 7e 2e 50 7e")
def auto_test(mode="auto", config=CENTERED, clock=CLOCK, extra=(), switch_clock=None, busy=False, switch_trigger=None, trigger_failure=None, switch_position=None, position_failure=None, slow_wait=False, cancel=False):
    master, slave = pty.openpty()
    proc = subprocess.Popen(["./tests/transport", os.ttyname(slave), mode, *extra],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        assert frame(master) == STATUS
        os.write(master, b"\x21")
        assert frame(master, len(RESET)) == RESET
        assert frame(master) == STATUS
        os.write(master, b"\x21")
        for expected in (clock, DAC, LOGIC, config, DC, ARM):
            actual = frame(master, len(expected))
            assert actual == expected, (actual.hex(), expected.hex())
        if cancel:
            assert frame(master,10)==bytes.fromhex("40 4c 44 53 7e 2e 51 2e 50 7e")
            assert frame(master)==STATUS
            os.write(master,b"\x31")
            stdout,stderr=proc.communicate(timeout=3)
            assert (proc.returncode,stdout.strip())==(1,f"errno {errno.ECANCELED}"),(stdout,stderr)
            print("PASS: cancellation resets controller before returning")
            return
        if slow_wait:
            # Keep returning triggered-but-filling for longer than the 500 ms
            # serial timeout. The acquisition deadline is separate.
            deadline=time.monotonic()+.7
            while time.monotonic()<deadline:
                assert frame(master)==STATUS
                os.write(master,b"\x35")
        assert frame(master) == STATUS
        os.write(master, b"\x36")
        assert frame(master) == BUFFER
        for i in range(0, len(data), 59):
            os.write(master, data[i:i+59])
        if switch_clock is not None:
            assert frame(master) == STATUS
            os.write(master, b"\x34" if busy else b"\x31")
            if busy:
                stdout, stderr = proc.communicate(timeout=3)
                assert (proc.returncode, stdout.strip()) == (1, f"frame 1 forced=0\nerrno {errno.EBUSY}"), (stdout, stderr)
                assert not select.select([master], [], [], 0)[0]
                print("PASS: clock change refuses to write while controller is armed")
                return
            assert frame(master,len(switch_clock)) == switch_clock
            assert frame(master) == STATUS
            os.write(master,b"\x31")
        if trigger_failure=="invalid":
            stdout, stderr=proc.communicate(timeout=3)
            assert (proc.returncode,stdout.strip())==(1,f"frame 1 forced=0\nerrno {errno.EINVAL}"),(stdout,stderr)
            assert not select.select([master],[],[],0)[0]
            print("PASS: invalid analog trigger rejected without writing")
            return
        if switch_trigger is not None:
            assert frame(master)==STATUS
            os.write(master,b"\x34" if trigger_failure=="busy" else b"\x31")
            if trigger_failure!="busy":
                assert frame(master,len(switch_trigger))==switch_trigger
                assert frame(master)==STATUS
                os.write(master,b"\x34" if trigger_failure=="final" else b"\x31")
            if trigger_failure:
                expected=errno.EBUSY if trigger_failure=="busy" else errno.EPROTO
                stdout,stderr=proc.communicate(timeout=3)
                assert (proc.returncode,stdout.strip())==(1,f"frame 1 forced=0\nerrno {expected}"),(stdout,stderr)
                assert not select.select([master],[],[],0)[0]
                print("PASS: trigger change refuses unexpected",trigger_failure,"status")
                return
        if position_failure=="invalid":
            stdout,stderr=proc.communicate(timeout=3)
            assert (proc.returncode,stdout.strip())==(1,f"frame 1 forced=0\nerrno {errno.EINVAL}"),(stdout,stderr)
            assert not select.select([master],[],[],0)[0]
            print("PASS: position outside verified range rejected without writing")
            return
        if switch_position is not None:
            assert frame(master)==STATUS
            os.write(master,b"\x34" if position_failure=="busy" else b"\x31")
            if position_failure!="busy":
                assert frame(master,len(switch_position))==switch_position
                assert frame(master)==STATUS
                os.write(master,b"\x34" if position_failure=="final" else b"\x31")
            if position_failure:
                expected=errno.EBUSY if position_failure=="busy" else errno.EPROTO
                stdout,stderr=proc.communicate(timeout=3)
                assert (proc.returncode,stdout.strip())==(1,f"frame 1 forced=0\nerrno {expected}"),(stdout,stderr)
                assert not select.select([master],[],[],0)[0]
                print("PASS: position change refuses unexpected",position_failure,"status")
                return
        # Second frame: arm directly, with no reset or DAC writes.
        assert frame(master, len(ARM)) == ARM
        polls = 0
        while True:
            packet = frame(master)
            if packet == STATUS:
                os.write(master, b"\x34")
                polls += 1
                assert polls < 100
            else:
                assert packet + frame(master, 2) == FORCE
                break
        assert frame(master) == STATUS
        os.write(master, b"\x36")
        assert frame(master) == BUFFER
        for i in range(0, len(data), 59):
            os.write(master, data[i:i+59])
        stdout, stderr = proc.communicate(timeout=5)
        assert (proc.returncode, stdout.strip()) == (0, "frame 1 forced=0\nframe 2 forced=1"), (stdout, stderr)
        assert not select.select([master], [], [], 0)[0]
        print("PASS:",mode,"one setup, two consecutive frames, normal then auto-forced trigger")
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        os.close(master)
        os.close(slave)

auto_test()
# 475 = 0x1db; falling flag gives 0x5db. Register 3 = db, 4 = 05.
EDGE = bytes.fromhex("40 4c 44 53 7e 33 5b 44 45 45 40 36 3f 37 37 48 41 4b 44 7e")
auto_test("edge", EDGE)
auto_test("rate", clock=bytes.fromhex("40 4c 44 53 7e 49 43 5a 22 7e"), extra=("1000000",))
auto_test("rate", clock=bytes.fromhex("40 4c 44 53 7e 49 47 2a 4e 7e"), extra=("250000",))
# Change only clock registers between full frames; no reset/DAC/strobe.
auto_test("switch", extra=("100000",), switch_clock=bytes.fromhex("40 4c 44 53 7e 49 4f 3a 26 7e"))
auto_test("switch", extra=("100000",), switch_clock=bytes.fromhex("40 4c 44 53 7e 49 4f 3a 26 7e"), busy=True)
# Only registers 3 and 4 change for a 475-count falling trigger.
TRIGGER_CHANGE=bytes.fromhex("40 4c 44 53 7e 33 5b 44 45 7e")
auto_test("trigger",switch_trigger=TRIGGER_CHANGE)
auto_test("trigger",switch_trigger=TRIGGER_CHANGE,trigger_failure="busy")
auto_test("trigger",switch_trigger=TRIGGER_CHANGE,trigger_failure="final")
auto_test("trigger-invalid",trigger_failure="invalid")
auto_test("switch-both",switch_clock=bytes.fromhex("40 4c 44 53 7e 49 4f 3a 26 7e"),switch_trigger=TRIGGER_CHANGE)
# Position 650 = 0x028a: only registers 7/8.
POSITION_CHANGE=bytes.fromhex("40 4c 44 53 7e 27 4a 48 42 7e")
auto_test("position",switch_position=POSITION_CHANGE)
auto_test("position",switch_position=POSITION_CHANGE,position_failure="busy")
auto_test("position",switch_position=POSITION_CHANGE,position_failure="final")
auto_test("position-invalid",position_failure="invalid")
# 1020 = 0x03fc, register 7 value fc -> 0x373c; register 8 value 03 -> 0x4843.
auto_test("position-edge",switch_position=bytes.fromhex("40 4c 44 53 7e 37 3c 48 43 7e"))
# Slow clock uses the same 0x9f0e word as 10 kS/s, but R15 bit 5 set.
SLOW100=bytes.fromhex("40 4c 44 53 7e 29 5f 4a 4e 4f 20 7e")
auto_test("rate",clock=SLOW100,extra=("100",),slow_wait=True)
auto_test("switch",extra=("100",),switch_clock=SLOW100)
auto_test("switch-from-slow",clock=SLOW100,switch_clock=bytes.fromhex("40 4c 44 53 7e 49 4f 3a 26 4f 40 7e"))
auto_test("cancel",clock=SLOW100,cancel=True)
# Additional slower clocks remain provisional on hardware.
for rate, packet in [
    (100000, "40 4c 44 53 7e 49 4f 3a 26 7e"),
    (50000, "40 4c 44 53 7e 49 5f 3a 4e 7e"),
    (200000, "40 4c 44 53 7e 49 47 3a 32 7e"),
    (20000, "40 4c 44 53 7e 59 4f 2a 46 7e"),
    (25000, "40 4c 44 53 7e 49 3f 2a 5e 7e"),
    (10000, "40 4c 44 53 7e 29 5f 4a 4e 7e"),
]:
    auto_test("rate", clock=bytes.fromhex(packet), extra=(str(rate),))
for args in (["--count","0","stream"], ["--count","10001","stream"], ["--count","2","capture"]):
    p = subprocess.run(["./mso19ctl"] + args, capture_output=True)
    assert p.returncode == 2, (args, p.returncode)
print("PASS: invalid stream count rejected")


# Cooperative cancellation followed by live source, pattern, edge, clock and coupling changes.
def registers(*ops):
    packet=bytearray.fromhex("40 4c 44 53 7e")
    for a,v in ops:
        word=(v&0x3f)|((v&0xc0)<<6)|((a&15)<<8)|(((v^0x20)&0x20)<<1)|(((v^0x80)&0x80)<<7)
        packet.extend(word.to_bytes(2,"big"))
    return bytes(packet)+b"\x7e"

def live_reconfigure(busy=False):
    master,slave=pty.openpty()
    proc=subprocess.Popen(["./tests/transport",os.ttyname(slave),"cancel-busy" if busy else "live-reconfigure"],
                          stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    def status(value=0x31):
        assert frame(master)==STATUS
        os.write(master,bytes([value]))
    def expect(packet):
        actual=frame(master,len(packet))
        assert actual==packet,(actual.hex(),packet.hex())
    def change(packet):
        status()
        expect(packet)
        status()
    def captured(couple_ac=False):
        expect(registers((14,0x11 if couple_ac else 0x91),(14,0x12 if couple_ac else 0x92),(14,0x10 if couple_ac else 0x90)))
        status(0x36)
        expect(BUFFER)
        for i in range(0,len(data),59): os.write(master,data[i:i+59])
    try:
        status(0x21); expect(RESET); status(0x21)
        for packet in (SLOW100,DAC,LOGIC,CENTERED,DC,ARM): expect(packet)
        expect(registers((14,0x91),(14,0x90)))
        status(0x34 if busy else 0x31)
        if not busy:
            change(registers((9,0x0f),(10,0xe6),(15,0)))
            change(registers((5,1),(6,0xfe),(3,0),(4,0xe4)))
            captured(True)
            change(registers((5,0),(6,0xfe),(3,0),(4,0xe0)))
            captured()
            change(registers((3,0xdb),(4,5)))
            captured()
        stdout,stderr=proc.communicate(timeout=3)
        assert (proc.returncode,stdout.strip())==((1,f"errno {errno.EPROTO}") if busy else (0,"live reconfiguration OK")),(stdout,stderr)
        assert not select.select([master],[],[],0)[0],"unexpected extra TX"
        print("PASS: cancel refuses non-idle controller" if busy else "PASS: cancel/re-arm, slow-to-fast, digital source/pattern/edge, AC/DC and analog source")
    finally:
        if proc.poll() is None: proc.kill(); proc.wait()
        os.close(master); os.close(slave)
live_reconfigure()
live_reconfigure(True)

# A true hardware-trigger wait must not issue FORCE, even after the ordinary
# acquisition deadline. Stop uses the same checked idle cancellation sequence.
def triggered_test(mode):
    master,slave=pty.openpty()
    proc=subprocess.Popen(["./tests/transport",os.ttyname(slave),mode],
                          stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    def status(value):
        assert frame(master)==STATUS
        os.write(master,bytes([value]))
    try:
        status(0x21)
        assert frame(master,len(RESET))==RESET
        status(0x21)
        for packet in (CLOCK,DAC,LOGIC,CENTERED,DC,ARM):
            assert frame(master,len(packet))==packet
        if mode=="triggered-cancel":
            for _ in range(120):
                status(0x34)
            packet=registers((14,0x91),(14,0x90))
            assert frame(master,len(packet))==packet
            status(0x31)
            expected=(1,f"errno {errno.ECANCELED}")
        elif mode=="triggered-io-timeout":
            assert frame(master)==STATUS
            expected=(1,f"errno {errno.ETIMEDOUT}")
        elif mode=="triggered-fill-timeout":
            deadline=time.monotonic()+3
            while proc.poll() is None:
                assert time.monotonic()<deadline
                if select.select([master],[],[],.05)[0]:
                    status(0x35)
            expected=(1,f"errno {errno.ETIMEDOUT}")
        else:
            deadline=time.monotonic()+.9
            while time.monotonic()<deadline:
                status(0x34)
            status(0x35)
            status(0x36)
            assert frame(master)==BUFFER
            for i in range(0,len(data),59): os.write(master,data[i:i+59])
            expected=(0,"triggered capture OK")
        stdout,stderr=proc.communicate(timeout=3)
        assert (proc.returncode,stdout.strip())==expected,(stdout,stderr,mode)
        assert not select.select([master],[],[],0)[0],"unexpected extra TX"
        print("PASS:",mode,"— never forced")
    finally:
        if proc.poll() is None:
            proc.kill();proc.wait()
        os.close(master);os.close(slave)
for command in ("triggered","triggered-cancel","triggered-io-timeout","triggered-fill-timeout"):
    triggered_test(command)

# An unread ready record (0x36) must be consumed and never mistaken for
# the newly requested capture. Reuse only after the controller reports idle.
def pending_ready_test(when, outcome="idle"):
    master,slave=pty.openpty()
    proc=subprocess.Popen(["./tests/transport",os.ttyname(slave),"capture"],
                          stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    def expect(packet):
        actual=frame(master,len(packet))
        assert actual==packet,(actual.hex(),packet.hex())
    def status(value):
        expect(STATUS)
        os.write(master,bytes([value]))
    def old_buffer():
        expect(BUFFER)
        # A stale record with different values from the new expected record.
        stale=bytes([0x40,0x40,0x40])*1024
        if outcome=="malformed":
            stale=b"\x21"+stale[1:]
        for i in range(0,len(stale),59):
            os.write(master,stale[i:i+59])
        if outcome=="malformed":
            return
        status(0x36 if outcome in ("latched","stuck") else 0x31)
        if outcome in ("latched","stuck"):
            expect(registers((14,0x91),(14,0x90)))
            if outcome=="latched":
                status(0x34)  # brief transition before idle
                status(0x31)
            else:
                deadline=time.monotonic()+3
                while proc.poll() is None:
                    assert time.monotonic()<deadline
                    if select.select([master],[],[],.05)[0]:
                        status(0x36)
    try:
        status(0x36 if when=="initial" else 0x21)
        if when=="initial":
            old_buffer()
        if when=="post-reset" or outcome not in ("stuck","malformed"):
            expect(RESET)
            status(0x36 if when=="post-reset" else 0x21)
            if when=="post-reset":
                old_buffer()
        if outcome not in ("stuck","malformed"):
            for packet in (CLOCK,DAC,LOGIC,CONFIG,ARM,FORCE):
                expect(packet)
            status(0x36)
            expect(BUFFER)
            for i in range(0,len(data),59):
                os.write(master,data[i:i+59])
            expected=(0,"capture OK")
        else:
            expected=(1,f"errno {errno.EPROTO}")
        stdout,stderr=proc.communicate(timeout=3)
        assert (proc.returncode,stdout.strip())==expected,(stdout,stderr,when,outcome)
        assert not select.select([master],[],[],0)[0],"unexpected extra TX"
        print("PASS: pending ready buffer",when,outcome,"— requires verified idle")
    finally:
        if proc.poll() is None:
            proc.kill();proc.wait()
        os.close(master);os.close(slave)
for when,outcome in (("initial","idle"),("post-reset","idle"),
                     ("post-reset","latched"),("post-reset","stuck"),
                     ("post-reset","malformed")):
    pending_ready_test(when,outcome)
