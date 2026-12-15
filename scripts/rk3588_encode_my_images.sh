#!/usr/bin/env bash
# rk3588_encode_my_images.sh
# 用之前的彩色 JPEG 图片做 RK3588 MPP 硬件 H.264 编码，再硬解验证。
#
# 用法：
#   bash rk3588_encode_my_images.sh
#   bash rk3588_encode_my_images.sh ~/color_images/diff_30
#   bash rk3588_encode_my_images.sh ~/color_images/diff_30 --save-frames
#
# 输出：
#   ~/rk3588_codec/seq/                 300 帧输入序列
#   ~/rk3588_codec/my_images_1280x720.h264
#   ~/rk3588_codec/summary.txt
#   ~/rk3588_codec/decoded/             可选，解码后的 PNG

set -u

SRC="${1:-$HOME/color_images/diff_30}"
SAVE_FRAMES=0
if [ "${2:-}" = "--save-frames" ]; then
    SAVE_FRAMES=1
fi

OUT="$HOME/rk3588_codec"
SEQ="$OUT/seq"
W=1280
H=720
FRAMES=300
FPS=30
H264="$OUT/my_images_${W}x${H}.h264"

mkdir -p "$OUT"

have_cmd() { command -v "$1" >/dev/null 2>&1; }
have_gst() { gst-inspect-1.0 "$1" >/dev/null 2>&1; }

echo "============================================================"
echo "RK3588 MPP encode/decode with my images"
echo "source : $SRC"
echo "output : $OUT"
echo "size   : ${W}x${H}, frames=${FRAMES}, fps=${FPS}"
echo "============================================================"

if [ ! -d "$SRC" ]; then
    echo "[FAIL] source dir not found: $SRC"
    exit 1
fi

mapfile -t FILES < <(find "$SRC" -maxdepth 1 -type f -name "*.jpg" | sort)
if [ "${#FILES[@]}" -eq 0 ]; then
    echo "[FAIL] no jpg in $SRC"
    exit 1
fi
echo "[OK] source jpg: ${#FILES[@]}"

for e in jpegdec videoconvert videoscale mpph264enc mppvideodec h264parse; do
    if have_gst "$e"; then
        echo "  [OK]   $e"
    else
        echo "  [FAIL] $e"
        exit 1
    fi
done
echo "[INFO] /dev/mpp_service: $([ -e /dev/mpp_service ] && echo present || echo MISSING)"

rm -rf "$SEQ"
mkdir -p "$SEQ"
for ((i=0; i<FRAMES; i++)); do
    src="${FILES[$((i % ${#FILES[@]}))]}"
    dst="$SEQ/frame_$(printf '%04d' "$i").jpg"
    cp "$src" "$dst"
done
echo "[OK] sequence: $SEQ ($(find "$SEQ" -name '*.jpg' | wc -l) frames)"

echo
echo "------------------------------------------------------------"
echo "ENCODE: $SEQ -> jpegdec -> videoscale -> mpph264enc"
echo "------------------------------------------------------------"

t0=$(date +%s%N)
gst-launch-1.0 -q \
    multifilesrc location="$SEQ/frame_%04d.jpg" start-index=0 stop-index=$((FRAMES-1)) \
    caps="image/jpeg,framerate=${FPS}/1" \
    ! jpegdec \
    ! videoconvert \
    ! videoscale \
    ! "video/x-raw,format=NV12,width=${W},height=${H}" \
    ! mpph264enc \
    ! h264parse \
    ! "video/x-h264,stream-format=byte-stream,alignment=au" \
    ! filesink location="$H264" \
    >"$OUT/encode_images.log" 2>&1
rc=$?
t1=$(date +%s%N)

if [ "$rc" -ne 0 ]; then
    echo "[FAIL] encode rc=$rc"
    tail -40 "$OUT/encode_images.log"
    exit 1
fi

enc_s=$(awk "BEGIN{printf \"%.3f\", (${t1}-${t0})/1000000000}")
enc_fps=$(awk "BEGIN{printf \"%.2f\", ${FRAMES}/((${t1}-${t0})/1000000000)}")
size=$(stat -c%s "$H264" 2>/dev/null || echo 0)

echo "[OK] encode done"
echo "     elapsed : ${enc_s} s"
echo "     fps     : ${enc_fps}"
echo "     file    : ${H264}"
echo "     size    : ${size} bytes"

if [ "$size" -le 0 ]; then
    echo "[FAIL] output empty"
    exit 1
fi

echo
echo "------------------------------------------------------------"
echo "DECODE: $H264 -> h264parse -> mppvideodec"
echo "------------------------------------------------------------"

if [ "$SAVE_FRAMES" -eq 1 ]; then
    mkdir -p "$OUT/decoded"
    rm -f "$OUT/decoded"/*.png
    t0=$(date +%s%N)
    gst-launch-1.0 -q \
        filesrc location="$H264" \
        ! h264parse \
        ! mppvideodec \
        ! videoconvert \
        ! pngenc \
        ! multifilesink location="$OUT/decoded/frame_%04d.png" \
        >"$OUT/decode_images.log" 2>&1
    rc=$?
    t1=$(date +%s%N)
    if [ "$rc" -eq 0 ]; then
        echo "[OK] decoded PNG: $OUT/decoded ($(find "$OUT/decoded" -name '*.png' | wc -l) files)"
    else
        echo "[FAIL] decode/save rc=$rc"
        tail -40 "$OUT/decode_images.log"
    fi
else
    t0=$(date +%s%N)
    gst-launch-1.0 -q \
        filesrc location="$H264" \
        ! h264parse \
        ! mppvideodec \
        ! fakesink sync=false \
        >"$OUT/decode_images.log" 2>&1
    rc=$?
    t1=$(date +%s%N)
    if [ "$rc" -ne 0 ]; then
        echo "[FAIL] decode rc=$rc"
        tail -40 "$OUT/decode_images.log"
        exit 1
    fi
fi

dec_s=$(awk "BEGIN{printf \"%.3f\", (${t1}-${t0})/1000000000}")
dec_fps=$(awk "BEGIN{printf \"%.2f\", ${FRAMES}/((${t1}-${t0})/1000000000)}")

echo "[OK] decode done"
echo "     elapsed : ${dec_s} s"
echo "     fps     : ${dec_fps}"

{
    echo "RK3588 encode/decode my images"
    echo "date: $(date)"
    echo "source: $SRC"
    echo "h264: $H264"
    echo "h264_bytes: $size"
    echo "encode_s: $enc_s"
    echo "encode_fps: $enc_fps"
    echo "decode_s: $dec_s"
    echo "decode_fps: $dec_fps"
    echo "mpp_service: $([ -e /dev/mpp_service ] && echo present || echo missing)"
} >"$OUT/summary_images.txt"

echo
echo "============================================================"
echo "SUMMARY"
echo "  encoded : $H264"
echo "  size    : $size bytes"
echo "  encode  : ${enc_s} s, ${enc_fps} FPS"
echo "  decode  : ${dec_s} s, ${dec_fps} FPS"
echo "  report  : $OUT/summary_images.txt"
echo "============================================================"
