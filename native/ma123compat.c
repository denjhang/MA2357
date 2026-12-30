/* The regular MA2/3 route stays unchanged. Require an explicit request
   for files rejected due to an ambiguous terminal zero gate. */
#include "ma_cli_path.h"
#undef MA_ENTRY
#define MA_ENTRY ordinary_main
#include "ma123play.c"
#undef MA_ENTRY
#if defined(_WIN32) && defined(UNICODE)
#define MA_ENTRY wmain
#else
#define MA_ENTRY main
#endif

int gate_main(int argc, ma_path_char **argv);

int MA_ENTRY(int argc, ma_path_char **argv) {
  if (argc > 1 && !ma_option_cmp(argv[1], "--terminal-gate"))
    return gate_main(argc - 1, argv + 1);
  if (argc > 2 && (!ma_option_cmp(argv[1], "--ma2") ||
                   !ma_option_cmp(argv[1], "--ma3")) &&
      !ma_option_cmp(argv[2], "--terminal-gate")) {
    if (!ma_option_cmp(argv[1], "--ma2")) {
      if (argc > 3 && !ma_option_cmp(argv[3], "--ma3"))
        return 2;
      return gate_main(argc - 2, argv + 2);
    }
    argv[2] = argv[1];
    return gate_main(argc - 1, argv + 1);
  }
  if (argc == 1)
    fputs("ma123compat [--ma2|--ma3] --terminal-gate INPUT OUTPUT.wav\n"
          "ma123compat [--ma2|--ma3] --terminal-gate --check INPUT\n", stderr);
  return ordinary_main(argc, argv);
}
