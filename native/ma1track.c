/* MA1 register audition of a single HPS MTR01. Equivalent to selecting
   the optional SSC track limit of two for this layout only. This does not
   change the default MTR00 entry, transpose arbitrary tracks or rewrite CRC. */
#include "ma_cli_utf8.h"
#undef MA_ENTRY
#define MA_ENTRY ma1reg_file_main
#include "ma1regplay.c"
#undef MA_ENTRY
#ifndef MA1TRACK_PUBLIC
#include "ma1_local_bank.h"

_Static_assert(sizeof ma1_local_bank == MA1_SSC_SIZE, "invalid preset table");
#endif
#if defined(_WIN32) && defined(UNICODE)
#define MA_ENTRY wmain
#else
#define MA_ENTRY main
#endif

#ifdef MA1TRACK_PUBLIC
static int track_one(const ma_path_char *src, const ma_path_char *dest,
                     const ma_path_char *ssc) {
#else
static int track_one(const ma_path_char *src, const ma_path_char *dest) {
#endif
    size_t n = 0, written = 0;
    uint32_t stats[10] = {0}, warnings = 0;
#ifdef MA1TRACK_PUBLIC
    uint8_t ma1_local_bank[MA1_SSC_SIZE];
    uint8_t *data = NULL;
#else
    uint8_t *data = load_file(src, 0, &n);
#endif
    uint8_t *stream = NULL;
    int rc = ERROR_EXIT;
    const char *status = "input_error";
#ifdef MA1TRACK_PUBLIC
    /* read_bank validates the supplied data, without executing the converter. */
    if (!read_bank(ssc, ma1_local_bank)) {
        status = "bank_error";
        goto done;
    }
    data = load_file(src, 0, &n);
#endif
    if (!data)
        goto done;
    status = "container_reject";
    if (!container_ok(data, n))
        goto done;
    status = "memory_error";
    stream = malloc(MAX_STREAM);
    if (!stream)
        goto done;
    status = "compile_reject";
    if (!ma1_ssc_compile(data, n, ma1_local_bank, sizeof ma1_local_bank,
                         stream, MAX_STREAM, &written, &warnings))
        goto done;
    /* Do not create a WAV for an empty register header or invalid words.
       render() removes a partial output if the FIFO rejects the stream. */
    status = "empty_header";
    if (written <= 84 || !render(stream, written, dest, stats, &status))
        goto done;
    if (!stats[PEAK] || !stats[STARTS]) {
        status = "silent";
        rc = SILENT_EXIT;
    } else if (warnings) {
        status = "warning";
        rc = WARNING_EXIT;
    } else {
        status = "audio";
        rc = 0;
    }
done:
    free(stream);
    free(data);
    printf("status=%s track=1 limit=2 warnings=%" PRIu32
           " bytes=%lu words=%" PRIu32 " notes=%" PRIu32
           " starts=%" PRIu32 " frames=%" PRIu32 " peak=%" PRIu32
           " rate=48000 hardware_credit=0\n", status, warnings,
           (unsigned long)written, stats[WORDS], stats[NOTES], stats[STARTS],
           stats[FRAMES], stats[PEAK]);
    return rc;
}

int MA_ENTRY(int argc, ma_path_char **argv) {
#ifdef MA1TRACK_PUBLIC
    const ma_path_char *ssc = NULL;
    int i = 1, check = 0, literal = 0;
    while (i < argc && argv[i][0] == '-') {
        if (!ma_option_cmp(argv[i], "--")) {
            literal = 1;
            ++i;
            break;
        }
        if (!check && !ma_option_cmp(argv[i], "--check")) {
            check = 1;
        } else if (!ssc && !ma_option_cmp(argv[i], "--ssc") && i+1 < argc &&
                   argv[i+1][0] && argv[i+1][0] != '-') {
            ssc = argv[++i];
        } else {
            goto usage;
        }
        ++i;
    }
    if (!ssc || argc-i != (check ? 1 : 2) || !argv[i][0] ||
        (!check && (!argv[i+1][0] || (!literal && argv[i+1][0] == '-'))))
        goto usage;
#ifdef FE_PC53_ENV
    if (fesetenv(FE_PC53_ENV))
        return ERROR_EXIT;
#endif
    return track_one(argv[i], check ? NULL : argv[i+1], ssc);
usage:
    fputs("Usage: ma1track --ssc FILE --check [--] INPUT.mmf\n"
          "       ma1track --ssc FILE [--] INPUT.mmf NEW.wav\n"
          "FILE must be SSC-MA1 1.21 or its verified 1664-byte instrument bank.\n"
          "Optional single MTR01 only. Exit 3 omitted pitches, 4 silent.\n", stderr);
    return USAGE_EXIT;
#else
    int i = 1, check = argc > 1 && !ma_option_cmp(argv[1], "--check");
    i += check;
    if (i < argc && !ma_option_cmp(argv[i], "--"))
        ++i;
    else if (i < argc && argv[i][0] == '-')
        i = argc;
    if (argc - i != (check ? 1 : 2)) {
        fputs("Usage: ma1track --check INPUT.mmf\n"
              "       ma1track INPUT.mmf NEW.wav\n"
              "Optional single MTR01 only. Exit 3 omitted pitches, 4 silent.\n", stderr);
        return USAGE_EXIT;
    }
#ifdef FE_PC53_ENV
    if (fesetenv(FE_PC53_ENV))
        return ERROR_EXIT;
#endif
    return track_one(argv[i], check ? NULL : argv[i+1]);
#endif
}
