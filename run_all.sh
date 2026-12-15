#!/usr/bin/env bash
# Run all RK3588 MPP hardware encode checks in this kit.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SAMPLES="$HERE/samples/color_images/diff_30"
OUT="$HOME/rk3588_codec"

echo "============================================================"
echo "RK3588 MPP hardware encode kit"
echo "kit    : $HERE"
echo "output : $OUT"
echo "============================================================"

command -v gst-launch-1.0 >/dev/null 2>&1 || {
  echo "[FAIL] gst-launch-1.0 not found"
  exit 1
}

for e in mpph264enc mppvideodec mppjpegenc mppjpegdec jpegdec h264parse; do
  if gst-inspect-1.0 "$e" >/dev/null 2>&1; then
    echo "  [OK]   $e"
  else
    echo "  [FAIL] $e"
  fi
done

echo
echo "=== 1/3 H.264 hardware encode/decode probe ==="
bash "$HERE/scripts/rk3588_codec_probe.sh"

echo
echo "=== 2/3 H.264 hardware encode from sample images ==="
bash "$HERE/scripts/rk3588_encode_my_images.sh" "$SAMPLES"

echo
echo "=== 3/3 JPEG hardware encode/decode from sample images ==="
bash "$HERE/scripts/rk3588_jpeg_codec_images.sh" "$SAMPLES" "$OUT/jpeg"

echo
echo "============================================================"
echo "Done. Results are under: $OUT"
echo "============================================================"
