/* Standalone, optional MA1 register release renderer. The load/CRC and
   WAVE helpers follow ma1regplay.c. The original interface is unchanged.
   Any supplied SSC-MA1 executable is read as instrument data only. */
#include "ma1_ssc_compile.h"
#include "ma1_ssc_input.h"
#include "ma_cli_path.h"
#include <fenv.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_STREAM = 65536, SSC_PE_SIZE = 401408, SSC_BANK_OFFSET = 0x561fc };
enum { WORDS, RESTS, NOTES, TIES, TICKS, FRAMES, PEAK, BURST, HELD, STARTS };
enum { ERROR_EXIT = 1, USAGE_EXIT = 2, WARNING_EXIT = 3, SILENT_EXIT = 4, RECOVERED_EXIT = 5 };

static uint8_t *load_file(const ma_path_char *path, int bank, size_t *size) {
    FILE *f = ma_input(path);
    if (!f) {
        ma_path_error(path);
        return NULL;
    }
    long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    int ok = n > 0 && (uintmax_t)n <= SIZE_MAX &&
             (bank ? n == MA1_SSC_SIZE || n == SSC_PE_SIZE :
                     n >= 10 && (uintmax_t)n <= UINT32_MAX + UINT64_C(10)) &&
             !fseek(f, 0, SEEK_SET);
    uint8_t *p = ok ? malloc((size_t)n) : NULL;
    ok = p && fread(p, 1, (size_t)n, f) == (size_t)n && fgetc(f) == EOF && !ferror(f);
    if (fclose(f) || !ok) {
        free(p);
        return NULL;
    }
    *size = (size_t)n;
    return p;
}

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = UINT32_MAX;
    while (n--) {
        c ^= *p++;
        for (unsigned i = 0; i < 8; ++i)
            c = (c >> 1) ^ ((c & 1) ? UINT32_C(0xedb88320) : 0);
    }
    return c ^ UINT32_MAX;
}

static int read_bank(const ma_path_char *path, uint8_t bank[MA1_SSC_SIZE]) {
    size_t n;
    uint8_t *p = load_file(path, 1, &n);
    if (!p)
        return 0;
    const uint8_t *records = n == MA1_SSC_SIZE ? p : p + SSC_BANK_OFFSET;
    int ok = (n == MA1_SSC_SIZE || crc32(p, n) == UINT32_C(0x78a2ef37)) &&
             crc32(records, MA1_SSC_SIZE) == UINT32_C(0x1abbbca9);
    if (ok)
        memcpy(bank, records, MA1_SSC_SIZE);
    free(p);
    return ok;
}

static uint16_t score_crc(const uint8_t *p, size_t size) {
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < size; ++i) {
        crc ^= (uint16_t)p[i] << 8;
        for (unsigned j = 0; j < 8; ++j)
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    }
    return crc;
}

/* A complete MMMD including its complemented CRC leaves residue 1d0f.
   ma1render also accepts a second, uncomplemented CRC outside MMMD. */
static int container_ok(const uint8_t *p, size_t size) {
    if (size < 10 || memcmp(p, "MMMD", 4))
        return 0;
    uint32_t n = (uint32_t)p[4] << 24 | (uint32_t)p[5] << 16 |
                 (uint32_t)p[6] << 8 | p[7];
    if (n < 2 || n > size - 8)
        return 0;
    size_t tail = size - 8 - n;
    if (tail && (tail != 2 || p[size - 2] != 0x1d || p[size - 1] != 0x0f))
        return 0;
    return score_crc(p, size - tail) == 0x1d0f;
}

/* Only accept a complete legacy score with a track and sequence ending
   exactly at the declared MMMD boundary. Space for an existing checksum,
   even a bad one, rules out recovery. This is not an integrity check. */
static uint32_t size_be(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8 | p[3];
}

static int next_chunk(const uint8_t *data, size_t size, size_t *pos,
                      const char tag[4], size_t minimum) {
    if (*pos > size || size - *pos < 8 || memcmp(data + *pos, tag, 4))
        return 0;
    uint32_t n = size_be(data + *pos + 4);
    if (n < minimum || n > size - *pos - 8)
        return 0;
    *pos += 8 + (size_t)n;
    return 1;
}

/* Return zero only for a different layout. The payload of a complete
   checksum-free sequence can coincidentally have the valid CRC residue. */
static int recover_crc(uint8_t **input, size_t *size) {
    uint8_t *p = *input;
    size_t n = *size, pos = 8;
    if (n < 10 || n > SIZE_MAX - 2 || n - 6 > UINT32_MAX ||
        memcmp(p, "MMMD", 4) || size_be(p + 4) != n - 8 ||
        !next_chunk(p, n, &pos, "CNTI", 5))
        return 0;
    size_t tr = pos;
    if (!next_chunk(p, n, &pos, "MTR\0", 6) || pos != n || p[tr+8] || p[tr+9])
        return 0;
    pos = tr + 14;
    if (!next_chunk(p, n, &pos, "Mtsu", 1) ||
        !next_chunk(p, n, &pos, "Mtsq", 1) || pos != n)
        return 0;

    p = realloc(p, n + 2);
    if (!p)
        return -1;
    *input = p;
    *size = n + 2;
    uint32_t length = (uint32_t)(n - 6);
    for (unsigned i = 0; i < 4; ++i)
        p[4+i] = (uint8_t)(length >> (24 - 8*i));
    uint16_t crc = (uint16_t)~score_crc(p, n);
    p[n] = (uint8_t)(crc >> 8);
    p[n+1] = (uint8_t)crc;
    return container_ok(p, *size) ? 1 : -1;
}

typedef struct {
    FILE *file;
    uint32_t frames, peak;
    int failed;
} wav_sink;

static void le32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(v >> (8 * i));
}

static int wav_header(FILE *file, uint32_t frames) {
    uint8_t header[44] = "RIFF....WAVEfmt ";
    le32(header + 4, 36 + 2 * frames);
    le32(header + 16, 16);
    header[20] = header[22] = 1;
    le32(header + 24, 48000);
    le32(header + 28, 96000);
    header[32] = 2;
    header[34] = 16;
    memcpy(header + 36, "data", 4);
    le32(header + 40, 2 * frames);
    return fwrite(header, 1, sizeof header, file) == sizeof header;
}

/* Defined by ma1_reg521.c. Supply an explicit stop flag from the MMMD
   metadata, because the register image has lost the MspI record. */
int ma1_reg521_image(const uint8_t *image, size_t size, int stop, ma1_sink sink,
                     void *ctx, uint32_t info[10], uint32_t *extra);

static int write_pcm(void *ctx, const int16_t *pcm, unsigned frames) {
    wav_sink *wav = ctx;
    uint8_t buf[1024];
    if (frames > sizeof buf / 2 || frames > (UINT32_MAX - 36) / 2 - wav->frames) {
        wav->failed = 1;
        return 0;
    }
    for (unsigned i = 0; i < frames; ++i) {
        uint32_t mag = (uint32_t)abs((int)pcm[i]);
        if (mag > wav->peak)
            wav->peak = mag;
        if (wav->file) {
            buf[2*i] = (uint8_t)pcm[i];
            buf[2*i+1] = (uint8_t)((uint16_t)pcm[i] >> 8);
        }
    }
    if (wav->file && fwrite(buf, 2, frames, wav->file) != frames) {
        wav->failed = 1;
        return 0;
    }
    wav->frames += frames;
    return 1;
}

static int render(const uint8_t *stream, size_t size, int stop, const ma_path_char *dest,
                  uint32_t info[10], uint32_t *extra, uint32_t *peak, const char **status) {
    wav_sink wav = {0};
    if (dest) {
        wav.file = ma_cli_output(dest, 1);
        if (!wav.file) {
            ma_path_error(dest);
            *status = "output_error";
            return 0;
        }
        wav.failed = !wav_header(wav.file, 0);
    }
    int ok = !wav.failed &&
             ma1_reg521_image(stream, size, stop, write_pcm, &wav, info, extra) &&
             info[FRAMES] && 84 + 2 * info[WORDS] == size &&
             (uint64_t)info[FRAMES] + *extra == wav.frames &&
             (!stop || !*extra);
    if (wav.file) {
        if (ok && (fseek(wav.file, 0, SEEK_SET) || !wav_header(wav.file, wav.frames)))
            wav.failed = 1;
        if (fclose(wav.file))
            wav.failed = 1;
        if ((!ok || wav.failed) && ma_path_remove(dest))
            ma_path_error(dest);
    }
    if (wav.failed)
        *status = "output_error";
    else if (!ok)
        *status = info[BURST] > 32 ? "fifo_burst" :
                  info[HELD] ? "held_tie" : info[FRAMES] ? "release_reject" : "fifo_reject";
    if (!ok || wav.failed)
        return 0;
    *peak = wav.peak;
    return 1;
}

static int run(const ma_path_char *src, const ma_path_char *dest,
               const ma_path_char *ssc, int recover) {
    uint8_t bank[MA1_SSC_SIZE];
    uint8_t *data = NULL, *stream = NULL;
    uint32_t info[10] = {0}, warnings = 0, extra = 0, peak = 0;
    ma1_ssc_input_info track = {0};
    size_t size = 0, written = 0;
    int result = ERROR_EXIT, recovered = 0;
    const char *status = "bank_error";
    if (ssc && !read_bank(ssc, bank)) {
        fprintf(stderr, "Expected SSC-MA1 1.21 or its 1664-byte instrument bank\n");
        goto report;
    }
    status = "input_error";
    data = load_file(src, 0, &size);
    if (!data)
        goto report;
    status = "container_reject";
    if (recover) {
        int rc = recover_crc(&data, &size);
        if (rc < 0) {
            status = "recovery_error";
            goto report;
        }
        recovered = rc;
    }
    if (!recovered && !container_ok(data, size))
        goto report;
    status = "memory_error";
    stream = malloc(MAX_STREAM);
    if (!stream)
        goto report;
    status = "compile_reject";
    if (!ma1_ssc_compile(data, size, ssc ? bank : NULL, ssc ? MA1_SSC_SIZE : 0,
                         stream, MAX_STREAM, &written, &warnings) ||
        written < 84 || written > MAX_STREAM || written % 2) {
        written = 0;
        goto report;
    }
    if (!ma1_ssc_input(data, size, ssc ? bank : NULL, ssc ? MA1_SSC_SIZE : 0,
                       &track, NULL, NULL) || track.warnings != warnings ||
        memcmp(track.header, stream, sizeof track.header))
        goto report;
    if (!render(stream, written, track.initial.has_stop, dest, info, &extra, &peak, &status))
        goto report;
    if (warnings) {
        status = "warning";
        result = WARNING_EXIT;
    } else if (!peak) {
        status = "silent";
        result = SILENT_EXIT;
    } else {
        status = recovered ? "recovered" : "audio";
        result = recovered ? RECOVERED_EXIT : 0;
    }
report:
    free(data);
    free(stream);
    printf("status=%s warnings=%" PRIu32 " bytes=%lu words=%" PRIu32
           " rests=%" PRIu32 " notes=%" PRIu32 " ties=%" PRIu32
           " ticks=%" PRIu32 " body_frames=%" PRIu32 " body_peak=%" PRIu32
           " cue_stop=%u appended=%" PRIu32 " frames=%" PRIu64 " peak=%" PRIu32
           " longest_same_tick=%" PRIu32 " held_at_end=%" PRIu32
           " starts=%" PRIu32 " rate=48000 ssc=%d check=%d recovered_crc=%d\n",
           status, warnings, (unsigned long)written, info[WORDS], info[RESTS],
           info[NOTES], info[TIES], info[TICKS], info[FRAMES], info[PEAK],
           (unsigned)track.initial.has_stop, extra, (uint64_t)info[FRAMES] + extra, peak,
           info[BURST], info[HELD], info[STARTS], ssc != NULL, dest == NULL, recovered);
    return result;
}

int MA_ENTRY(int argc, ma_path_char **argv) {
    const ma_path_char *ssc = NULL;
    int check = 0, recover = 0, i = 1;
    if (argc == 2 && !ma_option_cmp(argv[1], "--help"))
        goto usage;
    while (i < argc) {
        if (!ma_option_cmp(argv[i], "--")) {
            ++i;
            break;
        }
        if (!check && !ma_option_cmp(argv[i], "--check")) {
            check = 1;
        } else if (!recover && !ma_option_cmp(argv[i], "--recover-crc")) {
            recover = 1;
        } else if (!ssc && i + 1 < argc && !ma_option_cmp(argv[i], "--ssc")) {
            ssc = argv[++i];
        } else if (argv[i][0] == '-') {
            goto usage;
        } else {
            break;
        }
        ++i;
    }
    if (argc - i != (check ? 1 : 2))
        goto usage;
#ifdef FE_PC53_ENV
    if (fesetenv(FE_PC53_ENV))
        return ERROR_EXIT;
#endif
    return run(argv[i], check ? NULL : argv[i+1], ssc, recover);
usage:
    fprintf(stderr,
        "Usage: ma1regrelease [--ssc FILE] [--recover-crc] --check input.mmf\n"
        "       ma1regrelease [--ssc FILE] [--recover-crc] input.mmf output.wav\n"
        "Exit 0 audio, 1 error, 2 usage, 3 omitted notes, 4 silent, 5 recovered CRC\n");
    return argc == 2 && !ma_option_cmp(argv[1], "--help") ? 0 : USAGE_EXIT;
}
