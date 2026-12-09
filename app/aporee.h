/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <stdint.h>
enum { AP_IDLE, AP_BUSY, AP_DONE, AP_ERROR };
typedef struct {
    char url[512], title[96], place[96], artist[64], licence[32], id[16];
    int32_t lat, lon; /* degrees * 10000 */
} ap_track_t;
extern ap_track_t ap_track;
enum { AP_INDEX_NONE, AP_INDEX_QUICK, AP_INDEX_FULL };
extern volatile int ap_state, ap_indexing;
extern volatile uint32_t ap_bytes;
extern char ap_why[32];
int ap_start(uint16_t region);
int ap_start_near(int32_t lat,int32_t lon);
typedef struct {uint32_t id;int32_t lat,lon;} ap_loc_t;
unsigned ap_cache_load(uint16_t region,int near,int32_t lat,int32_t lon,ap_loc_t *locs);
void ap_cache_save(uint16_t region,int near,int32_t lat,int32_t lon,const ap_loc_t *locs,unsigned n);
int ap_start_full(void);
