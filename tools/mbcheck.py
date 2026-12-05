# SPDX-License-Identifier: GPL-3.0-only
# Poll coil 0 (%QX0.0) and holding register 0 (%QW0) for ~6 s and print the coil edges.
# Usage: python mbcheck.py [host] [port]   (needs pymodbus)
import time, sys
from pymodbus.client import ModbusTcpClient
host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
port = int(sys.argv[2]) if len(sys.argv) > 2 else 5020  # QEMU forwards host 5020 -> target 502
c = ModbusTcpClient(host, port=port, timeout=3)
assert c.connect(), "connect failed"
t0=time.time(); prev=None; edges=[]
for i in range(60):
    co = c.read_coils(0, count=1)
    hr = c.read_holding_registers(0, count=1)
    if co.isError() or hr.isError(): print("ERR", co, hr); break
    v = co.bits[0]
    if prev is not None and v != prev: edges.append(round(time.time()-t0,2))
    prev = v
    if i % 10 == 0: print(f"coil0={int(v)} QW0(scan counter)={hr.registers[0]}")
    time.sleep(0.1)
print(f"coil 0 changed {len(edges)} times while polled")
print("bad addr ->", c.read_holding_registers(50, count=1))
print("bad fc  ->", c.read_device_information() if hasattr(c,'read_device_information') else 'n/a')
c.close()
