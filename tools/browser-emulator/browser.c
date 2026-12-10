/* Browser transport for the firmware's native MP3 decoder and ring buffer. */
#include "emu_web.c"

static const char *browser_url;
static uint8_t *browser_ring;
static uint32_t browser_size, browser_generation, browser_file_start;
static uint8_t browser_loop, browser_eof;
static uint8_t browser_chunk[4096];
static uint8_t browser_catalog[LIVE_BANK_BYTES];

int radio_net_start(const char *url, uint8_t *ring, uint32_t size, int retry)
{
    browser_url = url;
    browser_ring = ring;
    browser_size = size;
    if (retry != 1) {
        radio_rd = radio_wr = radio_loop_at = radio_file_size = 0;
        browser_loop = retry == 2;
    }
    browser_file_start = radio_wr;
    browser_eof = 0;
    radio_net_why[0] = radio_net_name[0] = 0;
    radio_net_aac = 0;
    radio_net_state = RN_CONNECTING;
    browser_generation++;
    return 0;
}

void radio_net_stop(void)
{
    if (browser_url) browser_generation++;
    browser_url = NULL;
    browser_eof = 0;
    radio_net_state = RN_IDLE;
}

int radio_net_running(void) { return browser_url != NULL; }
int radio_net_tls(void) { return 0; }

#define WEB_EXPORT __attribute__((used, visibility("default")))
WEB_EXPORT char *web_radio_url(void) { return (char *)browser_url; }
WEB_EXPORT uint32_t web_radio_generation(void)
{
    if (browser_eof && !radio_loop_at) {
        /* Start the next request while the current file drains from the ring. */
        radio_loop_at = browser_file_start = radio_wr;
        browser_eof = 0;
        browser_generation++;
    }
    return browser_generation;
}
WEB_EXPORT uint8_t *web_radio_chunk(void) { return browser_chunk; }

WEB_EXPORT uint32_t web_radio_push(uint32_t generation, uint32_t count)
{
    if (generation != browser_generation || !browser_url || count > sizeof browser_chunk) return 0;
    uint32_t room = browser_size - (radio_wr - radio_rd);
    if (count > room) count = room;
    uint32_t at = radio_wr % browser_size;
    uint32_t first = browser_size - at;
    if (first > count) first = count;
    memcpy(browser_ring + at, browser_chunk, first);
    memcpy(browser_ring, browser_chunk + first, count - first);
    radio_wr += count;
    if (count) radio_net_state = RN_STREAMING;
    return count;
}

WEB_EXPORT void web_radio_finish(uint32_t generation, uint32_t status)
{
    if (generation != browser_generation || !browser_url) return;
    if (!status && browser_loop && radio_wr != browser_file_start) {
        radio_file_size = radio_wr - browser_file_start;
        browser_eof = 1;
        return;
    }
    browser_url = NULL;
    if (status == 0) {
        radio_net_state = RN_ENDED;
    } else {
        radio_net_state = RN_UNPLAYABLE;
        w_cpy(radio_net_why, status == 2 ? "MP3 streams only" : "Browser stream blocked", sizeof radio_net_why);
    }
}

WEB_EXPORT void web_browser_wifi(void)
{
    plat_wifi_on(1);
    /* The browser provides networking. The worklet emulates the status only. */
    w_cpy(wf_ssid, "Browser", sizeof wf_ssid);
    wf_st = WIFI_CONNECTED;
    if (radio_memory && plat_store_size(OBJ_LIVE_FAV) <= 2) {
        mosaic_tune(TUNE_RESUME);
    }
}

WEB_EXPORT void web_demo_radio(void)
{
    if (!radio_memory || radio_recording) return;
    mosaic_open(PG_HOME);
    mosaic_source = SOURCE_DEMO;
    mosaic_tune(TUNE_RESUME);
}

WEB_EXPORT uint8_t *web_flash(void)
{
    data_init();
    return data_area;
}
WEB_EXPORT uint32_t web_flash_size(void) { return sizeof data_area; }

WEB_EXPORT void web_load_catalog(uint32_t size)
{
    if (size <= sizeof browser_catalog)
        memcpy(web_flash() + LIVE_BANK_A - DATA_BASE, browser_catalog, size);
}
WEB_EXPORT uint8_t *web_catalog_buffer(void) { return browser_catalog; }
