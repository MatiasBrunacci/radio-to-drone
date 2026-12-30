/* MIDI from USB and from the TRS jack. Any channel plays the selected track, or with
 * midi_split channels 1-3 the tracks and 4 the radio. Notes use the track's own engine:
 * middle C (60) is the take as recorded.
 * mosaic_midi_poll runs before each audio render. Stretch
 * voices belong to the main loop, so their notes wait for mosaic_midi_service. */

static uint8_t mosaic_midi_key(unsigned note) { return (uint8_t)(note|0x80u); }

static void mosaic_midi_start(unsigned slot,unsigned note,unsigned velocity)
{
    const RadioLayer *l=&mosaic.layer[slot];
    RadioVoice *v=&radio_voices[slot];
    float outgoing=v->kind?v->last_sample:0;
    int grain=mosaic_slot_engine(slot)==TRACK_GRAIN;
    unsigned kind=grain?RADIO_CLOUD:RADIO_DIRECT, slice=0;
    int pitch=mosaic_note_fold((int)note-60+(grain?l->pitch:0));
    if(!grain && l->slices) slice=(note+l->slices*60u-60u)%l->slices+1u;
    mosaic_voice(slot,kind,grain?0:pitch,slice);
    if(v->kind!=kind || v->elapsed) return;           /* No take, or a trim too short to play. */
    if(grain) v->grain_stride=(uint32_t)(mosaic_tuned(slot,mosaic_rate(&takes[slot])*(65536.0f/44100.0f))*fm_exp2f((float)pitch/12.0f));
    if(outgoing) {v->trim_from=outgoing;v->trim_ramp=RADIO_TRIM_FADE;}
    v->velocity=(float)(velocity*velocity)*(1.0f/16129.0f);
    v->midi=mosaic_midi_key(note);
}

static void mosaic_midi_on(unsigned slot,unsigned note,unsigned velocity)
{
    MidiNote *next=&radio_memory->midi_next[slot];
    next->key=0;
    if(!takes[slot].frames) return;
    if(mosaic_slot_engine(slot)==TRACK_STRETCH || radio_voices[slot].kind==RADIO_STRETCH)
        *next=(MidiNote){mosaic_midi_key(note),(uint8_t)velocity};
    else mosaic_midi_start(slot,note,velocity);
}

/* A looping voice sounds while its key is held. A one-shot plays to its end.
 * All: every voice started over MIDI, one-shots included. Only: that track, or
 * RADIO_TRACKS for whichever holds the key, selected or not. */
static void mosaic_midi_off(unsigned key,unsigned only,int all)
{
    for(unsigned slot=0;slot<RADIO_TRACKS;slot++) {
        RadioVoice *v=&radio_voices[slot];
        MidiNote *next=&radio_memory->midi_next[slot];
        if(only<RADIO_TRACKS && slot!=only) continue;
        if(all || (next->key==key && mosaic.layer[slot].loop)) next->key=0;
        if(v->kind && v->midi && (all || (v->midi==key && v->loop))) {v->midi=0;v->release=1;}
    }
}

/* Controllers move what the knobs move: the channel's own value, or the side of MORPH
 * in view. An automatic MORPH keeps the parameters routed to it. */
static void mosaic_midi_control(unsigned channel,unsigned cc,unsigned value)
{
    RadioLayer *l=mosaic_fx_layer(channel);
    unsigned dest;
    switch(cc) {
    case 1:case 20:dest=MORPH_POS;break;
    case 21:dest=MORPH_SIZE;break;
    case 22:dest=MORPH_DENS;break;
    case 23:dest=MORPH_SPR;break;
    case 7:dest=MORPH_LEVEL;break;
    case 10:dest=MORPH_PAN;break;
    case 71:l->res=(uint8_t)value;return;
    case 74:dest=MORPH_CUT;if(!l->filter) l->filter=1;break;
    case 91:dest=MORPH_REVERB;break;
    case 94:dest=MORPH_DELAY;break;
    default:return;
    }
    int radio=channel==RADIO_INPUT;
    if(radio && dest<MORPH_CUT) return;
    /* 64 is the centre of PAN. */
    value=dest==MORPH_PAN?(value<=64u?value*100u/64u:100u+((value-64u)*100u+31u)/63u):
        (value*mosaic_morph_max(dest)+63u)/127u;
    if(l->morph==1 && (mosaic_fx_routes(channel)->mask&(1u<<dest))) {
        mosaic_set_morph_point(channel,mosaic_morph_side(l),dest,value);
        return;
    }
    uint8_t v=(uint8_t)value;
    switch(dest) {
    case MORPH_POS:l->position=v;break;
    case MORPH_SIZE:l->size=v;break;
    case MORPH_DENS:l->density=v;break;
    case MORPH_SPR:l->spread=v;break;
    case MORPH_CUT:l->cutoff=v;break;
    case MORPH_PAN:if(radio) mosaic.input.pan=(int8_t)((int)v-100);else l->pan=(int8_t)((int)v-100);break;
    case MORPH_LEVEL:if(radio) mosaic.input.level=v;else l->level=v;break;
    case MORPH_DELAY:
        if(radio) mosaic.radio_sends.delay=v;
        else mosaic_echo_settings(l,v,mosaic_echo_time(l),mosaic_echo_feedback(l),mosaic_echo_tone(l));
        break;
    default:if(radio) mosaic.radio_sends.reverb=v;else l->room=v;break;
    }
}

/* One MIDI clock, 24 a quarter note. Clocks are seen at block starts, up to 6 ms late:
 * a second order loop follows their average and the notes land evenly. For the first
 * beat, or after a jump, song time follows each clock directly instead. */
static void mosaic_sync_tick(void)
{
    enum { LOCK=24, FAR=2*SYNC_CLOCK };
    MidiSync *s=&radio_memory->sync;
    if(!s->on) {
        s->on=1;s->count=0;s->first=s->now;s->clocks=s->at=s->frac=0;
        s->rate=(float)(SYNC_STEP*mosaic.bpm)*(1.0f/661500.0f);
        mosaic_tempo_changed();
    } else {
        if(s->hold) s->clocks=s->at=s->frac=0;
        else s->clocks++;
        if(s->count<LOCK && ++s->count>1u && s->now!=s->first)
            s->rate=(float)(SYNC_CLOCK*s->count)/(float)(s->now-s->first);
    }
    s->hold=0;s->last=s->now;
    float error=(float)(int32_t)(s->clocks*SYNC_CLOCK-s->at),steer=0;
    if(s->count==LOCK && fm_fabsf(error)>FAR) {s->count=0;s->first=s->now;}
    if(s->count==LOCK) {
        s->rate=fm_clampf(s->rate+error*6.6e-6f/s->rate,.2f,2.5f);
        steer=error*1.8e-4f;
        s->limit=(s->clocks+3u)*SYNC_CLOCK;
    } else {
        s->rate=fm_clampf(s->rate,.2f,2.5f);
        for(unsigned n=0;n<4u*SYNC_CLOCK && (int32_t)(s->clocks*SYNC_CLOCK-s->at)>0;n++) {
            s->at++;
            mosaic_sequence_clock();
        }
        if(error>4.0f*SYNC_CLOCK) s->at=s->clocks*SYNC_CLOCK;
        s->limit=(s->clocks+1u)*SYNC_CLOCK;
    }
    s->step=(uint32_t)(fm_maxf(s->rate+steer,.1f)*65536.0f);
    if(s->count>=6u) {
        float bpm=s->rate*(661500.0f/SYNC_STEP);
        if(fm_fabsf(bpm-(float)s->bpm)>.75f) {s->bpm=(uint16_t)(bpm+.5f);if(ui_page==PG_PATTERN) ui_dirty=1;}   /* Only page with the tempo. */
    }
}

/* Start runs the sequencer from its first step on the next clock, Continue from where
 * Stop left it. Stop also silences the arpeggios and keeps their notes. */
static void mosaic_midi_transport(unsigned op)
{
    RadioMemory *m=radio_memory;
    MidiSync *s=&m->sync;
    if(m->usb_receiving || m->live_scan) return;
    ui_dirty=1;
    if(op==0xFCu) {
        s->paused|=radio_pattern;
        s->stopped=1;s->hold=0;
        radio_pattern=m->radio_gate_closed=0;
        for(unsigned i=0;i<RADIO_TRACKS;i++) {
            unsigned kind=radio_voices[i].kind;
            if(kind==RADIO_PULSE || kind==RADIO_ARP || mosaic_sequenced_cloud(kind)) radio_voices[i].kind=0;
        }
        return;
    }
    if(op==0xFBu && s->paused) {radio_pattern=1;s->paused=s->stopped=0;}
    else {
        mosaic_pattern_set(1);
        pattern_pos=m->orbit_pos=0;
        for(unsigned i=0;i<RADIO_TRACKS;i++) m->arp[i].index=m->arp[i].wait=0;
    }
    s->hold=1;s->hold_at=s->now;
}

/* Always drains the queue: a full one makes USB refuse every packet, SysEx included. */
static void mosaic_midi_poll(unsigned frames)
{
    uint32_t p;
    if(radio_memory) radio_memory->sync.now+=frames;
    for(unsigned n=0;n<64u && plat_midi_in(&p,0);n++) {
        unsigned op=p>>8&0xF0u, channel=p>>8&15u, note=p>>16&0x7Fu, value=p>>24&0x7Fu;
        if(!radio_memory) continue;
        unsigned split=radio_memory->midi_split,only=split?channel:RADIO_TRACKS;
        int busy=radio_memory->usb_receiving || radio_memory->live_scan;
        if(op==0xF0u) {
            unsigned status=p>>8&0xFFu;
            if(status==0xF8u) mosaic_sync_tick();
            else if(status>=0xFAu && status<=0xFCu) mosaic_midi_transport(status);
        } else if(split && channel>RADIO_INPUT) continue;
        else if(op==0xB0u && note<120u) {
            if(!busy) mosaic_midi_control(split?channel:mosaic_surface_channel(),note,value);
        } else if(split && channel==RADIO_INPUT) continue;   /* The radio has no notes. */
        else if(op==0x80u || (op==0x90u && !value)) mosaic_midi_off(mosaic_midi_key(note),only,0);
        else if(op==0x90u) {
            if(!radio_recording && !busy) mosaic_midi_on(split?channel:mosaic.slot,note,value);
        } else if(op==0xB0u && (note==120u || note>=123u)) mosaic_midi_off(0,only,1);
    }
    if(radio_memory) {                               /* Half a second without a clock: back to the scene's tempo. */
        MidiSync *s=&radio_memory->sync;
        if(s->on && s->now-s->last>22050u) {s->on=0;s->bpm=0;mosaic_tempo_changed();if(ui_page==PG_PATTERN) ui_dirty=1;}
        if(s->hold && s->now-s->hold_at>22050u) s->hold=0;
    }
}

static void mosaic_midi_service(void)
{
    for(unsigned slot=0;slot<RADIO_TRACKS;slot++) {
        RadioVoice *v=&radio_voices[slot];
        MidiNote *next=&radio_memory->midi_next[slot];
        uint32_t lock=plat_lock();
        MidiNote m=*next;
        int legato=m.key && v->kind==RADIO_STRETCH && v->loop && v->midi && mosaic_slot_engine(slot)==TRACK_STRETCH;
        if(legato) {                                  /* A held loop changes pitch without a new start. */
            v->midi=m.key;v->transpose=(int8_t)((int)(m.key&0x7Fu)-60);
            next->key=0;
        }
        plat_unlock(lock);
        if(!m.key || legato) continue;
        float outgoing=v->kind?v->last_sample:0;
        mosaic_stretch_cancel(slot);
        int started=0;
        if(mosaic_slot_engine(slot)==TRACK_STRETCH) {
            const RadioClip *clip=&takes[slot];
            const RadioLayer *l=&mosaic.layer[slot];
            unsigned first=mosaic_bound(clip->frames,l->in),last=mosaic_bound(clip->frames,l->out);
            started=stretch_buffer && last>first && ((last-first)<<clip->rate)>=4u &&
                    mosaic_stretch_start(slot,(MosaicResume){0});
        }
        lock=plat_lock();
        if(started) {
            v->transpose=(int8_t)((int)(m.key&0x7Fu)-60);
            v->velocity=(float)(m.velocity*m.velocity)*(1.0f/16129.0f);
            if(outgoing) {v->trim_from=outgoing;v->trim_ramp=RADIO_TRIM_FADE;}
            if(next->key) v->midi=m.key;
            else v->release=1;                       /* Released while it was starting. */
        } else if(next->key && mosaic_slot_engine(slot)!=TRACK_STRETCH)
            mosaic_midi_start(slot,m.key&0x7Fu,m.velocity);
        if(next->key==m.key) next->key=0;
        plat_unlock(lock);
    }
}
