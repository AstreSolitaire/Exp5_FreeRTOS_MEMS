# 实验五：基于 FreeRTOS 的嵌入式操作系统的使用

> 课程：微处理器结构与嵌入式系统设计
> 硬件：STM32F407G-DISC1（STM32F407VGT6，LQFP100，8 MHz 晶振，板载 LIS3DSH）
> 软件：STM32CubeMX 6.15.0 + Keil MDK 5.29（ARMCC 5.06 / ARM Compiler 5）+ STM32Cube FW_F4 V1.28.0
> 基础工程：实验四 `Exp4_LIS3DSH_MEMS`（SPI1 + LIS3DSH + USART2 + RTC）
> 许可：[MIT License](LICENSE)

本工程完成实验五的要求：在 **STM32F407VG** 上用 **STM32CubeMX** 建立 **FreeRTOS** 工程，
把实验四的 LIS3DSH 驱动与采样代码移植进来，按任务重新划分：

| 任务书要求 | 本工程实现 |
|---|---|
| 4）移植实验四代码，通过操作系统周期性读取数字加速度计 | `Sensor_Task` 每 20 ms（有 DRDY 中断则立即）读三轴，200 ms 送一帧到队列 |
| 5A）建立 4 个 LED 闪亮控制任务，按运动方向控制 | `LED1_Task`～`LED4_Task` 各控制一颗灯，共用 `LED_Run()`：方向匹配时 150 ms 翻转闪亮，否则熄灭 |
| 5B）建立加速度计读取任务，周期读取并判决方位，以结果作为方向 LED 的控制信号 | `Sensor_Task` 做 X/Y 主轴判决（带迟滞），把结果写入全局方向 `g_dir`，对应 LED 任务据此闪灯 |
| 5C）建立串口通信任务，把 RTC 时间、加速度值、方向编辑成消息发送给上位机 | `Uart_Task` 从队列取样本，按 `HH:MM:SS X=… Y=… Z=… mg \|a\|=… mg 方向` 格式 5 Hz 上传；另处理命令与统计行 |

工程已用 Keil 命令行完整编译：**0 Error / 0 Warning**，
`Code=24 316 B，RO-data=1 392 B，RW-data=176 B，ZI-data=34 936 B`
（ZI 中 30 720 B 是 FreeRTOS `heap_4` 堆）。生成：
`MDK-ARM/Exp5_FreeRTOS_MEMS/Exp5_FreeRTOS_MEMS.hex` / `.bin`。

> 本机未连接开发板，上板测试请按第六节步骤执行；配套上位机软件支持 `--demo` 无硬件演示。

---

## 一、实验要求与实现对照

### 1.1 任务划分

| 任务 | 优先级（CMSIS / FreeRTOS） | 栈（字） | 职责 |
|---|---|---|---|
| `LED1_Task` | `osPriorityLow` / 8 | 128 | +X 方向：LD3（PD13，橙）闪亮 |
| `LED2_Task` | `osPriorityLow` / 8 | 128 | -X 方向：LD4（PD12，绿）闪亮 |
| `LED3_Task` | `osPriorityLow` / 8 | 128 | +Y 方向：LD5（PD14，红）闪亮 |
| `LED4_Task` | `osPriorityLow` / 8 | 128 | -Y 方向：LD6（PD15，蓝）闪亮 |
| `Sensor_Task` | `osPriorityNormal` / 24 | 256 | 传感器自检、周期采样、方向判决、写入 `g_dir`、每 200 ms 送队列 |
| `Uart_Task` | `osPriorityBelowNormal` / 16 | 384 | 串口组帧上传、命令解析、10 s 统计 |

优先级从低到高：**LED(8) < UART(16) < Sensor(24)**。传感器任务最高，保证采样节拍；
串口任务次之，打印时不至于被 LED 任务频繁打断；4 个 LED 任务各自延时查询 `g_dir`，
方向匹配才翻转，其余时间处于阻塞延时。

### 1.2 任务间通信

| 机制 | 对象 | 作用 |
|---|---|---|
| 全局方向 | `g_dir`（`volatile Dir_t`） | `Sensor_Task` 判决后写入；4 个 LED 任务读取并与自己的方向比较 |
| 队列 | `s_sampleQ`（深度 8，`Sample_t`） | `Sensor_Task` → `Uart_Task` 传递 `x/y/z/mag/dir` |
| 互斥量 | `s_printMtx` | 多任务共用 USART2 打印，保证一行输出不被另一个任务插入 |
| 中断标志 | `s_drdy / s_cmdRdy / s_rxCnt …` | ISR 只置标志/计数，实际处理放在任务里 |

### 1.3 方向判决与 LED 映射

板子平放时 `Z≈+1000 mg`、`X/Y≈0`；向某个方向倾斜时该轴接近 ±1000 mg。

| 判决结果 | 条件（进入 / 退出阈值） | 点亮并闪亮的灯 |
|---|---|---|
| `+X` | `X > +500 mg`（退出 `+350 mg`） | LD3（PD13，橙） |
| `-X` | `X < -500 mg`（退出 `-350 mg`） | LD4（PD12，绿） |
| `+Y` | `Y > +500 mg`（退出 `+350 mg`） | LD5（PD14，红） |
| `-Y` | `Y < -500 mg`（退出 `-350 mg`） | LD6（PD15，蓝） |
| `FLAT` | X/Y 都在阈值内（平放/静止） | 全灭 |

- **迟滞**：进入用 500 mg、退出用 350 mg，避免在临界角度附近灯来回跳。
- **闪亮**：方向有效期间对应任务每 150 ms 翻转一次（约 3.3 Hz）；方向失效后在 50 ms 内熄灭。
- Z 轴只参与合加速度 `|a|` 计算与自由落体/超阈值判断，不单独占用 LED（4 个方向对应 4 颗灯）。

### 1.4 串口输出与命令

数据行（5 Hz，与实验四监测软件兼容）：

```
09:00:01  X=-0007 Y=-0005 Z=+0980 mg |a|= 980 mg FLAT
09:00:03  X=+0902 Y=+0012 Z=-0031 mg |a|= 902 mg +X
09:00:07  X=+0005 Y=-0899 Z=+0008 mg |a|= 899 mg -Y
```

- 结尾方向字段：`+X / -X / +Y / -Y / FLAT`，与 LED 控制信号完全一致；
- `[EVT]`：自由落体（连续 5 帧 `|a|<300 mg`）、超阈值（单轴 `>1.5 g`）；
- `[STAT]`：每 10 s 一行，`drdy / rx / err / drop / heap`，可核对 100 Hz 采样与堆余量；
- 命令（与实验四一致）：

| 发送 | 作用 | 回显 |
|---|---|---|
| `$0,1,251205,153000*` | 设置 RTC 为 2025-12-05 15:30:00 | `[RX] …` + `[RTC] 2025-12-05 15:30:00` |
| `$0,5,0*` | 关闭数据流（每秒只打印时间） | `[CMD] stream OFF` |
| `$0,5,1*` | 打开数据流 | `[CMD] stream ON` |

---

## 二、硬件连接（板载，无需外部接线）

| 信号 | STM32 引脚 | 外设配置 | 说明 |
|---|---|---|---|
| SPI1_SCK | PA5 | AF5 推挽，Very High | LIS3DSH SPC |
| SPI1_MISO | PA6 | AF5 推挽 | LIS3DSH SDO |
| SPI1_MOSI | PA7 | AF5 推挽 | LIS3DSH SDI |
| LIS3DSH_CS | **PE3** | GPIO 输出，上电置高 | 片选，低电平有效 |
| LIS3DSH_INT1 | **PE0** | EXTI0 上升沿，下拉 | DRDY 数据就绪中断 |
| USART2_TX | PA2 | AF7 | 接 USB-TTL 模块 RXD |
| USART2_RX | PA3 | AF7 | 接 USB-TTL 模块 TXD |
| LD3 / LD4 / LD5 / LD6 | PD13 / PD12 / PD14 / PD15 | 推挽输出 | 4 个方向指示灯 |

串口线只接 **RXD、TXD、GND** 三根（红线不接）：模块 RXD→PA2，TXD→PA3，GND→GND。

> EXTI0 被 LIS3DSH INT1（PE0）占用，因此板载 B1（PA0）不再配置外部中断；
> 本工程不需要按键，数据流开关通过串口命令完成。

---

## 三、CubeMX 关键配置

| 项目 | 设置 |
|---|---|
| MCU | STM32F407VGTx（STM32F407G-DISC1），LQFP100 |
| 时钟 | HSE 8 MHz，PLL M=8/N=336/P=2/Q=7 → SYSCLK **168 MHz**，APB1=42 MHz，APB2=84 MHz |
| SPI1 | Master，Full-Duplex，8 bit，MSB first，Mode 0，NSS 软件，预分频 16 → **5.25 MHz** |
| USART2 | 9600 bps，8 数据位，1 停止位，无校验，开中断 |
| RTC | LSI 32 kHz，异步 127 / 同步 249 |
| EXTI | PE0→EXTI0，上升沿，抢占优先级 5 |
| NVIC | USART2 抢占 5；`configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY=5`（两者相等，可用 `...FromISR()`） |
| FreeRTOS | **CMSIS-RTOS V1 接口**，`heap_4`，`configTICK_RATE_HZ=1000`，`configMAX_PRIORITIES=32`，`configUSE_PREEMPTION=1`，堆 `configTOTAL_HEAP_SIZE=30720` |
| 工程 | MDK-ARM V5，栈 0x800，堆 0x200 |

`.ioc` 中的任务行（CubeMX `Tasks and Queues` 页）等价于：

```
LED1_Task, -2, 128, StartLED1Task   → osPriorityLow        (FreeRTOS 8)
LED2_Task, -2, 128, StartLED2Task
LED3_Task, -2, 128, StartLED3Task
LED4_Task, -2, 128, StartLED4Task
Sensor_Task, 0, 256, StartSensorTask → osPriorityNormal     (FreeRTOS 24)
Uart_Task, -1, 384, StartUartTask    → osPriorityBelowNormal(FreeRTOS 16)
```

> **关于 CMSIS-RTOS 版本**：课程 PPT 推荐新工程选 CMSIS-RTOS V2，但 CubeMX 6.15 的
> F4 固件包（FW_F4 V1.28.0）对应的 FreeRTOS IP 只提供 `CMSIS_V1` 模式，
> 因此本工程使用 V1 接口（`osThreadCreate / osDelay / osThreadDef`）。
> 内核本身仍是 FreeRTOS 10.3.1，队列、事件组、互斥量、任务通知等原生 API 均可直接调用，
> 本工程的队列/互斥量就是用原生 API 写的。

### 3.1 时基说明（SysTick 复用）

CubeMX 生成的 `SysTick_Handler()` 是空的，而 `FreeRTOSConfig.h` 又特意注释掉了
`#define xPortSysTickHandler SysTick_Handler`。本工程在 `stm32f4xx_it.c` 的
`USER CODE SysTick_IRQn 0` 中补上：

```c
extern void xPortSysTickHandler(void);
HAL_IncTick();                                  /* HAL 时基：uwTick++ */
if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
{
    xPortSysTickHandler();                      /* FreeRTOS 心跳：推进节拍 */
}
```

- 调度器启动前 `HAL_Init()` 已经打开 SysTick，此时**不能**调用内核节拍函数
  （任务链表还没初始化），所以用 `xTaskGetSchedulerState()` 保护；
- 两者都是 1 kHz，共用一次 SysTick 中断即可；不需要额外占用 TIM6。
- 如果希望完全分离，可在 CubeMX 里把 `SYS → Timebase Source` 改为 TIM6，
  再把上面的 `HAL_IncTick()` 去掉、只保留 `xPortSysTickHandler()`。

### 3.2 LIS3DSH 寄存器配置（±2 g，与实验四一致）

| 寄存器 | 地址 | 写入值 | 含义 |
|---|---|---|---|
| `CTRL_REG5` | 0x24 | `0x00` | ±2 g，抗混叠滤波 800 Hz，4 线 SPI |
| `CTRL_REG4` | 0x20 | `0x67` | ODR=100 Hz，BDU 锁存，X/Y/Z 使能 |
| `CTRL_REG3` | 0x23 | `0xF8` | DRDY→INT1，高有效，脉冲方式 |
| `OUT_X_L`… | 0x28~0x2D | — | 逐字节读 6 字节，`mg = raw × 6 / 100`（0.06 mg/LSB） |

---

## 四、目录结构

```
Exp5_FreeRTOS_MEMS/
├─ Exp5_FreeRTOS_MEMS.ioc        CubeMX 工程（SPI1 / USART2 / RTC / EXTI0 / FreeRTOS 6 任务）
├─ Core/
│  ├─ Inc/  main.h  gpio.h  spi.h  usart.h  rtc.h
│  │        FreeRTOSConfig.h  stm32f4xx_it.h  stm32f4xx_hal_conf.h
│  └─ Src/  main.c               HAL 初始化 + RTC 初值 + 启动调度器
│           freertos.c           ★ 任务函数 + LIS3DSH 驱动 + 方向判决 + 串口协议
│           stm32f4xx_it.c       ★ SysTick 同时驱动 HAL 与 FreeRTOS
│           spi.c  usart.c  rtc.c  gpio.c          ← CubeMX 生成
├─ Middlewares/Third_Party/FreeRTOS/
│  ├─ Source/                    内核 + CMSIS_RTOS(V1) 封装
│  └─ portable/RVDS/ARM_CM4F/    Cortex-M4F 移植层；MemMang/heap_4.c
├─ Drivers/                      CMSIS + STM32F4xx HAL（CubeF4 V1.28.0）
├─ MDK-ARM/
│  ├─ Exp5_FreeRTOS_MEMS.uvprojx
│  └─ Exp5_FreeRTOS_MEMS/        .axf / .hex / .bin / .map
├─ tools/serial_monitor.py       配套图形化串口监测软件（实验五版）
├─ tools/serial_log.py           命令行 CSV 记录脚本（可选）
├─ docs/工程详解.md               FreeRTOS 任务设计与代码走读
└─ gen.txt                       CubeMX 命令行重新生成脚本
```

> **所有用户代码都在 `USER CODE` 区**：`freertos.c` 的 Includes / PTD / PD / Variables /
> FunctionPrototypes / 各任务函数 / Application，`main.c` 的 `USER CODE 2`，
> `stm32f4xx_it.c` 的 `USER CODE SysTick_IRQn 0`。CubeMX 重新生成时原样保留。

---

## 五、编译与烧录

1. Keil 打开 `MDK-ARM/Exp5_FreeRTOS_MEMS.uvprojx`，`F7` 编译。
   当前结果：**0 Error / 0 Warning**，Code=24 316 B，RO=1 392 B，RW=176 B，ZI=34 936 B。
2. 烧录三选一：
   - 把 `MDK-ARM/Exp5_FreeRTOS_MEMS/Exp5_FreeRTOS_MEMS.bin` 拖到 `DIS_F407VG` 盘（DAPLink）；
   - Keil `F8`（Options→Debug 选 ST-Link Debugger，Port: SW）；
   - STM32CubeProgrammer 下载 `.hex`。
3. 串口：USB-TTL 9600-8-N-1，接 PA2/PA3/GND；上电后应看到横幅、`[OK] LIS3DSH ready` 与数据行。

> `.bin` 由 `fromelf --bin` 生成；重新编译后可执行：
> `D:\EmbeddedLab\Keil_v5\ARM\ARMCC\bin\fromelf.exe --bin -o MDK-ARM/Exp5_FreeRTOS_MEMS/Exp5_FreeRTOS_MEMS.bin MDK-ARM/Exp5_FreeRTOS_MEMS/Exp5_FreeRTOS_MEMS.axf`

### 5.1 用 CubeMX 重新生成（慎用）

```bat
cd /d D:\CubeMx\jre\bin
java -jar D:\CubeMx\STM32CubeMX.exe -q D:\EmbeddedLab\Projects\Exp5_FreeRTOS_MEMS\gen.txt
```

`gen.txt` 内容为 `config load Exp5_FreeRTOS_MEMS.ioc` / `project generate` / `exit`。
重新生成后请检查：

1. `freertos.c` 的 6 个任务名、优先级（Low/Normal/BelowNormal）是否仍正确；
2. `FreeRTOSConfig.h` 的 `configMAX_PRIORITIES=32`、`configTOTAL_HEAP_SIZE=30720`；
3. `stm32f4xx_it.c` 的 SysTick 用户代码是否保留；
4. 若 CubeMX 把 `configUSE_PORT_OPTIMISED_TASK_SELECTION` 改回 1，确认 `configMAX_PRIORITIES<=32`。

---

## 六、上电后的串口输出

```
** Experiment 5: FreeRTOS + LIS3DSH **
FreeRTOS 10.3.1 (CMSIS-RTOS V1), heap_4, tick=1 kHz
Tasks: LED1..4(Low) Sensor(Normal) UART(BelowNormal)
SPI1 PA5/PA6/PA7 CS=PE3 INT1=PE0; USART2 9600-8-N-1
[OK] LIS3DSH ready: 100 Hz, +-2 g

09:00:01  X=-0007 Y=-0005 Z=+0980 mg |a|= 980 mg FLAT
09:00:01  X=-0006 Y=-0005 Z=+0981 mg |a|= 981 mg FLAT
...
09:00:05  X=+0896 Y=+0010 Z=+0020 mg |a|= 896 mg +X
...
[STAT] drdy=1002 rx=0 err=0 drop=0 heap=29320
```



- 静止平放：`Z≈+1000 mg`，`|a|≈1000 mg`，方向 `FLAT`，4 灯全灭；
- 绕 X 轴前后倾斜：`+X/-X` 切换，LD3/LD4 对应闪亮；
- 绕 Y 轴左右倾斜：`+Y/-Y` 切换，LD5/LD6 对应闪亮；
- 自由落体：`[EVT] FREE-FALL`；用力晃动：`[EVT] HIGH-G`；
- 每 10 s 的 `[STAT]`：`drdy` 每秒增加约 100，`heap` 应稳定在 29 KB 左右。

### 6.1 上板测试步骤（对照实验报告"测试过程及结果"）

| # | 操作 | 预期现象 | 判据 |
|---|---|---|---|
| 1 | 上电，串口助手 9600-8-N-1 打开 | 横幅完整，`[OK] LIS3DSH ready: 100 Hz, +-2 g` | SPI 链路与芯片工作正常 |
| 2 | 静止平放观察数据行 | `Z≈+1000 mg`、`|a|≈1000 mg`、方向 `FLAT`，4 灯灭 | 三轴换算与方向判决正确 |
| 3 | 板子向前倾（X 轴） | 方向 `+X`/`-X`，LD3 或 LD4 闪亮 | 方向→LED 映射正确 |
| 4 | 板子向左/右倾（Y 轴） | 方向 `+Y`/`-Y`，LD5 或 LD6 闪亮 | 4 个方向均有效 |
| 5 | 观察 4 颗灯 | 任一时刻只有当前方向对应的灯闪亮，其余熄灭 | `g_dir` 判决与任务切换正确 |
| 6 | 看每 10 s 的 `[STAT]` | `drdy` 每秒增加约 100，`drop=0`，`heap` 稳定 | FreeRTOS 节拍、队列与堆正常 |
| 7 | 松手让板子自由下落（落在软垫上） | `[EVT] FREE-FALL` | 事件检测有效 |
| 8 | 快速晃动板子 | `[EVT] HIGH-G` | 阈值检测有效 |
| 9 | 发送 `$0,1,251205,153000*` | `[RX]` + `[RTC] updated`，随后时间戳改变 | 命令解析与 RTC 更新正确 |
| 10 | 发送 `$0,5,0*` / `$0,5,1*` | `[CMD] stream OFF/ON`，数据行停/续 | 命令控制数据流有效 |
| 11 | 用上位机观察 | 波形、方向卡片、9 项判定自动打勾 | 上位机与固件协议一致 |

若第 1 步失败：先查 PE3 片选、PA5/6/7 是否被别的功能占用、杜邦线/板子是否虚焊；
串口乱码：确认 9600-8-N-1、TX/RX 交叉、共地。

---

## 七、配套串口监测软件

`tools/serial_monitor.py` 是在实验四监测软件基础上升级的实验五版本（纯 Python + tkinter，
除 pyserial 外无第三方依赖）。

| 区域 | 内容 |
|---|---|
| 状态卡片 | RTC 时间、合加速度 \|a\|、**方向 / 指示灯**、DRDY 中断频率 |
| 实时波形 | X/Y/Z + \|a\| 四线滚动显示（最近 50 s，±2 g） |
| 实验要求自动判定 | 9 项随数据自动打勾：自检、5 Hz 数据流、静止 1 g、方向改变、**四个方向均出现**、100 Hz、事件、命令、无错误 |
| 事件日志 | FREE-FALL / HIGH-G / 改时间 / 命令回显 / 统计行，按类型着色 |
| 命令面板 | 一键改 RTC（`$0,1,...*`）、开关数据流（`$0,5,x*`）、自定义帧 |
| CSV 记录 | 一键开始/停止，自动写到程序目录 `logs/exp5_日期_时间.csv` |

使用：

```bat
python tools/serial_monitor.py            :: 自动选 USB-TTL 口并连接
python tools/serial_monitor.py -p COM18   :: 指定串口
python tools/serial_monitor.py --demo     :: 无硬件演示（会循环 +X/-X/+Y/-Y/FLAT）
```

- 自动选口时优先选 Prolific / CH340 / CP210x，跳过 ST-Link 虚拟串口；
- `serial_log.py` 可把数据行直接存 CSV：`python tools/serial_log.py --port COM5 --out exp5_data.csv`，
  列为 `time_rtc, x_mg, y_mg, z_mg, mag_mg, axis`，可直接导入 Excel/Matlab；
- 两个脚本共用同一套数据行格式，与本工程 `freertos.c` 的输出一致。

---

## 八、与实验四的衔接

| 实验四（裸机） | 实验五（FreeRTOS） |
|---|---|
| 主循环 `while(1)` 轮询采样、打印、命令 | 拆成 6 个任务，由内核按优先级调度 |
| 全局变量在主循环与中断间共享 | 全局方向 `g_dir` + 队列传递样本 + 互斥量保护打印 |
| `HAL_Delay`/阻塞延时 | `osDelay`，延时期间让出 CPU |
| 方向只在上位机由三轴推算 | 固件内判决方向并直接驱动 4 颗方向灯 |
| LIS3DSH 驱动写在 `main.c` | 原样移植到 `freertos.c` 的 `Application` 区，函数名/寄存器配置不变 |

保留的公共部分：168 MHz 时钟树、SPI1（Mode 0，5.25 MHz）、USART2（9600-8-N-1）、
RTC（LSI）、PE3 软件片选、PE0 INT1 中断、`$0,1/$0,5` 命令帧格式。

---

## 九、常见问题

| 现象 | 原因 / 处理 |
|---|---|
| 编译报 `configUSE_PORT_OPTIMISED_TASK_SELECTION can only be set to 1 when configMAX_PRIORITIES <= 32` | `configMAX_PRIORITIES` 改回 32（本工程任务优先级 8/16/24 都在范围内） |
| 程序停在 `vApplicationStackOverflowHook` | 某任务栈不足；本工程 LED=128、Sensor=256、UART=384 字，若加功能按需加大 |
| 程序停在 `vApplicationMallocFailedHook` | `configTOTAL_HEAP_SIZE` 不够；本工程 30 720 B，可查看 `[STAT] heap=` |
| 串口没有数据 | 确认 `[OK]` 是否打印；检查 USART2 接线、9600-8-N-1；用 `$0,5,1*` 确认数据流已开 |
| 4 颗灯都不亮 | 平放时方向为 `FLAT` 属正常；倾斜板子观察对应灯；检查 PD12~PD15 |
| 灯常亮不闪 | 检查对应 LED 任务是否在运行（`[STAT]` 是否持续）、`osDelay(150)` 是否被改成阻塞调用 |
| 时间戳一直是 09:00:0x | RTC 初值在 `main.c` 的 USER CODE 2 设置；用 `$0,1,...*` 可在线修改 |
| 重新生成后用户代码消失 | 只把代码写在 `USER CODE` 区内；`freertos.c` 的驱动/协议放在 `USER CODE Application` 区 |

---

## 十、许可

本项目采用 **MIT License**，详见 [LICENSE](LICENSE)。
`Drivers/` 下的 CMSIS 与 STM32F4xx HAL 驱动由 ARM / STMicroelectronics 提供，
`Middlewares/Third_Party/FreeRTOS/` 由 Real Time Engineers Ltd / AWS 提供，
遵循其原始许可，详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
