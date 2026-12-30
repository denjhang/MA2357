/* Library entry with a locally provisioned SSC bank. The standalone MA1
   executable and historical --ssc file reader use the same convert() path.
   The build injects only the verified instrument records, never executable
   code. Do not consult the working directory or execute a converter. */
#include "ma_cli_path.h"
#undef MA_ENTRY
#define MA_ENTRY ma1_file_main
#include "ma1render.c"
#undef MA_ENTRY
#include "ma1_local_bank.h"
_Static_assert(sizeof ma1_local_bank == MA1_SSC_SIZE, "wrong SSC bank size");

int ma1_main(int argc, ma_path_char **argv) {
  int tone = 0, damp = 0, embedded = 0, first = 1;
  const ma_path_char *bank = NULL;
  while (first < argc && argv[first][0] == '-') {
    const ma_path_char *arg = argv[first++];
    if (!ma_option_cmp(arg, "--"))
      break;
    if (!tone && !ma_option_cmp(arg, "--tone-octave"))
      tone = 1;
    else if (!damp && !ma_option_cmp(arg, "--damp-rekey"))
      damp = 1;
    else if (!embedded && !bank && !ma_option_cmp(arg, "--embedded-only"))
      embedded = 1;
    else if (!embedded && !bank && first < argc && !ma_option_cmp(arg, "--ssc"))
      bank = argv[first++];
    else
      goto usage;
  }
  if (argc - first != 2)
    goto usage;
#ifdef FE_PC53_ENV
  if (fesetenv(FE_PC53_ENV))
    return 1;
#endif
  uint8_t supplied[MA1_SSC_SIZE];
  const uint8_t *table = embedded ? NULL : ma1_local_bank;
  if (bank) {
    if (!read_ssc(bank, supplied)) {
      fputs("Expected SSC-MA1 1.21 or its 1664-byte instrument bank\n", stderr);
      return 1;
    }
    table = supplied;
  }
  FILE *src = ma_input(argv[first]);
  if (!src) {
    ma_path_error(argv[first]);
    return 1;
  }
  /* convert tries embedded tones first and requires a complete, CRC-valid
     MTR0 with no Mtsu before applying the fallback. */
  int ok = convert(src, argv[first+1], tone, damp, table);
  fclose(src);
  return ok ? 0 : 1;
usage:
  fputs("Usage: ma123play --ma1 [--tone-octave] [--damp-rekey] "
        "[--embedded-only | --ssc FILE] [--] INPUT NEW.wav\n", stderr);
  return 2;
}
