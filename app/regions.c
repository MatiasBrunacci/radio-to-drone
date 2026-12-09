/* SPDX-License-Identifier: MPL-2.0 */
/* The Radio browser uses Aporee's worldwide pool. FIELD's offline country
 * index belongs to the reference build; the Radio globe uses the web map. */
#include "regions.h"

unsigned ap_region_total(void) {return 1;}
unsigned ap_country_total(void) {return 0;}
uint16_t ap_country_at(unsigned n) {(void)n;return 0;}
const char *ap_region_name(uint16_t r) {(void)r;return "World";}
unsigned ap_region_children(uint16_t r) {(void)r;return 0;}
unsigned ap_region_locations(uint16_t r) {(void)r;return 0;}
uint16_t ap_region_parent(uint16_t r) {(void)r;return 0;}
int ap_regions_ready(void) {return 1;}
uint16_t ap_location_region(uint32_t id) {(void)id;return 0;}
int ap_region_matches(uint32_t id,uint16_t selected) {(void)id;return selected==0;}
