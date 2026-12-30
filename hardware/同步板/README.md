# Pico 2 sync board for the MID-360 and Gemini 335L

**English** · [简体中文](README_CN.md) · [Design notes in Chinese](项目分析.md) · [Calibration and mapping workspace](../../README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](../../LICENSE)
[![Pico 2](https://img.shields.io/badge/Pico%202-RP2350-A22846.svg)](https://datasheets.raspberrypi.com/pico/pico-2-datasheet.pdf)
[![C11](https://img.shields.io/badge/C11-Pico%20SDK-00599C.svg)](pico2/CMakeLists.txt)
[![PIO](https://img.shields.io/badge/PIO-10%20%2F%2020%20Hz-147D71.svg)](pico2/src/pulse.pio)
[![Altium](https://img.shields.io/badge/Altium-Designer-946017.svg)](Altium/同步板.PrjPcb)

The Pico 2 uses one hardware clock to trigger a Gemini 335L camera and set the time on a MID-360 LiDAR. In the 10 Hz example, the computer schedules a future whole UTC second. At that instant the board sends a pulse to both devices. The camera then receives a trigger every 100 ms and captures one frame per trigger. The LiDAR receives a pulse every second (PPS), followed by a serial message (GPRMC) that gives the date and time of that pulse. The LiDAR scans continuously. Fusion software uses the time of each laser point and the actual exposure time of the image to match the two observations.

## How hardware triggering works

### How one wire requests a frame

In Orbbec Viewer, select [Hardware Triggering](https://doc.orbbec.com/documentation/Camera%20Accessories/Set%20up%20Cameras%20for%20External%20Synchronization), set one frame per trigger and start the stream. The camera now waits for an electrical signal on its sync port. Follow one cycle of the **10 Hz** build.

1. **Wait.** J2.5 provides a common ground and J2.1 sets the sync interface to 3.3 V. The camera gets power over USB. J2.2 sits near 0 V.
2. **Trigger.** GP3 switches from low to about 3.3 V. This transition is the rising edge. It travels through R12 and J2.2 to `VSYNC_IN` on camera sync pin 6. When the camera accepts the pulse, it starts a capture.
3. **Return low.** After 1 ms, GP3 goes low for 99 ms. The next rising edge occurs at 100 ms. This repeats ten times per second.
4. **Receive the image.** The camera exposes the sensor, reads it out and sends the image over USB. **The 1 ms interval is the trigger pulse width.** The camera controls exposure duration. Host arrival time also includes readout and transport delays.

### What the LiDAR receives in the same second

Suppose the first scheduled second is 12:00:00 UTC and the camera lead is zero. The drawing stretches the 1 ms pulses for visibility. Use the times above the traces. The TX box marks the transmission interval of one serial message.

```text
t (ms)    0    1            100  101    120           191    200  201
          │    │            │    │      │             │      │    │
          ┌─────────────────┐
J1.1 PPS ─┘                 └────────────────────────────────────────
          ┌────┐            ┌────┐                           ┌────┐
J2.2 CAM ─┘    └────────────┘    └───────────────────────────┘    └──
J1.2 TX                                 [   GPRMC     ]
```

| Elapsed time | Camera trigger on J2.2 | LiDAR signals |
| --- | --- | --- |
| 0 ms | Rising edge 1 | PPS on J1.1 rises to mark the second |
| 1 ms | Trigger goes low | PPS stays high |
| 100 ms | Rising edge 2 | PPS goes low. Scanning continues |
| About 120–191 ms | Waiting for edge 3 | J1.2 sends GPRMC identifying the edge at 0 ms as 12:00:00 UTC |
| 200–900 ms | Edges 3 through 10, spaced 100 ms apart | LiDAR timestamps each point in scan order |
| 1000 ms | Rising edge 11 | The next PPS marks 12:00:01 |

PPS marks the boundary. GPRMC names the date and second of that boundary. Together they implement [Livox GPS time synchronization](https://livox-wiki-cn.readthedocs.io/zh-cn/latest/tutorials/new_product/common/time_sync.html). The host supplies UTC here. There is no satellite receiver on the board. **The LiDAR controls its own scan phase even after it locks to PPS.**

### Choosing the trigger rate

`Period in ms = 1000 / triggers per second`. Both builds drive the camera line high for 1 ms and low for the remainder of the cycle.

| Build | Rising-edge interval | High / low times | Camera triggers per PPS period |
| --- | --- | --- | --- |
| 10 Hz | 100 ms | 1 ms / 99 ms | 10 |
| 20 Hz (default) | 50 ms | 1 ms / 49 ms | 20 |

Count the trigger at the first PPS and stop just before the next PPS. To reproduce the timing diagram, flash `build/10/sync_board.uf2` and check for `cam_hz=10` in `STATUS`.

## Files and power checks

Open [同步板.PrjPcb](Altium/同步板.PrjPcb) in Altium Designer. The [three schematic sheets](Altium/原理图/) cover the core, logic and ports. The project also contains the [PCB](Altium/同步板.PcbDoc) and [footprint library](Altium/同步板.PcbLib). The [Pico 2 firmware](pico2/) builds independently of ROS.

> [!WARNING]
> **Remove the Pico 2 from the carrier before flashing it for the first time.** On P3-Ports, D10 sits across the 12 V input. Its comment says SMF12A and its manufacturer part number says SMF5.0A. Leave 12 V disconnected until you have checked the part, its polarity, U1 and L1.
>
> The 0 Ω link `R?` connects the converter output `C3V3` to `VSYS` on H2.2. USB also powers VSYS. With all power disconnected, verify that the link is absent or the path is isolated before testing the assembled board over USB. This prevents backfeeding the converter. See the [Pico 2 power supply guidance](https://datasheets.raspberrypi.com/pico/pico-2-datasheet.pdf#page=16).
>
> The previous DRC reported 89 findings covering hole sizes, solder mask slivers, board clearance and track lengths. Check part designators, optional links and footprints. Run ERC and DRC with the intended fabrication rules before ordering boards.

## Build and flash

Install Git, CMake 3.18 or later, Ninja, Python 3, a native C/C++ compiler and the Arm GNU Toolchain with Newlib (`arm-none-eabi-gcc`). The commands use Pico SDK 2.3.1 and TinyUSB. The SDK locates or builds pioasm and picotool. Initial configuration may need network access.

Start in the repository root. If the SDK is already installed, skip the clone and set `PICO_SDK_PATH` to its directory. The two builds produce `build/10/sync_board.uf2` and `build/20/sync_board.uf2`.

```bash
git clone --depth 1 --branch 2.3.1 https://github.com/raspberrypi/pico-sdk.git "$HOME/pico-sdk"
export PICO_SDK_PATH="$HOME/pico-sdk"
git -C "$PICO_SDK_PATH" submodule update --init lib/tinyusb

cd hardware/同步板
cmake -S pico2 -B build/10 -G Ninja -DPICO_BOARD=pico2 -DSYNC_CAM_HZ=10 -DCMAKE_BUILD_TYPE=Release
cmake --build build/10
cmake -S pico2 -B build/20 -G Ninja -DPICO_BOARD=pico2 -DSYNC_CAM_HZ=20 -DCMAKE_BUILD_TYPE=Release
cmake --build build/20
```

Hold BOOTSEL while connecting the standalone Pico 2 to the computer with a USB data cable. Release it when the RP2350 volume appears. Copy the chosen UF2 to the volume and wait for the board to reboot. The board starts in `IDLE` and accepts `STATUS`. Pulse generation requires the carrier's VIO switch and voltage divider.

## Wiring

Check pad numbers with power off. The mating plug and socket face opposite directions. Use **3.3 V logic and a common ground**. Power the LiDAR separately and connect the camera by USB for power and data. Keep 5 V, 12 V and RS-232 levels off J1, J2 and J3.

| Pad | Pico 2 | Device pin | Signal |
| --- | --- | --- | --- |
| J1.1 | GP2 | MID-360 M12 pin 8 | PPS |
| J1.2 | GP0 | M12 pin 10 | UART0 TX → GPS input, 9600 8N1 |
| J1.3 | GND | M12 pin 2 or 3 | Signal ground |
| J2.1 | GP9 controls switch | 335L sync pin 1 | VIO_3V3 sets the interface level |
| J2.2 | GP3 | Sync pin 6 | VSYNC_IN |
| J2.3, J2.4 | GP4, GP5 | Leave open | No feedback or timer reset in the three-wire harness. Leave R14 unpopulated |
| J2.5 | GND | Sync pin 8 | Signal ground |
| J3.2 | GP7 | Optional external input | AUX rising edge, ground on J3.4 |

Keep both R5 and R6 in the divider. GP28 samples their midpoint. Check connector orientation against the [MID-360 quick start guide](https://dl.djicdn.com/downloads/Livox/Mid-360/QSG/Livox_Mid-360_Quick_Start_Guide_multi.pdf#page=14) and [Gemini 330 series datasheet, Table 4-12-2](https://www.orbbec.com/wp-content/uploads/2025/06/Gemini-330-series-Datasheet-V1.6.pdf#page=44).

## Run a short test

1. Synchronize the host clock. In Orbbec Viewer select [Hardware Triggering](https://doc.orbbec.com/documentation/Camera%20Accessories/Set%20up%20Cameras%20for%20External%20Synchronization), one frame per trigger and a stream profile that supports the selected rate. Start streaming before enabling pulses.
2. Check the LiDAR network. [Livox gives PTP priority](https://livox-wiki-cn.readthedocs.io/zh-cn/latest/tutorials/new_product/common/time_sync.html) when a valid PTP master is present.
3. Run `python3 -m pip install pyserial==3.5` in your Python environment. In the Bash example below, replace `/dev/ttyACM0` with the Pico 2 USB CDC port. The example uses the shortest of nine round trips to schedule a future UTC second, checks the result and stops the outputs. LiDAR lock may take longer than this test.

```bash
python3 - /dev/ttyACM0 <<'PY'
import sys, time, serial

def now_us():
    return time.time_ns() // 1000

def ask(cmd):
    port.write((cmd + "\n").encode("ascii"))
    end = time.monotonic() + 1
    while time.monotonic() < end:
        reply = port.readline().decode("ascii").strip()
        if reply.startswith(("ERR ", "FAULT ")):
            raise RuntimeError(reply)
        if reply.split()[:2] == ["OK", cmd.split()[0]]:
            return reply
    raise TimeoutError(cmd)

with serial.Serial(sys.argv[1], 115200, timeout=0.25, write_timeout=1) as port:
    time.sleep(0.3)
    state = ask("STATUS")
    print(state)
    if "state=IDLE" not in state.split():
        raise SystemExit("Board busy or faulted")
    ask("POWER")
    try:
        for _ in range(50):
            time.sleep(0.02)
            if "ready=1" in ask("STATUS").split():
                break
        else:
            raise RuntimeError("VIO not ready")
        samples = []
        for _ in range(9):
            a = now_us()
            b = int(ask("CLOCK").split()[2])
            c = now_us()
            samples.append((c - a, (a + c) // 2 - b))
        _, offset = min(samples)
        epoch = (now_us() + 2_500_000) // 1_000_000
        print(ask(f"START {epoch} {epoch * 1_000_000 - offset}"))
        time.sleep(4)
        state = ask("STATUS")
        print(state)
        if not {"state=RUN", "valid=1"}.issubset(state.split()):
            raise RuntimeError("Check PPS and UART")
    finally:
        print(ask("STOP"))
PY
```

Look for the selected `cam_hz`, `cam_high_us=1000`, `state=RUN`, `valid=1` and `dropped=0`. The board sets `valid=1` after transmitting at least one complete RMC sentence. For continuous capture, keep the session running until acquisition ends and send `STOP` explicitly. Closing the serial port leaves the outputs active.

| Observation point | What to check |
| --- | --- |
| J1.1 and J2.2 | Probe both rising edges on a scope. At the default phase, each PPS coincides with a camera trigger |
| J1.2 | Decode at 9600 8N1. Check UTC date, second and GPRMC checksum. Coordinates are zero placeholders |
| Sensors | Check Sync Type in Livox Viewer 2 and compare camera frame rate, frame numbers and exposure timestamps |
| LED | A slow blink indicates idle. Steady light indicates preparation. A double blink confirms camera edge readback and RMC completion in that cycle. Check `fault` on rapid blinking |

## How the Pico keeps the two signals in step

The host schedules the first PPS with `START` over USB. With zero camera lead, the Pico starts two state machines in its programmable I/O block, PIO0, at that instant. Each counts cycles of the same clock and changes its output when its counter expires. SM0 drives PPS on GP2. SM1 drives the camera trigger on GP3. The computer can leave the 100 ms intervals to the hardware.

For a 150 MHz system clock, zero frequency trim and a 10 Hz build, the counts are

```text
Camera period = 150,000,000 / 10    = 15,000,000 clocks
PPS period    =  15,000,000 * 10    = 150,000,000 clocks
Camera high   = 150,000,000 * 0.001 = 150,000 clocks
```

The firmware rounds the camera period once and multiplies it by the number of triggers per second to get the PPS period. Even with clock correction, ten camera periods still take exactly one PPS period in this example. Absolute UTC accuracy depends on host clock error and oscillator drift.

### Which instant does an image represent?

Count triggers from 1 and use microseconds throughout. Assume the camera accepts every trigger and captures one frame per trigger.

```text
Trigger n      = first PPS + (n - 1) * trigger period - camera lead
Exposure start = trigger time + camera response delay
Mid-exposure   = exposure start + exposure duration / 2
Exposure end   = exposure start + exposure duration
```

For example, suppose exposure starts 2 ms after a trigger and lasts 4 ms. A trigger at 12:00:00.000 puts exposure start at +2 ms, its midpoint at +4 ms and its end at +6 ms. Choose the reference instant required by the image timestamp convention and the fusion algorithm.

To align **exposure end** to the second in this example, first verify that the delay is stable. Insert `ask("TRIM 0 6000")` immediately before `samples = []` at the same indentation in the test above. The first argument leaves frequency trim at zero. The second advances camera triggers by 6000 microseconds and keeps PPS on schedule. To align the midpoint instead, the example needs a 4 ms lead. These values are illustrative.

`EV CAM` reports a rising edge on GP3. The three-wire harness leaves exposure feedback and timestamp reset disconnected. Check frame numbers, frame rate and timestamps at the camera before pairing images with laser points. See the [worked timing example in Chinese](项目分析.md), [period calculation](pico2/src/sync_core.c#L70-L90) and [PIO program](pico2/src/pulse.pio).

The workspace's [FAST-LIVO2 example](../../src/odometry/FAST-LIVO2/config/mid360.yaml) uses a D435i. For the 335L, supply a camera driver, recalibrate intrinsics and extrinsics, map image timestamps into the LiDAR time domain and check the external IMU offset independently.

## License and credits

See the repository's [MIT license](../../LICENSE). Thanks to the [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk), [TinyUSB](https://github.com/hathach/tinyusb), [Livox](https://github.com/Livox-SDK/livox_ros_driver2), [Orbbec](https://github.com/orbbec/OrbbecSDK_v2) and [HKU-MARS](https://github.com/hku-mars) teams. Some embedded models come from the [KiCad 3D library](https://gitlab.com/kicad/libraries/kicad-packages3D). Third-party code and models retain their respective licenses and credits.
