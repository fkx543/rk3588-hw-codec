/*
 * rk_hw_codec.c — RK3588 MPP hardware codec CLI (complete C source)
 *
 * This program builds GStreamer pipelines that use Rockchip MPP elements:
 *   mpph264enc  : H.264 hardware encoder
 *   mppjpegenc  : JPEG hardware encoder
 *   mppvideodec : H.264 hardware decoder
 *   mppjpegdec  : JPEG hardware decoder
 *
 * It does not invoke a shell or a .sh wrapper. All paths are escaped before
 * being inserted into the GStreamer launch description.
 *
 * Build:
 *   make
 *
 * Modes:
 *   encode-h264  : JPEG/PNG image (or JPEG sequence) -> .h264
 *   encode-jpeg  : JPEG/PNG image -> .jpg
 *   decode-jpeg  : JPEG -> .png (default) or raw NV12 (--raw)
 *   decode-h264  : H.264 -> .png (default) or raw NV12 (--raw)
 *
 * Examples:
 *   ./rk_hw_codec encode-h264 --input samples/color_images/diff_30/1_left_color.jpg \
 *       --output /tmp/out.h264 --width 1280 --height 720 --frames 300
 *
 *   ./rk_hw_codec encode-h264 --pattern "samples/color_images/diff_30/frame_%04d.jpg" \
 *       --start 0 --stop 299 --output /tmp/seq.h264
 *
 *   ./rk_hw_codec encode-jpeg --input samples/color_images/diff_30/1_left_color.jpg \
 *       --output /tmp/out.jpg
 *
 *   ./rk_hw_codec decode-jpeg --input /tmp/out.jpg --output /tmp/out.png
 *   ./rk_hw_codec decode-h264 --input /tmp/out.h264 --output /tmp/out.png
 *
 * Requirements:
 *   gstreamer1.0-tools / gstreamer1.0-plugins-* and the vendor's MPP plugin
 *   (mpph264enc, mppjpegenc, mppvideodec, mppjpegdec).
 */

#include <gst/gst.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef enum {
    MODE_ENCODE_H264,
    MODE_ENCODE_JPEG,
    MODE_DECODE_JPEG,
    MODE_DECODE_H264
} Mode;

typedef struct {
    Mode mode;
    const char *input;
    const char *pattern;
    const char *output;
    int width;
    int height;
    int fps;
    int frames;
    int start;
    int stop;
    int raw;
    int bitrate;
} Options;

static void usage(const char *argv0)
{
    fprintf(stderr,
        "Usage:\n"
        "  %s encode-h264 --input FILE --output FILE [--width W --height H --frames N] [--bitrate KBPS]\n"
        "  %s encode-h264 --pattern 'frame_%%04d.jpg' --start N --stop N --output FILE\n"
        "  %s encode-jpeg --input FILE --output FILE\n"
        "  %s decode-jpeg --input FILE --output FILE [--raw]\n"
        "  %s decode-h264 --input FILE --output FILE [--raw]\n"
        "\n"
        "Options:\n"
        "  --input FILE      single input image/bitstream\n"
        "  --pattern PATTERN JPEG sequence pattern (multifilesrc)\n"
        "  --start N         first sequence index (default 0)\n"
        "  --stop N          last sequence index (default start+frames-1)\n"
        "  --frames N        single-image repeat count (default 300)\n"
        "  --width W         scale width before encode (0 = keep source)\n"
        "  --height H        scale height before encode (0 = keep source)\n"
        "  --fps N           sequence framerate (default 30)\n"
        "  --bitrate KBPS    optional mpph264enc bitrate\n"
        "  --raw             decode to raw NV12 instead of PNG\n",
        argv0, argv0, argv0, argv0, argv0);
}

static int parse_int(const char *value, int *out)
{
    char *end = NULL;
    long parsed;
    if (value == NULL || *value == '\0') return 0;
    parsed = strtol(value, &end, 10);
    if (end == value || *end != '\0') return 0;
    *out = (int)parsed;
    return 1;
}

static int parse_args(int argc, char **argv, Options *opt)
{
    int i;
    memset(opt, 0, sizeof(*opt));
    opt->fps = 30;
    opt->frames = 300;
    opt->stop = -1;

    if (argc < 2) return 0;
    if (strcmp(argv[1], "encode-h264") == 0) opt->mode = MODE_ENCODE_H264;
    else if (strcmp(argv[1], "encode-jpeg") == 0) opt->mode = MODE_ENCODE_JPEG;
    else if (strcmp(argv[1], "decode-jpeg") == 0) opt->mode = MODE_DECODE_JPEG;
    else if (strcmp(argv[1], "decode-h264") == 0) opt->mode = MODE_DECODE_H264;
    else return 0;

    for (i = 2; i < argc; ++i) {
        const char *key = argv[i];
        const char *val = (i + 1 < argc) ? argv[i + 1] : NULL;
        if (strcmp(key, "--input") == 0 && val) { opt->input = val; ++i; }
        else if (strcmp(key, "--pattern") == 0 && val) { opt->pattern = val; ++i; }
        else if (strcmp(key, "--output") == 0 && val) { opt->output = val; ++i; }
        else if (strcmp(key, "--start") == 0 && val) { if (!parse_int(val, &opt->start)) return 0; ++i; }
        else if (strcmp(key, "--stop") == 0 && val) { if (!parse_int(val, &opt->stop)) return 0; ++i; }
        else if (strcmp(key, "--frames") == 0 && val) { if (!parse_int(val, &opt->frames)) return 0; ++i; }
        else if (strcmp(key, "--width") == 0 && val) { if (!parse_int(val, &opt->width)) return 0; ++i; }
        else if (strcmp(key, "--height") == 0 && val) { if (!parse_int(val, &opt->height)) return 0; ++i; }
        else if (strcmp(key, "--fps") == 0 && val) { if (!parse_int(val, &opt->fps)) return 0; ++i; }
        else if (strcmp(key, "--bitrate") == 0 && val) { if (!parse_int(val, &opt->bitrate)) return 0; ++i; }
        else if (strcmp(key, "--raw") == 0) { opt->raw = 1; }
        else if (strcmp(key, "--help") == 0 || strcmp(key, "-h") == 0) { return 0; }
        else return 0;
    }

    if (opt->frames < 1) opt->frames = 1;
    if (opt->fps < 1) opt->fps = 1;
    if (opt->stop < opt->start) opt->stop = opt->start + opt->frames - 1;
    if (opt->input == NULL && opt->pattern == NULL) return 0;
    if (opt->output == NULL) return 0;
    return 1;
}

/* Escape a GStreamer launch-description string value: backslash and quote. */
static char *quote_value(const char *value)
{
    GString *out = g_string_new("\"");
    const char *p;
    if (value == NULL) value = "";
    for (p = value; *p; ++p) {
        if (*p == '\\' || *p == '"') g_string_append_c(out, '\\');
        g_string_append_c(out, *p);
    }
    g_string_append_c(out, '"');
    return g_string_free(out, FALSE);
}

static gboolean has_suffix(const char *path, const char *suffix)
{
    size_t plen, slen;
    if (path == NULL || suffix == NULL) return FALSE;
    plen = strlen(path);
    slen = strlen(suffix);
    if (plen < slen) return FALSE;
    return strcasecmp(path + plen - slen, suffix) == 0;
}

static char *build_scale_caps(const Options *opt)
{
    if (opt->width > 0 && opt->height > 0) {
        return g_strdup_printf("video/x-raw,format=NV12,width=%d,height=%d", opt->width, opt->height);
    }
    if (opt->width > 0) {
        return g_strdup_printf("video/x-raw,format=NV12,width=%d", opt->width);
    }
    if (opt->height > 0) {
        return g_strdup_printf("video/x-raw,format=NV12,height=%d", opt->height);
    }
    return g_strdup("video/x-raw,format=NV12");
}

static char *build_pipeline(const Options *opt)
{
    char *input = quote_value(opt->input ? opt->input : opt->pattern);
    char *output = quote_value(opt->output);
    char *caps = build_scale_caps(opt);
    char *pipeline = NULL;

    if (opt->mode == MODE_ENCODE_H264) {
        gboolean is_png = opt->pattern == NULL && has_suffix(opt->input, ".png");
        const char *decoder = is_png ? "pngdec" : "jpegparse ! jpegdec";
        char *source = NULL;
        char *bitrate = opt->bitrate > 0
            ? g_strdup_printf(" bitrate=%d", opt->bitrate) : g_strdup("");
        if (opt->pattern != NULL) {
            source = g_strdup_printf(
                "multifilesrc location=%s start-index=%d stop-index=%d "
                "caps=\"image/jpeg,framerate=%d/1\" ! jpegparse ! jpegdec",
                input, opt->start, opt->stop, opt->fps);
            pipeline = g_strdup_printf(
                "%s ! videoconvert ! videoscale ! %s "
                "! mpph264enc%s ! h264parse "
                "! video/x-h264,stream-format=byte-stream,alignment=au "
                "! filesink location=%s",
                source, caps, bitrate, output);
        } else {
            source = g_strdup_printf(
                "filesrc location=%s ! %s",
                input, decoder);
            pipeline = g_strdup_printf(
                "%s ! videoconvert ! videoscale ! %s ! imagefreeze num-buffers=%d "
                "! mpph264enc%s ! h264parse "
                "! video/x-h264,stream-format=byte-stream,alignment=au "
                "! filesink location=%s",
                source, caps, opt->frames, bitrate, output);
        }
        g_free(source);
        g_free(bitrate);
    } else if (opt->mode == MODE_ENCODE_JPEG) {
        const char *decoder = has_suffix(opt->input, ".png")
            ? "pngdec" : "jpegparse ! jpegdec";
        pipeline = g_strdup_printf(
            "filesrc location=%s ! %s ! videoconvert ! videoscale ! %s "
            "! mppjpegenc ! filesink location=%s",
            input, decoder, caps, output);
    } else if (opt->mode == MODE_DECODE_JPEG) {
        pipeline = g_strdup_printf(
            "filesrc location=%s ! jpegparse ! mppjpegdec output-format=NV12 "
            "! videoconvert ! %s filesink location=%s",
            input, opt->raw ? "" : "pngenc !", output);
    } else {
        pipeline = g_strdup_printf(
            "filesrc location=%s ! h264parse ! mppvideodec "
            "! videoconvert ! %s filesink location=%s",
            input, opt->raw ? "" : "pngenc !", output);
    }

    g_free(input);
    g_free(output);
    g_free(caps);
    return pipeline;
}

int main(int argc, char **argv)
{
    Options opt;
    char *pipeline_text;
    GError *error = NULL;
    GstElement *pipeline;
    GstBus *bus;
    GstMessage *message;
    int result = 1;

    if (!parse_args(argc, argv, &opt)) {
        usage(argv[0]);
        return 2;
    }

    gst_init(NULL, NULL);
    pipeline_text = build_pipeline(&opt);
    if (pipeline_text == NULL) {
        fprintf(stderr, "failed to build pipeline\n");
        return 2;
    }

    fprintf(stderr, "pipeline: %s\n", pipeline_text);
    pipeline = gst_parse_launch(pipeline_text, &error);
    if (pipeline == NULL) {
        fprintf(stderr, "gst_parse_launch failed: %s\n", error ? error->message : "unknown");
        if (error) g_error_free(error);
        g_free(pipeline_text);
        return 1;
    }

    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        fprintf(stderr, "failed to set pipeline PLAYING (MPP plugin missing?)\n");
        gst_object_unref(pipeline);
        g_free(pipeline_text);
        return 1;
    }

    bus = gst_element_get_bus(pipeline);
    message = gst_bus_timed_pop_filtered(
        bus, GST_CLOCK_TIME_NONE,
        (GstMessageType)(GST_MESSAGE_ERROR | GST_MESSAGE_EOS));

    if (message != NULL) {
        if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
            GError *err = NULL;
            gchar *debug = NULL;
            gst_message_parse_error(message, &err, &debug);
            fprintf(stderr, "GStreamer error: %s\n", err ? err->message : "unknown");
            if (debug) fprintf(stderr, "debug: %s\n", debug);
            if (err) g_error_free(err);
            g_free(debug);
        } else {
            fprintf(stderr, "done: %s\n", opt.output);
            result = 0;
        }
        gst_message_unref(message);
    } else {
        fprintf(stderr, "no bus message (timeout)\n");
    }

    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(bus);
    gst_object_unref(pipeline);
    g_free(pipeline_text);
    return result;
}
