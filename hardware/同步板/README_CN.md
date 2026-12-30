# 同步板 · MID-360 与 Gemini 335L

[English](README.md) · **简体中文** · [项目分析](项目分析.md) · [标定与建图工作区](../../README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](../../LICENSE)
[![Pico 2](https://img.shields.io/badge/Pico%202-RP2350-A22846.svg)](https://datasheets.raspberrypi.com/pico/pico-2-datasheet.pdf)
[![C11](https://img.shields.io/badge/C11-Pico%20SDK-00599C.svg)](pico2/CMakeLists.txt)
[![PIO](https://img.shields.io/badge/PIO-10%20%2F%2020%20Hz-147D71.svg)](pico2/src/pulse.pio)
[![Altium](https://img.shields.io/badge/Altium-Designer-946017.svg)](Altium/同步板.PrjPcb)

这块硬同步板用 Pico 2 的同一个硬件时钟，给相机发拍摄指令，给雷达校准时间。以 10 Hz 为例，电脑先告诉板子下一个约定的整秒是什么时间。到了这一刻，板子同时向相机和雷达发出脉冲。之后，相机每隔 100 毫秒收到一次触发，采集一帧图像。雷达每秒收到一次秒脉冲（PPS），再通过串口报文（GPRMC）得知这个脉冲对应的日期和时间。雷达始终连续扫描，融合时再按每个激光点的采样时间和图像的实际曝光时间进行匹配。

## 硬触发是怎么工作的

### 一根线怎样让相机拍一帧

先在 Orbbec Viewer 选择 [Hardware Triggering](https://doc.orbbec.com/documentation/Camera%20Accessories/Set%20up%20Cameras%20for%20External%20Synchronization)，设置每次触发采一帧，并开始取流。此时相机等待同步口的电信号。以 **10 Hz** 固件为例，观察一次完整的触发。

1. **等待。** J2.5 与相机共地，J2.1 给同步口提供 3.3 V 电平参考。相机本身由 USB 供电。触发线 J2.2 保持低电平，约 0 V。
2. **触发。** Pico 的 GP3 从低电平跳到约 3.3 V。这次变化叫上升沿。信号经 R12、J2.2 到达相机同步口的 6 脚 `VSYNC_IN`。相机接受有效脉冲后启动一次采集。
3. **回到低电平。** 1 ms 后 GP3 拉低，再保持低电平 99 ms。到第 100 ms 出现下一次上升沿。每秒重复十次。
4. **取图。** 相机按曝光设置积分、读出并通过 USB 传图。**1 ms 是触发脉宽。** 曝光时长由相机决定，主机收到图像的时间还包含读出和传输延迟。

### 同一秒里，雷达收到什么

假设预约的第一个整秒是 UTC 12:00:00，提前量为零。下图把 1 ms 宽的脉冲放大了，时间以顶行数字为准。TX 一行的方框表示串口发报文的时间段。

```text
t (ms)    0    1            100  101    120           191    200  201
          │    │            │    │      │             │      │    │
          ┌─────────────────┐
J1.1 PPS ─┘                 └────────────────────────────────────────
          ┌────┐            ┌────┐                           ┌────┐
J2.2 CAM ─┘    └────────────┘    └───────────────────────────┘    └──
J1.2 TX                                 [   GPRMC     ]
```

| 相对时间 | 相机触发线 J2.2 | 雷达的两根信号线 |
| --- | --- | --- |
| 0 ms | 第 1 个上升沿 | J1.1 的 PPS 上升，标记新的一秒开始 |
| 1 ms | 拉低，等待下一次触发 | PPS 仍为高电平 |
| 100 ms | 第 2 个上升沿 | PPS 拉低。雷达仍在扫描 |
| 约 120 至 191 ms | 等待第 3 次触发 | J1.2 发送 GPRMC，告诉雷达 0 ms 的上升沿对应 12:00:00 UTC |
| 200 至 900 ms | 每 100 ms 触发一次，对应第 3 至第 10 次 | 雷达按自己的扫描顺序给点计时 |
| 1000 ms | 第 11 个上升沿 | 下一个 PPS 上升，进入 12:00:01 |

PPS 是每秒一次的脉冲，只标记秒边界。GPRMC 是携带日期和时间的串口报文，标明这个边界是哪一秒。两者配合完成 [Livox 的 GPS 授时](https://livox-wiki-cn.readthedocs.io/zh-cn/latest/tutorials/new_product/common/time_sync.html)。这里的 UTC 来自主机，板上没有卫星接收机。**雷达锁时后仍会连续扫描，PPS 不控制一帧点云从哪个方向开始。**

### 10 Hz 和 20 Hz 有什么区别

`触发周期（ms）= 1000 ÷ 每秒触发次数`。两档都用 1 ms 高电平，所以剩下的时间都保持低电平。

| 固件 | 相邻上升沿间隔 | 高 / 低电平 | 一个 PPS 周期内的相机触发数 |
| --- | --- | --- | --- |
| 10 Hz | 100 ms | 1 ms / 99 ms | 10 |
| 20 Hz（默认） | 50 ms | 1 ms / 49 ms | 20 |

上表从本次 PPS 上升沿数到下一次上升沿之前。若要复现图中的波形，请烧录 `build/10/sync_board.uf2`，确认 `STATUS` 显示 `cam_hz=10`。

## 文件与电源检查

用 Altium Designer 打开 [同步板.PrjPcb](Altium/同步板.PrjPcb)。[三页原理图](Altium/原理图/) 分为核心、逻辑和接口，工程另含 [PCB](Altium/同步板.PcbDoc) 与 [封装库](Altium/同步板.PcbLib)。[pico2/](pico2/) 是独立的 CMake 工程，编译和测试同步板无需 ROS。

> [!WARNING]
> **首次烧录请把 Pico 2 从底板取下。** P3-Ports 中，跨接 12 V 输入的 D10 标注为 SMF12A，制造商料号却是 SMF5.0A。核实实物、极性、U1 和 L1 的选型前保持 12 V 断开。
>
> 底板 `R?` 为 0 Ω，连接降压输出 `C3V3` 和 H2.2 的 `VSYS`。USB 也会向 VSYS 供电。装回 Pico 2 做 USB 联调前，断电测量，确认该电阻未装或这条通路已隔离，避免回灌。参阅 [Pico 2 数据手册的供电章节](https://datasheets.raspberrypi.com/pico/pico-2-datasheet.pdf#page=16)。
>
> 原工程的历史 DRC 有 89 项报告，涉及孔径、阻焊桥、板边间距和走线长度。制板前请按板厂参数重新执行 ERC 和 DRC，逐项确认位号、选装电阻和封装。

## 编译与烧录

需要 Git、CMake ≥ 3.18、Ninja、Python 3、主机 C/C++ 编译器和带 Newlib 的 Arm GNU Toolchain（`arm-none-eabi-gcc`）。下例使用 Pico SDK 2.3.1 和 TinyUSB。SDK 会查找或构建 pioasm 和 picotool，首次配置可能需要联网。

在仓库根目录执行。已有 SDK 时将 `PICO_SDK_PATH` 指向它，跳过克隆。两种频率分别生成 `build/10/sync_board.uf2` 和 `build/20/sync_board.uf2`。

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

按住 BOOTSEL，将独立的 Pico 2 通过 USB 数据线接到电脑。出现 RP2350 启动盘后松开，把选定的 UF2 复制进去，等待自动重启。上电默认 `IDLE`，此时可以查询 `STATUS`。启动输出需要装好底板上的 VIO 开关与分压电路。

## 接线

断电后按焊盘号核对，注意插头和机身插座的镜像关系。信号使用 **3.3 V 逻辑并共地**。雷达单独供电，相机通过 USB 供电和传输数据。J1、J2、J3 不接 5 V、12 V 或 RS-232 电平。

| 板端 | Pico 2 | 设备端 | 信号 |
| --- | --- | --- | --- |
| J1.1 | GP2 | MID-360 M12 脚 8 | PPS |
| J1.2 | GP0 | M12 脚 10 | UART0 TX → GPS 输入，9600 8N1 |
| J1.3 | GND | M12 脚 2 或 3 | 信号地 |
| J2.1 | GP9 控制 | 335L 同步口脚 1 | VIO_3V3，设置接口电平 |
| J2.2 | GP3 | 同步口脚 6 | VSYNC_IN |
| J2.3、J2.4 | GP4、GP5 | 留空 | 三线接法不接反馈和计时复位，R14 不装 |
| J2.5 | GND | 同步口脚 8 | 信号地 |
| J3.2 | GP7 | 可选外部输入 | 记录 AUX 上升沿，J3.4 为地 |

保留 R5、R6 分压，GP28 读取中点。接口针号见 [MID-360 快速入门指南](https://dl.djicdn.com/downloads/Livox/Mid-360/QSG/Livox_Mid-360_Quick_Start_Guide_multi.pdf#page=14) 和 [Gemini 330 系列规格书表 4-12-2](https://www.orbbec.com/wp-content/uploads/2025/06/Gemini-330-series-Datasheet-V1.6.pdf#page=44)。

## 运行一次短测试

1. 校准主机系统时间。在 Orbbec Viewer 中选择 [Hardware Triggering](https://doc.orbbec.com/documentation/Camera%20Accessories/Set%20up%20Cameras%20for%20External%20Synchronization)，每次触发取一帧，选择支持目标频率的流配置并开流等待触发。
2. 检查雷达所在网络。若同时存在有效的 PTP 主时钟，[Livox 优先使用 PTP](https://livox-wiki-cn.readthedocs.io/zh-cn/latest/tutorials/new_product/common/time_sync.html)。
3. 在 Python 环境执行 `python3 -m pip install pyserial==3.5`。下例使用 Bash，把 `/dev/ttyACM0` 换成实际的 Pico 2 USB CDC 串口。脚本选取九次往返中耗时最短的一次来校时，预约整秒启动，查询结果后自动停发。雷达锁时可能需要更长的观察时间。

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

检查 `cam_hz`、`cam_high_us=1000`、`state=RUN`、`valid=1` 和 `dropped=0`。`valid=1` 表示板端至少发完一条 RMC。连续采集时让会话保持运行，结束时发送 `STOP`。关闭串口后板端仍会继续输出。

| 检查位置 | 验收方法 |
| --- | --- |
| J1.1、J2.2 | 示波器同时测两路上升沿。默认相位下，每个 PPS 与一个相机触发重合 |
| J1.2 | 解码 9600 8N1，核对 GPRMC 的 UTC 日期、秒数和校验。经纬度为零占位值 |
| 设备端 | Livox Viewer 2 查看 Sync Type，核对相机实际帧率、帧号和曝光时间戳 |
| 状态灯 | 慢闪为待机，常亮为准备中，运行时双闪表明本周期读到了触发并已发完报文，快闪时查询 `fault` |

## Pico 怎样让两路脉冲保持同步

主机先通过 USB 发送 `START`，约定第一个整秒。提前量为零时，Pico 在预约时刻同时启动可编程输入输出模块 PIO0 里的两个状态机。可以把它们理解为两个共用同一时钟、各自数到指定次数就切换引脚电平的硬件计数器。SM0 管 GP2 的 PPS，SM1 管 GP3 的相机触发。主机之后无需每隔 100 ms 发一次 USB 命令。

假设系统时钟为 150 MHz，板钟频偏为零。10 Hz 模式下的计数如下。

```text
每个相机周期 = 150,000,000 ÷ 10 = 15,000,000 个时钟
每个 PPS 周期 = 15,000,000 × 10 = 150,000,000 个时钟
相机高电平   = 150,000,000 × 0.001 = 150,000 个时钟
```

固件先将相机周期取整，再乘以每秒触发次数得到 PPS 周期。这样即使调整板钟频偏，每 10 个相机周期也会与一个 PPS 周期同时结束。两路相对节拍稳定，绝对 UTC 仍会受主机校时误差和板上晶振温漂影响。

### 拍到的画面究竟对应哪个时刻

从第 1 帧开始计数，所有时间都换算成微秒。假定相机每次都成功接收一次触发并采一帧。

```text
第 n 次触发时刻 = 首个 PPS 时刻 + (n - 1) × 触发周期 - 提前量
曝光开始时刻   = 触发时刻 + 相机响应延迟
曝光中点时刻   = 曝光开始时刻 + 曝光时长 ÷ 2
曝光结束时刻   = 曝光开始时刻 + 曝光时长
```

假设在某一曝光设置下，触发后 2 ms 开始曝光，曝光持续 4 ms。若上升沿在 12:00:00.000，则曝光开始在第 2 ms，中点在第 4 ms，结束在第 6 ms。选择哪一个时刻与激光点对齐，取决于图像时间戳的定义和融合程序的要求。

若目标是让**曝光结束**落在整秒，先测量确认延迟稳定。以上面的测试程序为例，在 `samples = []` 前面加一行同级缩进的 `ask("TRIM 0 6000")`。第一个数表示不做频偏补偿，第二个数让相机提前 6000 微秒触发，PPS 仍按原计划输出。若目标是曝光中点，这个例子的提前量应是 4 ms。这里的数字仅用于演算。

板端的 `EV CAM` 记录 GP3 上升沿。三线接法没有接曝光反馈，也没有把相机时钟清零。请在相机端核对帧号、实际帧率和时间戳，再与点云逐点时间配对。详见 [从校时到曝光的完整推算](项目分析.md)、[周期计算](pico2/src/sync_core.c#L70-L90) 和 [PIO 程序](pico2/src/pulse.pio)。

工作区的 [FAST-LIVO2 示例](../../src/odometry/FAST-LIVO2/config/mid360.yaml) 使用 D435i 参数。换用 335L 时，需另接相机驱动、重标内外参、统一图像与点云时间基准，并单独核实外接 IMU 的时间偏移。

## 许可与致谢

仓库许可见 [MIT License](../../LICENSE)。感谢 [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)、[TinyUSB](https://github.com/hathach/tinyusb)、[Livox](https://github.com/Livox-SDK/livox_ros_driver2)、[Orbbec](https://github.com/orbbec/OrbbecSDK_v2) 和 [HKU-MARS](https://github.com/hku-mars)。部分内嵌模型来自 [KiCad 3D 库](https://gitlab.com/kicad/libraries/kicad-packages3D)。第三方代码和模型保留各自许可与署名。
