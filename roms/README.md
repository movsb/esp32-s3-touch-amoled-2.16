# 内嵌 FC 测试 ROM

此目录仅保留一个 `.nes` 文件。当前按用户授权从本地仓库复制了 `smb.nes`。运行 `idf.py build` 后直接嵌入固件，再运行 `idf.py flash` 烧录。桌面打开 FC 自动运行它，无选择页，不需要 SD 卡或网络。

仅支持 NTSC、iNES 1.0、Mapper 0（NROM），16/32 KiB PRG 和 0/8 KiB CHR；构建时检查文件数量、格式、长度和 Mapper。NES 2.0、FDS、NSF、VS 和 PlayChoice 格式不支持。

ROM 被 Git 忽略，不随代码提交。目录为空时仍可编译，FC 页面会提示放入文件；一个以上会明确中止构建。重新克隆工程后需自行补回唯一 ROM。
