# Programs from other projects

The test of a runtime port is whether the programs people already wrote run on it. These are
Structured Text programs that other people published on GitHub for OpenPLC, found with GitHub code
search, and run here **without editing a line**. Only repositories with a licence file are listed.
None of the files is copied into this repository: `scripts/fetch-programs.sh` downloads each one at
the commit below and checks its git blob hash (`programs/third-party.txt`).

Each was compiled with STruC++ 0.8.1 (`tools/st2cpp.mjs`), built for QNX 8.0 aarch64le with `q++`
through upstream's `Makefile.strucpp`, and loaded into one running `plc_main` with
`tools/plc-load.sh`. "Runs" means `STATUS:RUNNING` with a scan count that keeps rising; it says
nothing about the program's I/O. "I/O checked" means `tools/iocheck.py` drove the program's inputs
over Modbus and every output matched what the program's source says it should do.

| Program | Source (author / repository, pinned commit) | Licence | ST → C++ | q++ build (host) | Runs | I/O checked |
|---|---|---|---|---|---|---|
| Two-tank drain (generated from SLC 5/04 ladder by the upstream Rungstone tool, a Claude plugin; published as a draft for engineer review) | [arunvenkatadri/rungstone](https://github.com/arunvenkatadri/rungstone/blob/cd8675fa70eb7c3ed85b03a622377e56ece8c570/fixtures/plc/two_tank/openplc/two_tank_openplc.st) | MIT | yes | yes | yes | yes, 9 steps |
| Tank refill / compressor (CybICS) | [mniedermaier/CybICS](https://github.com/mniedermaier/CybICS/blob/e487370feb9e68b856eac883ec9551b17a2a52d0/software/OpenPLC/cybICS.st) | MIT | yes | yes | yes | yes, 6 steps + heartbeat |
| Three-input AND | [kinsamanka/openplc-uploader](https://github.com/kinsamanka/openplc-uploader/blob/e5eedd93f3f59ad137917468211ddb66e28d5d41/plc_prog.st) | GPL-3.0 | yes | yes | yes | yes, 4 steps |
| Heater | [Fraunhofer-AISEC/ot-security-testbed](https://github.com/Fraunhofer-AISEC/ot-security-testbed/blob/5ab5285d98020bbdfacc792a1c073b3dc040e078/PLC/PLC-Programs/heater.st) | Apache-2.0 | yes | yes | yes | no (see below) |
| Air receiver (starter) | [malgaroshy-maker/factoryforge](https://github.com/malgaroshy-maker/factoryforge/blob/3a6a494bf9263a754269525a3b21fa0182f9f921/examples/openplc/air-receiver/air_receiver.st) | MIT | yes | yes | yes | no (see below) |
| Batch dosing (starter) | [malgaroshy-maker/factoryforge](https://github.com/malgaroshy-maker/factoryforge/blob/3a6a494bf9263a754269525a3b21fa0182f9f921/examples/openplc/batch-dosing/batch_dosing.st) | MIT | yes | yes | yes | no (see below) |
| OpenPLC v3 default program | [thiagoralves/OpenPLC_v3](https://github.com/thiagoralves/OpenPLC_v3/blob/c768c58f8fb8906d6a5236868c6eb30fce7a43db/webserver/st_files/webserver_program.st) | GPL-3.0 | yes | yes | yes | no located I/O |
| Tank control | [Waltberry/flowpilot-scada](https://github.com/Waltberry/flowpilot-scada/blob/efa8e1fbb48610e6031ff1f7c351d16542cac5b4/plc/openplc_program.st) | MIT | yes | **no** | – | – |
| Chemical plant | [Fortiphyd/GRFICSv3](https://github.com/Fortiphyd/GRFICSv3/blob/e25b880e186015be1dabce6294a53a1ada3cd359/workstation/chemical.st) | GPL-3.0 | **no** | – | – | – |
| Tennessee Eastman (simplified) | [Fortiphyd/GRFICSv3](https://github.com/Fortiphyd/GRFICSv3/blob/22db795da1e9cc1af973896437e1e7917a4f1468/workstation/simplified_te.st) | GPL-3.0 | **no** | – | – | – |
| Tennessee Eastman (simplified) | [djformby/GRFICS](https://github.com/djformby/GRFICS/blob/56639c786a2643065a4d60452ed2f0b42f773aaa/hmi_vm/HMI/simplified_te.st) | GPL-3.0 | **no** | – | – | – |
| Oil plant sgs-oil-1 | [CRACK-MCR/MaCySTe](https://github.com/CRACK-MCR/MaCySTe/blob/aa7e13d3f235b347e10b2b7dc4e96d37252654fe/src/configs/plcs/sgs-oil-1/main.st) | AGPL-3.0 | **no** | – | – | – |

**7 of the 12 run on QNX unchanged; 3 of those had their I/O checked.** The five that do not run
fail on the host, before anything reaches QNX:

- **flowpilot**: the file has a `PROGRAM` but no `CONFIGURATION`, so there is no task to run. STruC++
  accepts it, and its debugger table then refers to a default `Configuration_CONFIG0` that its code
  generator never emits, so the C++ does not compile.
- **GRFICSv3 chemical**: the program itself (up to `END_CONFIGURATION`) compiles. After it the file
  carries 253 `(*DBG: … *)` lines of C from the OpenPLC v3 editor's debugger block; the C text
  contains `*)`, which closes the comment early.
- **Both simplified_te**: a `VAR_GLOBAL` block inside `RESOURCE`. IEC 61131-3 allows globals at
  resource level; STruC++ 0.8.1 accepts them at configuration level only. With that one block moved
  (as an experiment, not a result), a second problem appears: the program's own `flow_control`
  function block has the same name as one in the OSCAT library STruC++ loads, and the generated C++
  defines `FLOW_CONTROL` twice.
- **MaCySTe sgs-oil-1**: `{{ … }}` blocks of inline C, the MatIEC syntax. STruC++ takes inline C++
  through `{external …}` pragmas instead.

The name clash also stops a sixth file, from a repository without a licence file and so not in the
table: its own `Scale` function block collides with OSCAT's `SCALE` function.

**Why four were not I/O-checked.** The heater program switches the heater off on over-temperature
or over-pressure. That is a protective function, and this port makes no claim about safety
functions, so it is not presented as checked. The two FactoryForge files are starter templates:
their section 2, "Your program", is a comment, so they move values between registers and have no
control logic to check. The OpenPLC v3 default program has no located variables, so there is no
I/O to drive.

## Checking a program's I/O

The checks run against the Modbus plugin started with `conf/modbus_tcp-sim.conf`, which adds a
**simulation-only** window: coils from 20000 write `%IX`, holding registers from 20000 write `%IW`.
Nothing else in Modbus can set a PLC's inputs. Use the window only on a bench with no I/O hardware,
never for production or safety use. `%MW` is reached at holding register 1024 and up, as in the
upstream Modbus plugin.

```sh
scripts/fetch-programs.sh
scripts/build-programs.sh two_tank=programs/third-party/two_tank.st    # out/aarch64le/programs/two_tank.so
MODBUS_CONF=conf/modbus_tcp-sim.conf scripts/deploy.sh
scripts/load-program.sh out/aarch64le/programs/two_tank.so
python tools/iocheck.py two_tank
```

The expected values in `tools/iocheck.py` come from reading each program's source, not from a run.
