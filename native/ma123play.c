/* Build the three existing CLIs as separate translation units. Preserve
   the Music parser for every input except the checked Phrase family. */
#include "ma_cli_path.h"
#include <stdint.h>
#include <string.h>

int ma1_main(int argc, ma_path_char **argv);
int music_main(int argc, ma_path_char **argv);
int phrase_main(int argc, ma_path_char **argv);

static int phrase_header(const ma_path_char *path) {
  uint8_t h[18];
  FILE *in = ma_input(path);
  if (!in)
    return -1;
  size_t n = fread(h, 1, sizeof h, in);
  int err = ferror(in);
  if (fclose(in) || err)
    return -1;
  return n == sizeof h && !memcmp(h, "MMMD", 4) && !memcmp(h + 8, "CNTI", 4) &&
         h[16] == 0 && h[17] == 0xf0;
}

int MA_ENTRY(int argc, ma_path_char **argv) {
  if (argc > 1 && !ma_option_cmp(argv[1], "--ma1"))
    return ma1_main(argc - 1, argv + 1);
  if (argc > 1 && !ma_option_cmp(argv[1], "--ma2")) {
    /* Explicit MA2 cannot be overridden by a second model switch,
       even after the optional Phrase validation switch. */
    int i = argc > 2 && !ma_option_cmp(argv[2], "--unchecked") ? 3 : 2;
    if (i < argc && (!ma_option_cmp(argv[i], "--ma1") ||
                     !ma_option_cmp(argv[i], "--ma2") ||
                     !ma_option_cmp(argv[i], "--ma3"))) {
      fprintf(stderr, "Choose one MA model.\n");
      return 2;
    }
    --argc;
    ++argv;
  }
  int first = argc > 1 && !ma_option_cmp(argv[1], "--ma3") ? 2 : 1;
  if (argc > first && !ma_option_cmp(argv[first], "--unchecked"))
    return phrase_main(argc, argv);
  if (argc - first != 2 || argv[first][0] == '-' || argv[first + 1][0] == '-') {
    fprintf(stderr,
#ifdef MA1_LOCAL_BANK
                    "Usage: ma123play --ma1 [--embedded-only | --ssc FILE] INPUT OUTPUT.wav\n"
#else
                    "Usage: ma123play --ma1 [--ssc FILE] INPUT OUTPUT.wav\n"
#endif
                    "       ma123play [--ma2|--ma3] [--unchecked] INPUT OUTPUT.wav\n"
                    "Default MA2. --unchecked selects Phrase with validation disabled.\n");
    return 2;
  }
  int phrase = phrase_header(argv[first]);
  if (phrase < 0) {
    ma_path_error(argv[first]);
    return 1;
  }
  return phrase ? phrase_main(argc, argv) : music_main(argc, argv);
}
