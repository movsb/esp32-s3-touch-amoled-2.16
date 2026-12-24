# 音频应用 · VU 表与分频柱状频谱

整合固件使用板载 ES7210 麦克风输入，通过桌面进入 Spectrum、VU Dial 或 VU Bars。GPIO18 返回桌面，后台一分钟后回收音频任务和界面；重新打开恢复默认设置。编译与烧录参见[工程说明](../README.md)。

## 实时频谱页

新版默认进入 **FFT** 页。点击左下角按钮循环 **FFT → DIAL → BARS → FFT**，可随时回到原来的 VU 表。频谱页始终实时更新，没有冻结操作；点击顶部也不切换 DRUM / BASS / FULL，频谱始终读取全频输入。

16 根独立柱子从左到右显示以下频段的总能量，单位 Hz：

`32–45 / 45–63 / 63–90 / 90–125 / 125–180 / 180–250 / 250–355 / 355–500 / 500–710 / 710–1000 / 1000–1400 / 1400–2000 / 2000–2800 / 2800–4000 / 4000–5600 / 5600–8000`

频谱页的 **COLOR** 切换配色，**+12 dB** 调节显示增益，**FAST / VU / SLOW** 调节各柱起跳与回落，时间常数分别为 20 / 100 ms、45 / 140 ms、150 / 350 ms。频谱增益与响应速度独立保存于本次运行，不会改动旧 VU 页的参数；配色共用。低于 −48 dB 的柱子停在底部，不显示峰值保持线。

使用 22.05 kHz 单声道音频、2048 点 Hann 窗 FFT，每 512 个新采样更新一次频谱：窗口约 93 ms，频谱帧间隔约 23 ms，原始频率分辨率约 10.8 Hz。各柱合计对应频段的频谱功率，补偿 Hann 窗能量，再按 RMS 换算成 dBFS。它不是每个频段只取一个采样点；窄低频频段的分辨率受窗口长度限制。切回旧 VU 页时关闭 FFT 计算，保留原有采样、节奏计算与刷新方式。

## 混合配色

COLOR 按钮循环切换 10 套配色，默认 **AURORA 极光**。每套由四个颜色节点沿频率方向平滑混合，柱内再加入邻近色与亮度渐变，空柱轨道和 LOW / MID / HIGH 标签也随配色轻微着色。频谱底部显示当前配色名。

| 名称 | 配色 | 模拟预览 |
|---|---|---|
| GOLD | 暖金、蜜桃、淡紫、冰蓝 | [预览](images/audio/previews/gold.png) |
| MINT | 薄荷、青蓝、浅蓝、丁香紫 | [预览](images/audio/previews/mint.png) |
| ICE | 冰蓝、浅青、蓝紫、淡紫 | [预览](images/audio/previews/ice.png) |
| AURORA | 绿、青、靛蓝、紫 | [预览](images/audio/previews/aurora.png) |
| NEON | 电青、蓝、紫、玫红 | [预览](images/audio/previews/neon.png) |
| SUNSET | 金黄、橙、珊瑚粉、柔紫 | [预览](images/audio/previews/sunset.png) |
| LAGOON | 海绿、碧青、海蓝、蓝紫 | [预览](images/audio/previews/lagoon.png) |
| CANDY | 樱粉、丁香紫、浅蓝、薄荷 | [预览](images/audio/previews/candy.png) |
| EMBER | 奶油黄、琥珀、橙、玫红 | [预览](images/audio/previews/ember.png) |
| PRISM | 香槟、浅绿、天蓝、淡紫 | [预览](images/audio/previews/prism.png) |

## 界面预览

以下由实际 LVGL 界面代码在电脑上渲染，使用模拟电平，不是实机照片。

![16 段频谱，模拟电平](images/audio/preview-spectrum.png)

![暖金指针](images/audio/preview.png)

![薄荷绿灯柱](images/audio/preview-bars.png)

## 鼓点优先

默认 **DRUM**：同时检查全频和约 **45–150 Hz** 低频的突然起音，取两者较强的鼓点包络，让军鼓等中高频敲击也能响应。包络与近期较慢的背景功率比较；90 ms 的触发间隔与重新就绪条件减少重复抖动。触发后的脉冲按 80 ms 时间常数回落。

鼓点支路以完整强度保留；另加 0.4 倍低音和 0.2 倍全频振幅作为托底。三条包络按平方和开根号合成：`sqrt(drum² + (0.4 × bass)² + (0.2 × full)²)`，再转成 dB。没有贝斯时不会衰减单独的鼓点；没有鼓点时仍能跟随音乐电平。各路都安静时才回到底部，不添加人为摆动。

内部电平下限为 −96 dB，显示下限为 −48 dB。弱信号会保留到显示增益和表针平滑之后再裁到显示范围，避免“先裁掉、再加增益”造成高灵敏度也无效。

默认 **BEAT** 起跳／回落时间常数为 **20／100 ms**，比之前 FAST 的 8／65 ms 稍缓。DRUM 没有 BASS 的额外 +6 dB 补偿，默认底部增益仍为 +12 dB；也可用 VU / SLOW 进一步放慢。

点击顶部状态循环切换 **DRUM → BASS → FULL → DRUM**。切换会恢复实时读数，并清除旧的表针／峰值响应。DRUM 显示的是混合后的相对节奏强度（HIT LEVEL），不是全频 RMS。三种模式均保留输入削波提示与局部刷新优化。

这是对敲击起音的启发式检测，不是鼓声分离或自动节拍识别。新的贝斯音符、人声起音、碰撞等具有相似瞬态的声音仍可能触发，弱鼓点被其他声音掩盖时也可能漏检；全频托底仍提供读数。

## 低音与全频模式

**BASS**：用连续的二阶高通与二阶低通滤波，重点读取约 **40–200 Hz** 的低音，另外加入 **+6 dB 显示补偿**，让底鼓和贝斯更明显。该补偿与底部显示增益相加，不改变录音电路的硬件增益。

继续点击顶部可切换到 **FULL / LIVE** 全频拾音，再点回 DRUM。各条滤波路径持续运行。输入削波提示始终检查原始麦克风数据。

BASS 模式的数字是所选频段经过显示增益后的相对电平；FULL 模式保留原来的全频直流过滤路径。它不是自动识别鼓点的节拍器，音源和麦克风需要能实际播放、采集到低音。

## 显示与操作

- **FFT / DIAL / BARS**：切换实时分频柱状频谱、平滑指针和弧形灯柱。显示量程 −48～0 dB，低于 −48 时主读数与 PEAK 数字固定为 −48.0，指针／灯柱停在下限；高于下限后正常更新。该下限只作用于显示，不提前丢弃原始弱信号。
- **COLOR**：暖金、薄荷绿、冰蓝三种配色，接近满刻度的区域为红色。
- **+12 dB**：循环切换显示增益 0 / 12 / 24 / 36 dB，适应不同音量和摆放距离。麦克风硬件增益固定为 24 dB。
- **BEAT / FAST**：DRUM 模式循环切换 BEAT / VU / SLOW，默认 BEAT；BASS / FULL 模式循环切换 FAST / VU / SLOW。三档起跳／回落时间常数分别为 8 / 65 ms、45 / 140 ms、150 / 350 ms。
- **轻触 VU 表盘**：冻结／恢复读数。频谱页不冻结。采音继续运行，输入削波提示仍然有效。
- **PEAK**：底部数字显示峰值，外圈峰值标记已移除。FAST 档保持 120 ms、按 90 dB/s 回落；VU 档为 400 ms、36 dB/s；SLOW 档为 1.2 秒、12 dB/s。
- **INPUT CLIP**：原始输入接近 ADC 满幅，提示保持 1 秒。减小显示增益不能修复已经削波的输入，应拉远声源或降低硬件增益。
- **PWR 短按**：请求关闭主供电。接入 USB 时若不能断电，提示后恢复显示。

22.05 kHz / 16 bit 单声道采样，约 10 ms 一帧，界面每 20 ms 更新。两次界面更新之间的 RMS 最大值和采样峰值会暂存，避免短鼓点被后续帧覆盖。RMS 在直流偏置过滤后计算；数字和峰值包含所选显示增益。这是相对电平表，未经声压校准，不能作为 dB SPL 噪声计。响应为可调指数平滑，并非经过标准认证的模拟 VU 表。设置仅在本次运行有效。听音乐先用默认 DRUM、BEAT 和 +12 dB；如果指针长期顶满，应降低显示增益，让节奏有摆动空间。

鼓点、低音与全频电平并行计算，峰值与短时 RMS 分别暂存，避免界面更新之间丢失短音。所有声音仅在内存中实时处理，不保存录音、不联网、不播放声音。这里按“听筒听音”为麦克风拾音实现。

## 刷新方式

屏幕使用 PSRAM 中的两个 480 行绘制缓冲，仍只传输需要更新的区域。SPI DMA 分段上限为 8 行，限制临时内部内存占用；同一个区域的分段传输保持片选连续。指针使用独立的 LVGL 线对象，只重画新旧位置覆盖的区域；指针模式的外圈刻度固定亮度，灯柱模式仍显示动态亮度。

[官方原理图](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-2.16/ESP32-S3-Touch-AMOLED-2.16-Schematic.pdf)的 LCD_TE 信号仅引到测试点，没有连接 MCU GPIO。因此以上措施用于减少分块刷新和传输耗时，不等同于硬件垂直同步，不能保证完全消除物理屏幕撕裂。界面创建和电源提示使用 adapter 的阻塞锁，避免与 LVGL 刷屏并行；亮度在刷屏线程启动前设置。USB 串口已开启启动日志输出。

## 验证

离线信号处理测试（macOS）：

```bash
c++ -std=c++20 -Wall -Wextra -Werror \
	-isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1" \
	-Imain/apps/audio tests/audio/levels.cpp -o /tmp/aurora-levels-test
/tmp/aurora-levels-test
```

覆盖静音、已知正弦 RMS、直流偏置过滤、负满幅削波、响应快慢、峰值保持与衰减、增益饱和、连续鼓点的快速回弹，以及低音通带、1 kHz / 4 kHz 抑制、10 Hz 次声抑制、低音与强中高频混合输入和频段选择。

上板后检查：安静环境下表针回落；拍手使峰值标记快速抬升；四个按钮和冻结操作有效；PWR 可关机。实测拾音效果与板载麦克风通道、电路和环境有关，必要时调整灵敏度。

界面局部刷新测试（macOS，复用本工程 LVGL）：

```bash
cmake -S tests/audio/ui_preview -B /tmp/aurora-ui-test -G Ninja \
	-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build /tmp/aurora-ui-test -j 8
/tmp/aurora-ui-test/preview
```

测试使用模拟电平调用实际界面代码，比较局部指针刷新与强制表盘重画的传输像素量，并校验连续 120 帧的局部刷新与完整重画逐像素一致。它验证绘制结果，不模拟面板扫描时序。预览生成到 `/tmp/aurora-dial.ppm` 和 `/tmp/aurora-bars.ppm`。

鼓点检测测试（macOS）：

```bash
c++ -std=c++20 -Wall -Wextra -Werror \
	-isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1" \
	-Imain/apps/audio tests/audio/drums.cpp -o /tmp/aurora-drums-test
/tmp/aurora-drums-test
```

覆盖无贝斯时的低／中／高频敲击、弱敲击、军鼓形态的宽带噪声、鼓点不衰减、全频托底、弱信号增益、持续低音托底、拍间回落、静音、渐强低音与模式选择。界面测试另外覆盖 DRUM / BASS / FULL 三态切换。

频谱分析测试（macOS）：

```bash
c++ -std=c++20 -Wall -Wextra -Werror \
	-isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1" \
	-Imain/apps/audio tests/audio/spectrum.cpp -o /tmp/aurora-spectrum-test
/tmp/aurora-spectrum-test
```

覆盖 16 个频段各自的单音归属、非整数频点 RMS 标定、双音、弱信号、直流抑制、静音和 FFT 重叠更新。界面测试同时检查 FFT / DIAL / BARS 切换，以及连续 60 帧频谱局部刷新与完整重画逐像素一致。
