/* MA5 numbered Handy Phone Standard. Included after event() by ma57render.
   The parser only accepts the single MTR01 family and never rewrites the
   input. Unsupported setup or sequence constructs keep the parse failure. */
#ifndef MA5_HPS635_H
#define MA5_HPS635_H

typedef struct {
  const uint8_t *seq;
  size_t n, start, stop;
  unsigned tick, count;
  uint8_t voice[16][82], bank[16], program[16];
} ma5_hps635;

static int hps635_read(ma5_hps635 *h, const uint8_t *b, size_t bytes) {
  if (bytes < 10 || memcmp(b, "MMMD", 4) || be32(b+4) != bytes-8)
    return 0;
  memset(h, 0, sizeof *h);
  h->stop = SIZE_MAX;
  const uint8_t *tr = NULL;
  size_t track_size = 0;
  for (size_t i=8; i<bytes-2;) {
    if (bytes-2-i < 8)
      return 0;
    size_t len = be32(b+i+4);
    if (len > bytes-2-i-8)
      return 0;
    if (!memcmp(b+i, "MTR", 3)) {
      if (b[i+3]!=1 || tr || len < 6)
        return 0;
      tr=b+i+8;
      track_size=len;
    } else if (memcmp(b+i,"CNTI",4) && memcmp(b+i,"OPDA",4))
      return 0;
    i+=len+8;
  }
  if (!tr || tr[0] || tr[1] || (tr[2]!=2 && tr[2]!=3) || tr[2]!=tr[3])
    return 0;
  h->tick=tr[2]==3 ? 5u : 4u;
  int setup=0, cue=0;
  for (size_t i=6; i<track_size;) {
    if (track_size-i<8)
      return 0;
    const uint8_t *p=tr+i+8;
    size_t len=be32(tr+i+4);
    if (len>track_size-i-8)
      return 0;
    if (!memcmp(tr+i,"MspI",4)) {
      if (cue++ || len!=16 || memcmp(p,"st:",3) || memcmp(p+8,"sp:",3))
        return 0;
      h->start=be32(p+3);
      h->stop=be32(p+11);
    } else if (!memcmp(tr+i,"Mtsu",4)) {
      if (setup++)
        return 0;
      for (size_t j=0; j<len;) {
        if (len-j<3 || p[j]!=255 || p[j+1]!=240)
          return 0;
        size_t n=p[j+2];
        const uint8_t *v=p+j+3;
        if ((n!=18 && n!=28) || n>len-j-3 || v[0]!=67 || v[1]!=3 ||
            v[2]>15 || v[n-1]!=247 || h->count>=16)
          return 0;
        unsigned id=h->count++;
        h->bank[id]=v[3];
        h->program[id]=v[4];
        uint8_t *patch=h->voice[id]+1;
        if (ma2_unpack_vma(patch,v+5,n-6))
          return 0;
        patch[0]=16;
        patch[2]=v[6]&3;
        j+=n+3;
      }
    } else if (!memcmp(tr+i,"Mtsq",4)) {
      if (h->seq)
        return 0;
      h->seq=p;
      h->n=len;
    } else
      return 0;
    i+=len+8;
  }
  return h->seq && h->count && h->start<h->n &&
         (h->stop==SIZE_MAX || (h->start<h->stop && h->stop<=h->n));
}

static int hps635_var(const ma5_hps635 *h,size_t *i) {
  if (*i>=h->n) return -1;
  int a=h->seq[(*i)++];
  if (a<128) return a;
  if (*i>=h->n) return -1;
  return (a-127)*128+(h->seq[(*i)++]&127);
}

static int hps635_score(const ma5_hps635 *h, ma_score_info *info, player *p) {
  static const uint8_t expression[16]={0,0,31,39,47,55,63,71,79,87,95,103,111,119,127,127};
  static const uint8_t modulation[16]={0,0,8,16,24,32,40,48,56,64,72,80,96,112,127,0};
  size_t i=0;
  uint32_t ms=0, origin=0;
  int seen=0, finished=0, octave[4]={0};
  uint8_t bank_id[4]={0}, selected[4]={0};
  ma_score_info a={0};
  a.format=2;
  a.setup=h->count;
  if (p) {
    p->numbered_hps=1;
    p->master=127;
    for (unsigned j=0;j<4;j++) {
      channel *c=p->ch+j;
      /* Overlapping notes on one HPS channel retune the held voice. */
      c->mono=1;
      c->bank=124;
      c->sub=1;
      c->gain_set=1;
      c->gain_pos=c->gain_target=ma5_gain_index(100);
      ma5_pan_indices(c->pan_pos,64);
      ma5_pan_indices(c->pan_target,64);
    }
    for (unsigned t=0;t<h->count;t++)
      p->bank[p->count++]=(patch){124,1,t,0,0,0,0,h->voice[t],82};
  }
  while (i<h->n) {
    if (i==h->start) {
      origin=ms;
      seen=1;
    }
    if (i==h->stop || (h->n-i>=4 && !be32(h->seq+i))) {
      finished=1;
      break;
    }
    int dt=hps635_var(h,&i);
    if (dt<0 || i>=h->n || ++a.events>1000000)
      return 0;
    ms+=(uint32_t)dt*h->tick;
    if (ms>3600000)
      return 0;
    uint8_t op=h->seq[i++];
    ma_event e={.ms=seen ? ms-origin : 0};
    if (op==255) {
      if (i>=h->n || h->seq[i++]) return 0;
      continue;
    }
    if (op) {
      int gate=hps635_var(h,&i);
      if (gate<0) return 0;
      if (!seen || !gate) continue;
      unsigned j=op>>6;
      if (!selected[j]) return 0;
      int key=36+12*((op>>4)&3)+12*octave[j]+(op&15);
      e.status=144;
      e.channel=(uint8_t)j;
      e.a=(uint8_t)(key<0 ? 0 : key>127 ? 127 : key);
      e.b=127;
      e.gate=(uint32_t)gate*h->tick;
      ++a.notes;
      a.channels|=1u<<j;
    } else {
      if (i>=h->n) return 0;
      uint8_t ctl=h->seq[i++];
      unsigned j=ctl>>6;
      ctl&=63;
      unsigned val=0;
      if (ctl>=48) {
        if (i>=h->n) return 0;
        val=h->seq[i++];
      }
      if (ctl==49) {
        bank_id[j]=(uint8_t)val;
        continue;
      }
      if (ctl==48) {
        unsigned x=0;
        while (x<h->count && (h->bank[x]!=bank_id[j] || h->program[x]!=val))
          ++x;
        /* An explicit 0/0 without a definition selects MA5 preset 0.
           Do not substitute the first user patch on that bank. */
        int factory=x==h->count && val==0 && bank_id[j]==0;
        selected[j]=(uint8_t)(x<h->count || factory);
        if (p && selected[j]) {
          channel *c=p->ch+j;
          c->bank= factory ? 0 : 124;
          c->sub= factory ? 0 : 1;
          c->program= factory ? 0 : (uint8_t)x;
        }
        continue;
      }
      if (ctl==50) {
        if (val>4 && (val<129 || val>132)) return 0;
        octave[j]=val>=128 ? 128-(int)val : (int)val;
        continue;
      }
      if (ctl>0 && ctl<15) {
        val=expression[ctl];
        ctl=59;
      } else if (ctl>32 && ctl<47) {
        val=modulation[ctl&15];
        ctl=51;
      }
      if (val>=128 || (ctl!=51 && ctl!=55 && ctl!=58 && ctl!=59)) return 0;
      e.status=176;
      e.channel=(uint8_t)j;
      e.a=ctl==51 ? 1 : ctl-48;
      e.b=(uint8_t)val;
      if (p && a.events==1 && e.a==7) {
        /* The first setup volume precedes the playback clock. */
        channel *c=p->ch+j;
        c->gain_pos=c->gain_target=ma5_gain_index(e.b);
      }
    }
    if (p && event(p,&e)) return 0;
    if (p && !seen) {
      channel *c=p->ch+e.channel;
      c->gain_pos=c->gain_target;
      memcpy(c->pan_pos,c->pan_target,sizeof c->pan_target);
    }
  }
  if (!seen || !finished || origin>=ms || !a.notes) return 0;
  a.ms=ms-origin;
  a.end=1;
  *info=a;
  return 1;
}
#endif
