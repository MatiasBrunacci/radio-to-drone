/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Changed for X0X and fm1-base: the object map is the app's (see below). */
/* Persistent storage on the SPI NOR.
 *
 * Every object has an A/B sector pair. A save goes to the copy that is not
 * the current one: erase the sector, program the payload (from offset 256),
 * then the 32-byte header at offset 0 last. The header is the commit record;
 * on load the valid copy with the highest seq wins, so a torn write leaves
 * the previous copy in charge.
 *
 * Flash access goes through three hooks (also used by the host test):
 *   st_read(off, dst, n)   st_erase(off)   st_prog(off, src, n)
 */
#define ST_MAGIC 0x30583058u                   /* "X0X0": never mistaken for a Felucca object */
#define ST_SECTOR 4096u
#define ST_PAYLOAD_OFF 256u
#define ST_PAYLOAD_MAX (ST_SECTOR - ST_PAYLOAD_OFF)

/* flash map: the app's (app.h APP_STORE_MAP, an offset per object, plat.h). Nothing between 0xE0000 and 0xFBFFF:
 * that is the update loader's staging area. The magic is X0X's; an app tells its own objects apart by its own magic. */
typedef struct {
    uint32_t magic;
    uint16_t type, slot;
    uint32_t seq, len, crc, rsv[2];
    uint32_t hcrc;
} st_hdr_t;

static int st_read(uint32_t off, void *dst, uint32_t n);
static int st_erase(uint32_t off);
static int st_prog(uint32_t off, const void *src, uint32_t n);

static uint32_t st_crc32(const void *p, uint32_t n)   /* zlib CRC-32, 4 bits per step */
{
    static const uint32_t T[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        c = (c >> 4) ^ T[c & 15u];
        c = (c >> 4) ^ T[c & 15u];
    }
    return ~c;
}

static uint32_t st_sector(uint32_t obj, uint32_t copy)  /* flash offset of copy A (0) / B (1) */
{
    static const uint32_t map[OBJ_NOBJ] = APP_STORE_MAP;
    return map[obj] + copy * ST_SECTOR;
}

static uint8_t st_buf[ST_PAYLOAD_MAX] __attribute__((aligned(4)));

static int st_head(uint32_t obj, uint32_t copy, st_hdr_t *h)   /* commit record valid: 0 */
{
    if (st_read(st_sector(obj, copy), h, sizeof *h))
        return -1;
    if (h->magic != ST_MAGIC || h->type != obj || h->len > ST_PAYLOAD_MAX ||
        h->hcrc != st_crc32(h, sizeof *h - 4u))
        return -1;
    return 0;
}

static int st_body(uint32_t obj, uint32_t copy, const st_hdr_t *h)   /* payload -> st_buf, CRC ok: 0 */
{
    if (st_read(st_sector(obj, copy) + ST_PAYLOAD_OFF, st_buf, h->len) || st_crc32(st_buf, h->len) != h->crc)
        return -1;
    return 0;
}

/* the current copy: the valid one with the highest seq (A on a tie), -1 when
 * neither is valid. Headers first, so only the winner's payload is read (it
 * is left in st_buf); *h gets its header. */
static int st_current(uint32_t obj, st_hdr_t *h)
{
    st_hdr_t a, b;
    int va = st_head(obj, 0, &a) == 0, vb = st_head(obj, 1, &b) == 0;
    if (vb && (!va || b.seq > a.seq)) {
        if (st_body(obj, 1, &b) == 0) {
            *h = b;
            return 1;
        }
        vb = 0;
    }
    if (va && st_body(obj, 0, &a) == 0) {
        *h = a;
        return 0;
    }
    if (vb && st_body(obj, 1, &b) == 0) {
        *h = b;
        return 1;
    }
    return -1;
}

/* An 8-byte object can also be appended: each new value takes 16 bytes of the current sector, so it needs no erase
 * (which stops the audio for about 14 ms). The last valid entry wins over the payload. Firmware without this log
 * still loads the payload, the value of the last full save. */
#define ST_LOG_OFF 512u
#define ST_LOG_LEN 8u
#define ST_LOG_MAX ((ST_SECTOR - ST_LOG_OFF) / sizeof(st_log_t))
typedef struct {
    uint8_t data[ST_LOG_LEN];
    uint32_t seq, crc;                          /* the header's seq: an entry belongs to its own sector */
} st_log_t;

/* the last valid entry -> *last (returns 1, 0 = none) and the first free place -> *next; uses st_buf */
static int st_log_find(uint32_t obj, uint32_t copy, const st_hdr_t *h, st_log_t *last, uint32_t *next)
{
    const st_log_t *e = (const st_log_t *)st_buf;
    uint32_t i, k;
    int found = 0;
    *next = ST_LOG_MAX;
    if (st_read(st_sector(obj, copy) + ST_LOG_OFF, st_buf, ST_SECTOR - ST_LOG_OFF))
        return 0;
    *next = 0;
    for (i = 0; i < ST_LOG_MAX; i++) {
        const uint8_t *b = (const uint8_t *)&e[i];
        for (k = 0; k < sizeof *e && b[k] == 0xFFu; k++)
            ;
        if (k == sizeof *e)
            continue;
        *next = i + 1u;                         /* a torn entry keeps its place */
        if (e[i].seq == h->seq && e[i].crc == st_crc32(&e[i], sizeof *e - 4u)) {
            *last = e[i];
            found = 1;
        }
    }
    return found;
}

/* load object into dst (up to max bytes); returns the length, or -1 (none; an empty object is none too: a restore
 * writes one for an object the backup did not have, backup.c) */
static int st_load(uint32_t obj, void *dst, uint32_t max)
{
    uint32_t i, next;
    st_hdr_t h;
    st_log_t e;
    int cur = st_current(obj, &h), log = h.len == ST_LOG_LEN;
    if (cur < 0 || !h.len)
        return -1;
    if (h.len > max)
        h.len = max;
    for (i = 0; i < h.len; i++)
        ((uint8_t *)dst)[i] = st_buf[i];
    if (log && st_log_find(obj, (uint32_t)cur, &h, &e, &next))
        for (i = 0; i < h.len; i++)
            ((uint8_t *)dst)[i] = e.data[i];
    return (int)h.len;
}

/* the object's length, or -1 (none) */
static int st_size(uint32_t obj)
{
    st_hdr_t h;
    if (st_current(obj, &h) < 0 || !h.len)
        return -1;
    return (int)h.len;
}

/* the object's first n bytes (a header, without a buffer for the whole): n, or -1 (none, or shorter than n) */
static int st_load_head(uint32_t obj, void *dst, uint32_t n)
{
    uint32_t i;
    st_hdr_t h;
    if (st_current(obj, &h) < 0 || !h.len || h.len < n)
        return -1;
    for (i = 0; i < n; i++)
        ((uint8_t *)dst)[i] = st_buf[i];
    return (int)n;
}

static int st_save(uint32_t obj, const void *src, uint32_t len)
{
    uint32_t seq, base, off;
    int cur, rc;
    st_hdr_t h;
    if (len > ST_PAYLOAD_MAX)
        return -1;
    cur = st_current(obj, &h);
    seq = cur < 0 ? 0u : h.seq;
    base = st_sector(obj, cur == 0 ? 1u : 0u);       /* write the other copy */
    for (off = 0; off < len; off++)
        st_buf[off] = ((const uint8_t *)src)[off];    /* the driver wants RAM sources */
    if ((rc = st_erase(base)) != 0)
        return rc;
    for (off = 0; off < len; off += 256u) {
        uint32_t n = len - off > 256u ? 256u : len - off;
        if ((rc = st_prog(base + ST_PAYLOAD_OFF + off, st_buf + off, n)) != 0)
            return rc;
    }
    h.magic = ST_MAGIC;
    h.type = (uint16_t)obj;
    h.slot = (uint16_t)(cur == 0 ? 1 : 0);
    h.seq = seq + 1u;
    h.len = len;
    h.crc = st_crc32(st_buf, len);
    h.rsv[0] = h.rsv[1] = 0xFFFFFFFFu;
    h.hcrc = st_crc32(&h, sizeof h - 4u);
    if ((rc = st_prog(base, &h, sizeof h)) != 0)       /* the commit record, last */
        return rc;
    {   /* read back: a write-protected or failing part must not report SAVED */
        st_hdr_t chk;
        uint32_t c = cur == 0 ? 1u : 0u;
        if (st_head(obj, c, &chk) || chk.seq != h.seq || st_body(obj, c, &chk))
            return -7;
    }
    return 0;
}

/* save without an erase while the current sector has room for the entry, else as st_save */
static int st_append(uint32_t obj, const void *src, uint32_t len)
{
    st_hdr_t h;
    st_log_t e, chk;
    uint32_t i, next, off;
    int cur = len == ST_LOG_LEN ? st_current(obj, &h) : -1;
    if (cur < 0 || h.len != ST_LOG_LEN)
        return st_save(obj, src, len);
    st_log_find(obj, (uint32_t)cur, &h, &e, &next);
    if (next >= ST_LOG_MAX)
        return st_save(obj, src, len);
    for (i = 0; i < ST_LOG_LEN; i++)
        e.data[i] = ((const uint8_t *)src)[i];
    e.seq = h.seq;
    e.crc = st_crc32(&e, sizeof e - 4u);
    off = st_sector(obj, (uint32_t)cur) + ST_LOG_OFF + next * sizeof e;
    if (st_prog(off, &e, sizeof e) || st_read(off, &chk, sizeof chk) || chk.seq != e.seq || chk.crc != e.crc ||
        chk.crc != st_crc32(&chk, sizeof chk - 4u))
        return st_save(obj, src, len);
    return 0;
}
