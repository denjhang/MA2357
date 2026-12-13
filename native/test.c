#include "ma2.h"
#include "ma_adpcm.h"
#include "ma_ports.h"
#include <inttypes.h>
#include <stdio.h>
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "line %d failed %s\n", __LINE__, #x);                    \
      return 1;                                                                \
    }                                                                          \
  } while (0)
int main(void) {
  static ma2 m;
  static int16_t buf[65536];
  uint32_t hash = 2166136261u;
  ma2_init(&m);
  CHECK(!ma2_preset(128));
  CHECK(ma2_voice(m.fm, ma2_preset(0), 1) != 0);
  CHECK(!ma2_drum(127, buf, 65536));
  for (unsigned i = 128; i <= 134; i++) {
    size_t count = ma2_drum(i, buf, 65536);
    CHECK(count > 0 && count <= 65536);
    for (size_t k = 0; k < count; k++)
      hash = (hash ^ (uint16_t)buf[k]) * 16777619u;
  }
  for (unsigned batch = 0; batch < 4; batch++) {
    for (unsigned i = 0; i < 32; i++) {
      ma2_fm *c = &m.fm[i];
      CHECK(!ma2_voice(c, ma2_preset(32 * batch + i), 81));
      ma2_pitch(c, 3, 512 + i, 65536);
      ma2_pan(c, i * 4);
      ma2_volume(c, 32);
      ma2_key(c, 1);
    }
    for (unsigned block = 0; block < 100; block++) {
      if (block == 60)
        for (unsigned i = 0; i < 32; i++)
          ma2_key(&m.fm[i], 0);
      ma2_render(&m, buf, 64);
      for (int k = 0; k < 128; k++)
        hash = (hash ^ (uint16_t)buf[k]) * 16777619u;
    }
  }
  printf("drums + 128 presets %08" PRIx32 "\n", hash);
  CHECK(hash == 0x9c30aa50u);
  ma2_init(&m);
  int16_t data[] = {1000, -1000};
  CHECK(!ma2_pcm_start(m.pcm, data, 2, 2048, 32768, 0));
  ma2_render(&m, buf, 5);
  CHECK(buf[0] == 1000 && !buf[1] && !buf[2] && buf[4] == -1000 &&
        buf[6] == -500 && !buf[8]);
  ma5_lane lane = {0, 127, 0, {0}};
  const uint8_t codes[] = {0x87};
  int16_t sample;
  CHECK(!ma5_read_lane(&lane, codes, 1, MA5_LEFT, 0, 0, &sample));
  CHECK(sample == 236 && lane.next == 1);
  CHECK(!ma5_read_lane(&lane, codes, 1, MA5_LEFT, 0, 1, &sample));
  CHECK(sample == 236 && lane.next == 1);
  ma5_ports m5 = {0};
  m5.size = 3;
  ma5_select(&m5, 1);
  for (int i = 0; i < 4; i++)
    CHECK(ma5_write(&m5, i) == 1);
  CHECK(m5.command.write == 2 && m5.command.data[1] == 1);
  ma7_ports m7 = {0};
  m7.samples[0].mask = 7;
  for (int i = 0; i < 9; i++)
    CHECK(ma7_write(&m7, 6, i) == 1);
  CHECK(m7.samples[0].count == 8 && m7.samples[0].data[0] == 8);
  CHECK(!ma7_write(&m7, 2, 0));
  ma2_init(&m);
  CHECK(!ma2_voice(m.fm, ma2_preset(0), 81));
  ma2_pitch(m.fm, 4, 682, 65536);
  ma2_key(m.fm, 1);
  ma3_render(&m, buf, 64);
  CHECK(m.fm[0].v[396] == 0 && m.fm[0].v[397] == 0 && m.fm[0].v[398] == 0xaa &&
        m.fm[0].v[399] == 2);
  puts("MA2/3/5/7 smoke tests passed");
  return 0;
}
