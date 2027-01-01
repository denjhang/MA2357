/* Optional MA5 playback processing, local to one worker per song. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>

enum { HQ_HALF = 16, HQ_TAPS = 2*HQ_HALF, HQ_PHASES = 1024 };
static struct {
    int enabled;
    double kernel[HQ_PHASES][HQ_TAPS];
    double peak, energy, block_energy, estimate;
    unsigned count, active, sampled, bins;
    uint32_t gain;
} hq;

static void hq_init(void) {
    const double pi = 3.141592653589793;
    hq.enabled = 1;
    /* Normalized Blackman-windowed sinc. Phase zero is an exact copy. */
    hq.kernel[0][HQ_HALF-1] = 1;
    for (int p=1; p<HQ_PHASES; ++p) {
        double sum = 0;
        for (int i=0; i<HQ_TAPS; ++i) {
            double x = pi * (i-(HQ_HALF-1)-(double)p/HQ_PHASES);
            double w = .42 + .5*cos(x/HQ_HALF) + .08*cos(2*x/HQ_HALF);
            sum += hq.kernel[p][i] = w * sin(x)/x;
        }
        for (int i=0; i<HQ_TAPS; ++i) hq.kernel[p][i] /= sum;
    }
}

/* Keep the hardware playback cursor and gate. Only change interpolation.
   The decoder supplies one guard frame, including ADPCM's terminal step. */
static int hq_stream(const int16_t *pcm, unsigned frames, unsigned channels,
                     unsigned lane, unsigned index, unsigned fraction) {
    const double *w = hq.kernel[fraction >> 6];
    double x = 0;
    for (int i=0; i<HQ_TAPS; ++i) {
        int pos = (int)index + i - (HQ_HALF-1);
        unsigned k = pos < 0 ? 0 : (unsigned)pos > frames ? frames : (unsigned)pos;
        x += w[i] * pcm[k*channels+lane];
    }
    /* Interpolation can exceed 16 bits. Keep the extra headroom. */
    return (int)lrint(x);
}

/* A score-only pass estimates headroom from simultaneous gated notes,
   velocity, volume and expression. It never advances a synth or decodes PCM.
   Patch level and phase are unknown here, so this is only a starting point. */
typedef struct {
    uint8_t volume[32], expression[32], master;
    struct { uint64_t off; double power; } voices[96];
    unsigned used;
    double maximum;
} ScoreLevel;

static int hq_event(void *ctx, const ma_event *e) {
    ScoreLevel *s = ctx;
    unsigned ch = e->channel, kind = e->status >> 4;
    if (e->status == 240 && e->length >= 7 && e->data[0]==67 && e->data[1]==121 &&
        e->data[3]==127 && !e->data[4]) s->master = e->data[5]&127;
    if (ch >= 32) return 0;
    if (kind == 11 && e->a == 7) s->volume[ch] = e->b;
    if (kind == 11 && e->a == 11) s->expression[ch] = e->b;
    if ((kind!=8 && kind!=9) || !e->gate || !e->b) return 0;
    double level = (double)e->b*s->volume[ch]*s->expression[ch]*s->master /
                   (127.0*127*127*127);
    double power = level*level;
    unsigned n = 0;
    for (unsigned i=0; i<s->used; ++i) {
        if (s->voices[i].off <= e->ms) continue;
        power += s->voices[i].power;
        s->voices[n++] = s->voices[i];
    }
    if (n<96) {
        s->voices[n].off = e->ms+e->gate;
        s->voices[n++].power = level*level;
    }
    s->used = n;
    if (power>s->maximum) s->maximum = power;
    return 0;
}

static void hq_estimate(const uint8_t *data, size_t bytes, unsigned master) {
    ScoreLevel score = {0};
    ma_score_info info;
    memset(score.volume,100,sizeof score.volume);
    memset(score.expression,127,sizeof score.expression);
    score.master = (uint8_t)master;
    if (data) ma_score_file(data,bytes,&info,hq_event,&score,NULL);
    /* Reserve headroom for dense passages. Never boost on score alone. */
    hq.estimate = 1/sqrt(1+score.maximum);
}

/* Only the two absolute maxima need every sample. Decimate energy by
   seven, rotating phase across 100 ms blocks. No oversampling pass. */
static void hq_block(void) {
    if (hq.block_energy > 32768.0*32768*1e-5*2*hq.sampled) {
        hq.energy += hq.block_energy;
        hq.active += hq.sampled;
    }
    hq.count = hq.sampled = 0;
    hq.block_energy = 0;
    double gain = hq.active ? 5193.0/sqrt(hq.energy/(2.0*hq.active)) : 1;
    if (gain > 2) gain = 2;
    /* Fade the score estimate out over the first two analyzed seconds.
       An early rest is not a reason to boost the first attack. */
    if (hq.bins<20) gain = hq.estimate + (gain-hq.estimate)*(hq.bins+1)/20;
    if (gain*hq.peak > 28000) gain = 28000/hq.peak;
    hq.gain = (uint32_t)(gain*16777216);
    if (!hq.gain) hq.gain = 1;
    if (ram && hq.bins<RAM_BINS) {
        ram->gains[hq.bins] = hq.gain;
        InterlockedExchange(&ram->bins,(LONG)hq.bins+1);
    }
    ++hq.bins;
}

static void hq_measure(double left, double right) {
    if (fabs(left)>hq.peak) hq.peak=fabs(left);
    if (fabs(right)>hq.peak) hq.peak=fabs(right);
    if (hq.count%7 == hq.bins%7) {
        hq.block_energy += left*left + right*right;
        ++hq.sampled;
    }
    if (++hq.count == 4800) hq_block();
}

static void hq_finish(void) {
    if (hq.count) hq_block();
}
