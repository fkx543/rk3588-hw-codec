#!/usr/bin/env bash
# rk3588_jpeg_codec_images.sh
# 用之前的图片做 RK3588 MPP JPEG 硬件编码 + 硬件解码验证。
#
# 输入可以是：
#   - 彩色 JPEG（3 分量，jpegdec 可解）
#   - 灰度 PNG（pngdec 可解）
#
# 用法：
#   bash rk3588_jpeg_codec_images.sh
#   bash rk3588_jpeg_codec_images.sh ~/color_images/diff_30
#   bash rk3588_jpeg_codec_images.sh ~/gray_images
#
# 输出：
#   ~/rk3588_codec/jpeg/<原名>_hw.jpg
#   ~/rk3588_codec/jpeg_summary.csv
#   ~/rk3588_codec/jpeg_encode.log
#   ~/rk3588_codec/jpeg_decode.log

set -u

SRC="${1:-$HOME/color_images/diff_30}"
OUT="${2:-$HOME/rk3588_codec/jpeg}"

mkdir -p "$OUT"

have_gst() { gst-inspect-1.0 "$1" >/dev/null 2>&1; }

echo "============================================================"
echo "RK3588 MPP JPEG encode/decode on my images"
echo "source : $SRC"
echo "output : $OUT"
echo "============================================================"

if [ ! -d "$SRC" ]; then
    echo "[FAIL] source dir not found: $SRC"
    exit 1
fi

for e in mppjpegenc mppjpegdec jpegdec pngdec videoconvert; do
    if have_gst "$e"; then
        echo "  [OK]   $e"
    else
        echo "  [FAIL] $e"
    fi
done

if ! have_gst mppjpegenc; then
    echo "[FAIL] mppjpegenc not found; no hardware JPEG encode"
    exit 1
fi
if ! have_gst mppjpegdec; then
    echo "[FAIL] mppjpegdec not found; no hardware JPEG decode"
    exit 1
fi

CSV="$OUT/../jpeg_summary.csv"
echo "file,src_bytes,hw_jpg_bytes,encode_ok,decode_ok" >"$CSV"

enc_ok=0
dec_ok=0
total=0

shopt -s nullglob
for f in "$SRC"/*.jpg "$SRC"/*.png; do
    ext="${f##*.}"
    ext="$(echo "$ext" | tr 'A-Z' 'a-z')"
    base="$(basename "$f")"
    base="${base%.*}"
    dst="$OUT/${base}_hw.jpg"

    total=$((total+1))
    src_bytes=$(stat -c%s "$f" 2>/dev/null || echo 0)

    echo
    echo "------------------------------------------------------------"
    echo "[$total] $base  ($ext, $src_bytes bytes)"
    echo "------------------------------------------------------------"

    if [ "$ext" = "jpg" ] || [ "$ext" = "jpeg" ]; then
        # 彩色 JPEG 输入
        gst-launch-1.0 -q \
            filesrc location="$f" \
            ! jpegparse ! jpegdec \
            ! videoconvert \
            ! "video/x-raw,format=NV12" \
            ! mppjpegenc \
            ! filesink location="$dst" \
            >>"$OUT/../jpeg_encode.log" 2>&1
        rc=$?
    elif [ "$ext" = "png" ]; then
        # 灰度/彩色 PNG 输入
        gst-launch-1.0 -q \
            filesrc location="$f" \
            ! "image/png" ! pngdec \
            ! videoconvert \
            ! "video/x-raw,format=NV12" \
            ! mppjpegenc \
            ! filesink location="$dst" \
            >>"$OUT/../jpeg_encode.log" 2>&1
        rc=$?
    else
        echo "[SKIP] unsupported extension"
        echo "$base,$src_bytes,0,SKIP,SKIP" >>"$CSV"
        continue
    fi

    if [ "$rc" -ne 0 ] || [ ! -s "$dst" ]; then
        echo "[FAIL] encode rc=$rc"
        echo "$base,$src_bytes,0,FAIL,SKIP" >>"$CSV"
        continue
    fi

    enc_ok=$((enc_ok+1))
    jpg_bytes=$(stat -c%s "$dst" 2>/dev/null || echo 0)
    echo "[OK] encode -> $dst ($jpg_bytes bytes)"

    gst-launch-1.0 -q \
        filesrc location="$dst" \
        ! jpegparse ! mppjpegdec output-format=NV12 \
        ! fakesink \
        >>"$OUT/../jpeg_decode.log" 2>&1
    rc=$?
    if [ "$rc" -eq 0 ]; then
        dec_ok=$((dec_ok+1))
        echo "[OK] decode"
        echo "$base,$src_bytes,$jpg_bytes,OK,OK" >>"$CSV"
    else
        echo "[FAIL] decode rc=$rc"
        echo "$base,$src_bytes,$jpg_bytes,OK,FAIL" >>"$CSV"
    fi
done

echo
echo "============================================================"
echo "RESULT"
echo "  total : $total"
echo "  encode: $enc_ok"
echo "  decode: $dec_ok"
echo "  output: $OUT"
echo "  csv   : $CSV"
echo "  logs  : $OUT/../jpeg_encode.log, $OUT/../jpeg_decode.log"
echo "============================================================"

[ "$enc_ok" -gt 0 ] && exit 0 || exit 1
