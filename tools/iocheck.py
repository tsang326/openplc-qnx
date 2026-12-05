# SPDX-License-Identifier: GPL-3.0-only
"""Drive a running program's inputs over Modbus and check its outputs.

Usage: python iocheck.py <scenario> [host] [port]
Needs pymodbus, and the plugin started with simulate_inputs=1
(conf/modbus_tcp-sim.conf): %IX and %IW are written through the simulation
window at coil / holding register 20000. That window is for a bench with no
I/O hardware only, never for production or safety use.

Each scenario follows what the program's own source says it does; the
expected values are worked out from that source, not from a run.
"""
import sys
import time

from pymodbus.client import ModbusTcpClient

SIM = 20000  # simulation window: coils -> %IX, holding registers -> %IW
MW = 1024    # holding registers -> %MW, as in the upstream Modbus plugin
SETTLE = 0.6  # seconds: a few scans plus the Modbus round trips


def ix(n):  # %IXa.b with n = 8*a + b
    return ("coil", SIM + n)


def iw(n):
    return ("reg", SIM + n)


def qx(n):
    return ("coil", n)


def qw(n):
    return ("reg", n)


def mw(n):
    return ("reg", MW + n)


# (description, {address: value to write}, {address: expected value})
SCENARIOS = {
    # kinsamanka/openplc-uploader plc_prog.st: and_out := AND(and_a, and_b, and_c),
    # all four on %QX0.0-0.3.
    "kinsamanka": [
        ("a, b, c all TRUE -> and_out TRUE", {qx(0): 1, qx(1): 1, qx(2): 1}, {qx(3): 1}),
        ("b FALSE -> and_out FALSE", {qx(1): 0}, {qx(3): 0}),
        ("b TRUE again -> and_out TRUE", {qx(1): 1}, {qx(3): 1}),
        ("all FALSE -> and_out FALSE", {qx(0): 0, qx(1): 0, qx(2): 0}, {qx(3): 0}),
    ],
    # arunvenkatadri/rungstone two_tank_openplc.st. Start_PB %IX0.0, Stop_PB %IX0.1
    # (normally closed: TRUE = not pressed), Tank1_LLS %IX0.2, Tank2_LLS %IX0.3,
    # Level_Raw %IW0 (0..65535 -> 0..1000), Level_Cutoff %MW0, Drain_Cmd %MW1;
    # Master_Run %QX0.0, Valve1_AO %QW0, Valve2_AO %QW1.
    "two_tank": [
        ("stop not pressed, no start -> not running",
         {ix(1): 1, ix(0): 0, ix(2): 0, ix(3): 0, iw(0): 0, mw(0): 500, mw(1): 1234},
         {qx(0): 0, qw(0): 0, qw(1): 0}),
        ("press start -> running", {ix(0): 1}, {qx(0): 1}),
        ("release start -> stays running (seal-in)", {ix(0): 0}, {qx(0): 1}),
        ("level 80% over cutoff 50%, tank 1 has liquid -> valve 1 = drain command",
         {iw(0): 52428, ix(2): 1, ix(3): 1}, {qw(0): 1234, qw(1): 0}),
        ("tank 1 empty, tank 2 has liquid -> valve 1 closed, valve 2 = drain command",
         {ix(2): 0}, {qw(0): 0, qw(1): 1234}),
        ("tank 1 has liquid again, level 20% under cutoff -> both closed",
         {ix(2): 1, iw(0): 13107}, {qw(0): 0, qw(1): 0}),
        ("level 80% again -> valve 1 open", {iw(0): 52428}, {qw(0): 1234}),
        ("press stop -> not running, valves closed", {ix(1): 0}, {qx(0): 0, qw(0): 0, qw(1): 0}),
        ("release stop -> stays stopped", {ix(1): 1}, {qx(0): 0}),
    ],
    # mniedermaier/CybICS cybICS.st. gst %MW100, hpt %MW102, stop %MW104,
    # manual %MW106; heartbeat %QX0.0, compressor %QX0.1, systemValve %QX0.2,
    # gstSig %QX0.3, compressorState %MW200, gstState %MW202.
    "cybics": [
        ("auto, GST 40 < 60 -> refill GST, compressor off (GST not > 50)",
         {mw(104): 0, mw(106): 0, mw(100): 40, mw(102): 40},
         {qx(3): 1, mw(202): 1, qx(1): 0, qx(2): 0}),
        ("GST 70, HPT 40 -> GST keeps filling (< 240), compressor on",
         {mw(100): 70}, {qx(3): 1, qx(1): 1, mw(200): 1, qx(2): 0}),
        ("HPT 80 -> compressor still on (< 90), system valve open (50 < HPT < 100)",
         {mw(102): 80}, {qx(1): 1, qx(2): 1}),
        ("HPT 95 -> compressor off, valve still open", {mw(102): 95}, {qx(1): 0, mw(200): 0, qx(2): 1}),
        ("GST 250 -> GST refill stops", {mw(100): 250}, {qx(3): 0, mw(202): 0}),
        ("stop -> everything off", {mw(100): 40, mw(102): 40, mw(104): 1},
         {qx(1): 0, qx(2): 0, qx(3): 0}),
    ],
}


def write(c, addr, value):
    kind, a = addr
    r = c.write_coil(a, bool(value)) if kind == "coil" else c.write_register(a, value)
    if r.isError():
        raise RuntimeError(f"write {kind} {a}: {r}")


def read(c, addr):
    kind, a = addr
    r = c.read_coils(a, count=1) if kind == "coil" else c.read_holding_registers(a, count=1)
    if r.isError():
        raise RuntimeError(f"read {kind} {a}: {r}")
    return int(r.bits[0]) if kind == "coil" else r.registers[0]


def name(addr):
    kind, a = addr
    if a >= SIM:
        return f"%IX{(a - SIM) // 8}.{(a - SIM) % 8}" if kind == "coil" else f"%IW{a - SIM}"
    if kind == "reg" and a >= MW:
        return f"%MW{a - MW}"
    return f"%QX{a // 8}.{a % 8}" if kind == "coil" else f"%QW{a}"


def heartbeat(c, seconds=4.0):
    """CybICS heartbeat: %QX0.0 must change while the program runs."""
    edges, prev, t0 = 0, None, time.time()
    while time.time() - t0 < seconds:
        v = read(c, qx(0))
        edges += prev is not None and v != prev
        prev = v
        time.sleep(0.05)
    return edges


def main():
    scen = sys.argv[1]
    host = sys.argv[2] if len(sys.argv) > 2 else "127.0.0.1"
    port = int(sys.argv[3]) if len(sys.argv) > 3 else 5020  # QEMU forwards 5020 -> 502
    c = ModbusTcpClient(host, port=port, timeout=3)
    if not c.connect():
        sys.exit("connect failed")
    fails = 0
    for i, (desc, sets, expect) in enumerate(SCENARIOS[scen], 1):
        for a, v in sets.items():
            write(c, a, v)
        time.sleep(SETTLE)
        got = {a: read(c, a) for a in expect}
        ok = got == expect
        fails += not ok
        detail = ", ".join(f"{name(a)}={got[a]}" + ("" if got[a] == expect[a] else f" (want {expect[a]})")
                           for a in expect)
        print(f"{'PASS' if ok else 'FAIL'} {i}. {desc}: {detail}")
    if scen == "cybics":
        e = heartbeat(c)
        fails += e == 0
        print(f"{'PASS' if e else 'FAIL'} heartbeat %QX0.0 changed {e} times in 4 s")
    c.close()
    print(f"{scen}: {'all passed' if not fails else f'{fails} failed'}")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
