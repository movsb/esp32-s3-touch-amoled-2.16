# CST9217 / CST9220 多点触控

本地覆盖 `waveshare/esp_lcd_touch_cst9217` 2.0.0，保留微雪初始化与坐标变换方式。原文件来自项目已锁定的微雪组件（Apache-2.0，版权标注保留在源文件中）。

改动：读取最多五点的完整报文，压紧有效触点，保留硬件 track ID；实现 `get_track_id` 供 LVGL 多指跟踪；读取报文后向 `0xD000` 应答 `0xAB`；I2C 失败清除缓存触点。解析协议与 [SensorLib TouchDrvCST92xx](https://github.com/lewisxhe/SensorLib/blob/master/src/touch/TouchDrvCST92xx.cpp) 核对。实际面板固件上报的最大触点数仍需上板验证（参考库目前只读取两点）。

不要修改 `managed_components/` 中的同名组件；构建应选中本目录。离线测试覆盖多点解码、触点释放、重排与异常报文。
