# AURORA 桌面 · ESP32-S3-Touch-AMOLED-2.16

独立 Wi-Fi 版，应用使用 C++20。ESP32-S3 通过 HTTPS 访问 OpenAI，使用微雪 BSP 和 LVGL 9 显示 Codex 各时间窗口的已用百分比和重置时间。默认北京时间（UTC+8），每 120 秒刷新，达到 90% 变红。USB 只用于烧录或供电。无需运行 Python 服务，也无需复制电脑上的登录文件。

## 目录结构

- `main/main.cpp`：固件启动入口。
- `main/system/`：桌面与应用生命周期、GPIO18、电源和显示驱动适配。
- `main/apps/codex/`：额度查询、账号授权、配网与 Codex 界面。
- `main/apps/audio/`：采音、VU、FFT、配色与音频界面。
- `main/apps/wifi/`：WiFi 扫描、覆盖检测、信号统计与界面。
- `main/apps/sand/`：重力沙盒、细沙模拟与 QMI8658 加速度读取。
- `main/apps/hourglass/`：电子沙漏、稳定翻转识别与单调时钟计时。
- `main/apps/snake/`：按键步进贪吃蛇、红色食物与蛇头变白胜利。
- `main/apps/nes/`：Anemoia CPU/PPU/APU、内嵌 Mapper 0 ROM 与多点按键。
- `tests/codex/`、`tests/audio/`、`tests/wifi/`、`tests/sand/`、`tests/hourglass/`、`tests/snake/`、`tests/desktop_preview/`：各模块测试与实际 LVGL 渲染测试。
- `docs/`：音频使用说明与界面预览。

## 桌面与应用切换

桌面使用纯黑背景，无顶部标识、底部按键提示、屏幕内边距、壁纸、渐变和图标阴影。图标为保留圆角的正方形，名称在图标下方居中，网格整体左右对称，各列等间距；按每行从左到右排满再换行，最后一行沿用第一列起点，不单独居中。桌面和全部应用统一使用屏幕最大内接安全正方形，内部 padding 为 0。安全区采用人工实屏测量结果，由 `main/system/safe_area.hpp` 的 `calibrated_size` 统一指定为 438×438；在 480×480 面板上居中，原点为 (21,21)，四边各留 21px，不再通过估算圆角半径推算。业务页面、图表、配网二维码和 WiFi 弹出列表均在此范围内布局；Screen Test 校准页直接使用完整屏幕，以便测量物理裁切边界。安全区内每行四个图标，网格按图标外框贴齐安全区左右边界，名称独立居中并限制在安全区内，不增加统一外边距；新增应用沿网格顺序接着排。根目录固件已整合十个桌面入口：**Codex** 额度表、**Spectrum** 实时频谱、**VU Dial** 指针表、**VU Bars** 灯柱表、**WiFi Test** 信号覆盖检测、**Screen Test** 屏幕安全区校准、**Sand** 重力沙盒、**Hourglass** 电子沙漏、**FC** 模拟器测试、**Snake** 贪吃蛇。开机先显示图标桌面，点图标进入应用；GPIO18 按键按下接地，启用内部上拉，稳定按下 35 ms 后返回桌面。按住不重复触发，在桌面按下保持桌面。PWR 仍用于关机，BOOT 保留配置清除用途。

返回桌面或进入其他应用时，立即暂停离开页面的定时器、采音、FFT 和额度查询。后台保留 **60 秒**，期间返回可复用已有任务和界面；超过 60 秒仍未返回，则安全结束后台任务、删除界面和定时器并释放缓冲。再次打开会重新初始化，音频配色、增益、速度和冻结状态恢复默认。前台应用不会因运行超过一分钟被回收。

三个音频入口共用一个采音引擎和界面：在 FFT／指针／灯柱之间切换只保留当前模式，离开整个音频应用一分钟后回收采音任务、FFT 分析缓冲和界面。FFT 大缓冲改为动态分配，可随应用回收；底层板级驱动句柄保留以便重建，不保留后台采音线程。音频应用原有的页内切换按钮仍可使用。

Codex 首次打开才创建查询任务并启动网络。退出一分钟后会停止配网网页、NTP 和 Wi-Fi，释放账号在内存中的令牌、响应缓冲及查询任务，Wi-Fi 和登录配置仍保存在 NVS。再次进入时重新连接。回收使用协作退出，若恰有 HTTPS 请求或令牌写入正在执行，允许其安全收尾后再释放资源，避免强制删除持锁任务或丢失刷新令牌。首次打开 Codex 时看到 Hold BOOT 提示，可按原手势清除配置。

显示沿用音频工程的全高双缓冲和局部刷新，SPI 单次传输限制为 8 行，TLS 分配使用 PSRAM，避免应用切换或联网时内部 DMA 内存不足造成残留。音频各模式、按键和配色见[音频应用说明](docs/audio.md)。

桌面切换测试与预览（macOS；使用模拟 GPIO、采音和电源，实际 LVGL 桌面及应用界面）：

```bash
cmake -S tests/desktop_preview -B /tmp/amoled-launcher-test -G Ninja \
	-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build /tmp/amoled-launcher-test -j 8
/tmp/amoled-launcher-test/desktop
/tmp/amoled-launcher-test/audio-preview/preview
```

覆盖十个应用循环进入／退出、GPIO18 消抖与返回桌面、后台音频界面停止读取、重复打开不重复创建采音、迟到的 Codex 结果保持隐藏，以及一分钟回收边界、前台保护、反复回收后重开和原有音频界面局部刷新。桌面预览输出到 `/tmp/amoled-desktop.ppm`，WiFi 模拟测量预览输出到 `/tmp/amoled-wifi.ppm`。桌面回归同时逐像素比较返回后的完整画面。另提供 `idf.py -DAURORA_DISPLAY_SELF_TEST=ON build` 诊断构建，在板上自动切换 Codex 与三个音频页面，实际等待后台一分钟后重新打开，整轮约 94 秒；发布前必须用 `idf.py -DAURORA_DISPLAY_SELF_TEST=OFF build` 关闭。USB 串口现已启用诊断日志。实际按键电平和画面观感仍需人工确认。


## FC 模拟器测试

桌面打开 **FC**，直接运行内嵌的唯一一个 `roms/smb.nes`，无 ROM 选择页面，不使用 SD 卡或网络。当前测试文件经用户授权从本地仓库复制，Git 忽略 ROM；重新克隆工程后需补回一个文件再构建。构建脚本拒绝多个 ROM、不支持的 Mapper、非 NTSC、无效头和截断文件。

当前固件完整采用 [Shim06/Anemoia-ESP32](https://github.com/Shim06/Anemoia-ESP32) 的 CPU、PPU、APU 和 Mapper 0，未混用其他模拟器核心。原始 256×240 RGB565 图像不缩放；APU 通过板载 ES8311 以 44.1 kHz、16 位单声道输出。当前只开放 **Mapper 0（NROM）** 测试 ROM。固定版本、适配范围与 GPL-3.0 许可证见 [Anemoia 说明](main/apps/nes/anemoia/README.md)。

- **方向盘 / A / B / SELECT / START**：方向区为 180×156，支持按住、滑动及斜方向，多根手指独立合并与释放。触控驱动保留硬件触点 ID，LVGL 启用五个独立指针，实际面板上报触点数需人工确认。
- **Pause / Resume**：暂停、继续模拟；**Reset**：重置游戏。**− / + / Mute** 调整或静音扬声器。
- GPIO18 返回桌面立即暂停并释放音频设备。60 秒内重开保持暂停，点击 Resume 继续；后台满一分钟释放核心工作内存、两个任务和显示缓冲，之后打开重新运行 ROM。

直接 `idf.py build flash` 即使用 Anemoia，工程仅保留这一套模拟器核心。

离线测试：

```bash
cmake -S tests/nes -B /tmp/amoled-fc-tests -G Ninja \
	-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build /tmp/amoled-fc-tests
ctest --test-dir /tmp/amoled-fc-tests --output-on-failure
/tmp/amoled-fc-tests/anemoia_test roms/smb.nes
```

Anemoia 测试覆盖 CPU/RAM、手柄串行读取、脉冲 APU、反复加载释放、复位及无效 ROM，并使用本地 ROM 运行 600 帧、按 Start、验证非空白画面及非零音频。桌面回归使用真实 LVGL 指针验证三指组合、大方向盘滑动、音量静音、复位、暂停和后台回收；预览 `/tmp/amoled-fc.ppm` 使用模拟色块。

ESP32-S3 实机在相同 ROM、开启声音时测得 Anemoia 约 **50～52 FPS**（约 15.7～16.7 ms 核心耗时/模拟帧），UI 每两帧发布一次，显示刷新约 25～26 FPS。日志确认 44.1 kHz codec 初始化及非零 APU PCM 写入成功。

`idf.py -DAURORA_FC_SELF_TEST=ON build flash` 会开机自动进入 FC，在第 180～183 帧按 Start，用于固定场景的板上帧率检查。正常使用应通过 `idf.py -DAURORA_FC_SELF_TEST=OFF build flash` 关闭自动测试。

## 重力沙盒

桌面打开 **Sand**。1378 颗彩色细沙随板子倾斜向低处流动、碰撞并堆积；平放时屏幕平面上的重力接近零，沙粒基本停住；自动重力经过低通平滑，约 7° 倾斜开始流动、回到约 4.5° 内停止，减少静止漂移和临界抖动。明显摇晃会打散沙子，触发间隔至少 1.2 秒。整个沙盒离线运行，不使用麦克风或网络。

- **Draw**：手指画挡板，只填充空位，不覆盖沙粒；快速拖动会连续连接笔迹。
- **Erase**：擦除挡板，保留沙子。
- **Stir**：默认工具，触摸或拖动拨散附近的沙子。
- **Level**：把设备屏幕朝上放在桌面，点左上角 **Level**，看到 **KEEP FLAT** 后保持静止约 1 秒。成功显示 **LEVEL SET**，保存当前平面为零点并写入 NVS，重启、重置细沙和后台回收均保留。用于消除传感器偏差或外壳使板子轻微倾斜造成的漂移；明显倾斜或移动时不采纳，10 秒未测得稳定数据则显示 **TRY LEVEL**，可重试。过程中点 **Cancel** 取消，沙子暂停，完成后自动使用 TILT。若显示 **LEVEL RAM**，说明本次已应用但存储失败，重启后需重新校准。
- **Reset**：清除挡板，将细沙恢复为初始色带，保留平放校准。
- 顶部 **TILT**：默认使用 IMU。点击依次切换 **DOWN / LEFT / UP / RIGHT / TILT**，也可手动指定重力方向。初始化失败或连续 500 ms 未收到有效数据时显示 **IMU OFF**，自动重力暂停，触摸与手动方向仍可使用；退出后重新打开会重试初始化。
- GPIO18 返回桌面，立即停止计算并关闭加速度采样。60 秒内重开保留沙子、挡板、工具及重力模式；后台满 60 秒释放模拟和界面，再次打开恢复默认。

沙盒位于 438×438 安全区，使用 73×57 网格、6px 沙粒，每 40 ms 最多推进一帧。采用单张 RGB565 图像放大绘制，避免为每颗沙粒创建界面对象或绘制任务。它是占格细沙模拟，不是液体或连续刚体求解器；传感器轴向已根据实机右倾、下倾反馈修正：右边降低向右流，下边降低向下流。实际刷新速度与摇晃手感仍需上板验证。

离线物理测试：

```bash
cmake -S tests/sand -B /tmp/amoled-sand-tests -G Ninja \
	-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build /tmp/amoled-sand-tests
ctest --test-dir /tmp/amoled-sand-tests --output-on-failure
```

覆盖零偏与噪声下的平放静止、稳定采样校准、移动拒绝、启停迟滞、四个实机倾斜方向的传感器映射、六种重力方向、挡板阻挡、画擦与拨动、随机打散、沙粒守恒和重置。桌面回归另外使用模拟 IMU 与真实 LVGL 指针事件验证平放校准与保存、失败与取消、静止画面保持、沙盒拖画、擦除、模式切换、退出暂停、后台回收及传感器丢失和恢复，预览输出到 `/tmp/amoled-sand.ppm`。

## 贪吃蛇

桌面打开 **Snake**。屏幕下方的 **↑、↓、←、→** 四个触摸方向键每按下一次走一格，长按不连走，松手后再次按下才走下一格。蛇不会自动移动，反向进入脖子的操作会忽略。

蛇头初始为纯黑色，蛇身为深绿色，食物为红色方块。每吃一个红色方块，蛇增长一格，蛇头 RGB 三个通道各增加 17；吃满 **15 个**后蛇头成为纯白色（`#ffffff`），显示 **YOU WIN!**。撞墙或撞到蛇身显示 **GAME OVER**，胜负后方向键不再移动；点击右上角 **Reset** 重新开始。

棋盘为 18×12 格，页面完整放在 438×438 安全区内。GPIO18 返回桌面，后台保留进度 60 秒，再次进入可继续；超时回收页面，之后进入重新开局。

逻辑测试（macOS）：

```bash
cmake -S tests/snake -B /tmp/amoled-snake-tests -G Ninja \
	-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build /tmp/amoled-snake-tests
ctest --test-dir /tmp/amoled-snake-tests --output-on-failure
```

覆盖移动、反向忽略、增长、尾格让位、撞墙、自撞、食物避开蛇身、100 个随机种子的完整通关、胜负冻结和重置。桌面 LVGL 回归另验证四个方向、真实触摸长按只走一步、食物颜色、蛇头灰阶与纯白胜利、返回桌面、后台保留和回收。预览输出到 `/tmp/amoled-snake.ppm` 和 `/tmp/amoled-snake-win.ppm`。

## 电子沙漏

桌面打开 **Hourglass**，默认 **1 分钟**。先将设备竖起、屏幕朝向自己，保持约半秒，让设备识别上下方向；然后像翻真实沙漏一样，将屏幕上沿和下沿对调，稳定约 250 ms 后自动开始计时。翻转指屏幕平面内的上下颠倒，使用板载加速度计判断；将屏幕正反面翻过去不作为开始手势。初次打开和单纯拿起不会直接启动，轻晃、短暂抖动和强加速度不会被视为翻转。

- **翻转**：从设定时长重新开始一轮，沙子重新装满上半部；界面同步旋转 180°，文字与触摸控件随拿持方向转正。
- **平放／横放**：自动沙漏暂停；恢复原来的竖立方向、稳定约 250 ms 后继续。如果上下换位，则重新开始一轮。
- **− / ＋**：在 **1 / 3 / 5 / 15 / 25 分钟**之间调整，切换时长会停止当前计时并回到等待翻转状态。
- **Start / Pause / Resume**：触摸手动开始、暂停或继续。手动计时支持平放，不因姿态变化自动暂停；再次翻转会切回自动沙漏并重新开始。
- **TIME'S UP**：计时完成，沙子落到下半部、轮廓变绿，保持此状态直到再次翻转或触摸 Start。
- **IMU OFF / TAP START**：传感器不可用，可触摸 Start 使用手动计时。自动运行时连续 500 ms 没有有效样本会暂停，恢复后重新确认姿态，避免把传感器断线前后的读数误判为翻转。
- GPIO18 返回桌面，立即暂停计时并释放 IMU。60 秒内重开保留剩余时间和所选时长，点 Resume 继续或翻转重新计时；后台满 60 秒回收界面和状态，再打开恢复默认 1 分钟。关机或重启不保留计时。

倒计时使用单调时钟计算实际经过时间，不按动画帧数减秒。上半部沙量、落沙和下半部堆积按剩余时间绘制，25 Hz 读取传感器并更新界面，全部内容限定在 438×438 安全区。沙漏与沙盒只在前台使用 IMU；任一应用后台回收均不会关闭另一应用正在使用的传感器。

离线计时与翻转测试：

```bash
cmake -S tests/hourglass -B /tmp/amoled-hourglass-tests -G Ninja \
	-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build /tmp/amoled-hourglass-tests
ctest --test-dir /tmp/amoled-hourglass-tests --output-on-failure
```

覆盖稳定翻转与重新计时、抖动与摇晃拒绝、准确倒计时、平放暂停与继续、手动控制、计时完成、传感器丢失及退出暂停。桌面回归同时验证十个入口循环切换、沙漏倒置后的真实指针输入、时长设置、前台 IMU 保护与后台回收。模拟预览输出到 `/tmp/amoled-hourglass.ppm`、`/tmp/amoled-hourglass-flipped.ppm` 和 `/tmp/amoled-hourglass-done.ppm`；实际翻转手感和实屏旋转表现仍需上板确认。

## 屏幕安全区校准

桌面打开 **Screen Test**。页面在完整 480×480 屏幕上绘制居中的白色直角正方形，不经过安全区裁剪。初始边长 438px，点击 **− / ＋** 每次调整 1px，长按连续调整，范围为 240～480px，中心显示当前宽高。先缩小到四角均完整可见，再逐步增大，记录四角仍完整可见的最大边长。GPIO18 返回桌面；本次开机内保留调整值，重启恢复 438px，不会自动修改其他页面的安全区。校准预览输出到 `/tmp/amoled-screen-test.ppm`。

## WiFi 信号覆盖检测

桌面打开 **WiFi Test**，等待附近网络列表，点下拉框选择要测的路由器。不需要密码或互联网连接。拿着设备走到卧室、阳台等位置，停留几秒观察读数，点击 **Mark** 记录当前位置；位置依次标为 P1、P2 等，屏幕显示最近一组最多三个点。点击 **Choose** 选择其他节点，**Reset** 清除当前统计和打点。GPIO18 返回桌面，立即停止扫描并释放检测资源；重新进入从头测量，记录只保存在内存中。

- 大字为实时 RSSI，单位 dBm；负数越接近 0，信号越强，例如 -50 比 -80 强。
- 参考等级：≥ -55 优秀，-56～-67 良好，-68～-75 一般，低于 -75 为弱覆盖。等级是排查参考，实际可用性还受干扰、终端天线和业务影响。
- Min／Avg／Max 分别为本轮最弱／平均／最强读数，未发现目标的扫描不参与平均值；Missed 表示未发现目标的次数／成功扫描次数。目标再次出现后会自动恢复显示。
- 曲线显示最近 60 次成功扫描，纵向范围 -100～-20 dBm，超出范围的值仅在曲线上截断，大字与统计仍用原始值；未发现目标时曲线留空。全信道轮询通常约两秒一次，曲线横轴按扫描次数排列。
- 列表显示最强的最多 16 个接入点，并显示信道与 BSSID 后三字节。选择后按完整 BSSID 锁定同一个节点，标题显示完整地址，避免同名 Mesh／中继节点混淆。测量期间会检查全部扫描结果，即使目标变弱而退出前 16 名，也继续跟踪。
- 扫描失败或超时显示 `Scan failed / Retrying...`，自动重试，不计入覆盖丢失，也不能打点。成功扫描但未发现目标显示 `NO SIGNAL`，可打点；单次未发现不代表确定存在物理死角，可原地多观察几轮。

ESP32-S3 仅支持 **2.4 GHz**，此功能用于信号覆盖排查，不提供 5 GHz 检测、测速、丢包率或自动房屋热力图。中文 SSID 的显示受固件现有字库限制，可以结合 BSSID 识别节点。

检测和 Codex 独占使用同一个 WiFi 驱动。若 Codex 尚在后台，进入检测会显示 `Preparing WiFi...`，等待其请求安全结束后释放网络再扫描；保存的配网信息和登录凭据不会被清除。退出检测后再打开 Codex 会重新连接。其他应用原有的 60 秒后台保留规则继续生效。

WiFi 统计与扫描器离线测试（扫描驱动使用模拟实现）：

```bash
cmake -S tests/wifi -B /tmp/amoled-wifi-tests -G Ninja \
	-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build /tmp/amoled-wifi-tests
ctest --test-dir /tmp/amoled-wifi-tests --output-on-failure
```

桌面测试同时覆盖 WiFi 选择、等级、打点、清零、目标丢失、扫描错误和 Codex 驱动交接。真实信号值、刷新耗时和触控体验需要在板上验证。

## 烧录

在工程根目录执行。首次烧录会改写分区表和应用，请先备份需要保留的原厂固件和数据。确认端口指向目标板。

```bash
source ../esp-idf-v6.1.1/export.sh
idf.py build
ls /dev/cu.usbmodem*
idf.py -p /dev/cu.usbmodem1301 flash
```

## 首次设置

1. 用手机相机扫描屏幕上的 Wi-Fi 二维码，确认加入 Codex-Meter 热点。若相机不支持，可用二维码下方的 16 位密码手动连接。每次开启热点时会重新生成密码和二维码。手机提示无互联网时选择保持连接。
2. 在浏览器手动打开 http://192.168.4.1，输入家里 2.4 GHz Wi-Fi 的名称和密码。配网页只需要 Wi-Fi 信息。连接成功后热点关闭，板子通过 NTP 校时。
3. 手机切回能上网的网络。打开 [OpenAI 设备授权页](https://auth.openai.com/codex/device)，输入板上显示的一次性代码。只授权自己正在操作的设备。按需在 ChatGPT 安全设置或工作区权限中启用[设备码登录](https://developers.openai.com/codex/auth/)。授权码有效期约 15 分钟。
4. 等待屏幕显示双环用量表。环内显示已用百分比与重置倒计时，环下显示重置日期和时间。底部显示供电状态、电量和上次同步时间。可使用独立 USB 电源供电。登录失效需要重新授权。

首次打开 Codex 后看到 Hold BOOT 提示时，立即按住 BOOT 至少 5 秒，然后松开，可清除本程序保存的登录和配网信息。不要在上电前按住 BOOT，以免进入下载模式。更换网络时若 20 秒内未连接，板子也会开启配网热点。

## PWR 电源键

短按板上的 PWR 键，请求 AXP2101 关闭主供电。再次按住 PWR 约半秒后松开，设备会重新启动并显示桌面，打开 Codex 后连接 Wi-Fi 并查询额度。关机期间不刷新，原有 Wi-Fi 和登录配置保留。BOOT 在首次打开 Codex 时的清除手势不变。

固件通过 I²C 读取按键状态。每 200 毫秒检查一次，正在执行 HTTPS 请求时会等请求和令牌写入完成。接入 USB 时请以实际供电表现为准。如果显示 Still powered，说明电源没有切断。

## 限制和排查

- 实验性设备客户端。参考 [Codex 设备授权实现](https://github.com/openai/codex/blob/main/codex-rs/login/src/device_code_auth.rs)，直接访问 chatgpt.com/backend-api/wham/usage。该接口及设备登录可能变化或被服务端拒绝。没有使用 OpenAI API 计费接口。
- HTTPS 使用 ESP-IDF 证书包校验。刷新令牌和 Wi-Fi 信息保存在板载 NVS。当前构建未启用 Flash 或 NVS 加密，具备物理访问权限的人可能读取凭据。仅在自己控制的设备上使用。转交设备前撤销账号会话并擦除 Flash。
- 若一直显示 Syncing clock，检查网络能否访问 pool.ntp.org（UDP 123）。HTTP 401/403 需检查登录、工作区权限或服务端限制。HTTP 429 会等待 10 分钟。HTTP 200 仍报错代表响应缺少支持的额度窗口或内容无法解析。

## 离线解析测试

首次构建下载 cJSON 后，可在 Mac 运行以下命令。

```bash
j=managed_components/espressif__cjson/cJSON
cc -I"$j" -c "$j/cJSON.c" -o /tmp/meter-json.o
c++ -std=c++20 -isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1" -Imain/apps/codex -I"$j" tests/codex/quota.cpp /tmp/meter-json.o -o /tmp/meter-test
/tmp/meter-test
```
