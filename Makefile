CC ?= gcc
PKG_CONFIG ?= pkg-config

GST_CFLAGS := $(shell $(PKG_CONFIG) --cflags gstreamer-1.0 2>/dev/null)
GST_LIBS := $(shell $(PKG_CONFIG) --libs gstreamer-1.0 2>/dev/null)
MPP_LIBS ?= -lrockchip_mpp

CFLAGS ?= -O2 -g -Wall -Wextra
CPPFLAGS += $(GST_CFLAGS)

all: rk_hw_codec

rk_hw_codec: src/rk_hw_codec.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $< $(GST_LIBS)

# Optional: direct MPP JPEG decoder (bypasses GStreamer caps).
mpp_jpegdec_test: src/mpp_jpegdec_test.c
	$(CC) $(CFLAGS) -o $@ $< $(MPP_LIBS)

clean:
	rm -f rk_hw_codec mpp_jpegdec_test

.PHONY: all clean
