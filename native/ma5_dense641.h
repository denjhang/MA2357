/* M5 FIFO, legacy custom drum banks. Each element already describes
   a single indivisible operation (including a delta). Reserve three
   bytes for the address/delta fetched before the next deadline. */
static int dense_fifo(ma5_fifo_command *a, size_t n) {
  if (!a || !n || n > UINT32_MAX)
    return 0;
  uint32_t packet = 0, used = 0, delay = 0, previous_end = 0;
  for (size_t i = 0; i < n; ++i) {
    if (!a[i].bytes || a[i].bytes > 256 || (i && a[i].ms < a[i-1].ms))
      return 0;
    if (used + a[i].bytes > 256) {
      /* Account for equal tails of the previous two packets even
         when this operation starts a new tick. */
      uint32_t last = a[i-1].ms;
      if (packet && previous_end == last) {
        size_t q = i;
        uint32_t remaining = 0;
        while (q && a[q-1].ms == last && a[q-1].packet >= packet - 1)
          remaining += a[--q].bytes;
        if (!q || a[q-1].ms == last ||
            !ma5_fifo_refill(remaining > 3 ? remaining - 3 : 0, 4))
          ++delay;
      }
      previous_end = last;
      ++packet;
      used = 0;
    }
    used += a[i].bytes;
    a[i].packet = packet;
    a[i].delay_ms = delay;
  }
  return 1;
}

/* Narrow domain: legacy Mobile kit with explicit FM definitions, no clips,
   no seek, no filters, and non-overlapping bursts. All other material uses
   the previous player without any timing or allocation changes. */
typedef struct {
    uint32_t tick, id, key, gate;
} dense_event;
typedef struct {
    dense_event *op;
    uint32_t count, cap, index;
    unsigned char banks[16], lsb[16], selected[16], kit[16], key[11][128];
} dense_plan;
static unsigned drum_group(unsigned n) {
    switch(n) {
    case 42:case 44:case 46:return 1;
    case 71:case 72:return 2;
    case 73:case 74:return 3;
    case 78:case 79:return 4;
    case 80:case 81:return 5;
    default:return 0;
    }
}
static int collect_dense(void *arg,const ma_event *e) {
    dense_plan *p=arg;
    unsigned ch=e->channel;
    if (ch>=16 || (e->status<240 && e->a>=128) || p->index>=p->cap || e->ms>UINT32_MAX-e->gate || e->ms%4)
        return 1;
    dense_event x={(uint32_t)e->ms,p->index++,0,0};
    if (e->status==240) {
        const uint8_t *v=e->data;
        if (e->ms || e->length<6 || memcmp(v,"\x43\x79\x06\x7f",4))
            return 1;
        if ((e->length==6 && v[4]==127) || (!v[4] && e->length==7) ||
            (e->setup && v[4]==7 && e->length==7 && v[5]<=2))
            return 0;
        if (!e->setup || e->length<12 || v[4]!=1 || v[5]!=125 || v[6] ||
            v[7]>=11 || v[8]>=128 || v[9]) return 1;
        p->key[v[7]][v[8]]=1;
        return 0;
    }
    if (e->status==255) return e->a!=47;
    switch (e->status>>4) {
    case 11:
        if (!e->a) p->banks[ch]=e->b;
        else if (e->a==32) p->lsb[ch]=e->b;
        else if (e->a!=11 && e->a!=7) return 1;
        break;
    case 12:
        if (e->a>=11 || p->banks[ch]!=125 || p->lsb[ch]) return 1;
        p->kit[ch]=e->a;
        p->selected[ch]=1;
        break;
    case 8:case 9:
        if (!p->selected[ch] || !e->b || !e->gate || e->gate%4 ||
            e->a<13 || e->a>91 || !p->key[p->kit[ch]][e->a])
            return 1;
        x.key=ch*128u+e->a;
        x.gate=e->gate;
        break;
    default:return 1;
    }
    p->op[p->count++]=x;
    return 0;
}
static void emit_dense(ma5_fifo_command *cmd,size_t *count,uint32_t *prev,
                    uint32_t ms,unsigned n) {
    for (uint32_t t=(ms-*prev)/4;t>=128;t>>=7) n++;
    cmd[(*count)++]=(ma5_fifo_command){ms,0,n,0,0,0};
    *prev=ms;
}
static ma5_event_delay *dense_delays(const uint8_t *b,size_t size,unsigned events,uint64_t end) {
    if (!events || events>1000000 || !end || end>UINT32_MAX) return NULL;
    dense_plan p={.op=calloc(events,sizeof(dense_event)),.cap=events};
    ma_score_info info;
    ma5_event_delay *r=NULL;
    ma5_fifo_command *cmd=NULL;
    if (!p.op || ma_score_file(b,size,&info,collect_dense,&p,NULL) || p.index!=events)
        goto done;
    cmd=calloc((size_t)events*3,sizeof(*cmd));
    r=calloc(events,sizeof(*r));
    if (!cmd || !r) goto fail;
    size_t count=0;
    uint32_t prev=0;
    unsigned bursts=0;
    for (unsigned i=0;i<p.count;) {
        unsigned start=i;
        dense_event u=p.op[start];
        if (u.tick<prev) goto fail;
        if (!u.gate) {
            if (bursts || (count && u.tick==prev)) goto fail;
            emit_dense(cmd,&count,&prev,u.tick,4);
            r[u.id].on=(uint32_t)count;
            i++;
            continue;
        }
        if (!count || u.tick==prev || u.tick+u.gate>end) goto fail;
        bursts++;
        unsigned used=0,held[32];
        for (;i<p.count && p.op[i].tick==u.tick;i++) {
            dense_event x=p.op[i];
            if (x.gate!=u.gate) goto fail;
            unsigned group=drum_group(x.key&127u);
            for (unsigned j=0;j<used;j++) {
                unsigned key=p.op[held[j]].key;
                if (key==x.key) goto fail;
                if (group && key/128==x.key/128 && group==drum_group(key&127u)) {
                    emit_dense(cmd,&count,&prev,x.tick,4);
                    r[x.id].latch=(uint32_t)count;
                    memmove(held+j,held+j+1,(--used-j)*sizeof(*held));
                    break;
                }
            }
            if (used==32) memmove(held,held+1,(--used)*sizeof(*held));
            held[used++]=i;
            emit_dense(cmd,&count,&prev,x.tick,13);
            r[x.id].on=(uint32_t)count;
        }
        for (unsigned j=start;j<i;j++) {
            int active=j==start;
            for (unsigned k=0;k<used;k++) active|=held[k]==j;
            if (active) emit_dense(cmd,&count,&prev,u.tick+u.gate,4);
            r[p.op[j].id].off=(uint32_t)count;
        }
    }
    if (!bursts || !dense_fifo(cmd,count)) goto fail;
    for (unsigned j=0;j<events;j++) {
        if (r[j].on) r[j].on=cmd[r[j].on-1].delay_ms;
        if (r[j].off) r[j].off=cmd[r[j].off-1].delay_ms;
        if (r[j].latch) r[j].latch=r[j].on-cmd[r[j].latch-1].delay_ms;
    }
    r[events-1].on=cmd[count-1].delay_ms;
    goto done;
fail:
    free(r);r=NULL;
done:
    free(p.op);
    free(cmd);
    return r;
}
