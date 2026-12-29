# Anemoia-ESP32 板级移植

来源：[Shim06/Anemoia-ESP32](https://github.com/Shim06/Anemoia-ESP32)，固定版本 `0cfa4b5a265e761a60a5aa662e5921a88f10f557`，GPL-3.0，许可证见 [LICENSE](LICENSE)。

本固件完整采用该版本的 CPU6502、扫描线 PPU2C02、APU2A03 和 Mapper 0。工程仅保留 Anemoia 模拟器核心。当前只编译 Mapper 0，以满足唯一内嵌测试 ROM 的需求；上游其他 Mapper、SD 浏览、存档和复合视频功能未引入。

平台适配：

- `cartridge.cpp` 使用构建时嵌入的只读 iNES 数据，交给上游 Mapper 0 的 FLASH 页表路径；CHR RAM 在卸载时释放。
- 去除 Arduino、SD、TFT_eSPI 依赖和未使用的存档方法，保留 CPU / PPU / APU 模拟算法。
- PPU 每 8 行的 RGB565 回调汇总为 256×240 原始帧，不缩放、不交换字节、不启用 FRAMESKIP。UI 每两模拟帧发布一次，核心每帧仍渲染全部扫描线。
- APU 按上游方式在独立核心运行，生成 44.1 kHz PCM；每 128 帧双声道中取一份相同声道，交给 BSP ES8311 单声道输出。移除上游旧版 I2S 写入，只替换输出接口。音量由板载 codec 控制。
- APU 时钟与 CPU 寄存器写入通过互斥锁同步；暂停、复位和退出先等待音频线程停止访问核心，避免关闭 codec 或释放内存时仍有写入。
- PPU `transferScroll` 的重复赋值改为等价的单次赋值，消除 GCC `sequence-point` 编译错误。
- ESP32 核心按上游方向启用 O3、循环展开、跳转表及 LTO 优化；保留 IRAM / DRAM / DMA 属性。核心状态放内部 RAM，完整图像放 PSRAM。
- 源码统一 TAB 缩进。

`tests/nes/anemoia.cpp` 覆盖 CPU/RAM、串行手柄、脉冲 APU、反复加载与释放、复位、无效 ROM；传入本地 ROM 时额外运行 600 帧，按 Start，并验证画面及非零 PCM。

验证记录：离线核心、ROM 嵌入、通用触控测试及桌面多指/音量/暂停回归通过；本地 ROM 的 600 帧测试在 AddressSanitizer / UndefinedBehaviorSanitizer 下通过。实机带声音约 50～52 模拟帧/秒，显示发布约 25～26 帧/秒；暂停/继续、复位、卸载/重载后均恢复 PCM 输出。最终固件已关闭自动测试，开机进入桌面。
