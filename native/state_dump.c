/* Read one HPS channel from each block of a binary FM trace. */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t word(const uint8_t *s) {
  return (uint32_t)s[0] | ((uint32_t)s[1] << 8) | ((uint32_t)s[2] << 16) |
         ((uint32_t)s[3] << 24);
}
int main(int argc, char **argv) {
  char *end;
  if (argc != 3) {
    fprintf(stderr, "usage: state_dump SNAPSHOT.bin CHANNEL\n");
    return 2;
  }
  long ch = strtol(argv[2], &end, 10);
  if (*end || end == argv[2] || ch < 0 || ch > 15)
    return 2;
  FILE *f = fopen(argv[1], "rb");
  if (!f)
    return 1;
  uint8_t buf[16 * 428];
  size_t n;
  unsigned block = 0;
  puts("block,channel,algorithm,octave,fnum,left,right,op,stage,level,phase,"
       "step");
  while ((n = fread(buf, 1, sizeof buf, f)) == sizeof buf) {
    const uint8_t *s = buf + 428 * ch;
    for (unsigned i = 0; i < s[4] && i < 4; i++) {
      const uint8_t *o = s + 28 + i * 84;
      printf("%u,%ld,%d,%d,%d,%" PRIu32 ",%" PRIu32 ",%u,%" PRIu32 ",%" PRIu32
             ",%" PRIu32 ",%" PRIu32 "\n",
             block, ch, s[9], s[11], s[12] + 256 * s[13], word(s + 408),
             word(s + 412), i, word(o + 20), word(o + 68), word(o + 32),
             word(o + 80));
    }
    ++block;
  }
  int bad = n != 0 || ferror(f) || ferror(stdout);
  fclose(f);
  return bad;
}
