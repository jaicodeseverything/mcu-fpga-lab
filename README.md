# MCU FPGA Lab

An MCU platform for experimenting with a small Verilog interpreter. Edit a source file on a USB drive, run it in software, and inspect results over UART. Optional directives map signals to physical GPIO and an LEDC PWM channel.

Supported targets are **ESP32-S3**, **original ESP32**, and **Raspberry Pi Pico / Pico W** (shared UF2 firmware). Pico 2 and Pico 2 W remain planned.

This is a teaching prototype. It does not synthesize an FPGA bitstream or implement the full Verilog language.

## Features

| Stage | Status |
|---|---|
| 1 | USB mass storage with editable `project.v` |
| 2 | Run after safe eject or at boot; reset to re-expose storage |
| 3 | Read source into RAM, up to 16 KiB |
| 4 | Parse one module with inputs, outputs, wires and continuous assignments |
| 5 | Bitwise logic and logical negation |
| 6 | Unsigned buses up to 32 bits, addition, subtraction, comparisons, muxes and selects |
| 7 | One rising-edge clock, registers and simultaneous nonblocking updates; optional GPIO and PWM |
| 8 | Clocked and combinational if/else, case and begin/end blocks |
| 9 | Single-instance testbenches with explicit delays and checks |
| 10 | VCD waveform export to the USB drive |
| 11 | Nested modules with named port connections |
| 12 | Multiplication, division, remainder, shifts, exponentiation, logical and reduction operators, concatenation |
| 13 | Register arrays with synchronous writes and asynchronous reads |
| 14 | Multiple rising/falling edges, two-event sensitivity lists and bounded delta settling |
| 15 | Line/column diagnostics, hierarchy context and named dependency errors |

## ESP32-S3 firmware downloads

The GitHub Releases page provides two builds. Choose the one matching the module's memory hardware.

- **No PSRAM** works with ESP32-S3 boards without external PSRAM.
- **Octal PSRAM** enables 8-line PSRAM at 80 MHz. It requires an octal-PSRAM module. Quad PSRAM is not supported by this build.

Both use a 4 MiB flash layout with a 2 MiB app partition and 1 MiB USB storage. Larger flash chips can use this layout when compatible with DIO flash mode. Confirm the module and flash specifications before flashing.

Each variant has a **full** image for a first installation and an **app** image for updates to an existing MCU FPGA Lab installation with the same partition table. Full flashing writes the bootloader, partition table and app. Back up important board data first. An app-only update preserves the storage partition when the existing layout matches.

With esptool installed, replace the port and file name as needed.

```bash
# First installation, offset 0x0
python -m esptool --chip esp32s3 -p /dev/ttyACM0 write-flash 0x0 MCU-FPGA-Lab-ESP32-S3-no-psram-full.bin

# App-only update, offset 0x10000
python -m esptool --chip esp32s3 -p /dev/ttyACM0 write-flash 0x10000 MCU-FPGA-Lab-ESP32-S3-no-psram-app.bin
```

Use the corresponding octal-psram filename for an octal module. Check SHA256SUMS.txt from the release before flashing. Native USB and UART wiring vary by board. The Octal PSRAM build has been physically verified on an 8 MB octal-PSRAM ESP32-S3 (boot, PSRAM test, all self-tests, eject execution, and NimBLE BLE GATT).

Rebuild both variants with `./scripts/build-s3-variants.sh`. Images and checksums are written to `release-firmware/`.

## Hierarchy, operators, memory and events

The first module is the top. Define helper modules anywhere after it and connect instances using named ports, for example `adder u(.a(a), .b(b), .sum(y));`. See `examples/hierarchy.v`. Up to 24 definitions and eight levels of hierarchy are supported within the signal and expression limits.

See `examples/operators.v` for arithmetic, shifts, concatenation and reduction. Values are unsigned and at most 32 bits. Division or remainder by zero and out-of-range dynamic selects return zero in this two-state simulator. Signed arithmetic and X/Z remain unsupported.

Declare memory as `reg [7:0] mem [0:7];`. Read with `mem[addr]` and write with `mem[addr] <= data` inside a clocked block. Arrays hold up to 32 words and share the 64-signal budget. Words start at zero. See `examples/ram.v` and `examples/ram_testbench.v`.

Clocked blocks can use separate scalar edges, falling edges or a two-edge sensitivity list such as `@(posedge clk or negedge rst_n)`. All triggered registers read the same pre-update state. Derived clock edges settle for up to 32 deltas. The testbench processes one initial block with explicit delays and settles pending edges when it yields. General concurrent processes, arbitrary delays inside design blocks and full Verilog event-region scheduling remain unsupported. See `examples/events.v`.

Automatic demonstration runs use one top-level clock input. Use a testbench to drive multiple clocks deterministically. Physical IO supports one software `@clock` directive and mapped GPIO inputs.

## Download website

The static site lives in `website/` and serves firmware directly from Vercel. The repository can be connected to Vercel for automatic deployments on pushes to the production branch. The `vercel.json` file selects the website output directory.

After building new firmware, run `python3 scripts/sync-website-firmware.py` to update the downloadable files and checksums. Commit those files and update the release label in `website/index.html` for a new release. Firmware files in the deployed website are publicly downloadable. The GitHub source repository can remain private.

## Automated board test scripts (Windows & Linux/macOS)

Each release includes `test-board.py`, `test-board.sh` (Linux/macOS), and `test-board.bat` (Windows) — also stored in `scripts/`.

For **ESP32-S3** (requires Python 3.8+, `esptool`, and `pyserial`):

```bash
# Install dependencies once
pip install esptool pyserial

# Linux / macOS: probe chip, partition table, Stages 6–15 self-tests, and USB MSC ready
./scripts/test-board.sh --board esp32s3 --port /dev/ttyACM0

# Optional: flash an app .bin at 0x10000 before verifying boot
./scripts/test-board.sh --board esp32s3 --port /dev/ttyACM0 --flash MCU-FPGA-Lab-ESP32-S3-octal-psram-app.bin

# Windows (Command Prompt / PowerShell)
scripts\test-board.bat --board esp32s3 --port COM3
```

For **Pico / Pico W** (stdlib only, checks the mounted Lab drive):

```bash
./scripts/test-board.sh --board pico --drive /run/media/$USER/5421-0080
```

## Build and test

Use ESP-IDF 6.1.1 with the ESP32-S3 toolchain. Activate its environment, then run

```bash
idf.py -B build-lab build
./scripts/test-host.sh
./scripts/run-qemu.sh
```

The host tests use a C compiler with address and undefined-behavior sanitizers. The QEMU script expects Espressif's ESP32-S3 QEMU under `~/.espressif/tools` as installed on the development machine. Adapt its path for other installations. QEMU checks boot and simulator self-tests. USB enumeration, GPIO and PWM require a real board.

## Install and edit

The first full installation needs the bootloader, partition table and app from the build directory. Back up existing firmware and files first. The partition table reserves 1 MiB for FAT storage. The initial boot may format this partition. The build uses a conservative 4 MiB flash image configuration.

For an app-only update on a board already running this project's partition layout,

```bash
idf.py -B build-lab -p /dev/ttyACM0 app-flash
```

Check the serial port name before flashing. Use the UART connector for logs at 115200 baud and the native USB OTG connector for the drive. The latter must be wired to S3 GPIO19/20.

Open `project.v` on the drive, edit, save and safely eject. The firmware attempts to run the file when storage returns to the application. Reset to expose the drive again. Boot-time execution has been verified; eject-triggered execution needs a live UART check. Keep a local copy of important files.

## Example counter

```verilog
module counter(input clk, output reg [3:0] q);
    always @(posedge clk) begin
        q <= q + 4'd1;
    end
endmodule
```

The simulator starts registers at zero and prints cycle 0 through 16. For automatic demonstrations, the first top-level clock input is driven. Other inputs alternate between zero and all ones in the demonstration run. For combinational designs, all combinations are printed for up to eight input bits. Larger designs use eight deterministic samples.

## Stage 8 behavioral blocks

See `examples/enabled_counter.v` for a synchronous reset and enable, and `examples/case_mux.v` for a combinational selector.

Clocked blocks support nonblocking assignments (`<=`), nested `if/else`, `case` with numeric labels and an optional final `default`, and `begin/end`. Registers hold their previous value when no branch assigns them. Each register may be driven by only one block.

Combinational `always @(*)` and `always @*` blocks use blocking assignments (`=`). Give each combinational register an unconditional default assignment before conditional assignments. The parser rejects potentially incomplete assignments to avoid modeling latches. Case wildcard matching, blocking assignments in clocked blocks and arbitrary sensitivity lists are unsupported. Two-edge asynchronous reset sensitivity lists are supported.

## Testbenches and waveforms

Put the DUT module first and one testbench module second in `project.v`. See `examples/testbench.v`. The testbench uses matching signal and port names, one DUT instance and one `initial` block. Drive inputs with blocking assignments, advance time with `#N`, and check results with `if (...) $error;` or `$fatal;`. Use `$finish;` to stop stimulus. Explicit clock toggles advance clocked DUT registers on rising edges. The simulator uses 1 ns per delay unit.

The supported testbench subset excludes parallel processes, automatic clock generators, general tasks, formatted display, and full event scheduling. Testbench runs do not enable physical GPIO. The limit is 10,000 statements and 1,000,000,000 ns.

Successful runs write `wave.vcd` on the USB drive. Open it in GTKWave. For designs without a testbench, the demonstration samples are also recorded with one nanosecond per sample. Waveforms larger than approximately 256 KiB are discarded. Save and eject to run, then reset the board to see the updated file. Keep a copy of any important waveform because the next successful run replaces it.

## Physical GPIO and clock

Physical outputs are **off by default**. Add explicit comments to `project.v` to opt in. Verify your board schematic and connected circuitry before choosing a pin. The examples use GPIO4 only as a placeholder.

```verilog
// @clock clk 10
// @gpio led 4
module blink(input clk, output led);
    reg [3:0] count;
    always @(posedge clk) begin
        count <= count + 4'd1;
    end
    assign led = count[3];
endmodule
```

`@clock clk 10` generates a 10 Hz software clock on the named scalar input. `@gpio led 4` connects a scalar output to GPIO4. The same directive can map a scalar input to an input pin. Supported pins are GPIO4–18, with at most 12 mappings. Some boards use these pins for built-in peripherals. Do not connect 5 V to an ESP32 GPIO.

A software clock is approximate and subject to task scheduling. It supports 1–100 Hz. To output it directly, assign the clock input to a scalar output and map that output with `@gpio`.

## Hardware PWM

```verilog
// @pwm duty 4 1000
module pwm_demo(output [7:0] duty);
    assign duty = 8'd128;
endmodule
```

The directive maps an unsigned output of 1–16 bits to one LEDC channel. Its final argument is the carrier frequency in Hz, from 100 to 20,000. The value is scaled to the 8-bit LEDC duty setting. The example is approximately 50% duty at 1 kHz. Duty updates follow the software runner rate. Verify wiring before enabling the output.

## Language limits

Supported constructs include `input`, `output`, `wire`, `reg`, `assign`, structural gate primitives (`and`, `nand`, `or`, `nor`, `xor`, `xnor`, `buf`, `not` with optional instance names and multi-input gates; see `examples/gates.v`), `always @(posedge clk)`, nonblocking register assignments, unsigned `[N:0]` declarations, constant bit/part selects, bitwise operations, `!`, `+`, `-`, comparisons and `?:`. Registers initialize to zero in the simulator.

Signed arithmetic, arbitrary packed ranges, X/Z values, positional module connections and general concurrent testbenches remain unsupported. Timing is not cycle-accurate to a physical FPGA.

## Layout

- `main/vsim.c` and `main/vsim.h` implement parsing, simulation and testbenches.
- `main/vcd.c` writes VCD waveforms.
- `main/io_runtime.c` handles opt-in GPIO, the software clock, LEDC PWM, Wi-Fi and BLE signal bindings.
- `main/wifi_runtime.c` implements ESP32-S3 station Wi-Fi and UDP port 4242 configured by `wifi.txt`.
- `main/ble_runtime.c` implements ESP32-S3 NimBLE GATT (`MCU-FPGA-Lab`).
- `main/main.c` handles USB storage, boot self-tests and serial output.
- `examples/` contains sample projects (`adder.v`, `ble_demo.v`, `bt_classic_demo.v`, `case_mux.v`, `counter.v`, `enabled_counter.v`, `events.v`, `gates.v`, `gpio_clock.v`, `gpio_counter.v`, `hierarchy.v`, `mux.v`, `operators.v`, `pll_demo.v`, `pwm.v`, `ram.v`, `ram_testbench.v`, `testbench.v`, `wifi_demo.v`).
- `tests/` and `scripts/` contain host tests and QEMU helpers.

## Original ESP32 firmware

Original ESP32 (`MCU-FPGA-Lab-ESP32-full.bin` / `MCU-FPGA-Lab-ESP32-app.bin`) includes the full Stages 1–15 Verilog simulator, structural gate primitives, PLL control (`@pll`, `@pll_lock`), safe GPIO (`4–5`, `12–19`, `21–23`, `25–27`, `32–33`) / PWM, Wi-Fi (`wifi.txt`, UDP port `4242`), and **dual-mode Bluedroid Bluetooth (both BLE GATT `@ble_*` and Classic BT SPP `@bt_*`)**.

Because original ESP32 has no native USB OTG peripheral, it mounts the same 1 MiB FAT storage partition internally and exposes a UART console at **115200 baud**:

- `help` — list commands
- `run` — re-run `/data/project.v`
- `status` / `wave` / `cat` — print `/data/status.txt`, `/data/wave.vcd`, or `/data/project.v`
- `put` — upload new `project.v` (terminate with a line containing `EOF`), save, and run
- `wifi <ssid> <pass|-> <peer_ip>` — save `/data/wifi.txt` and connect

```bash
# First installation, offset 0x0
python -m esptool --chip esp32 -p /dev/ttyUSB0 write-flash 0x0 MCU-FPGA-Lab-ESP32-full.bin

# App-only update, offset 0x10000
python -m esptool --chip esp32 -p /dev/ttyUSB0 write-flash 0x10000 MCU-FPGA-Lab-ESP32-app.bin
```

Rebuild with `./scripts/build-esp32.sh`. Verified booting and passing Stages 6–15 self-tests + FATFS format + `wave.vcd` + UART console in `qemu-system-xtensa -machine esp32`.

## Shared Pico / Pico W firmware

Use MCU-FPGA-Lab-Pico-Pico-W.uf2 on either RP2040 board. The firmware probes
the CYW43439 using the Pico SDK. On a regular Pico, Wi-Fi inputs stay low and
transmit does nothing. The @pico_led directive selects GPIO25 on Pico or the
wireless-chip LED on Pico W. It builds with `boot2_generic_03h`
(`PICO_FLASH_SPI_CLKDIV=4`), `PICO_XOSC_STARTUP_DELAY_MULTIPLIER=64`, and early
USB initialization before storage/wireless startup. Physical boot, USB mass
storage (`project.v`, `status.txt`, `wave.vcd`), simulator self-test, and
CYW43439 detection have been verified on Pico W; regular Pico boot, Wi-Fi UDP,
and eject-triggered reruns still need live hardware checks.

On either board, hold BOOTSEL while connecting, then copy the UF2 to RPI-RP2.
This replaces existing firmware. Save project.v and safely eject the Lab drive
to run it. Reconnect to see status.txt and wave.vcd.

### Wi-Fi in Verilog

On **ESP32-S3** and **Pico W**, create `wifi.txt` on the Lab drive with three lines: SSID, password (blank for an open network), and destination IPv4 address. Save and eject. Credentials are stored in plaintext on the drive. Remove `wifi.txt` and eject to clear the active configuration.

Add these comments to project.v to connect scalar ports:

```verilog
// @wifi_present present
// @wifi_connected connected
// @wifi_rx received
// @wifi_tx send_bit
module demo(input present, input connected, input received, output send_bit);
  assign send_bit = received & connected;
endmodule
```

Presence means the chip probe succeeded. Connected means the Wi-Fi link has an
IP address. UDP listens on port 4242 and takes the low bit of the first byte.
A change to send_bit while connected sends one byte to the configured peer on
port 4242. UDP is unauthenticated. Use a trusted local network.

### PLL control (`@pll` & `@pll_lock`)

Both **ESP32-S3** and **Pico / Pico W** support software PLL clock scaling via comments in `project.v`:

```verilog
// @pll clk 4 2
// @pll_lock locked
// @gpio led 4
module pll_demo(input clk, input locked, output led);
    reg [3:0] count;
    always @(posedge clk) begin
        if (locked) count <= count + 4'd1;
        else count <= 4'd0;
    end
    assign led = count[3];
endmodule
```

- `// @pll <sig> <mul> <div>` scales the base `@clock` frequency (default `10 Hz` if `@clock` is omitted) by `mul / div` (`mul`, `div` in `1–32`, clamped to `1–1000 Hz`).
- `// @pll_lock <sig>` binds a 1-bit input that stays low for the first 4 ticks and goes high once locked.
- See `examples/pll_demo.v`.

### Bluetooth (BLE & Classic SPP)

Both **ESP32-S3** (NimBLE) and **Pico W** (BTstack) support **BLE** advertising as `MCU-FPGA-Lab` with a custom 128-bit GATT service (`6e400001-b5a3-f393-e0a9-e50e24dcca9e`, RX write `6e400002-...`, TX notify `6e400003-...`). **Pico W** also supports **Bluetooth Classic SPP (RFCOMM)** as `MCU-FPGA-Lab SPP`. On regular Pico, Bluetooth inputs stay low and transmit does nothing.

```verilog
// @ble_present ble_ok
// @ble_connected ble_conn
// @ble_rx ble_in
// @ble_tx ble_out
module ble_demo(input ble_ok, input ble_conn, input ble_in, output ble_out);
  assign ble_out = ble_in & ble_conn;
endmodule
```

On **Pico W**, use `@bt_present`, `@bt_connected`, `@bt_rx`, and `@bt_tx` for Bluetooth Classic SPP. Bluetooth starts on demand only when these directives are present in `project.v`.

Build with Pico SDK 2.3.1, an Arm toolchain, CMake and Ninja. Initialize the
SDK's tinyusb, cyw43-driver, lwip and btstack submodules. Set PICO_SDK_PATH and run
./scripts/build-pico-unified.sh. The UF2 and checksums go to release-firmware.
