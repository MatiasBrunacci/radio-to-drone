/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Felucca update loader, the portable part (step 2 of the M-UPGRADE update
 * protocol).
 *
 * The host serves the package ("logical image") with cmd 0x30 reads (ota.c).
 * The loader:
 *   1. reads the UFW header and finds flash.bin;
 *   2. checks that the package's app area decrypts with THIS chip's key
 *      (taken from isd_config.ini in the device's own flash head), so a
 *      package for another key is refused before anything is erased;
 *   2b. reads the whole flash.bin once and checks it against the CRC16 of its
 *      UFW entry (the vendor tools' check), keeping each app sector's CRC16:
 *      a damaged or truncated package is refused before anything is erased;
 *   3. writes ONLY the app area [0x4000, 0x93000), sector by sector, skipping
 *      sectors that are already equal, and verifies each one; a sector that
 *      comes in different from the checked pass is read again, never written;
 *      the flash head (SPL, isd_config) is never written;
 *      Install world.bin into a reserved catalog bank, also accepting legacy trailers.
 *   4. asks 0xF0000000 ("success"), then invalidates the update record (RAM
 *      and flash: 4K boundary - 256 between 0x93000 and 0xFC000, outside
 *      Felucca's store, where only user data lives) so the SPL boots the new
 *      app, and resets.
 * Power loss during 3: the record is still there, the SPL runs the loader
 * again on the next power-on and the host can resume.
 *
 * Hooks from the platform (loader.c, ldr_test.c):
 *   ldr_fread(off, p, n)  ldr_erase(off)  ldr_prog(off, p, n)   flash, 0 = ok
 *   ldr_record_clear()    forget the RAM update record
 *   ldr_progress(done, total)  both passes on one scale: the check (2b, flash.bin) then the write (3, the app area)
 * plus the ota.c hooks (frames, time, idle). */
#define LDR_APP_LO 0x4000u
#define LDR_APP_HI 0x93000u
#define LDR_REC_LO 0x93000u                     /* update records live above the app ... */
#define LDR_REC_HI 0xFC000u                     /* ... and below Felucca's globals (Felucca's records: 0xE4F00, */
#define LDR_DATA_LO 0x97000u                    /* the stock firmware's: 0xE8F00), never in Felucca's store, whose */
#define LDR_DATA_HI 0xE0000u                    /* bytes (user samples) the host writes */
#define LDR_NSEC ((LDR_APP_HI - LDR_APP_LO) >> 12)
#define LDR_CATALOG_TYPE 0x66u  /* world.bin */
#define LDR_CATALOG_BYTES 0xA000u
#define LDR_CATALOG_A 0xE7000u
#define LDR_CATALOG_B 0xF1000u
#define LDR_CATALOG_MAGIC 0x3143564Cu
#define LDR_CATALOG_HEADER 32u
#define LDR_CATALOG_NSEC (LDR_CATALOG_BYTES >> 12)
#define LDR_FL_MAX 0x100000u                    /* flash.bin: at most the 1 MiB part */

static int ldr_fread(uint32_t off, void *p, uint32_t n);
static int ldr_erase(uint32_t off);
static int ldr_prog(uint32_t off, const void *p, uint32_t n);
static void ldr_record_clear(void);
static void ldr_progress(uint32_t done, uint32_t total);

/* SFC cipher: per 32-byte block, key ^ (block offset >> 2) */
static void ldr_sfc(uint8_t *p, uint32_t n, uint32_t base_off, uint32_t key)
{
    uint32_t i, j;
    for (i = 0; i < n; i += 32u) {
        uint32_t k = key ^ ((base_off + i) >> 2);
        for (j = 0; j < 32u && i + j < n; j++) {
            p[i + j] ^= (uint8_t)k;
            k = ((k << 1) ^ (k & 0x8000u ? 0x1021u : 0u)) & 0xFFFFu;
        }
    }
}

/* chip key from the device's flash head: JLFS top entries (ENC 0xFFFF) -> isd_config.ini blob */
static int ldr_chip_key(uint32_t *key)
{
    uint8_t e[32], blob[34];
    uint32_t off, i, sum, k;
    for (off = 32; off < 0x400u; off += 32u) {
        if (ldr_fread(off, e, 32))
            return -1;
        ota_jl_enc(e, 32);
        if (ota_crc16(e + 2, 30, 0) != ota_rd16(e))
            return -2;
        if (!ota_memeq(e + 16, (const uint8_t *)"isd_config.ini", 15)) {
            if (ota_rd16(e + 14))
                return -3;                               /* last entry, not found */
            continue;
        }
        if (ldr_fread(ota_rd32(e + 4), blob, 34) || ota_crc16(blob, 32, 0) != ota_rd16(blob + 32))
            return -4;
        for (i = 0, sum = 0; i < 16u; i++)
            sum += blob[i];
        sum &= 0xFFu;
        sum = sum >= 0xE0u ? 0xAAu : sum <= 0x10u ? 0x55u : sum;
        for (i = 0, k = 0; i < 16u; i++)
            if ((uint32_t)(blob[16 + i] ^ blob[15 - i]) < sum)
                k |= 1u << i;
        *key = k;
        return 0;
    }
    return -3;
}

/* 2b. flash.bin [0, fl_size) from the host, before any erase: its CRC16 must be the UFW entry's (want); sc gets
 * the CRC16 of each app sector as it came in */
static int ldr_check(uint32_t fl_off, uint32_t fl_size, uint32_t want, uint16_t *sc, uint16_t *catalog_sc, uint8_t *b)
{
    uint32_t i, n, crc = 0;
    for (i = 0; i < fl_size; i += n) {
        n = fl_size - i > 512u ? 512u : fl_size - i;
        if (ota_read(fl_off + i, b, n))
            return -7;
        crc = ota_crc16(b, n, crc);
        if (!((i + n) & 0xFFFu))
            ldr_progress(i + n, fl_size + (LDR_APP_HI - LDR_APP_LO));
        uint16_t *sums = 0;
        uint32_t sector = 0;
        if (i >= LDR_APP_LO && i < LDR_APP_HI) {
            sums = sc;
            sector = (i - LDR_APP_LO) >> 12;
        } else if (catalog_sc && i >= LDR_APP_HI) {
            sums = catalog_sc;
            sector = (i - LDR_APP_HI) >> 12;
        }
        if (sums)     /* 512-byte reads from 0 never cross a sector */
            sums[sector] = (uint16_t)ota_crc16(b, n, (i & 0xFFFu) ? sums[sector] : 0u);
    }
    return crc == want ? 0 : -12;
}

static uint32_t ldr_catalog_crc(uint32_t crc, const uint8_t *buf, uint32_t len)
{
    while (len--) {
        crc ^= *buf++;
        for (unsigned bit = 0; bit < 8u; bit++)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return crc;
}

/* Re-read each sector against the verified package before writing it. */
static int ldr_write_sector(uint32_t source, uint32_t dest, uint16_t crc, uint8_t *sec, uint8_t *cur, uint32_t generation)
{
    uint32_t attempt, offset;
    for (attempt = 0; attempt < 3u; attempt++) {
        for (offset = 0; offset < 0x1000u; offset += 512u)
            if (ota_read(source + offset, sec + offset, 512)) return -7;
        if (ota_crc16(sec, 0x1000u, 0) == crc) break;
    }
    if (attempt == 3u) return -13;
    /* The transport CRC covers the original sector. Only the local header
     * generation changes, outside the payload covered by the catalog CRC. */
    if (generation)
        for (unsigned j = 0; j < 4; j++) sec[4 + j] = (uint8_t)(generation >> (8u * j));
    if (ldr_fread(dest, cur, 0x1000u)) return -8;
    for (attempt = 0; !ota_memeq(sec, cur, 0x1000u); attempt++) {
        if (attempt == 2u) return -11;
        if (ldr_erase(dest)) return -9;
        for (offset = 0; offset < 0x1000u; offset += 256u)
            if (ldr_prog(dest + offset, sec + offset, 256)) return -10;
        /* The transport CRC covers the original sector. Only the local header
     * generation changes, outside the payload covered by the catalog CRC. */
    if (generation)
        for (unsigned j = 0; j < 4; j++) sec[4 + j] = (uint8_t)(generation >> (8u * j));
    if (ldr_fread(dest, cur, 0x1000u)) return -8;
    }
    return 0;
}

static int ldr_catalog_header(const uint8_t *header)
{
    uint32_t bytes = ota_rd16(header + 12);
    uint32_t stations = ota_rd16(header + 14);
    uint32_t countries = ota_rd16(header + 16);
    return ota_rd32(header) == LDR_CATALOG_MAGIC && ota_rd32(header + 4)
        && stations && countries >= 3u && countries <= 255u
        && bytes > stations * 12u + countries * 6u && bytes <= LDR_CATALOG_BYTES - LDR_CATALOG_HEADER;
}

/* Verify the separate UFW member before writing the app or catalog banks. */
static int ldr_check_catalog(uint32_t source, uint32_t want, uint16_t *sc, uint8_t *buf)
{
    uint32_t crc = 0, payload_crc = ~0u, expected = 0, remaining = 0;
    for (uint32_t off = 0; off < LDR_CATALOG_BYTES; off += 512u) {
        if (ota_read(source + off, buf, 512)) return -7;
        if (!off) {
            if (!ldr_catalog_header(buf)) return -14;
            remaining = ota_rd16(buf + 12);
            expected = ota_rd32(buf + 8);
        }
        uint32_t skip = off ? 0u : LDR_CATALOG_HEADER;
        uint32_t n = remaining < 512u - skip ? remaining : 512u - skip;
        payload_crc = ldr_catalog_crc(payload_crc, buf + skip, n);
        remaining -= n;
        crc = ota_crc16(buf, 512, crc);
        uint16_t *sector = sc + (off >> 12);
        *sector = (uint16_t)ota_crc16(buf, 512, (off & 0xFFFu) ? *sector : 0u);
    }
    return crc == want && ~payload_crc == expected ? 0 : -14;
}

/* Return 1 for an existing catalog, 0 for an empty/invalid bank, -8 on read error. */
static int ldr_catalog_present(uint32_t bank, uint8_t *buf)
{
    if (ldr_fread(bank, buf, LDR_CATALOG_HEADER)) return -8;
    if (!ldr_catalog_header(buf)) return 0;
    uint32_t remaining = ota_rd16(buf + 12), want = ota_rd32(buf + 8), crc = ~0u;
    for (uint32_t off = LDR_CATALOG_HEADER; remaining;) {
        uint32_t n = remaining > 512u ? 512u : remaining;
        if (ldr_fread(bank + off, buf, n)) return -8;
        crc = ldr_catalog_crc(crc, buf, n);
        remaining -= n;
        off += n;
    }
    return ~crc == want;
}

static int ldr_record_at(uint32_t address)
{
    uint8_t r[80];
    if (ldr_fread(address, r, sizeof r)) return -8;
    return ota_rd16(r + 6) == 0x5441u && ota_rd16(r) && ota_rd16(r) == ota_crc16(r + 2, 78, 0);
}

static int ldr_seed_catalog(uint32_t source, const uint16_t *sc, uint8_t *sec, uint8_t *cur)
{
    /* Select the same valid generation as live_catalog_open. Never replace
     * an unknown active bank or write over the current recovery copy. */
    uint32_t active = 0, generation = 0;
    int rc;
    for (unsigned i = 0; i < 2; i++) {
        uint32_t bank = i ? LDR_CATALOG_B : LDR_CATALOG_A;
        rc = ldr_catalog_present(bank, sec);
        if (rc < 0) return rc;
        if (!rc) continue;
        if (ldr_fread(bank, sec, LDR_CATALOG_HEADER)) return -8;
        uint32_t gen = ota_rd32(sec + 4);
        if (!active || (int32_t)(gen - generation) > 0) {
            active = bank;
            generation = gen;
        }
    }
    if (active) {
        if (ldr_fread(active, sec, LDR_CATALOG_HEADER)) return -8;
        /* Official 1.0.9, 1.0.10-1.1, 1.2.0, 1.2.1-dev, 1.2.1-1.2.2 and 1.3.0-dev payloads. Leave custom catalogs untouched. */
        uint32_t crc = ota_rd32(sec + 8), stations = ota_rd16(sec + 14);
        if (crc != 0xb2fc41c4u && crc != 0xdabfd445u && crc != 0x1a926083u && crc != 0x7574c4e6u && crc != 0x8d98e435u && crc != 0xdd72d3e6u) return 0;
        if (ota_read(source, sec, 512)) return -7;
        if (ota_rd16(sec + 14) < stations || ota_rd32(sec + 8) == crc) return 0;
        if (!++generation) generation = 1u;
    }

    /* Stock V15's update record can occupy bank A. Keep all resume records
     * intact until the app and catalog are verified. */
    for (unsigned choice = 0; choice < 2u; choice++) {
        uint32_t bank = choice ? LDR_CATALOG_A : LDR_CATALOG_B;
        if (bank == active) continue;
        unsigned i;
        for (i = 0; i < LDR_CATALOG_NSEC; i++) {
            rc = ldr_record_at(bank + (i + 1u) * 0x1000u - 0x100u);
            if (rc < 0) return rc;
            if (rc) break;
        }
        if (i != LDR_CATALOG_NSEC) continue;
        /* Write the header sector last so a lost USB connection can be resumed. */
        for (i = LDR_CATALOG_NSEC; i > 0u; i--) {
            unsigned sector = i - 1u;
            uint32_t off = sector * 0x1000u;
            rc = ldr_write_sector(source + off, bank + off, sc[sector], sec, cur, sector ? 0u : generation);
            if (rc) return rc;
        }
        rc = ldr_catalog_present(bank, sec);
        return rc == 1 ? 0 : rc < 0 ? rc : -14;
    }
    return active ? 0 : -14;
}

static int ldr_session(void)
{
    static uint8_t hdr[0x400], sec[0x1000], cur[0x1000];
    static uint16_t sc[LDR_NSEC], catalog_sc[LDR_CATALOG_NSEC];
    uint32_t i, fl_off, fl_size, ota_off, ota_len, key, s, want = ~0u, done = 0;   /* (no CRC16: no flash.bin entry) */
    int rc;
    /* 1. UFW header + entry list (ota.c; it leaves the entries decoded in hdr) */
    if ((rc = ota_ufw(hdr, &fl_off, &fl_size, &ota_off, &ota_len)) != 0)
        return rc;
    if (!fl_off || fl_size < LDR_APP_HI || fl_size > LDR_FL_MAX)
        return -3;
    uint32_t cat_off = 0, cat_crc = 0;
    for (i = 0; i < ota_rd16(hdr + 8); i++) {
        const uint8_t *entry = hdr + 0x40 + i * 0x50u;
        uint32_t type = ota_rd16(entry);
        if (type == 0) want = ota_rd16(entry + 4);
        if (type == LDR_CATALOG_TYPE) {
            uint32_t off = ota_rd32(entry + 8), end = ota_rd32(hdr + 4);
            if (cat_off || fl_size != LDR_APP_HI || ota_rd32(entry + 12) != LDR_CATALOG_BYTES ||
                off < fl_off || off - fl_off < fl_size || off < ota_off || off - ota_off < ota_len ||
                off > end || end - off < LDR_CATALOG_BYTES)
                return -14;
            cat_off = off;
            cat_crc = ota_rd16(entry + 4);
        }
    }
    /* 2. the package's app area must decrypt with this chip's key */
    if ((rc = ldr_chip_key(&key)) != 0)
        return -40 + rc;
    if (ota_read(fl_off + LDR_APP_LO, sec, 32))
        return -5;
    ldr_sfc(sec, 32, 0, key);
    if (ota_crc16(sec + 2, 30, 0) != ota_rd16(sec))
        return -6;                                       /* package for another chip key */
    /* 2b. Validate both members before the first flash erase. */
    int legacy_catalog = fl_size == LDR_APP_HI + LDR_CATALOG_BYTES;
    if (legacy_catalog) {
        cat_off = fl_off + LDR_APP_HI;
        if (ota_read(cat_off, sec, LDR_CATALOG_HEADER)) return -7;
        if (!ldr_catalog_header(sec)) return -14;
    } else if (cat_off && (rc = ldr_check_catalog(cat_off, cat_crc, catalog_sc, sec)) != 0) {
        return rc;
    }
    if ((rc = ldr_check(fl_off, fl_size, want, sc, legacy_catalog ? catalog_sc : 0, sec)) != 0)
        return rc;
    /* 3. app area, sector by sector */
    for (s = LDR_APP_LO; s < LDR_APP_HI; s += 0x1000u) {
        rc = ldr_write_sector(fl_off + s, s, sc[(s - LDR_APP_LO) >> 12], sec, cur, 0);
        if (rc) return rc;
        done += 0x1000u;
        ldr_progress(fl_size + done, fl_size + (LDR_APP_HI - LDR_APP_LO));
    }
    if (cat_off && (rc = ldr_seed_catalog(cat_off, catalog_sc, sec, cur)) != 0)
        return rc;
    /* 4. finish: the host confirms, the record goes, the SPL boots the app */
    for (i = 0; i < 4u; i++)
        if (!ota_read(0xF0000000u, sec, 8))
            break;
    ldr_record_clear();
    for (s = LDR_REC_HI; s > LDR_REC_LO; s -= 0x1000u) {   /* flash records: 4K boundary - 256 */
        if (s - 0x1000u >= LDR_DATA_LO && s - 0x1000u < LDR_DATA_HI)
            continue;                                    /* Felucca's store: user data that may look like one */
        int record = ldr_record_at(s - 0x100u);
        if (record < 0) break;
        if (record) ldr_erase(s - 0x1000u);
    }
    return 0;
}
