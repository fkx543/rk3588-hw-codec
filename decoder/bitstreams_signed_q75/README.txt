有符号差分直接进 DCT 的码流（Q=75）
=====================================

目录结构
--------
bitstreams_signed_q75/
    1/
        1_left_signed_q75.jpg
        1_right_signed_q75.jpg
        1_up_signed_q75.jpg
    2/
        ...
    10/
        ...
    reference_decoded/
        1/
            1_left_signed_q75_std_decoded.png
            1_right_signed_q75_std_decoded.png
            1_up_signed_q75_std_decoded.png
        ...
    manifest.csv
    README.txt

共 10 个源图文件夹，每个 3 个码流（左/右/上），合计 30 个 .jpg。

码流是怎么来的
--------------
gray -> 有符号空间差分 d（当前像素 - 邻域，边界 0）
     -> 不做 abs、不做 -128（level_shift=0）
     -> 8x8 DCT -> 量化 -> Z 扫描 -> DC DPCM / AC RLE -> Huffman
     -> 标准解码器（PIL/libjpeg，+128 后裁剪到 0..255）

也就是说，码流语法是 baseline JPEG，但样本语义是“有符号残差”，
不是标准 JPEG 的 0..255 图像。

重要：NX 解码会得到什么
-----------------------
标准 JPEG 解码器会在 IDCT 后执行 +128，并裁剪到 0..255。
因此 NX 解出来的图是：

    decoded_nx = clip(d' + 128, 0, 255)

它不是原始差分 d，也不是原始灰度图。
reference_decoded/ 里放的是同一码流用 PIL/libjpeg 解出来的参考结果，
NX 解码结果应当和它基本一致（不同 IDCT 实现可能差 ±1 个灰阶）。

如果你的目标是“解码后与原图对应”，这版码流做不到：
- 它编码的是差分 d，不是原图；
- 标准解码器还会 +128 并裁剪；
- 要还原原图，还需要逆差分/积分，并且边界行/列缺失。

格式信息
--------
- baseline sequential JPEG（SOF0）
- 8 bit
- 单分量灰度（components = 1）
- 标准亮度量化表 + 标准亮度 Huffman 表
- Q = 75
- 无 restart marker
- 30/30 已用 PIL/libjpeg 解码通过
- 30/30 已用 ffmpeg 解码通过
- 总字节数：2,013,011 B

manifest.csv 字段
------------------
image             源图编号
direction         left / right / up
filename          码流文件名
rel_path          相对本目录的路径
bytes             码流字节数
width, height     图像宽高
components        分量数（1）
precision         位深（8）
mode              PIL 解码模式（L）
sha256            文件 SHA-256
pil_decode_ok     PIL 是否解码成功
reference_png     参考解码图相对路径
reference_exists  参考图是否存在

NX 检测建议
-----------
1. 先直接用 NX 解码 jpg，保存输出，和 reference_decoded 对应 PNG 比较。
2. 如果 NX 解不出来，先用 ffmpeg/PIL 确认码流本身有效：
       ffmpeg -v error -i 1_left_signed_q75.jpg -f null -
   若 ffmpeg/PIL 可解、NX 不可解，说明是 NX 对单分量灰度 JPEG 的支持问题。
3. 如果 NX 能解，但结果和参考图差很多，检查 NX 是否做了 +128/裁剪，
   以及是否把单分量灰度当成 YCbCr 处理。
4. 这些码流没有 RSTn；逐文件解码没问题，但不适合直接丢包传输。
