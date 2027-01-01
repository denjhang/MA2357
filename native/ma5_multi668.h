/* Numbered Handy Phone tracks, after ma5_hps635.h. Restrict to a single
   shared 43 03 FM setup, ordinary events and the measured 4 ms clock. */
#ifndef MA5_MULTI662_H
#define MA5_MULTI662_H
typedef struct {
  ma5_hps635 track[4];
  unsigned mask;
} ma5_multi662;

static int multi662_setup(ma5_hps635 *h,const uint8_t *p,size_t n) {
  for (size_t j=0;j<n;) {
    if (n-j<3 || p[j]!=255 || p[j+1]!=240) return 0;
    unsigned len=p[j+2];
    const uint8_t *v=p+j+3;
    if ((len!=18 && len!=28) || len>n-j-3 || v[0]!=67 || v[1]!=3 ||
        v[len-1]!=247) return 0;
    if (len==28 && n-j==31 && h->count && v[2]==255 && v[3]==126 &&
        v[4]==255 && !memcmp(v+5,(const uint8_t[22]){0},22)) break;
    if (v[2]>15 || h->count>=16) return 0;
    unsigned id=h->count++;
    h->bank[id]=v[3];
    h->program[id]=v[4];
    uint8_t *patch=h->voice[id]+1;
    if (ma2_unpack_vma(patch,v+5,len-6)) return 0;
    patch[0]=16;
    patch[2]=v[6]&3;
    j+=len+3;
  }
  return h->count!=0;
}

static int multi662_read(ma5_multi662 *m,const uint8_t *b,size_t bytes) {
  if (bytes<10 || memcmp(b,"MMMD",4) || be32(b+4)!=bytes-8) return 0;
  memset(m,0,sizeof *m);
  const size_t end=bytes-2;
  for (size_t i=8;i<end;) {
    if (end-i<8) return 0;
    size_t n=be32(b+i+4);
    if (n>end-i-8) return 0;
    const uint8_t *tag=b+i,*tr=b+i+8;
    i+=n+8;
    if (!memcmp(tag,"CNTI",4) || !memcmp(tag,"OPDA",4)) continue;
    if (memcmp(tag,"MTR",3) || !tag[3] || tag[3]>4 || n<6 ||
        tr[0] || tr[1] || tr[2]!=2 || tr[3]!=2) return 0;
    unsigned k=tag[3]-1;
    if (m->mask>=(1u<<k) || (!m->mask && k)) return 0;
    m->mask|=1u<<k;
    ma5_hps635 *h=m->track+k;
    h->tick=4;
    h->stop=SIZE_MAX;
    for (size_t j=6;j<n;) {
      if (n-j<8) return 0;
      size_t length=be32(tr+j+4);
      if (length>n-j-8) return 0;
      const uint8_t *v=tr+j+8;
      if (!memcmp(tr+j,"MspI",4)) {
        if (h->stop!=SIZE_MAX || length!=16 || memcmp(v,"st:",3) ||
            memcmp(v+8,"sp:",3)) return 0;
        h->start=be32(v+3);
        h->stop=be32(v+11);
      } else if (!memcmp(tr+j,"Mtsu",4)) {
        if (k || h->count || !multi662_setup(h,v,length)) return 0;
      } else if (!memcmp(tr+j,"Mtsq",4)) {
        if (h->seq) return 0;
        h->seq=v;
        h->n=length;
      } else return 0;
      j+=length+8;
    }
    if (!h->seq || h->start>=h->n || (h->stop!=SIZE_MAX &&
        (h->stop<=h->start || h->stop>h->n))) return 0;
  }
  return m->mask>1 && m->track[0].count;
}

typedef struct {
  size_t i;
  uint32_t ms;
  unsigned seen,done,events,serial,direct[4],until[4];
  int octave[4];
  uint8_t bank[4],selected[4];
} multi662_cursor;

/* Preload only the delay, never the controls or instrument state of a
   future event. MspI points to the delay before the first visible event. */
static int multi662_next(const ma5_hps635 *h,multi662_cursor *c) {
  size_t i=c->i;
  if (i==h->start) c->seen=1;
  if (i==h->stop || (h->n-i>=4 && !be32(h->seq+i))) {
    c->done=1;
    return c->seen!=0;
  }
  int dt=hps635_var(h,&c->i);
  if (dt<0 || c->i>=h->n) return 0;
  if (c->seen)c->ms+=(uint32_t)dt*h->tick;
  return c->ms<=3600000;
}

static int multi662_score(const ma5_multi662 *m,ma_score_info *info,player *p) {
  static const uint8_t expression[16]={0,0,31,39,47,55,63,71,79,87,95,103,111,119,127,127};
  static const uint8_t modulation[16]={0,0,8,16,24,32,40,48,56,64,72,80,96,112,127,0};
  const ma5_hps635 *setup=m->track;
  ma_score_info a={0};
  multi662_cursor cur[4]={0};
  a.format=2;
  a.setup=setup->count;
  if (p) {
    p->numbered_hps=1;
    p->master=127;
    if (p->count>MAX_PATCH-setup->count) return 0;
    for (unsigned n=0;n<setup->count;n++)
      p->bank[p->count++]=(patch){124,1,n,0,0,0,0,setup->voice[n],82};
    for (unsigned j=0;j<16;j++) {
      channel *q=p->ch+j;
      q->mono=1;
      /* Before the first program change the slot selects factory 0. */
      q->bank=q->sub=q->program=0;
      q->gain_set=1;
      q->gain_pos=q->gain_target=ma5_gain_index(100);
      ma5_pan_indices(q->pan_pos,64);
      ma5_pan_indices(q->pan_target,64);
    }
  }
  for (unsigned t=0;t<4;t++) {
    cur[t].serial=t;
    memset(cur[t].selected,1,sizeof cur[t].selected);
    if (!(m->mask&(1u<<t))) cur[t].done=1;
    else if (!multi662_next(m->track+t,cur+t)) return 0;
  }
  for (;;) {
    int t=-1;
    for (int j=0;j<4;j++)
      if (!cur[j].done && (t<0 || cur[j].ms<cur[t].ms ||
          (cur[j].ms==cur[t].ms && cur[j].serial<cur[t].serial))) t=j;
    if (t<0) break;
    multi662_cursor *c=cur+t;
    const ma5_hps635 *h=m->track+t;
    if (++a.events>1000000) return 0;
    /* One pending head per track. A successor at the same time
       joins behind every previously queued event, including CCs. */
    c->serial=4+a.events;
    c->events++;
    unsigned op=h->seq[c->i++];
    ma_event e={.ms=c->ms};
    if (op==255) {
      if (c->i>=h->n) return 0;
      if (!h->seq[c->i]) c->i++;
      else {
        size_t i=c->i;
        const uint8_t *v=h->seq+i;
        if (!c->seen || h->n-i<8 || memcmp(v,"\xf0\x06\x43\x03",4) ||
            v[7]!=247) return 0;
        c->i+=8;
        if (v[4]==145) {
          if (v[5]<24 || v[5]>27) return 0;
        } else {
          /* 43 03 90 uses an absolute FM slot, not an offset into
             the current four-voice track. Require it to be local. */
          unsigned ch=v[5]&15,j=ch&3;
          if (v[4]!=144 || (v[5]&240)!=176 || ch/4!=(unsigned)t) return 0;
          unsigned prev=c->direct[j];
          unsigned word=(prev&0xff00u)|v[6];
          i=c->i;
          if (h->n-i>=10 && i!=h->stop &&
              !memcmp(h->seq+i,"\x00\xff\xf0\x06\x43\x03\x90",7) &&
              h->seq[i+7]==192+ch && h->seq[i+9]==247) {
            if (h->seq[i+8]>=64) return 0;
            word=(word&255u)|((unsigned)h->seq[i+8]<<8);
            c->i+=10;
          } else if (!prev)return 0;
          if (!(word&8192u) && !prev)return 0;
          if (!c->selected[j]) return 0;
          /* A B+C pitch update inside a normal gate neither retriggers
             the operator nor replaces that gate with an infinite one. */
          if (c->until[j]>e.ms) {
            if (!(word&8192u)) return 0;
            prev|=8192u;
          } else c->until[j]=0;
          c->direct[j]=word;
          if ((word&8192u) && !(prev&8192u)) {
            a.notes++;
            a.channels|=1u<<ch;
          }
          if (p) {
            if (run(p,event_frame(p,e.ms))) return 0;
            unsigned fnum=((word&1023u)*0x10911u)>>16;
            unsigned block=(word>>10)&7u;
            if (fnum>1023) {
              if (block<7) ++block;
              fnum>>=1;
            }
            p->hps_direct[ch]=1+(block<<16)+fnum;
            if (!(word&8192u)) {
              release(p,(int)ch);
              controls(p,(int)ch);
            } else if (prev&8192u) {
              controls(p,(int)ch);
            } else {
              e.channel=(uint8_t)ch;
              e.status=144;
              e.b=127;
              e.gate=(uint32_t)info->ms+1-e.ms;
              if (event(p,&e)) return 0;
            }
          }
        }
      }
    } else if (op) {
      int gate=hps635_var(h,&c->i);
      if (gate<0) return 0;
      if (gate && c->seen) {
        unsigned j=op>>6,ch=4u*(unsigned)t+j;
        if (!c->selected[j] ||
            ((c->direct[j]&8192u) && (!c->until[j] || c->until[j]>e.ms))) return 0;
        c->until[j]=e.ms+(uint32_t)gate*h->tick;
        if (c->direct[j]) {
          if (p) {
            if (run(p,event_frame(p,e.ms))) return 0;
            p->hps_direct[ch]=0;
          }
          c->direct[j]=0;
        }
        int key=36+12*(int)((op>>4)&3)+12*c->octave[j]+(int)(op&15);
        e.status=144;e.channel=(uint8_t)ch;
        e.a=(uint8_t)(key<0 ? 0 : key>127 ? 127 : key);
        e.b=127;e.gate=(uint32_t)gate*h->tick;
        a.notes++;
        a.channels|=1u<<ch;
        if (p && event(p,&e)) return 0;
      }
    } else {
      if (c->i>=h->n) return 0;
      unsigned ctl=h->seq[c->i++],j=ctl>>6,ch=4u*(unsigned)t+j;
      ctl&=63;
      unsigned val=0;
      if (ctl>=48) {
        if (c->i>=h->n) return 0;
        val=h->seq[c->i++];
      }
      if (ctl==49) c->bank[j]=(uint8_t)val;
      else if (ctl==48) {
        unsigned x=0;
        while (x<setup->count && (setup->bank[x]!=c->bank[j] || setup->program[x]!=val)) x++;
        int factory=x==setup->count && !val && !c->bank[j];
        c->selected[j]=(uint8_t)(x<setup->count || factory);
        if (p && c->selected[j]) {
          channel *q=p->ch+ch;
          q->bank=factory ? 0 : 124;
          q->sub=factory ? 0 : 1;
          q->program=factory ? 0 : (uint8_t)x;
        }
      } else if (ctl==50) {
        if (val>4 && (val<129 || val>132)) return 0;
        c->octave[j]=val>=128 ? 128-(int)val : (int)val;
      } else {
        if (ctl>0 && ctl<15) {val=expression[ctl];ctl=59;}
        else if (ctl>32 && ctl<47) {val=modulation[ctl&15];ctl=51;}
        if (val>=128 || (ctl!=51 && ctl!=55 && ctl!=58 && ctl!=59)) return 0;
        e.status=176;e.channel=(uint8_t)ch;
        e.a=ctl==51 ? 1 : ctl-48;
        if (ctl==51)val=!val ? 0 : val<=16 ? 1 : val<=48 ? 32 : val<=80 ? 64 : 96;
        e.b=(uint8_t)val;
        if (p) {
          channel *q=p->ch+ch;
          if (c->events==1 && e.a==7)q->gain_pos=q->gain_target=ma5_gain_index(e.b);
          if (event(p,&e))return 0;
          if (!c->seen) {
            q->gain_pos=q->gain_target;
            memcpy(q->pan_pos,q->pan_target,sizeof q->pan_target);
          }
        }
      }
    }
    if (c->i>h->stop || !multi662_next(h,c))return 0;
  }
  for (unsigned t=0;t<4;t++)if (cur[t].ms>a.ms)a.ms=cur[t].ms;
  if (!a.ms || !a.notes)return 0;
  a.end=1;
  *info=a;
  return 1;
}
#endif
