#!/usr/bin/env bash
# rk3588_codec_probe.sh
# 目的：验证 RK3588 的 MPP 硬件编码/解码，并保存编码码流供后续解码测试。
# 用法：bash rk3588_codec_probe.sh
# 输出：~/rk3588_codec/hw_1280x720.h264
#       ~/rk3588_codec/encode.log
#       ~/rk3588_codec/decode.log
#       ~/rk3588_codec/summary.txt

set -u

OUT="${HOME}/rk3588_codec"
W=1280
H=720
FRAMES=300
FPS=30
H264="${OUT}/hw_${W}x${H}.h264"

mkdir -p "$OUT"

have_cmd() { command -v "$1" >/dev/null 2>&1; }
have_gst() { gst-inspect-1.0 "$1" >/dev/null 2>&1; }

echo "============================================================"
echo "RK3588 MPP codec probe"
echo "output : $OUT"
echo "size   : ${W}x${H}, frames=${FRAMES}, fps=${FPS}"
echo "============================================================"

if ! have_cmd gst-launch-1.0; then
    echo "[FAIL] gst-launch-1.0 not found"
    exit 1
fi

echo "[INFO] /dev/mpp_service: $([ -e /dev/mpp_service ] && echo present || echo MISSING)"
echo "[INFO] elements:"
for e in mpph264enc mpph265enc mppjpegenc mppvideodec mppjpegdec h264parse; do
    if have_gst "$e"; then
        echo "  [OK]   $e"
    else
        echo "  [FAIL] $e"
    fi
done

if ! have_gst mpph264enc; then
    echo "[FAIL] mpph264enc missing; cannot test H.264 hardware encode"
    exit 1
fi
if ! have_gst mppvideodec; then
    echo "[FAIL] mppvideodec missing; cannot test H.264 hardware decode"
    exit 1
fi

echo
echo "------------------------------------------------------------"
echo "ENCODE: videotestsrc -> mpph264enc -> $H264"
echo "------------------------------------------------------------"

t0=$(date +%s%N)
gst-launch-1.0 -q \
    videotestsrc num-buffers="${FRAMES}" \
    ! "video/x-raw,format=I420,width=${W},height=${H},framerate=${FPS}/1" \
    ! videoconvert \
    ! "video/x-raw,format=NV12" \
    ! mpph264enc \
    ! h264parse \
    ! "video/x-h264,stream-format=byte-stream,alignment=au" \
    ! filesink location="${H264}" \
    >"${OUT}/encode.log" 2>&1
rc=$?
t1=$(date +%s%N)

if [ "$rc" -ne 0 ]; then
    echo "[FAIL] encode rc=${rc}"
    tail -30 "${OUT}/encode.log"
    exit 1
fi

enc_s=$(awk "BEGIN{printf \"%.3f\", (${t1}-${t0})/1000000000}")
enc_fps=$(awk "BEGIN{printf \"%.2f\", ${FRAMES}/((${t1}-${t0})/1000000000)}")
size=$(stat -c%s "${H264}" 2>/dev/null || echo 0)

echo "[OK] encode done"
echo "     elapsed : ${enc_s} s"
echo "     fps     : ${enc_fps}"
echo "     file    : ${H264}"
echo "     size    : ${size} bytes"

if [ "$size" -le 0 ]; then
    echo "[FAIL] output file is empty"
    exit 1
fi

echo
echo "------------------------------------------------------------"
echo "DECODE: $H264 -> h264parse -> mppvideodec -> fakesink"
echo "------------------------------------------------------------"

t0=$(date +%s%N)
gst-launch-1.0 -q \
    filesrc location="${H264}" \
    ! h264parse \
    ! mppvideodec \
    ! fakesink sync=false \
    >"${OUT}/decode.log" 2>&1
rc=$?
t1=$(date +%s%N)

if [ "$rc" -ne 0 ]; then
    echo "[FAIL] decode rc=${rc}"
    tail -30 "${OUT}/decode.log"
    exit 1
fi

dec_s=$(awk "BEGIN{printf \"%.3f\", (${t1}-${t0})/1000000000}")
dec_fps=$(awk "BEGIN{printf \"%.2f\", ${FRAMES}/((${t1}-${t0})/1000000000)}")

echo "[OK] decode done"
echo "     elapsed : ${dec_s} s"
echo "     fps     : ${dec_fps}"

# 可选：JPEG 硬编/硬解
echo
echo "------------------------------------------------------------"
echo "OPTIONAL: JPEG hardware encode/decode"
echo "------------------------------------------------------------"

if have_gst mppjpegenc; then
    JPEG="${OUT}/hw_${W}x${H}.jpg"
    gst-launch-1.0 -q \
        videotestsrc num-buffers=1 \
        ! "video/x-raw,format=I420,width=${W},height=${H},framerate=1/1" \
        ! videoconvert \
        ! "video/x-raw,format=NV12" \
        ! mppjpegenc \
        ! filesink location="${JPEG}" \
        >"${OUT}/jpeg_encode.log" 2>&1
    if [ $? -eq 0 ] && [ -s "${JPEG}" ]; then
        echo "[OK] JPEG encode: ${JPEG} ($(stat -c%s "${JPEG}") bytes)"
        if have_gst mppjpegdec; then
            gst-launch-1.0 -q \
                filesrc location="${JPEG}" \
                ! jpegparse \
                ! mppjpegdec output-format=NV12 \
                ! fakesink \
                >"${OUT}/jpeg_decode.log" 2>&1
            if [ $? -eq 0 ]; then
                echo "[OK] JPEG decode"
            else
                echo "[FAIL] JPEG decode; log: ${OUT}/jpeg_decode.log"
                tail -20 "${OUT}/jpeg_decode.log"
            fi
        fi
    else
        echo "[FAIL] JPEG encode; log: ${OUT}/jpeg_encode.log"
        tail -20 "${OUT}/jpeg_encode.log"
    fi
else
    echo "[SKIP] mppjpegenc not found"
fi

{
    echo "RK3588 MPP codec probe"
    echo "date: $(date)"
    echo "h264: ${H264}"
    echo "h264_bytes: ${size}"
    echo "encode_s: ${enc_s}"
    echo "encode_fps: ${enc_fps}"
    echo "decode_s: ${dec_s}"
    echo "decode_fps: ${dec_fps}"
    echo "mpp_service: $([ -e /dev/mpp_service ] && echo present || echo missing)"
} >"${OUT}/summary.txt"

echo
echo "============================================================"
echo "SUMMARY"
echo "  encoded : ${H264}"
echo "  size    : ${size} bytes"
echo "  encode  : ${enc_s} s, ${enc_fps} FPS"
echo "  decode  : ${dec_s} s, ${dec_fps} FPS"
echo "  report  : ${OUT}/summary.txt"
echo "============================================================"
