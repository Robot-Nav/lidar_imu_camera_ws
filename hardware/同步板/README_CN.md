# 同步板 · MID-360 与 Gemini 335L

[English](README.md) · **简体中文** · [项目分析](项目分析.md) · [标定与建图工作区](../../README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](../../LICENSE)
[![Pico 2](https://img.shields.io/badge/Pico%202-RP2350-A22846.svg)](https://datasheets.raspberrypi.com/pico/pico-2-datasheet.pdf)
[![C11](https://img.shields.io/badge/C11-Pico%20SDK-00599C.svg)](pico2/CMakeLists.txt)
[![PIO](https://img.shields.io/badge/PIO-10%20%2F%2020%20Hz-147D71.svg)](pico2/src/pulse.pio)
[![Altium](https://img.shields.io/badge/Altium-Designer-946017.svg)](Altium/同步板.PrjPcb)

一块 Raspberry Pi Pico 2 同时给 Livox MID-360 授时，给 Orbbec Gemini 335L USB 发曝光触发信号。主机通过 USB 串口约定第一个 UTC 整秒。此后 RP2350 的两个 PIO 状态机持续输出脉冲，主机无需逐帧发命令。

| 输出 | 10 Hz 模式 | 20 Hz 模式（默认） |
| --- | --- | --- |
| 雷达 PPS | 每秒 1 次，高 100 ms | 每秒 1 次，高 100 ms |
| 雷达 UART | PPS 后约 120 ms 开始发送 GPRMC | 同左 |
| 相机 VSYNC | 每 100 ms 一次，高 1 ms | 每 50 ms 一次，高 1 ms |

PPS 给雷达提供秒边界，扫描相位仍由雷达决定。相机收到触发后还要完成曝光。板端能回读 GPIO 边沿，实际出帧时刻和相机时间戳需在相机端核对。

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

## 同步算法与上层接入

设系统频率为 $F$，相机触发频率为 $f$，测得板钟快了 $q$ ppb。固件只对相机周期取整，再乘以每秒触发次数得到 PPS 周期。两路始终保持整数比。

$$
N_{\rm cam}=\operatorname{round}\left(\frac{F(1+q\,10^{-9})}{f}\right),
\qquad N_{\rm pps}=fN_{\rm cam}.
$$

第一个 PPS 的 Unix 秒为 $E$，相机提前量为 $A$ 微秒。从 $k=0$ 计，第 $k$ 个相机触发的计划时间为 $10^6 E + k\,10^6/f - A$ 微秒。频偏和提前量默认均为零。详见 [周期计算](pico2/src/sync_core.c)、[PIO 程序](pico2/src/pulse.pio) 和 [校时、命令及故障分析](项目分析.md)。

工作区的 [FAST-LIVO2 示例](../../src/odometry/FAST-LIVO2/config/mid360.yaml) 使用 D435i 参数。换用 335L 时，需另接相机驱动、重标内外参、统一图像与点云时间基准，并单独核实外接 IMU 的时间偏移。

## 许可与致谢

仓库许可见 [MIT License](../../LICENSE)。感谢 [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)、[TinyUSB](https://github.com/hathach/tinyusb)、[Livox](https://github.com/Livox-SDK/livox_ros_driver2)、[Orbbec](https://github.com/orbbec/OrbbecSDK_v2) 和 [HKU-MARS](https://github.com/hku-mars)。部分内嵌模型来自 [KiCad 3D 库](https://gitlab.com/kicad/libraries/kicad-packages3D)。第三方代码和模型保留各自许可与署名。
