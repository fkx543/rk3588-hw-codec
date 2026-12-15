/*
 * mpp_jpegdec_test.c —— RK3588 / Rockchip MPP 硬件 JPEG 解码测试（直连 MPP，绕开 GStreamer）
 *
 * 为什么要绕过 GStreamer：
 *   gst 的 mppjpegdec 只透传它自己 caps 里声明的格式。单分量灰度 JPEG 在 MPP 里
 *   会解成 MPP_FMT_YUV400（单平面），如果插件没有声明 GRAY8 caps，pipeline 会
 *   在协商阶段就失败，看起来像"硬件不支持灰度"，其实硬件是能的。
 *   这个程序直接调用 MPP，按帧读取真实 fmt/stride，最接近硬件的真实能力。
 *
 * 编译：
 *     make            # 见同目录 Makefile / build.sh
 *
 * 用法：
 *     ./mpp_jpegdec_test a.jpg
 *     ./mpp_jpegdec_test --loops 50 a.jpg b.jpg c.jpg
 *     ./mpp_jpegdec_test --dump-yuv out.yuv --json r.json a.jpg
 *     ./mpp_jpegdec_test --force-nv12 a.jpg        # 让硬件输出 NV12 而不是单平面
 *
 * 输出：
 *     [ OK ] #0 file.jpg 1000x536 fmt=0x6 chroma=none stride=1008x544 buf=548352 1.83ms ...
 *     summary: frames=1 errors=0 total=1.83ms avg=1.83ms fps=546.4 throughput=66.6 MB/s
 *
 * 注意：
 *   - 宽度/高度不是 16 的倍数时，MPP 会把 stride 补到 16 的倍数，右/下边缘由硬件填充；
 *     本程序按 mpp_frame_get_width()/height() 裁剪后再写 Y 平面 / 算哈希。
 *   - 只 dump Y 平面（灰度码流本来就只需要 Y；NV12 的 Y 也与灰度完全一致）。
 */

#define _GNU_SOURCE

#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#if defined(__has_include)
#  if __has_include(<rockchip/rk_mpi.h>)
#    include <rockchip/rk_mpi.h>
#  else
#    include "rk_mpi.h"
#  endif
#else
#  include <rockchip/rk_mpi.h>
#endif

#ifndef MPP_FMT_YUV420SP
#define MPP_FMT_YUV420SP ((MppFrameFormat)0)
#endif

#define MAX_FILES 4096

typedef struct {
    const char *name;
    int ok;
    RK_U32 width, height;
    RK_U32 hor_stride, ver_stride;
    RK_U32 fmt;
    size_t buf_size;
    double ms;
    uint64_t hash;
} FileResult;

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
}

static uint64_t fnv1a(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ULL;
    while (n--) {
        h ^= (uint64_t)(*p++);
        h *= 1099511628211ULL;
    }
    return h;
}

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long n;

    if (!f) {
        fprintf(stderr, "open %s failed: %s\n", path, strerror(errno));
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "seek %s failed\n", path);
        fclose(f);
        return NULL;
    }
    buf = (unsigned char *)malloc((size_t)n + 16);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fprintf(stderr, "read %s failed\n", path);
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

/*
 * 解一帧。成功返回 0，并把帧信息写进 out。
 * dump 不为 NULL 时把 Y 平面（裁剪到 width x height）追加写入。
 */
static int decode_one(MppCtx ctx, MppApi *mpi, unsigned char *data, size_t size,
                      long timeout_ms, FILE *dump, FileResult *out)
{
    MppPacket pkt = NULL;
    MppFrame frame = NULL;
    MppBuffer buf = NULL;
    MPP_RET ret;
    double t0, deadline;
    RK_U32 w, h, hs, vs;
    MppFrameFormat fmt;
    uint8_t *base = NULL;
    size_t buf_size = 0;
    uint64_t hash = 0;

    memset(out, 0, sizeof(*out));
    out->ok = 0;

    ret = mpp_packet_init(&pkt, data, size);
    if (ret != MPP_OK || !pkt) {
        fprintf(stderr, "mpp_packet_init failed: %d\n", ret);
        return -1;
    }
    mpp_packet_set_data(pkt, data);
    mpp_packet_set_size(pkt, size);
    mpp_packet_set_pos(pkt, data);
    mpp_packet_set_length(pkt, size);
    mpp_packet_set_pts(pkt, 0);

    t0 = now_ms();
    deadline = t0 + (double)timeout_ms;

    ret = mpi->decode_put_packet(ctx, pkt);
    if (ret != MPP_OK) {
        fprintf(stderr, "decode_put_packet failed: %d (size=%lu)\n", ret, (unsigned long)size);
        mpp_packet_deinit(&pkt);
        return -2;
    }

    for (;;) {
        ret = mpi->decode_get_frame(ctx, &frame);
        if (ret == MPP_ERR_TIMEOUT) {
            /* 非阻塞模式下的"暂时没帧"，继续等 */
            ret = MPP_OK;
            frame = NULL;
        } else if (ret != MPP_OK) {
            fprintf(stderr, "decode_get_frame failed: %d\n", ret);
            mpp_packet_deinit(&pkt);
            return -3;
        }
        if (frame) {
            if (mpp_frame_get_info_change(frame)) {
                /* 没有设置外部 buffer group 时一般不会走到这里，保险处理一下 */
                mpi->control(ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);
                mpp_frame_deinit(&frame);
                frame = NULL;
            } else {
                break;
            }
        }
        if (now_ms() > deadline) {
            fprintf(stderr, "decode timeout after %ld ms\n", timeout_ms);
            mpp_packet_deinit(&pkt);
            return -4;
        }
        usleep(200);
    }

    out->ms = now_ms() - t0;
    mpp_packet_deinit(&pkt);

    w = mpp_frame_get_width(frame);
    h = mpp_frame_get_height(frame);
    hs = mpp_frame_get_hor_stride(frame);
    vs = mpp_frame_get_ver_stride(frame);
    fmt = mpp_frame_get_fmt(frame);
    buf = mpp_frame_get_buffer(frame);

    out->width = w;
    out->height = h;
    out->hor_stride = hs;
    out->ver_stride = vs;
    out->fmt = (RK_U32)fmt;

    if (buf) {
        base = (uint8_t *)mpp_buffer_get_ptr(buf);
        buf_size = mpp_buffer_get_size(buf);
    } else {
        buf_size = mpp_frame_get_buf_size(frame);
    }
    out->buf_size = buf_size;

    if (mpp_frame_get_errinfo(frame)) {
        fprintf(stderr, "frame errinfo=0x%x (hardware decode error)\n", mpp_frame_get_errinfo(frame));
        out->ok = 0;
        mpp_frame_deinit(&frame);
        return -5;
    }

    if (base && w && h && hs >= w) {
        RK_U32 y;
        uint8_t *row = (uint8_t *)malloc(w);
        if (!row) {
            mpp_frame_deinit(&frame);
            return -6;
        }
        for (y = 0; y < h; y++) {
            memcpy(row, base + (size_t)y * hs, w);
            if (dump)
                fwrite(row, 1, w, dump);
            hash = fnv1a(row, w) ^ (hash * 1099511628211ULL);
        }
        free(row);
    } else if (base) {
        hash = fnv1a(base, buf_size);
    }

    out->hash = hash;
    out->ok = 1;
    mpp_frame_deinit(&frame);
    return 0;
}

static void print_result(int idx, const FileResult *r, size_t bytes)
{
    const char *chroma = "unknown";
    size_t ysize = (size_t)r->hor_stride * r->ver_stride;

    if (r->buf_size < ysize + ysize / 4)
        chroma = "none(YUV400)";
    else if (r->buf_size < ysize * 7 / 4)
        chroma = "420";
    else if (r->buf_size < ysize * 5 / 2)
        chroma = "422";
    else
        chroma = "444";

    printf("[ OK ] #%-3d %-40s %4ux%-4u fmt=0x%-3x chroma=%-12s stride=%ux%u buf=%lu %7.3f ms %7.2f MB/s fnv=%016" PRIx64 "\n",
           idx, r->name, r->width, r->height, r->fmt, chroma,
           r->hor_stride, r->ver_stride, (unsigned long)r->buf_size, r->ms,
           r->ms > 0 ? (double)bytes / 1024.0 / 1024.0 / (r->ms / 1000.0) : 0.0,
           r->hash);
}

static void usage(const char *prog)
{
    printf("usage: %s [options] file1.jpg [file2.jpg ...]\n", prog);
    printf("  --loops N       每个文件重复解码 N 次（默认 1；0 = 一直解，Ctrl+C 停）\n");
    printf("  --dump-yuv FILE 把 Y 平面（裁剪后）追加写入 FILE\n");
    printf("  --force-nv12    强制输出 NV12（MPP_DEC_SET_OUTPUT_FORMAT=YUV420SP）\n");
    printf("  --timeout MS    单帧等待超时，默认 5000 ms\n");
    printf("  --json FILE     输出 JSON 汇总\n");
    printf("  --quiet         只在最后打印汇总\n");
}

int main(int argc, char **argv)
{
    MppCtx ctx = NULL;
    MppApi *mpi = NULL;
    MppFrameFormat out_fmt = MPP_FMT_YUV420SP;
    MppPollType timeout = MPP_POLL_NON_BLOCK;
    const char *json_path = NULL;
    const char *dump_path = NULL;
    FILE *dump = NULL;
    int loops = 1, quiet = 0, force_nv12 = 0;
    long timeout_ms = 5000;
    const char *files[MAX_FILES];
    int nfiles = 0, i, l, idx = 0;
    int errors = 0, frames = 0;
    double total_ms = 0.0, min_ms = 1e9, max_ms = 0.0;
    size_t total_bytes = 0;
    FileResult *results = NULL;
    MPP_RET ret;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--loops") && i + 1 < argc) {
            loops = atoi(argv[++i]);
        } else if (!strcmp(a, "--dump-yuv") && i + 1 < argc) {
            dump_path = argv[++i];
        } else if (!strcmp(a, "--json") && i + 1 < argc) {
            json_path = argv[++i];
        } else if (!strcmp(a, "--timeout") && i + 1 < argc) {
            timeout_ms = atol(argv[++i]);
        } else if (!strcmp(a, "--force-nv12")) {
            force_nv12 = 1;
        } else if (!strcmp(a, "--quiet")) {
            quiet = 1;
        } else if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            usage(argv[0]);
            return 0;
        } else if (a[0] == '-') {
            fprintf(stderr, "unknown option %s\n", a);
            usage(argv[0]);
            return 2;
        } else if (nfiles < MAX_FILES) {
            files[nfiles++] = a;
        }
    }
    if (!nfiles) {
        usage(argv[0]);
        return 2;
    }
    if (loops < 0)
        loops = 1;

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    if (dump_path) {
        dump = fopen(dump_path, "wb");
        if (!dump) {
            fprintf(stderr, "open %s failed: %s\n", dump_path, strerror(errno));
            return 2;
        }
    }

    ret = mpp_create(&ctx, &mpi);
    if (ret != MPP_OK || !ctx || !mpi) {
        fprintf(stderr, "mpp_create failed: %d\n"
                        "  -> 检查 /dev/mpp_service 是否存在、当前用户是否有权限（一般需要 root 或 video 组）\n", ret);
        return 3;
    }
    ret = mpp_init(ctx, MPP_CTX_DEC, MPP_VIDEO_CodingMJPEG);
    if (ret != MPP_OK) {
        fprintf(stderr, "mpp_init(MJPEG) failed: %d\n", ret);
        mpp_destroy(ctx);
        return 3;
    }

    mpi->control(ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout);

    if (force_nv12) {
        ret = mpi->control(ctx, MPP_DEC_SET_OUTPUT_FORMAT, &out_fmt);
        if (ret != MPP_OK)
            fprintf(stderr, "warn: MPP_DEC_SET_OUTPUT_FORMAT(YUV420SP) failed: %d\n", ret);
        else
            printf("info: force output NV12\n");
    }

    results = (FileResult *)calloc((size_t)nfiles, sizeof(FileResult));
    if (!results) {
        mpp_destroy(ctx);
        return 3;
    }

    double t_start = now_ms();
    for (l = 0; (loops == 0 || l < loops) && !g_stop; l++) {
        for (i = 0; i < nfiles; i++) {
            unsigned char *data;
            size_t size = 0;
            FileResult r;
            int ok;

            data = read_file(files[i], &size);
            if (!data) {
                errors++;
                continue;
            }
            ok = decode_one(ctx, mpi, data, size, timeout_ms, dump, &r);
            if (ok == 0 && r.ok) {
                const char *base_name = strrchr(files[i], '/');
                base_name = base_name ? base_name + 1 : files[i];
                r.name = base_name;
                frames++;
                total_ms += r.ms;
                if (r.ms < min_ms) min_ms = r.ms;
                if (r.ms > max_ms) max_ms = r.ms;
                total_bytes += size;
                if (l == 0 && !quiet)
                    print_result(idx, &r, size);
                if (l == 0)
                    results[i] = r;
                if (frames % 100 == 0 && !quiet) {
                    double el = (now_ms() - t_start) / 1000.0;
                    printf("progress: frames=%d elapsed=%.1fs fps=%.1f\n",
                           frames, el, el > 0 ? frames / el : 0.0);
                    fflush(stdout);
                }
            } else {
                errors++;
                fprintf(stderr, "[FAIL] %s (ret=%d)\n", files[i], ok);
                /* 失败后设备状态可能已脏，重建解码器 */
                mpp_destroy(ctx);
                ctx = NULL;
                mpi = NULL;
                if (mpp_create(&ctx, &mpi) != MPP_OK ||
                    mpp_init(ctx, MPP_CTX_DEC, MPP_VIDEO_CodingMJPEG) != MPP_OK) {
                    fprintf(stderr, "fatal: recreate decoder failed\n");
                    free(data);
                    free(results);
                    return 3;
                }
                mpi->control(ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout);
                if (force_nv12)
                    mpi->control(ctx, MPP_DEC_SET_OUTPUT_FORMAT, &out_fmt);
            }
            idx++;
            free(data);
        }
    }

    /* EOS：让解码器把内部缓存的帧吐完（packet 要等解码器用完再释放） */
    {
        MppPacket eos = NULL;
        MppFrame frame = NULL;
        if (mpp_packet_init(&eos, NULL, 0) == MPP_OK && eos) {
            mpp_packet_set_eos(eos);
            mpi->decode_put_packet(ctx, eos);
            while (mpi->decode_get_frame(ctx, &frame) == MPP_OK && frame) {
                mpp_frame_deinit(&frame);
                frame = NULL;
            }
            mpp_packet_deinit(&eos);
        }
    }

    printf("------------------------------------------------------------------------------\n");
    printf("summary: frames=%d errors=%d total=%.2f ms avg=%.3f ms min=%.3f ms max=%.3f ms fps=%.1f throughput=%.2f MB/s\n",
           frames, errors, total_ms,
           frames ? total_ms / frames : 0.0,
           frames ? min_ms : 0.0,
           frames ? max_ms : 0.0,
           total_ms > 0 ? frames * 1000.0 / total_ms : 0.0,
           total_ms > 0 ? (double)total_bytes / 1024.0 / 1024.0 / (total_ms / 1000.0) : 0.0);

    if (json_path) {
        FILE *jf = fopen(json_path, "w");
        if (jf) {
            fprintf(jf, "{\n  \"frames\": %d,\n  \"errors\": %d,\n", frames, errors);
            fprintf(jf, "  \"total_ms\": %.3f,\n  \"avg_ms\": %.3f,\n",
                    total_ms, frames ? total_ms / frames : 0.0);
            fprintf(jf, "  \"fps\": %.2f,\n  \"bytes\": %lu,\n  \"files\": [\n",
                    total_ms > 0 ? frames * 1000.0 / total_ms : 0.0, (unsigned long)total_bytes);
            for (i = 0; i < nfiles; i++) {
                fprintf(jf, "    {\"file\": \"%s\", \"ok\": %s, \"width\": %u, \"height\": %u, "
                            "\"hor_stride\": %u, \"ver_stride\": %u, \"fmt\": %u, \"buf\": %lu, \"ms\": %.4f}%s\n",
                        files[i], results[i].ok ? "true" : "false",
                        results[i].width, results[i].height,
                        results[i].hor_stride, results[i].ver_stride,
                        results[i].fmt, (unsigned long)results[i].buf_size, results[i].ms,
                        i + 1 < nfiles ? "," : "");
            }
            fprintf(jf, "  ]\n}\n");
            fclose(jf);
            printf("json: %s\n", json_path);
        }
    }

    if (dump)
        fclose(dump);
    free(results);
    mpi->reset(ctx);
    mpp_destroy(ctx);
    return errors ? 1 : 0;
}
