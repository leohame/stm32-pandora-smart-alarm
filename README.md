# Pandora STM32L475 智能倾斜防赖床闹钟

基于 **正点原子 / RT-Thread 潘多拉（Pandora V2.4）`STM32L475VET6`** IoT 开发板的智能闹钟项目，集成：

- **4 组独立闹钟 & 多种循环规则**：每天、固定星期（周一~周日任意组合）、每隔 X 天无限周期循环，全部持久化保存于片上 RTC 备份寄存器（`RTC_BKP_DR0..DR10`）。
- **防赖床随机倾斜解锁 + 错倾惩罚**：通过 `ICM-20608` 六轴 IMU 与互补滤波解算倾角，响铃时按 LCD 中文大字指引完成随机方向倾斜解锁；倾错方向自动触发次数 `+1` 惩罚，解锁后按当前时段展示对应中文问候（早安 / 中午好 / 下午好 / 晚上好 / 晚安）。
- **倒计时 & 秒表计时**：支持后台持续运行、秒表 3 组计次；倒计时结束自动共用闹钟震动/蜂鸣/倾斜解锁逻辑。
- **多模态执行器**：板载 `TC214B` 直流震动电机（20 kHz PWM）、外接 `PD12` 50 Hz 舵机接口、有源/无源（2.7 kHz LPTIM1）蜂鸣器与 RGB 指示灯。
- **双通道远程控制**：
  - **板载 Wi-Fi（AP6181 + RT-Thread 4.0.1 + lwIP）**：默认开启 SoftAP 热点 `Pandora-Alarm`（密码 `12345678`），内置 Apple 亮色极简风 Web 控制台（`http://192.168.169.1`），支持手机端调时间、多闹钟、倒计时/秒表与 2.4 GHz 路由器切换；
  - **USB 虚拟串口（`COM10`, `115200 8N1`）**：配套浏览器 WebSerial 页面（`pc_control/alarm_console.html`）与 PowerShell WinForms 桌面工具（`pc_control/Start_AlarmRemote.bat`）。

## 目录结构

- `firmware_wifi/`：完整版主固件工程（RT-Thread + AP6181 Wi-Fi + lwIP Web Server + 全部闹钟/计时/LCD/IMU 功能）
- `firmware/`：早期纯裸机版固件（不含 Wi-Fi，作基础备份参考）
- `pc_control/`：电脑端 USB 串口遥控网页与桌面工具
- `docs/`：硬件原理图 `Pandora_STM32L4_Board_V2.4_SCH.pdf` 与芯片数据手册 `STM32L475xxDataSheet.pdf`
- `使用说明书.md`：完整硬件引脚表、按键组合说明、Wi-Fi/串口通信协议及编译烧录指南

## 快速构建与烧录

```powershell
cd firmware_wifi
C:\TDM-GCC-64\bin\make.exe -j4
STM32_Programmer_CLI.exe -c port=SWD -w build/pandora_alarm_wifi.bin 0x08000000 -v -rst
```

详细操作说明见 [使用说明书.md](使用说明书.md)。
