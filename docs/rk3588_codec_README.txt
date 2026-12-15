RK3588 硬件编解码探测
======================

目标
----
先确认 RK3588 能不能用 MPP 做硬件编码/解码，并保存一段硬件编码的 H.264 码流，
供后面的解码测试使用。

一、能力检查
------------
gst-inspect-1.0 | grep -i -E "mpp|rkvdec|jpeg"
gst-inspect-1.0 mpph264enc
gst-inspect-1.0 mpph265enc
gst-inspect-1.0 mppjpegenc
gst-inspect-1.0 mppvideodec
gst-inspect-1.0 mppjpegdec

ls -l /dev/mpp_service

二、运行探测脚本
----------------
wget -O ~/rk3588_codec_probe.sh http://192.168.11.156:8000/rk3588_codec_probe.sh
bash ~/rk3588_codec_probe.sh

输出：
  ~/rk3588_codec/hw_1280x720.h264
  ~/rk3588_codec/encode.log
  ~/rk3588_codec/decode.log
  ~/rk3588_codec/summary.txt

三、手工编码命令（与脚本等价）
------------------------------
gst-launch-1.0 -v \
  videotestsrc num-buffers=300 \
  ! video/x-raw,format=I420,width=1280,height=720,framerate=30/1 \
  ! videoconvert \
  ! video/x-raw,format=NV12 \
  ! mpph264enc \
  ! h264parse \
  ! video/x-h264,stream-format=byte-stream,alignment=au \
  ! filesink location=$HOME/rk3588_codec/hw_1280x720.h264

四、手工解码命令
----------------
gst-launch-1.0 -v \
  filesrc location=$HOME/rk3588_codec/hw_1280x720.h264 \
  ! h264parse \
  ! mppvideodec \
  ! fakesink sync=false

五、判断
--------
- mpph264enc 成功且 h264 文件非空：硬件编码可用；
- mppvideodec 能解同一文件：硬件解码可用；
- /dev/mpp_service 缺失时，MPP 硬编/硬解通常会失败；
- mppjpegenc/mppjpegdec 是 JPEG 路径，单独测，不要和 H.264 混在一起。
