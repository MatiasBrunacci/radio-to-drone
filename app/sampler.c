/* SPDX-License-Identifier: MPL-2.0 */
/* One 16/8/4/2 kHz mono IMA ADPCM clip in the reclaimed 24 KiB FX buffer.
 * Independent 64-sample blocks support pitched playback with a tiny cache. */
#define SAM_BYTES 24576u
#define SAM_BLOCK 36u
#define SAM_FRAMES ((SAM_BYTES/SAM_BLOCK)*64u)
#define SAM_RATE 16000u
#include "capture_fir.h"
static unsigned sam_capture_frames=32000u;
enum {SAM_EMPTY,SAM_CAPTURE,SAM_READY};
static uint8_t *sam_data, *sam_capture_data;
static volatile uint8_t sam_active,sam_state,sam_voice,sam_gate;
static volatile uint8_t sam_muted,sam_usb,sam_usb_ready;
static uint8_t sam_quality=1,sam_rate_shift=1,sam_live_mix=127;
static unsigned sam_rate(void) {return SAM_RATE>>sam_rate_shift;}
static uint8_t sam_layer,sam_dubbing,sam_dub_fresh,sam_dub_changed,sam_dub_block[SAM_BLOCK];
static uint32_t sam_dub_pos;
static float sam_dub_old,sam_dub_monitor;
static float sam_monitor_level=1;
static volatile uint32_t sam_len;
static uint8_t sam_start,sam_end=127,sam_level=110,sam_loop,sam_div,sam_slice;
static uint8_t sam_slices=27;
static int8_t sam_pitch,sam_oct;
static int sam_pred,sam_index;
static uint32_t sam_tick,sam_cached=0xFFFFFFFFu;
static int16_t sam_cache[64];
static uint32_t sam_position;
static float sam_sum,sam_fraction,sam_step,sam_env;
static const int16_t sam_steps[89]={
 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,
 88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,
 544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,
 2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,
 9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767
};
static const int8_t sam_adjust[8]={-1,-1,-1,-1,2,4,6,8};
#ifndef PLAT_HOST
__attribute__((always_inline))
#endif
static inline int sam_decode_ima(unsigned nibble,int *pred,int *index,const int16_t *steps,
                                 const int8_t *adjust)
{
 int step=steps[*index],delta=step>>3;
 if(nibble&1u) delta+=step>>2;
 if(nibble&2u) delta+=step>>1;
 if(nibble&4u) delta+=step;
 *pred+=nibble&8u?-delta:delta;
 if(*pred>32767) *pred=32767;
 if(*pred < -32768) *pred=-32768;
 *index+=adjust[nibble&7u];
 if(*index<0) *index=0;
 if(*index>88) *index=88;
 return *pred;
}
static int sam_decode(unsigned nibble,int *pred,int *index)
{
 return sam_decode_ima(nibble,pred,index,sam_steps,sam_adjust);
}
static unsigned sam_encode(int v)
{
 int delta=v-sam_pred,step=sam_steps[sam_index];unsigned code=0;
 if(delta<0) {code=8;delta=-delta;}
 if(delta>=step) {code|=4;delta-=step;}
 if(delta>=step/2) {code|=2;delta-=step/2;}
 if(delta>=step/4) code|=1;
 sam_decode(code,&sam_pred,&sam_index);return code;
}
static void sam_decode_block(unsigned block, int16_t *cache)
{
 const uint8_t *b=sam_data+block*SAM_BLOCK;
 int pred=(int16_t)(b[0]|(unsigned)b[1]<<8),index=b[2];
 unsigned i;
 for(i=0;i<64;i++) cache[i]=(int16_t)sam_decode((b[4+i/2]>>(4*(i&1u)))&15u,&pred,&index);
}
static int sam_sample(unsigned pos)
{
 unsigned block=pos/64u;
 if(block!=sam_cached) {
  sam_decode_block(block,sam_cache);
  sam_cached=block;
 }
 return sam_cache[pos%64u];
}
static void sam_init(void *buffer)
{
 sam_data=sam_capture_data=buffer;sam_state=SAM_EMPTY;sam_len=0;sam_voice=sam_gate=0;sam_active=0;
 sam_muted=sam_usb=sam_usb_ready=0;sam_monitor_level=1;sam_slices=27;
 sam_layer=sam_dubbing=0;sam_dub_pos=0;sam_dub_old=sam_dub_monitor=0;
 sam_quality=sam_rate_shift=1;sam_live_mix=127;
}
static void sam_monitor(float *l,float *r)
{
 float target=sam_active?(sam_muted?0.0f:(float)sam_live_mix/127.0f):1.0f;
 if(sam_monitor_level<target) sam_monitor_level=fm_minf(target,sam_monitor_level+1.0f/220.0f);
 else if(sam_monitor_level>target) sam_monitor_level=fm_maxf(target,sam_monitor_level-1.0f/220.0f);
 *l*=sam_monitor_level;*r*=sam_monitor_level;
}
static void sam_enter(void) {sam_active=1;}
/* The old ADPCM block stays intact until the replacement block is complete.
 * Playback is stopped during this pass, so its decode cache can hold the old
 * block. Only 36 extra bytes are needed, never a second sample bank. */
static void sam_dub_put(unsigned at,int value)
{
 unsigned code;
 if(!at) {sam_dub_block[0]=(uint8_t)sam_pred;sam_dub_block[1]=(uint8_t)((unsigned)sam_pred>>8);sam_dub_block[2]=(uint8_t)sam_index;sam_dub_block[3]=0;}
 code=sam_encode(value);
 if(at&1u) sam_dub_block[4+at/2]|=(uint8_t)(code<<4);
 else sam_dub_block[4+at/2]=(uint8_t)code;
}
static void sam_dub_flush(void)
{
 unsigned used=sam_dub_pos%64u,i,block=(sam_dub_pos-1u)/64u;
 if(used) for(i=used;i<64;i++) sam_dub_put(i,sam_cache[i]);
 if(sam_dub_changed) memcpy(sam_data+block*SAM_BLOCK,sam_dub_block,SAM_BLOCK);
 sam_cached=0xFFFFFFFFu;
}
static void sam_finish(void)
{
 if(sam_state==SAM_CAPTURE) {
  sam_state=SAM_EMPTY;
  /* An early stop discards the unfinished 8 ms block, preserving the old
   * tail byte-for-byte rather than re-encoding audio that was not recorded. */
  sam_dubbing=0;sam_state=sam_len>=64?SAM_READY:SAM_EMPTY;
 }
}
static void sam_exit(void)
{
 if(sam_loop!=2) sam_voice=sam_gate=0;
 sam_active=0;
 sam_finish();
}
static void sam_record(uint8_t *capture)
{
 sam_voice=sam_gate=0;sam_env=0;
 if(sam_state==SAM_CAPTURE) {sam_finish();return;}
 sam_dubbing=sam_layer && sam_state==SAM_READY && sam_len>=64;
 sam_state=SAM_EMPTY;sam_div=0;sam_sum=0;sam_tick=0;sam_pred=sam_index=0;
 sam_fir_reset();
 sam_dub_pos=0;sam_dub_old=sam_dub_monitor=0;sam_dub_fresh=0;
 if(!sam_dubbing) {sam_len=0;sam_start=0;sam_end=127;sam_rate_shift=sam_quality;}
 sam_cached=0xFFFFFFFFu;
 sam_capture_data=capture;
 sam_state=SAM_CAPTURE;
}
/* Buffering does not advance capture. Filter mono at the input clock before
 * downsampling the native 16 kHz recording. Older modes retain their averaging. */
static void sam_capture(float l,float r,int fresh)
{
 unsigned pos,at,code;uint8_t *b;int value;
 if(sam_state!=SAM_CAPTURE) return;
 sam_dub_fresh=(uint8_t)fresh;
 if(!fresh) return;
 int filtered=sam_capture_filter && !sam_rate_shift && !sam_dubbing;
 float mono=(l+r)*0.5f;
 if(filtered) sam_fir_push(mono);
 else {sam_sum+=mono;sam_div++;}
 sam_tick+=sam_rate();
 if(sam_tick<44100u) return;
 sam_tick-=44100u;
 if(filtered) value=sam_fir_get(sam_tick*SAM_FIR_PHASES/SAM_RATE);
 else {
  value=(int)(sam_sum*(32767.0f/(float)sam_div));
  sam_sum=0;sam_div=0;
 }
 pos=sam_dubbing?sam_dub_pos:(unsigned)sam_len;at=pos%64u;b=sam_capture_data+(pos/64u)*SAM_BLOCK;
 if(sam_dubbing) {
  int old=sam_sample(pos);
  sam_dub_old=(float)old/32768.0f;
  /* Live mix sets overdub strength: 0 preserves the old block, full
   * retains the original 50/50 blend. Monitor mute remains independent. */
  unsigned mix=sam_live_mix;
  if(!at) sam_dub_changed=0;
  if(mix) sam_dub_changed=1;
  sam_dub_put(at,(old*(254-(int)mix)+value*(int)mix)/254);sam_dub_pos=pos+1u;
  if(at==63u || sam_dub_pos==sam_len) sam_dub_flush();
  if(sam_dub_pos==sam_len) {sam_dubbing=0;sam_state=SAM_READY;}
  return;
 }
 if(!at) {b[0]=(uint8_t)sam_pred;b[1]=(uint8_t)((unsigned)sam_pred>>8);b[2]=(uint8_t)sam_index;b[3]=0;}
 code=sam_encode(value);
 if(at&1u) b[4+at/2]|=(uint8_t)(code<<4);
 else b[4+at/2]=(uint8_t)code;
 sam_len=pos+1u;
 if(sam_len==sam_capture_frames) sam_state=SAM_READY;
}
static unsigned sam_trim_first(void) {return (unsigned)(sam_len*sam_start/127u);}
static unsigned sam_trim_last(void)
{
 unsigned first=sam_trim_first(),last=(unsigned)(sam_len*sam_end/127u);
 if(last<first+32u) last=first+32u;
 return last>sam_len?(unsigned)sam_len:last;
}
static unsigned sam_first(void)
{
 unsigned first=sam_trim_first();
 return sam_loop==3?first+(sam_trim_last()-first)*sam_slice/sam_slices:first;
}
static unsigned sam_last(void)
{
 unsigned first=sam_trim_first(),last=sam_trim_last();
 return sam_loop==3?first+(last-first)*(sam_slice+1u)/sam_slices:last;
}
static void sam_note(int note)
{
 if(sam_loop==3) sam_slice=(uint8_t)(note<53?0:note>79?26:note-53)%sam_slices;
 if(sam_state!=SAM_READY || sam_len<64 || sam_first()+2u>sam_last()) return;
 sam_voice=0;sam_position=sam_first();sam_fraction=0;sam_env=0;
 sam_step=((float)sam_rate()/44100.0f)*fm_exp2f((float)((sam_loop==3?0:note-60)+sam_pitch+12*sam_oct)/12.0f);
 sam_gate=1;sam_voice=1;
}
static float sam_next(void)
{
 unsigned first,last,i,j;float t,v,edge;
 if(sam_state==SAM_CAPTURE && sam_dubbing) {
  sam_dub_monitor+=0.25f*((sam_dub_fresh?sam_dub_old:0)-sam_dub_monitor);
  edge=fm_minf(1.0f,fm_minf((float)sam_dub_pos,(float)(sam_len-sam_dub_pos))/24.0f);
  return sam_dub_monitor*edge*(float)sam_level*(2.0f/127.0f);
 }
 if(!sam_voice || sam_state!=SAM_READY) return 0;
 first=sam_first();last=sam_last();
 if(first+2u>last) {sam_voice=0;return 0;}
 if(sam_position<first) {sam_position=first;sam_fraction=0;}
 if(sam_position>=last) {
  if((sam_loop==1 || sam_loop==2) && sam_gate) {sam_position=first;sam_fraction=0;}
  else {sam_voice=0;return 0;}
 }
 i=sam_position;j=i+1u<last?i+1u:i;t=sam_fraction;
 v=(float)sam_sample(i);v+=(sam_sample(j)-v)*t;
 sam_env+=(sam_gate?1.0f:-1.0f)/220.0f;
 if(sam_env>1) sam_env=1;
 if(sam_env<=0) {sam_env=0;sam_voice=0;return 0;}
 edge=fm_minf(1.0f,fm_minf((float)(i-first)+t,(float)(last-1u-i)-t)/24.0f);
 sam_fraction+=sam_step;i=(unsigned)sam_fraction;sam_position+=i;sam_fraction-=(float)i;
 return v*(1.0f/32768.0f)*sam_env*fm_maxf(edge,0)*(float)sam_level*(2.0f/127.0f);
}
