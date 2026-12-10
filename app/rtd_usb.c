/* SPDX-License-Identifier: MPL-2.0 */
/* USB MIDI file bridge. One acknowledged range at a time, with the same
 * validation as a local clip or scene before publishing it to the audio thread. */
enum {
    USB_BANK_SIZE=4+RADIO_SLOTS*62, USB_SLICE=36, USB_VERSION=1,
    USB_INFO=0, USB_BANK_READ, USB_BANK_WRITE, USB_BANK_COMMIT, USB_TAKE_INFO,
    USB_TAKE_READ, USB_TAKE_BEGIN, USB_TAKE_WRITE, USB_TAKE_COMMIT, USB_TAKE_ABORT,
    USB_TAKE_CLEAR, USB_SAVE_SCENE, USB_TEST_STATE, USB_AUDIO_LEVELS,
    USB_STRETCH_STATS, USB_STRETCH_CONTROL, USB_STRETCH_DRAW, USB_STRETCH_LOOKAHEAD,
    USB_CAPTURE_FILTER, USB_STRETCH_POSITION, USB_STRETCH_AUTO, USB_STRETCH_RADIO_PRIORITY,
    USB_GRAIN_LIMIT, USB_TLS_PROFILE, USB_GLOBE_CACHE, USB_HOME_DRAW, USB_STRETCH_TUNE, USB_SAMPLER_TRANSPORT,
    USB_GRAIN_STATS, USB_PLATE_STATUS, USB_ECHO_BUS, USB_RADIO_INPUT, USB_REVERB_BUS, USB_RETIRED_DRIVE_TRACK, USB_RADIO_CHOP, USB_RADIO_PUNCH, USB_RETIRED_LOFI_TRACK, USB_MIX_SEND, USB_TRACK_ENGINE, USB_RADIO_SENDS, USB_STRETCH_RECOVERY, USB_RETIRED_MOD_TRACK,
    USB_RETIRED_MOD_RANGE, USB_RETIRED_MOD_DRAW, USB_MORPH_STATUS, USB_MORPH_ROUTE, USB_MORPH_CONFIG, USB_MORPH_TIMING, USB_RADIO_FX,
    USB_RADIO_RESERVE, USB_GRAIN_QUALITY, USB_LIVE_FX_STATE, USB_WORK_PROFILE, USB_SAMPLER_DRAW_RESERVE, USB_RADIO_DEADLINES, USB_RADIO_QUALITY, USB_STRETCH_FIFO_SPACE, USB_STRETCH_STAGE_PROFILE, USB_STRETCH_EARLY_OUTPUT, USB_STRETCH_BATCH_FFT, USB_PLATE_PERFORMANCE, USB_LIVE_CATALOG=61, USB_FX_BYPASS, USB_STRETCH_PITCH, USB_FINE_MORPH
};
typedef char usb_layer_width[sizeof(RadioLayer)==62?1:-1];
_Static_assert(sizeof(EchoSettings)==7,"USB echo settings layout");
_Static_assert(sizeof(RadioInputMix)==3,"USB radio input layout");
_Static_assert(sizeof(RadioBusSends)==2,"USB radio sends layout");
_Static_assert(sizeof(PlateShift)==4,"USB reverb controls layout");

#ifdef PLAT_WEB
static int local_demo_status=-1;
#endif

static void mosaic_usb_reply(unsigned op,unsigned status,const uint8_t *bytes,unsigned size)
{
#ifdef PLAT_WEB
    if(local_demo_status>=0) {local_demo_status=(int)status;return;}
#endif
    uint8_t frame[2*USB_SLICE+7];
    unsigned i;
    frame[0]=0xF0;frame[1]=0x7D;frame[2]=0x57;frame[3]=0x66;frame[4]=(uint8_t)op;frame[5]=(uint8_t)status;
    for(i=0;i<size;i++) {
        frame[6u+2u*i]=bytes[i]>>4;frame[7u+2u*i]=bytes[i]&15u;
    }
    frame[6u+2u*size]=0xF7;plat_sysex_send(frame,7u+2u*size);
}
static unsigned mosaic_usb_offset(const uint8_t *p)
{
    return (unsigned)p[0]|(unsigned)p[1]<<7|(unsigned)p[2]<<14;
}
static void mosaic_usb_u32(uint8_t *out,uint32_t value)
{
    for(unsigned i=0;i<4u;i++) out[i]=(uint8_t)(value>>(8u*i));
}
static void mosaic_usb_unpack(uint8_t *dest,const uint8_t *src,unsigned n)
{
    unsigned i;
    for(i=0;i<n;i++) dest[i]=(uint8_t)((src[2u*i]&15u)<<4 | (src[2u*i+1u]&15u));
}
static int mosaic_usb_live_catalog(const uint8_t *p,unsigned n,uint8_t *data,unsigned *count)
{
    RadioMemory *m=radio_memory;
    const LiveCatalog *old=live_catalog();
    if(n==2 && !p[1]) {
        unsigned stations=old?old->stations:0;
        data[0]=(uint8_t)stations;data[1]=(uint8_t)(stations>>8);
        data[2]=old?(uint8_t)old->countries:0;
        mosaic_usb_u32(data+3,old?old->crc:0);
        *count=7;return 0;
    }
    if(n<2 || radio_recording || radio_want || radio_demo_on || radio_pattern || m->usb_receiving) return 1;
    for(unsigned i=0;i<RADIO_TRACKS;i++) if(radio_voices[i].kind) return 1;
    if(p[1]==1 && n==5) {
        unsigned size=mosaic_usb_offset(p+2);
        if(!size || size>LIVE_BANK_BYTES-LIVE_DATA_OFFSET) return 1;
        uint32_t base=old==(const LiveCatalog *)plat_data(LIVE_BANK_A)?LIVE_BANK_B:LIVE_BANK_A;
        m->catalog_write_size=0;
        if(!plat_data(base)) return 1;
        for(unsigned off=0;off<size+LIVE_DATA_OFFSET;off+=4096)
            if(plat_data_erase(base+off)) return 1;
        m->catalog_write_size=(uint16_t)size;
        m->catalog_write_base=base;m->catalog_write_pos=0;
    } else {
        if(!m->catalog_write_size || (int32_t)(plat_ms()-m->catalog_write_until)>=0) return 1;
        const uint8_t *base=plat_data(m->catalog_write_base);
        if(!base) return 1;
        if(p[1]==2 && n>=7 && n<=69 && (n&1u)) {
            unsigned off=mosaic_usb_offset(p+2),len=(n-5u)/2u;
            if(off!=m->catalog_write_pos || len+off>m->catalog_write_size ||
               (len!=32 && len+off!=m->catalog_write_size)) return 1;
            uint8_t block[32];
            mosaic_usb_unpack(block,p+5,len);
            if(plat_data_write(m->catalog_write_base+LIVE_DATA_OFFSET+off,block,len)) return 1;
            m->catalog_write_pos+=(uint16_t)len;
        } else if(p[1]==3 && n==18 && m->catalog_write_pos==m->catalog_write_size) {
            uint8_t raw[8];
            mosaic_usb_unpack(raw,p+2,sizeof raw);
            LiveCatalog header={.magic=LIVE_CATALOG_MAGIC,.generation=old?old->generation+1u:1u,
                .size=m->catalog_write_size};
            memcpy(&header.crc,raw,4);
            memcpy(&header.stations,raw+4,2);
            memcpy(&header.countries,raw+6,2);
            m->catalog_write_size=0;
            if(clip_crc(base+LIVE_DATA_OFFSET,header.size)!=header.crc ||
               plat_data_write(m->catalog_write_base,&header,sizeof header) ||
               !live_catalog_valid((const LiveCatalog *)base)) return 1;
            m->live_catalog=base;
            m->live_country=m->live_genre=0;
            mosaic_focus[SOURCE_LIVE]=mosaic_focus[SOURCE_WORLD]=0;
            mosaic_tuned_source=SOURCE_COUNT;
            ui_dirty=1;
            return 0;
        } else return 1;
    }
    m->catalog_write_until=plat_ms()+10000u;
    return 0;
}
static void mosaic_usb_pack_bank(uint8_t *p)
{
    p[0]=(uint8_t)mosaic.bpm;p[1]=(uint8_t)(mosaic.bpm>>8);
    p[2]=mosaic.slot;p[3]=mosaic.autoplay;
    memcpy(p+4,mosaic.layer,RADIO_SLOTS*sizeof(RadioLayer));
}
static int mosaic_usb_set_bank(const uint8_t *p)
{
    RadioLayer layer;
    unsigned bpm=p[0]|(unsigned)p[1]<<8,slot=p[2],i;
    uint32_t lock;
    if(bpm<40 || bpm>240 || slot>=RADIO_SLOTS || p[3]>1) return -1;
    for(i=0;i<RADIO_SLOTS;i++) {
        memcpy(&layer,p+4u+i*sizeof layer,sizeof layer);
        if(!mosaic_layer_valid(&layer)) return -1;
    }
    mosaic_pattern_set(0);
    for(i=0;i<RADIO_SLOTS;i++) mosaic_stop(i);
    lock=plat_lock();
    mosaic.bpm=(uint16_t)bpm;mosaic.slot=(uint8_t)(slot<RADIO_TRACKS?slot:RADIO_TRACKS-1);mosaic.autoplay=p[3];
    memcpy(mosaic.layer,p+4,RADIO_SLOTS*sizeof layer);
    for(i=0;i<RADIO_TRACKS;i++) {
        mosaic.morph_routes[i]=mosaic_morph_defaults(&mosaic.layer[i]);
        mosaic.morph_timing[i]=(MorphTiming){.seconds={0}};
        memset(mosaic.morph_timing[i].seconds,mosaic.layer[i].seconds,MORPH_COUNT);
        morph_time[i]=0;
        memset(morph_offsets[i],0,sizeof morph_offsets[i]);
    }
    memset(mosaic.fx_send,100,sizeof mosaic.fx_send);
    mosaic_echo_from_layer(&mosaic.echo,&mosaic.layer[slot]);
    plat_unlock(lock);
    mosaic_refresh_edit_slot();
    return 0;
}
static void mosaic_usb_generate(int16_t const *pcm,uint8_t *block)
{
    int pred=pcm[0],index=0;
    unsigned i;
    memset(block,0,SAM_BLOCK);
    block[0]=(uint8_t)pred;block[1]=(uint8_t)((unsigned)pred>>8);
    for(i=0;i<64u;i++) {
        int delta=pcm[i]-pred,step=sam_steps[index];
        unsigned code=0;
        if(delta<0) {code=8;delta=-delta;}
        if(delta>=step) {code|=4;delta-=step;}
        if(delta>=step/2) {code|=2;delta-=step/2;}
        if(delta>=step/4) code|=1;
        sam_decode(code,&pred,&index);
        block[4+i/2]|=(uint8_t)(code<<(4u*(i&1u)));
    }
}
static void mosaic_usb_demo_block(const RadioClip *clip,unsigned at,uint8_t *out)
{
    int16_t samples[64];
    RadioCache cache;
    unsigned i;
    cache.block=UINT16_MAX;
    for(i=0;i<64u;i++) samples[i]=mosaic_sample(clip,&cache,at/36u*64u+i);
    mosaic_usb_generate(samples,out);
}
static int mosaic_usb_command(const uint8_t *p,unsigned n)
{
    uint8_t data[USB_SLICE],bank[USB_BANK_SIZE];
    unsigned op=n?p[0]:127u,slot=0,offset=0,count=0,status=1;
    const RadioClip *clip=0;
    if(!radio_memory || !sam_data || (radio_recording && op!=USB_TEST_STATE &&
        op!=USB_AUDIO_LEVELS && op!=USB_STRETCH_STATS && op!=USB_STRETCH_POSITION)) {
        mosaic_usb_reply(op,2,0,0);return 1;
    }
    if(n>=2 && p[1]<RADIO_SLOTS) {slot=p[1];clip=&takes[slot];}
    switch(op) {
    case USB_INFO:
        data[0]=USB_VERSION;data[1]=USB_BANK_SIZE&255u;data[2]=USB_BANK_SIZE>>8;
        status=0;count=3;
        break;
    case USB_BANK_READ:
        if(n==5) {
            offset=mosaic_usb_offset(p+1);count=p[4];
            if(count>USB_SLICE || offset>USB_BANK_SIZE || count>USB_BANK_SIZE-offset) break;
            mosaic_usb_pack_bank(bank);memcpy(data,bank+offset,count);status=0;
        }
        break;
    case USB_BANK_WRITE:
        if(n>=6 && !(n&1u)) {
            offset=mosaic_usb_offset(p+1);count=(n-4u)/2u;
            if(offset==0) radio_memory->usb_bank_pos=0;
            if(offset!=radio_memory->usb_bank_pos || count>USB_BANK_SIZE-offset) break;
            mosaic_usb_unpack(radio_memory->usb_bank+offset,p+4,count);
            radio_memory->usb_bank_pos+=count;status=0;count=0;
        }
        break;
    case USB_BANK_COMMIT:
        if(radio_memory->usb_bank_pos==USB_BANK_SIZE && !mosaic_usb_set_bank(radio_memory->usb_bank)) {
            radio_memory->usb_bank_pos=0;status=0;mosaic_notice("USB SCENE IMPORTED");
        }
        break;
    case USB_TAKE_INFO:
        if(clip && n==2) {
            data[0]=(uint8_t)clip->frames;data[1]=(uint8_t)(clip->frames>>8);data[2]=clip->rate;
            memset(data+3,0,USB_SLICE-3u);
            w_cpy((char *)data+3,clip->name,USB_SLICE-3u);
            status=0;count=USB_SLICE;
        }
        break;
    case USB_TAKE_READ:
        if(clip && clip->frames && n==6) {
            unsigned size=clip_bytes(clip->frames);
            offset=mosaic_usb_offset(p+2);count=p[5];
            if(count>USB_SLICE || offset>size || count>size-offset) break;
            if(clip->data) memcpy(data,clip->data+offset,count);
            else {
                if(offset%SAM_BLOCK || count!=SAM_BLOCK) break;
                mosaic_usb_demo_block(clip,offset,data);
            }
            status=0;
        }
        break;
    case USB_TAKE_BEGIN:
        if(clip && n>=8 && n<=70 && !(n&1u) && !radio_memory->usb_receiving) {
            unsigned frames=mosaic_usb_offset(p+2),rate=p[5];
            if(frames<64 || frames>sam_capture_frames || rate>3 || mosaic_spill()) break;
            radio_memory->usb_receiving=1;radio_memory->usb_slot=(uint8_t)slot;
            radio_memory->usb_frames=frames;radio_memory->usb_rate=(uint8_t)rate;radio_memory->usb_pos=0;
            count=(n-6u)/2u;mosaic_usb_unpack((uint8_t *)radio_memory->usb_name,p+6,count);
            radio_memory->usb_name[count]=0;
            status=0;count=0;mosaic_notice("USB CLIP TRANSFER");
        }
        break;
    case USB_TAKE_WRITE:
        if(radio_memory->usb_receiving && n>=6 && !(n&1u)) {
            unsigned size=clip_bytes(radio_memory->usb_frames);
            offset=mosaic_usb_offset(p+1);count=(n-4u)/2u;
            if(offset!=radio_memory->usb_pos || offset>size || count>size-offset) break;
            mosaic_usb_unpack(sam_data+offset,p+4,count);
            radio_memory->usb_pos+=count;status=0;count=0;
        }
        break;
    case USB_TAKE_COMMIT:
        if(radio_memory->usb_receiving && n==9 && radio_memory->usb_pos==clip_bytes(radio_memory->usb_frames)) {
            uint32_t crc;
            unsigned i;
            mosaic_usb_unpack(data,p+1,4);
            crc=(uint32_t)data[0]|(uint32_t)data[1]<<8|(uint32_t)data[2]<<16|(uint32_t)data[3]<<24;
            if(crc!=clip_crc(sam_data,radio_memory->usb_pos)) break;
            for(i=0;i<radio_memory->usb_pos;i+=SAM_BLOCK) if(sam_data[i+2]>88) break;
            if(i<radio_memory->usb_pos) break;
            slot=radio_memory->usb_slot;
            mosaic_stop(slot);radio_ram_slot=(uint8_t)slot;
            mosaic.layer[slot].in=0;mosaic.layer[slot].out=127;
            mosaic_publish_capture(slot,radio_memory->usb_frames,radio_memory->usb_rate,radio_memory->usb_name);
            radio_memory->usb_receiving=0;status=0;mosaic_notice("USB CLIP IMPORTED");
        }
        break;
    case USB_TAKE_ABORT:radio_memory->usb_receiving=0;status=0;break;
    case USB_TAKE_CLEAR:
        if(clip && n==2 && !radio_memory->usb_receiving) {
            mosaic_stop(slot);
            if(radio_ram_slot==slot) radio_ram_slot=RADIO_SLOTS;
            mosaic_publish(slot,0,0,1,"",0);
            status=0;
        }
        break;
    case USB_SAVE_SCENE:
        if(!radio_memory->usb_receiving && !mosaic_scene_save()) status=0;
        break;
    case USB_TEST_STATE:
        if(n==1) {
            data[0]=ui_page;data[1]=mosaic.slot;data[2]=(uint8_t)mosaic_source;
            data[3]=(uint8_t)(radio_recording | (radio_pattern<<1) | (mosaic_receiving()<<2) |
                (radio_want<<3) | (radio_memory->usb_receiving<<4) | (mosaic_bank<<5) |
                (mosaic_shift_options(plat_buttons())<<7));
            for(count=0;count<RADIO_SLOTS;count++) {
                unsigned frames=takes[count].frames;
                data[4u+2u*count]=(uint8_t)frames;
                data[5u+2u*count]=(uint8_t)(frames>>8);
            }
            data[12]=(uint8_t)(plat_store_size(OBJ_SCENE)>0);
            data[13]=(uint8_t)mosaic_storage_error;
            data[14]=volatile_take_bank!=0;
#ifdef PLAT_HOST
            data[15]=data[16]=data[17]=0;
#else
            data[15]=(uint8_t)(flash_jedec>>16);
            data[16]=(uint8_t)(flash_jedec>>8);
            data[17]=(uint8_t)flash_jedec;
#endif
            count=18;status=0;
        }
        break;
    case USB_AUDIO_LEVELS:
        if(n==1) {
            uint32_t key=plat_lock();
            float power[7];
            unsigned i;
            power[0]=radio_memory->monitor_power;
            for(i=0;i<RADIO_SLOTS;i++) power[i+1u]=radio_memory->clip_power[i];
            power[5]=radio_memory->output_mid_power;
            power[6]=radio_memory->output_side_power;
            plat_unlock(key);
            for(i=0;i<7u;i++) mosaic_usb_u32(data+4u*i,(uint32_t)(fm_clampf(power[i],0,16)*16777216.0f));
            status=0;count=28;
        }
        break;
    case USB_STRETCH_STATS:
        if(n==1) {
            data[0]=stretch_quality;data[1]=radio_monitor;data[2]=radio_st==RS_PLAYING;data[3]=stretch_active_tracks;
            mosaic_usb_u32(data+4,plat_cpu_pct());
            mosaic_usb_u32(data+8,plat_xruns());
            mosaic_usb_u32(data+12,radio_rebuffers);
            mosaic_usb_u32(data+16,radio_underruns);
            status=0;count=20;
        } else if(n==2 && clip) {
            const MosaicStretch *s=mosaic_stretch_for(slot);
            const StretchProbe *probe=&stretch_probes[slot];
            data[0]=s && radio_voices[slot].kind==RADIO_STRETCH;
            data[1]=s?s->ratio:0;
            data[2]=s && s->ready;
            data[3]=s?stretch_rate_khz(stretch_queues[slot].read_rate):0u;
            mosaic_usb_u32(data+4,s?s->underruns:stretch_last_underruns[slot]);
            mosaic_usb_u32(data+8,probe->blocks);
            mosaic_usb_u32(data+12,probe->longest/PLAT_TICKS_PER_US);
            mosaic_usb_u32(data+16,probe->work_at_longest/PLAT_TICKS_PER_US);
            mosaic_usb_u32(data+20,probe->min_start);
            mosaic_usb_u32(data+24,probe->start_at_longest);
            mosaic_usb_u32(data+28,probe->late_blocks);
            mosaic_usb_u32(data+32,s?s->produced-s->consumed:0u);
            status=0;count=36;
        }
        break;
    case USB_STRETCH_CONTROL:
        if(n==1 || (n==2 && p[1]<=ST_16K_ECO)) {
            if(n==2) mosaic_stretch_set_quality(p[1]);
            mosaic_stretch_probe_reset();
            data[0]=stretch_quality;status=0;count=1;
        }
        break;
    case USB_STRETCH_DRAW:
    case USB_STRETCH_LOOKAHEAD:
        if(n==1 || (n==2 && p[1]<=1u)) {
            uint8_t *enabled=op==USB_STRETCH_DRAW?&stretch_between_strips:&stretch_lookahead;
            if(n==2) *enabled=p[1];
            data[0]=*enabled;status=0;count=1;
        }
        break;
    case USB_CAPTURE_FILTER:
        if(n==1 || (n==2 && p[1]<=1u)) {
            if(n==2) sam_capture_filter=p[1];
            data[0]=sam_capture_filter;status=0;count=1;
        }
        break;
    case USB_STRETCH_POSITION:
        if(n==1) {
            for(unsigned i=0;i<RADIO_SLOTS;i++) {
                const MosaicStretch *s=mosaic_stretch_for(i);
                mosaic_usb_u32(data+4u*i,s?s->consumed:0u);
            }
            status=0;count=16;
        }
        break;
    case USB_STRETCH_AUTO:
        if(n==1 || (n==2 && stretch_quality==ST_AUTO && (p[1]<=ST_AUTO_STEPS || p[1]==127u))) {
            if(n==2) {
                uint32_t now=plat_ms();
                stretch_auto.forced=p[1]!=127u;
                stretch_auto_clear_limit();
                stretch_auto.trying=stretch_auto.rolling_back=stretch_auto.drop_pending=0;
                stretch_auto.tune=ST_TUNE_IDLE;
                if(stretch_auto.forced) stretch_auto.step=p[1];
                else {
                    stretch_auto.low_polls=0;
                    stretch_auto.change_at=now;
                    stretch_auto.raise_at=now+ST_AUTO_RECOVER_MS;
                }
            }
            data[0]=stretch_auto.step;data[1]=stretch_auto.forced;
            for(unsigned i=0;i<RADIO_TRACKS;i++)
                data[i+2u]=(uint8_t)stretch_rate_khz(stretch_auto_rate(i,stretch_auto.step));
            data[RADIO_INPUT+2u]=0;
            mosaic_usb_u32(data+6,stretch_auto.downgrades);
            mosaic_usb_u32(data+10,stretch_auto.upgrades);
            status=0;count=14;
        }
        break;
    case USB_STRETCH_RADIO_PRIORITY:
        if(n==1 || (n==2 && p[1]<=1u)) {
            if(n==2) {
                stretch_radio_priority=p[1];
                stretch_radio_slices=0;
            }
            data[0]=stretch_radio_priority;
            mosaic_usb_u32(data+1,stretch_radio_slices);
            status=0;count=5;
        }
        break;
    case USB_PLATE_PERFORMANCE:
        if(n==1 || (n==3 && p[1]<=3u && p[2]<=1u)) {
            uint32_t key=plat_lock();
            if(n==3) {plate_optimization=p[1];plate_profile_enabled=p[2];}
            data[0]=plate_optimization;
            data[1]=plate_profile_enabled;
            mosaic_usb_u32(data+2,plate_profile_samples);
            mosaic_usb_u32(data+6,plate_tank_ticks);
            mosaic_usb_u32(data+10,plate_return_ticks);
            plat_unlock(key);
            status=0;count=14;
        }
        break;
    case USB_STRETCH_STAGE_PROFILE:
        if(n==2 && p[1]<=1u) {
            const uint32_t *counters=p[1]?stretch_stage_gaps:stretch_stage_ticks;
            for(unsigned i=0;i<ST_DONE;i++) mosaic_usb_u32(data+4u*i,counters[i]);
            status=0;count=4u*ST_DONE;
        }
        break;
    case USB_STRETCH_BATCH_FFT:
        if(n==1 || (n==2 && p[1]<=3u)) {
            if(n==2) stretch_batch_fft=p[1];
            data[0]=stretch_batch_fft;
            mosaic_usb_u32(data+1,stretch_fft_batches);
            status=0;count=5;
        }
        break;
    case USB_STRETCH_EARLY_OUTPUT:
        if(n==1 || (n==2 && p[1]<=2u)) {
            if(n==2) stretch_publish_early=p[1];
            data[0]=stretch_publish_early;
            status=0;count=1;
        }
        break;
    case USB_STRETCH_FIFO_SPACE:
        if(n==1 || (n==2 && p[1]<=1u)) {
            if(n==2) stretch_use_fifo_space=p[1];
            data[0]=stretch_use_fifo_space;
            status=0;count=1;
        }
        break;
    case USB_RADIO_QUALITY:
        if(n==1) {
            data[0]=0; /* adaptive quality disabled */
            mosaic_usb_u32(data+1,RADIO_MAX_KBPS);
            mosaic_usb_u32(data+5,radio_memory->quality.observed);
            status=0;count=9;
        }
        break;
    case USB_RADIO_DEADLINES:
        if(n==1 || (n==2 && p[1]<=3u)) {
            if(n==2) radio_deadline_scheduler=p[1];
            data[0]=radio_deadline_scheduler;
            mosaic_usb_u32(data+1,radio_network_turns);
            mosaic_usb_u32(data+5,radio_stretch_turns);
            status=0;count=9;
        }
        break;
    case USB_SAMPLER_DRAW_RESERVE:
        if(n==1 || (n==2 && p[1]<=1u)) {
            if(n==2) sampler_draw_reserve=p[1];
            data[0]=sampler_draw_reserve;
            status=0;count=1;
        }
        break;
    case USB_WORK_PROFILE:
        if(n==1) {
            uint32_t key=plat_lock();
            uint32_t counters[]={grain_blocks_decoded,grain_blocks_reused,stretch_work_ticks,
                hud_draw_ticks,hud_draw_calls,radio_frames,radio_dec_n,radio_dec_us,radio_reconnects};
            plat_unlock(key);
            for(unsigned i=0;i<sizeof counters/sizeof *counters;i++)
                mosaic_usb_u32(data+4u*i,counters[i]);
            status=0;count=sizeof counters;
        }
        break;
    case USB_LIVE_FX_STATE:
        if(n==1 || (n==4 && p[1]<(1u<<RADIO_TRACKS) && p[2]<=1u && p[3]<=1u)) {
            uint32_t key=plat_lock();
            unsigned tracks=(1u<<RADIO_TRACKS)-1u;
            if(n==4) {
                mosaic.fx_bypass=(uint8_t)((mosaic.fx_bypass&~tracks)|(p[1]^tracks));
                radio_memory->plate_frozen=p[2];
                radio_monitor=p[3];
                ui_dirty=1;
            }
            data[0]=(uint8_t)(~mosaic.fx_bypass&tracks);
            data[1]=radio_memory->plate_frozen;
            data[2]=radio_monitor;
            plat_unlock(key);
            status=0;count=3;
        }
        break;
    case USB_GRAIN_QUALITY:
        if(n==1 || (n==2 && p[1]<=GRAIN_ECO)) {
            if(n==2) mosaic_grain_quality_set(p[1]);
            data[0]=grain_quality;data[1]=grain_eco;
            status=0;count=2;
        }
        break;
    case USB_GRAIN_LIMIT:
        if(n==1 || (n==2 && p[1]>=1u && p[1]<=FM1_GRAIN_VOICES)) {
            if(n==2) mosaic_grain_limit=p[1];
            data[0]=mosaic_grain_limit;
            status=0;count=1;
        }
        break;
#ifndef PLAT_HOST
    case USB_TLS_PROFILE:
        if(n==1 || (n==2 && p[1]<=2u)) {
            extern unsigned radio_tls_profile(uint32_t counters[7],int mode);
            uint32_t timings[7];
            data[0]=(uint8_t)radio_tls_profile(timings,n==2?p[1]:-1);
            for(unsigned i=0;i<7;i++) mosaic_usb_u32(data+1u+4u*i,timings[i]);
            status=0;count=29;
        }
        break;
#endif
    case USB_GLOBE_CACHE:
        if(n==1 || (n==2 && p[1]<=1u)) {
            if(n==2) {
                globe_cache_enabled=p[1];
                cv_home_geometry_valid=0;
                globe_cache_hits=globe_cache_builds=0;
                ui_dirty=1;
            }
            data[0]=globe_cache_enabled;
            mosaic_usb_u32(data+1,globe_cache_hits);
            mosaic_usb_u32(data+5,globe_cache_builds);
            status=0;count=9;
        }
        break;
    case USB_HOME_DRAW:
        if(n==1 || (n==2 && p[1]<=HOME_DRAW_PAUSED)) {
            if(n==2) {
                home_draw_mode=p[1];
                ui_dirty=1;
            }
            data[0]=home_draw_mode;
            status=0;count=1;
        }
        break;
    case USB_STRETCH_TUNE:
        if(n==1 || (n==2 && p[1]<=1u)) {
            if(n==2) {
                stretch_tune_recovery_enabled=p[1];
                stretch_auto.tune=ST_TUNE_IDLE;
            }
            data[0]=stretch_tune_recovery_enabled;
            data[1]=stretch_auto.tune;
            mosaic_usb_u32(data+2,last_station_select_ms);
            mosaic_usb_u32(data+6,last_station_select_us);
            for(unsigned i=0;i<RADIO_SLOTS;i++) {
                const MosaicStretch *s=mosaic_stretch_for(i);
                mosaic_usb_u32(data+10u+4u*i,s?s->underrun_frames:0u);
            }
            status=0;count=26;
        }
        break;
    case USB_SAMPLER_TRANSPORT:
        if(n==2 && p[1]<RADIO_SLOTS) {
            MosaicTransport t=mosaic_transport(p[1]);
            data[0]=(uint8_t)t.kind;
            mosaic_usb_u32(data+1,t.first);
            mosaic_usb_u32(data+5,t.last);
            mosaic_usb_u32(data+9,t.head);
            status=0;count=13;
        }
        break;
    case USB_GRAIN_STATS:
        if(n==2 && p[1]<RADIO_SLOTS) {
            const RadioVoice *v=&radio_voices[p[1]];
            uint32_t key=plat_lock();
            unsigned density=v->param.density,interval=mosaic_grain_interval(&mosaic.layer[p[1]]);
            uint32_t starts=v->grain.starts,wait=v->grain.wait;
            plat_unlock(key);
            data[0]=(uint8_t)interval;
            data[1]=(uint8_t)density;
            mosaic_usb_u32(data+2,starts);
            mosaic_usb_u32(data+6,wait);
            status=0;count=10;
        }
        break;
    case USB_PLATE_STATUS:
        if(n==1) {
            data[0]=2; /* Stereo plate replaced the two ROOM profiles. */
            data[1]=plate_pcm!=0;
            data[2]=radio_memory->plate.pending!=0;
            status=0;count=3;
        }
        break;
    case USB_ECHO_BUS:
        if(n==1 || n==15) {
            if(n==15) {
                EchoSettings echo;
                mosaic_usb_unpack((uint8_t *)&echo,p+1,sizeof echo);
                if(!mosaic_echo_valid(&echo)) break;
                uint32_t key=plat_lock();
                mosaic_echo_publish(echo);
                plat_unlock(key);
            }
            memcpy(data,&mosaic.echo,sizeof mosaic.echo);
            status=0;count=sizeof mosaic.echo;
        }
        break;
    case USB_RADIO_INPUT:
        if(n==1 || n==7) {
            if(n==7) {
                RadioInputMix mix;
                mosaic_usb_unpack((uint8_t *)&mix,p+1,sizeof mix);
                if(!mosaic_input_mix_valid(&mix)) break;
                uint32_t key=plat_lock();
                mosaic.input=mix;
                plat_unlock(key);
            }
            memcpy(data,&mosaic.input,sizeof mosaic.input);
            status=0;count=sizeof mosaic.input;
        }
        break;
    case USB_REVERB_BUS:
        if(n==1 || n==13) {
            if(n==13) {
                uint8_t values[6];
                PlateShift shift;
                mosaic_usb_unpack(values,p+1,sizeof values);
                uint16_t config=(uint16_t)(values[0]|(unsigned)values[1]<<8);
                memcpy(&shift,values+2,sizeof shift);
                if(!plate_config_valid(config) || !plate_shift_valid(&shift)) break;
                uint32_t key=plat_lock();
                mosaic.plate_config=config;
                mosaic.plate_shift=shift;
                plat_unlock(key);
            }
            data[0]=(uint8_t)mosaic.plate_config;
            data[1]=(uint8_t)(mosaic.plate_config>>8);
            memcpy(data+2,&mosaic.plate_shift,sizeof mosaic.plate_shift);
            status=0;count=6;
        }
        break;
    case USB_RADIO_CHOP:
        if(n==1) {
            uint32_t key=plat_lock();
            const RadioChop *chop=&radio_memory->chop;
            data[0]=chop->held;
            data[1]=(uint8_t)(chop->gain*100+.5f);
            mosaic_usb_u32(data+2,chop->held?chop->period:0);
            plat_unlock(key);
            status=0;count=6;
        }
        break;
    case USB_RADIO_PUNCH:
        if(n==1) {
            uint32_t key=plat_lock();
            const RadioPunch *p=&radio_memory->punch;
            data[0]=p->source;
            data[1]=(uint8_t)(p->mix*100+.5f);
            data[2]=(uint8_t)(p->speed*(100.0f*PUNCH_DIV)+.5f);
            data[3]=radio_memory->plate_frozen;
            mosaic_usb_u32(data+4,p->count);
            mosaic_usb_u32(data+8,p->length);
            mosaic_usb_u32(data+12,(uint32_t)(radio_memory->plate.peak_l*4096));
            plat_unlock(key);
            status=0;count=16;
        }
        break;
    case USB_MIX_SEND:
        if(n==1 || n==9) {
            if(n==9) {
                uint8_t send[sizeof mosaic.fx_send];
                mosaic_usb_unpack(send,p+1,sizeof send);
                if(send[0]>100 || send[1]>100 || send[2]>100 || send[3]>100) break;
                uint32_t key=plat_lock();
                memcpy(mosaic.fx_send,send,sizeof send);
                plat_unlock(key);
            }
            memcpy(data,mosaic.fx_send,sizeof mosaic.fx_send);
            status=0;count=sizeof mosaic.fx_send;
        }
        break;
    case USB_FINE_MORPH:
        if(n==2 && p[1]<RADIO_TRACKS) {
            const MosaicStretch *s=mosaic_stretch_for(slot);
            int values[]={mosaic.fine_morph[slot].point[0],mosaic.fine_morph[slot].point[1],
                          s?s->pitch_cents-mosaic.stretch_pitch[slot].notes*100:0};
            for(unsigned i=0;i<3;i++) {
                data[2*i]=(uint8_t)values[i];
                data[2*i+1]=(uint8_t)((uint16_t)values[i]>>8);
            }
            data[6]=*mosaic_morph_seconds(slot,MORPH_FINE);
            data[7]=!!(mosaic_morph_available(slot)&MORPH_FINE_MASK);
            status=0;count=8;
        }
        break;
    case USB_STRETCH_PITCH:
        if(n==2 && p[1]<RADIO_TRACKS) {
            uint16_t cents=(uint16_t)mosaic.stretch_pitch[slot].cents;
            data[0]=(uint8_t)mosaic.stretch_pitch[slot].notes;
            data[1]=(uint8_t)cents;
            data[2]=(uint8_t)(cents>>8);
            status=0;count=3;
        }
        break;
    case USB_FX_BYPASS:
        if(n==1 || (n==2 && p[1]<=15u)) {
            if(n==2) {mosaic.fx_bypass=p[1];ui_dirty=1;}
            data[0]=mosaic.fx_bypass;
            status=0;count=1;
        }
        break;
    case USB_TRACK_ENGINE:
        if((n==2 || n==3) && p[1]<RADIO_TRACKS) {
            if(n==3) {
                if(p[2]>TRACK_STRETCH || radio_voices[slot].kind) break;
                mosaic_set_engine(slot,p[2]);
                if(mosaic.slot==slot) mosaic_refresh_edit_slot();
            }
            data[0]=(uint8_t)mosaic_slot_engine(slot);
            status=0;count=1;
        }
        break;
    case USB_RADIO_SENDS:
        if(n==1 || n==5) {
            if(n==5) {
                RadioBusSends sends;
                mosaic_usb_unpack((uint8_t *)&sends,p+1,sizeof sends);
                if(!mosaic_radio_sends_valid(&sends)) break;
                uint32_t key=plat_lock();
                mosaic.radio_sends=sends;
                plat_unlock(key);
            }
            memcpy(data,&mosaic.radio_sends,sizeof mosaic.radio_sends);
            status=0;count=sizeof mosaic.radio_sends;
        }
        break;
    case USB_STRETCH_RECOVERY:
        if(n==1) {
            uint32_t now=plat_ms();
            data[0]=stretch_auto.limit;
            data[1]=stretch_auto.retry_shift;
            data[2]=stretch_auto.trying;
            data[3]=stretch_auto.rolling_back;
            mosaic_usb_u32(data+4,stretch_auto.limit && !stretch_auto_due(now,stretch_auto.retry_at)?
                stretch_auto.retry_at-now:0);
            mosaic_usb_u32(data+8,!stretch_auto_due(now,stretch_auto.raise_at)?stretch_auto.raise_at-now:0);
            status=0;count=12;
        }
        break;
    case USB_MORPH_STATUS:
        if(n==2 && p[1]<RADIO_SLOTS) {
            uint32_t key=plat_lock();
            unsigned dest=mosaic_morph_selected(slot);
            unsigned phase=mosaic_morph_phase(slot,dest);
            data[0]=(uint8_t)phase;data[1]=(uint8_t)(phase>>8);
            data[2]=mosaic_fx_layer(slot)->morph;
            data[3]=*mosaic_morph_seconds(slot,dest);
            for(unsigned i=0;i<5;i++) data[4+i]=(uint8_t)mosaic_morph_live(slot,i);
            plat_unlock(key);
            status=0;count=9;
        }
        break;
    case USB_MORPH_ROUTE:
        if(n==3 && p[1]<RADIO_SLOTS && p[2]<MORPH_COUNT) {
            unsigned dest=p[2];
            const MorphRoutes *routes=&(*mosaic_fx_routes(slot));
            data[0]=(uint8_t)routes->mask;data[1]=(uint8_t)(routes->mask>>8);
            data[2]=routes->selected;
            data[3]=mosaic_morph_point(slot,0,dest);
            data[4]=mosaic_morph_point(slot,1,dest);
            data[5]=(uint8_t)mosaic_morph_live(slot,dest);
            status=0;count=6;
        }
        break;
    case USB_MORPH_CONFIG:
        if((n==2 || n==2+2*(sizeof(MorphRoutes)+sizeof(MorphTiming))) && p[1]<RADIO_SLOTS) {
            if(n!=2) {
                MorphRoutes routes;
                MorphTiming timing;
                mosaic_usb_unpack((uint8_t *)&routes,p+2,sizeof routes);
                mosaic_usb_unpack((uint8_t *)&timing,p+2+2*sizeof routes,sizeof timing);
                if(!mosaic_morph_routes_valid(&routes,slot<RADIO_TRACKS) || !mosaic_morph_timing_valid(&timing)) break;
                uint32_t key=plat_lock();
                for(unsigned dest=0;dest<MORPH_COUNT;dest++)
                    mosaic_morph_resize(slot,dest,timing.seconds[dest]);
                (*mosaic_fx_routes(slot))=routes;
                (*mosaic_fx_timing(slot))=timing;
                radio_memory->morph_ready&=(uint8_t)~(1u<<slot);
                plat_unlock(key);
            }
            memcpy(data,&(*mosaic_fx_routes(slot)),sizeof(MorphRoutes));
            memcpy(data+sizeof(MorphRoutes),&(*mosaic_fx_timing(slot)),sizeof(MorphTiming));
            status=0;count=sizeof(MorphRoutes)+sizeof(MorphTiming);
        }
        break;
    case USB_MORPH_TIMING:
        if(n==3 && p[1]<RADIO_SLOTS && p[2]<MORPH_COUNT) {
            unsigned dest=p[2];
            uint32_t key=plat_lock();
            unsigned phase=mosaic_morph_phase(slot,dest);
            data[0]=(uint8_t)phase;data[1]=(uint8_t)(phase>>8);
            data[2]=*mosaic_morph_seconds(slot,dest);
            data[3]=*mosaic_morph_curve(slot,dest);
            data[4]=(mosaic_morph_available(slot)&(1u<<dest))!=0;
            plat_unlock(key);
            status=0;count=5;
        }
        break;
    case USB_RADIO_FX:
        if(n==1 || n==7) {
            RadioLayer *input=&mosaic.radio_fx.layer;
            if(n==7) {
                uint8_t values[3];
                mosaic_usb_unpack(values,p+1,sizeof values);
                if(values[0]>3 || values[1]>127 || values[2]>127) break;
                uint32_t key=plat_lock();
                input->filter=values[0];input->cutoff=values[1];input->res=values[2];
                plat_unlock(key);
            }
            data[0]=(uint8_t)mosaic_surface_channel();
            data[1]=input->filter;
            data[2]=input->cutoff;
            data[3]=input->res;
            status=0;count=4;
        }
        break;
    case USB_RADIO_RESERVE:
        if(n==1) {
            data[0]=(uint8_t)radio_st;
            data[1]=(uint8_t)radio_net_state;
            mosaic_usb_u32(data+2,radio_wr-radio_rd);
            mosaic_usb_u32(data+6,pcm_w-pcm_r);
            mosaic_usb_u32(data+10,radio_buffer_target());
            mosaic_usb_u32(data+14,radio_kbps);
            status=0;count=18;
        }
        break;
    case USB_LIVE_CATALOG:
        status=mosaic_usb_live_catalog(p,n,data,&count);break;
    default:break;
    }
    if(radio_memory->usb_receiving) radio_memory->usb_until=plat_ms()+9000u;
    mosaic_usb_reply(op,status,data,status?0:count);
    return 1;
}

#ifdef PLAT_WEB
static uint8_t *local_demo;
static unsigned local_demo_size;

__attribute__((used, visibility("default"))) uint8_t *web_demo_buffer(unsigned size)
{
    if(local_demo || size<5 || size>192u*1024u) return NULL;
    local_demo=malloc(size);
    if(local_demo) local_demo_size=size;
    return local_demo;
}

static int mosaic_load_local_demo(void)
{
    if(!local_demo || local_demo[0]<1 || local_demo[0]>3) return 0;
    unsigned capture=local_demo[0]==3;
    unsigned commands=capture?6u+7u*RADIO_TRACKS:local_demo[0]==2?6u:4u;
    if(local_demo_size<=commands) return 0;
    int16_t tuning[RADIO_TRACKS][4];
    if(capture) for(unsigned i=0;i<RADIO_TRACKS;i++) {
        const uint8_t *p=local_demo+6u+7u*i;
        tuning[i][0]=(int8_t)p[0];
        if(tuning[i][0]<-ST_NOTE_LIMIT || tuning[i][0]>ST_NOTE_LIMIT) return 0;
        for(unsigned j=1;j<4;j++) {
            tuning[i][j]=(int16_t)(p[2*j-1]|(unsigned)p[2*j]<<8);
            if(tuning[i][j]<-ST_CENT_LIMIT || tuning[i][j]>ST_CENT_LIMIT) return 0;
        }
    }
    unsigned soundscape=APOREE_CATALOG_COUNT;
    if(capture || commands==6u) {
        soundscape=local_demo[4]|(unsigned)local_demo[5]<<8;
        if(soundscape>=APOREE_CATALOG_COUNT && !(capture && soundscape==UINT16_MAX)) return 0;
    }
    for(unsigned i=1;i<=RADIO_TRACKS;i++)
        if(local_demo[i]!=8 && local_demo[i]!=16 && local_demo[i]!=32) return 0;
    for(unsigned at=commands;at<local_demo_size;) {
        unsigned size=local_demo[at++];
        if(!size || size>4u+USB_SLICE*2u || size>local_demo_size-at) return 0;
        at+=size;
    }

    RadioScene previous=mosaic;
    local_demo_status=0;
    for(unsigned at=commands;at<local_demo_size && !local_demo_status;) {
        unsigned size=local_demo[at++];
        mosaic_usb_command(local_demo+at,size);
        at+=size;
    }
    if(local_demo_status) {
        mosaic_usb_command((const uint8_t[]){USB_TAKE_ABORT},1);
        for(unsigned i=0;i<RADIO_SLOTS;i++)
            mosaic_usb_command((const uint8_t[]){USB_TAKE_CLEAR,i},2);
        mosaic=previous;
        local_demo_status=-1;
        return 0;
    }
    local_demo_status=-1;

    ap_full_pending=0;
    if(capture && soundscape==UINT16_MAX) {
        radio_want=radio_demo_on=ap_pending=0;
        radio_stop();
        mosaic_punch_reset();
    } else {
        mosaic_source=soundscape<APOREE_CATALOG_COUNT?SOURCE_APOREE:SOURCE_DEMO;
        if(mosaic_source==SOURCE_APOREE) mosaic_focus[SOURCE_APOREE]=soundscape;
        mosaic_tune(TUNE_RESUME);
    }
    for(unsigned i=0;i<RADIO_TRACKS;i++) {
        if(capture) {
            mosaic.stretch_pitch[i].notes=(int8_t)tuning[i][0];
            mosaic.stretch_pitch[i].cents=tuning[i][1];
            mosaic.fine_morph[i].point[0]=tuning[i][2];
            mosaic.fine_morph[i].point[1]=tuning[i][3];
        }
        unsigned ratio=local_demo[i+1];
        stretch_ratios[i]=ratio==32?2:ratio==16?1:0;
        mosaic_stretch_play(i,0);
    }
    mosaic_patpage=PAT_MIX;
    mosaic_mix_page=MIX_LEVEL;
    mosaic_open(PG_PATTERN);
    mosaic_notice("DEMO SCENE LOADED");
    return 1;
}
#endif

#ifdef PLAT_HOST
static int mosaic_usb_catalog_fixture(const char *path,int bad_crc)
{
    FILE *file=fopen(path,"rb");
    uint8_t header[LIVE_DATA_OFFSET], bytes[32], reply[7];
    unsigned count=0;
    if(!file) return 0;
    if(fread(header,1,sizeof header,file)!=sizeof header) {fclose(file);return 0;}
    LiveCatalog catalog;
    memcpy(&catalog,header,sizeof catalog);
    uint8_t start[]={USB_LIVE_CATALOG,1,catalog.size&127u,catalog.size>>7&127u,catalog.size>>14};
    int failed=mosaic_usb_live_catalog(start,sizeof start,reply,&count);
    for(unsigned off=0;!failed && off<catalog.size;off+=32) {
        unsigned n=catalog.size-off<32?catalog.size-off:32;
        uint8_t packet[69]={USB_LIVE_CATALOG,2,off&127u,off>>7&127u,off>>14};
        if(fread(bytes,1,n,file)!=n) {failed=1;break;}
        for(unsigned i=0;i<n;i++) {packet[5+2*i]=bytes[i]>>4;packet[6+2*i]=bytes[i]&15u;}
        failed=mosaic_usb_live_catalog(packet,5+2*n,reply,&count);
    }
    fclose(file);
    if(failed) return 0;
    mosaic_usb_u32(bytes,catalog.crc^(bad_crc!=0));
    bytes[4]=(uint8_t)catalog.stations;bytes[5]=(uint8_t)(catalog.stations>>8);
    bytes[6]=(uint8_t)catalog.countries;bytes[7]=(uint8_t)(catalog.countries>>8);
    uint8_t end[18]={USB_LIVE_CATALOG,3};
    for(unsigned i=0;i<8;i++) {end[2+2*i]=bytes[i]>>4;end[3+2*i]=bytes[i]&15u;}
    return mosaic_usb_live_catalog(end,sizeof end,reply,&count)==(bad_crc!=0);
}

static int mosaic_usb_self_test(void)
{
    uint8_t begin[]={USB_TAKE_BEGIN,3,64,0,0,1,5,4};
    uint8_t write[4+SAM_BLOCK*2]={USB_TAKE_WRITE,0,0,0};
    uint8_t commit[9]={USB_TAKE_COMMIT};
    uint8_t block[SAM_BLOCK]={0};
    uint32_t crc=clip_crc(block,sizeof block);
    unsigned i;
    mosaic_usb_command(begin,sizeof begin);
    if(!radio_memory->usb_receiving) return 0;
    mosaic_usb_command(write,sizeof write);
    if(radio_memory->usb_pos!=SAM_BLOCK) return 0;
    mosaic_usb_command(commit,sizeof commit);
    if(!radio_memory->usb_receiving) return 0;
    for(i=0;i<4;i++) {
        commit[1+2*i]=(uint8_t)((crc>>(i*8+4))&15u);
        commit[2+2*i]=(uint8_t)((crc>>(i*8))&15u);
    }
    mosaic_usb_command(commit,sizeof commit);
    if(radio_memory->usb_receiving || takes[3].frames!=64) return 0;
    {
        uint8_t bank[USB_BANK_SIZE],payload[4+USB_SLICE*2]={USB_BANK_WRITE};
        const uint8_t apply[]={USB_BANK_COMMIT};
        mosaic_usb_pack_bank(bank);bank[0]=130;bank[2]=3;
        for(i=0;i<USB_BANK_SIZE;i+=USB_SLICE) {
            unsigned n=USB_BANK_SIZE-i,j;
            if(n>USB_SLICE) n=USB_SLICE;
            payload[1]=i&127u;payload[2]=i>>7;payload[3]=0;
            for(j=0;j<n;j++) {
                payload[4+j*2]=bank[i+j]>>4;
                payload[5+j*2]=bank[i+j]&15u;
            }
            mosaic_usb_command(payload,n*2+4);
        }
        mosaic_usb_command(apply,sizeof apply);
    }
    mosaic_voice(RADIO_INPUT,RADIO_DIRECT,0,0);
    return mosaic.slot==RADIO_TRACKS-1 && mosaic.bpm==130 &&
        takes[RADIO_INPUT].frames==64 && !radio_voices[RADIO_INPUT].kind;
}
#endif
