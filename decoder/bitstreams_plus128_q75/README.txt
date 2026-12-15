差分图 +128 后标准 JPEG 码流（Q=75）
=====================================

目录内容
--------
30 个 JPEG 码流 + manifest.csv + 本说明。

命名：
    <序号>_<方向>_plus128_q75.jpg
    方向 = left / right / up
    序号 = 1..10，对应 10 张原始源图

码流来源
--------
s = clip(d + 128, 0, 255)
s -> 标准 JPEG（8x8 -> -128 -> DCT -> 量化 -> Z 扫描 -> DC DPCM / AC RLE -> Huffman）
其中 d 为有符号空间差分（当前像素 - 邻域，边界 0）。

格式信息
--------
- baseline sequential JPEG（SOF0）
- 8 bit
- 单分量灰度（components = 1）
- 标准亮度量化表 + 标准亮度 Huffman 表
- Q = 75
- 无 restart marker（RSTn）
- 30/30 已用 PIL/libjpeg 解码通过
- 30/30 已用 ffmpeg 解码通过（`ffmpeg -v error -i <file> -f null -`）
- 总字节数：2,012,324 B

manifest.csv 字段
------------------
filename        文件名
image           源图编号
direction       left / right / up
quality         75
width, height   图像宽高
components      分量数（1）
precision       位深（8）
mode            PIL 解码模式（L）
bytes           码流字节数
sha256          文件 SHA-256
soi_eoi         是否以 FFD8 开头、FFD9 结尾
pil_decode_ok   PIL 是否解码成功
source_rel      原始输出相对路径

NX 检测注意事项
---------------
1. 这些是“单分量灰度 JPEG”，不是常见的 YCbCr 彩色 JPEG。
   Jetson Xavier NX 的硬件 JPEG 解码器（NVJPG）通常面向 YCbCr 4:2:0/4:2:2，
   对单分量灰度 JPEG 的支持要看具体 JetPack/驱动版本，可能直接拒绝。
2. 如果 NX 解码失败，先用 ffmpeg 或 PIL 确认码流本身可解：
       ffmpeg -v error -i 1_left_plus128_q75.jpg -f null -
   若 ffmpeg/PIL 可解、NX 不可解，说明是 NX 硬件/软件对灰度 JPEG 的支持问题，
   不是码流损坏。
3. 如需 NX 硬件解码，可把灰度图补成 YCbCr（Cb=Cr=128）再编码为 4:2:0/4:2:2 JPEG，
   或改用软件解码器。
4. 码流没有 RSTn；逐帧文件解码没问题，但若后续做 RTP 分片传输，丢包会导致整帧损坏。
