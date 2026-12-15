# RK3588 MPP 硬件编解码 C 工具

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Release](https://img.shields.io/github/v/release/fkx543/rk3588-hw-codec?style=flat-square)](https://github.com/fkx543/rk3588-hw-codec/releases)
[![CI](https://github.com/fkx543/rk3588-hw-codec/actions/workflows/ci.yml/badge.svg)](https://github.com/fkx543/rk3588-hw-codec/actions/workflows/ci.yml)
![C](https://img.shields.io/badge/C-00599C?style=flat-square&logo=c&logoColor=white)
![GStreamer](https://img.shields.io/badge/GStreamer-FF3131?style=flat-square&logo=gstreamer&logoColor=white)
![RK3588](https://img.shields.io/badge/Platform-RK3588-0B5FFF?style=flat-square)

> 相关仓库：[rk3588-jpeg-hwdec](https://github.com/fkx543/rk3588-jpeg-hwdec)（灰度 JPEG 硬解、4:2:0 无损包装与 RTSP 推流验证）
>
> 状态：C 版 CLI 已完成实现，尚未在 RK3588 板端编译运行；早先的 Shell 管线已在板端验证。

> 打包时间：2026-11-23
> 平台：RK3588 / ARM64 Linux
> 说明：本包同时包含**完整 C 源码**和此前的 **Shell 参考实现**；
> 新项目优先使用 C 源码，Shell 仅用于对照和快速上板验证。
>
> **源码维护提示**：`src/mpp_jpegdec_test.c` 是从项目 B 的
> 同作者仓库 `rk3588-jpeg-hwdec` 的 `c/mpp_jpegdec_test.c` 复制而来的构建集成副本；
> `rk3588-jpeg-hwdec` 仓库中的版本是主维护副本，修改后需同步两边。

本包提供：

- `rk_hw_codec`：完整 C CLI，使用 GStreamer + Rockchip MPP 元素做
  H.264 / JPEG 硬件编码与硬件解码；
- `mpp_jpegdec_test.c`：直连 Rockchip MPP 的 JPEG 解码器源码，
  用于绕过 GStreamer caps 限制、直接查询硬件真实输出格式；
- `Makefile`：编译、链接规则；
- `scripts/` 与 `run_all.sh`：此前的 GStreamer 管线脚本，保留作参考；
- 样例图片与 JPEG 码流，便于上板验证。

---

## 1. 目录

```text
rk3588-hw-codec/
├─ Makefile
├─ README.md
├─ run_all.sh                    # Shell 版编码一键跑（参考）
├─ scripts/
│  ├─ rk3588_codec_probe.sh
│  ├─ rk3588_encode_my_images.sh
│  └─ rk3588_jpeg_codec_images.sh
├─ src/
│  ├─ rk_hw_codec.c              # 完整 C CLI：H.264/JPEG 编解码
│  └─ mpp_jpegdec_test.c         # 直连 MPP 的 JPEG 解码器
├─ samples/color_images/         # 编码输入
│  ├─ diff_30/
│  ├─ gray_10/
│  └─ README.txt
├─ decoder/
│  ├─ bitstreams_plus128_q75/    # JPEG 硬解测试码流
│  └─ bitstreams_signed_q75/
└─ docs/
   └─ rk3588_codec_README.txt    # 原始验证说明
```

---

## 2. 编译

### 2.1 GStreamer CLI

```bash
sudo apt install -y build-essential pkg-config \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-tools gstreamer1.0-plugins-base \
  gstreamer1.0-plugins-good gstreamer1.0-plugins-bad

cd RK3588_HW_CODEC_SRC_20261123
make
```

生成：

```text
./rk_hw_codec
```

### 2.2 直连 MPP 解码器（可选）

```bash
make mpp_jpegdec_test
```

需要：

```text
/usr/include/rockchip/rk_mpi.h
librockchip_mpp.so
```

---

## 3. CLI 用法

```text
rk_hw_codec encode-h264 --input FILE --output FILE [--width W --height H --frames N] [--bitrate KBPS]
rk_hw_codec encode-h264 --pattern 'frame_%04d.jpg' --start N --stop N --output FILE
rk_hw_codec encode-jpeg --input FILE --output FILE
rk_hw_codec decode-jpeg --input FILE --output FILE [--raw]
rk_hw_codec decode-h264 --input FILE --output FILE [--raw]
```

### 3.1 H.264 硬件编码（单张图循环成视频）

```bash
./rk_hw_codec encode-h264 \
  --input samples/color_images/diff_30/1_left_color.jpg \
  --output /tmp/out.h264 \
  --width 1280 --height 720 --frames 300
```

### 3.2 H.264 硬件编码（JPEG 序列）

先把 `diff_30` 复制成连续文件名，例如：

```bash
mkdir -p /tmp/seq
i=0
for f in samples/color_images/diff_30/*.jpg; do
  cp "$f" "/tmp/seq/frame_$(printf '%04d' "$i").jpg"
  i=$((i+1))
done
```

然后：

```bash
./rk_hw_codec encode-h264 \
  --pattern '/tmp/seq/frame_%04d.jpg' \
  --start 0 --stop 29 \
  --output /tmp/seq.h264
```

### 3.3 JPEG 硬件编码

```bash
./rk_hw_codec encode-jpeg \
  --input samples/color_images/diff_30/1_left_color.jpg \
  --output /tmp/out.jpg
```

### 3.4 JPEG 硬件解码

```bash
# 输出 PNG
./rk_hw_codec decode-jpeg \
  --input decoder/bitstreams_plus128_q75/1_left_plus128_q75.jpg \
  --output /tmp/decoded.png

# 输出原始 NV12
./rk_hw_codec decode-jpeg \
  --input decoder/bitstreams_plus128_q75/1_left_plus128_q75.jpg \
  --output /tmp/decoded.yuv --raw
```

### 3.5 H.264 硬件解码

```bash
./rk_hw_codec decode-h264 \
  --input /tmp/out.h264 \
  --output /tmp/decoded.png
```

---

## 4. 直连 MPP 解码器

```bash
make mpp_jpegdec_test
./mpp_jpegdec_test decoder/bitstreams_plus128_q75/1_left_plus128_q75.jpg
./mpp_jpegdec_test --dump-yuv /tmp/out.yuv \
  decoder/bitstreams_plus128_q75/1_left_plus128_q75.jpg
```

它用于：

- 绕过 `mppjpegdec` 的 caps 协商；
- 查看真实 `fmt` / `stride` / `errinfo`；
- 单分量灰度 JPEG 的硬件解码验证。

---

## 5. 依赖

```bash
ls -l /dev/mpp_service

gst-inspect-1.0 mpph264enc
gst-inspect-1.0 mppjpegenc
gst-inspect-1.0 mppvideodec
gst-inspect-1.0 mppjpegdec
```

MPP 插件和 `rk_mpi.h` 通常由板卡厂商镜像/`rockchip-mpp` 提供；
若没有 `mpph264enc` / `mppjpegenc`，先安装厂商多媒体包。

---

## 6. 限制

- MPP 硬件编码器不支持“无损 + 4:0:0”；
- `mppjpegdec` 默认 `output-format=auto` 可能选择 YUY2，源码中显式使用
  `output-format=NV12`；
- 本包是代码与验证工具，不包含产品服务 `product_service_platform`；
- 代码未在本次 Windows 环境编译，需在 RK3588 板端执行 `make` 验证。

---

## 7. Shell 参考实现

C 源码之外，包内仍保留原来的 GStreamer 管线脚本，便于快速对照：

```bash
chmod +x run_all.sh scripts/*.sh
./run_all.sh
```

或单独执行：

```bash
bash scripts/rk3588_codec_probe.sh
bash scripts/rk3588_encode_my_images.sh "$PWD/samples/color_images/diff_30"
bash scripts/rk3588_jpeg_codec_images.sh "$PWD/samples/color_images/diff_30" "$HOME/rk3588_codec/jpeg"
```

这些脚本依赖 `gst-launch-1.0` 和 MPP 插件；C 版本不经过 shell，
更适合集成到产品进程或服务中。

## 8. 来源

编码逻辑来自早先的 `rk3588_codec_probe.sh` / `rk3588_encode_my_images.sh` /
`rk3588_jpeg_codec_images.sh`，已改写为完整 C 程序；
直连 MPP 解码器来自 同作者仓库 `rk3588-jpeg-hwdec` 的 `c/mpp_jpegdec_test.c`；
样例码流来自 `RK3588_bundle/bitstreams_*`。

> 当前交接包把完整码流放在 `decoder/` 下；项目 B 的
> `rk3588_hwdec/samples/` 只有 3 个快速样例。