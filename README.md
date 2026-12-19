# MCU FPGA Lab

An MCU platform for experimenting with a small Verilog interpreter. Edit a source file on a USB drive, run it in software, and inspect results over UART. Optional directives map signals to physical GPIO and an LEDC PWM channel.

The established target is **ESP32-S3**. An experimental **Raspberry Pi Pico W** port is included. Original ESP32, Pico, Pico 2 and Pico 2 W remain planned.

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

Use the corresponding octal-psram filename for an octal module. Check SHA256SUMS.txt from the release before flashing. Native USB and UART wiring vary by board. The Octal build has been compiled and its configuration checked, and physical boot on an octal module remains unverified.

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

## Raspberry Pi Pico W (experimental)

The Pico W port uses the same Verilog parser and simulator. It provides a 64 KiB FAT USB drive, `project.v`, `status.txt`, and a bounded `wave.vcd`. The host filesystem is staged in RAM and saved to two alternating, checksummed flash slots after safe eject. Save and **safely eject** before unplugging, then reconnect to see the results. An unplug before eject can lose edits. The firmware reserves flash from 0x1d0000 onward.

Build with Raspberry Pi's Pico C/C++ SDK 2.3.1 and its tinyusb and cyw43-driver submodules, plus an Arm embedded toolchain and CMake/Ninja.

```bash
export PICO_SDK_PATH=/path/to/pico-sdk
./scripts/build-pico-w.sh
PICO_SDK_PATH="$PICO_SDK_PATH" ./scripts/test-pico-fs.sh
```

The output is `build-pico-w/MCU-FPGA-Lab-Pico-W.uf2`. To install, hold BOOTSEL while connecting the Pico W, then copy the UF2 onto the RPI-RP2 drive. The board reboots. This replaces its existing firmware. The port was built and the UF2 was copied to an RP2040 bootloader, but normal USB enumeration and physical operation have not yet been confirmed.

For physical outputs, `// @pico_led led` maps a scalar output named `led` to the Pico W onboard LED. The driver initializes the wireless chip for this LED. `@gpio`, `@clock` and `@pwm` also work with GPIO2–22 and the same directive syntax as above. Check the board pinout and use 3.3 V signals. The Pico W LED and external IO still need hardware verification. UART logs use GPIO0/1; `status.txt` is available over USB.

Official references are the [Pico C/C++ SDK](https://www.raspberrypi.com/documentation/microcontrollers/c_sdk.html) and [Pico W datasheet](https://datasheets.raspberrypi.com/picow/pico-w-datasheet.pdf).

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

Supported constructs include `input`, `output`, `wire`, `reg`, `assign`, `always @(posedge clk)`, nonblocking register assignments, unsigned `[N:0]` declarations, constant bit/part selects, bitwise operations, `!`, `+`, `-`, comparisons and `?:`. Registers initialize to zero in the simulator.

Signed arithmetic, arbitrary packed ranges, X/Z values, positional module connections and general concurrent testbenches remain unsupported. Timing is not cycle-accurate to a physical FPGA.

## Layout

- `main/vsim.c` and `main/vsim.h` implement parsing, simulation and testbenches.
- `main/vcd.c` writes VCD waveforms.
- `main/io_runtime.c` handles opt-in GPIO, the software clock and LEDC PWM.
- `main/main.c` handles USB storage, boot self-tests and serial output.
- `examples/` contains sample projects.
- `tests/` and `scripts/` contain host tests and QEMU helpers.
