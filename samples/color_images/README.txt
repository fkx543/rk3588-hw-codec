灰度图转三通道彩色 JPEG
================================

说明
----
这不是“恢复真实颜色”，而是把灰度值复制到 R/G/B 三个通道：

    R = G = B = 原灰度值

然后用 YCbCr 4:2:0 编码成 3 分量 JPEG。
视觉上仍然是灰度图，但码流从单分量变成 3 分量，
用于测试 mppjpegdec / rtpjpegpay 对彩色 JPEG 的支持。

目录
----
彩色图_10张/
    1_color.jpg
    1_color.png
    ...
    10_color.jpg
    10_color.png

彩色差分_30张/
    1_left_color.jpg
    1_right_color.jpg
    1_up_color.jpg
    ...
    10_up_color.jpg

共 10 张灰度彩色图（jpg+png）和 30 张差分彩色图（jpg）。

生成参数
--------
JPEG quality = 90
subsampling = 2（4:2:0）
PNG = RGB 24bit

注意
----
彩色 JPEG 的 Cb/Cr 都是 128，颜色信息是中性的；
它只解决“单分量灰度 JPEG 不被某些硬件/RTSP 接受”的问题，
不会增加原图不存在的颜色细节。
