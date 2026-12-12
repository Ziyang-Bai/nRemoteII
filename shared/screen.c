/* SPDX-License-Identifier: GPL-3.0-only */
/* Ndless additional permission: ../THIRD_PARTY_NOTICES.md */
#include "screen.h"

#include <string.h>

enum {
    LITERAL = 0, REPEAT = 0x4000, SKIP = 0x8000, COUNT = 0x3fff,
    COPY = 0xc000, MASK = 0xd000, INDEXED = 0xe000, PACKED_COUNT = 0xfff,
    AGAIN = 128, UNCHANGED = 192, COLOR = 255
};

static unsigned color_index(uint16_t color)
{
    return (color * UINT32_C(2654435761)) >> 25;
}

static uint32_t match(const uint16_t *a, const uint16_t *b, uint32_t limit)
{
    uint32_t n = 0;
    while (n < limit && a[n] == b[n])
        ++n;
    return n;
}

struct scroll {
    int shift;
    uint32_t next_search;
};

/* Try the last displacement first. Search at most once per scanline, not
 * for every changed pixel of an unrelated image. */
static uint32_t scroll_run(struct scroll *scroll, const uint16_t *pixels,
                           const uint16_t *previous, uint32_t pos, uint32_t limit)
{
    if (limit < 32)
        return 0;
    const uint32_t src = pos + scroll->shift;
    if (scroll->shift && src <= NRP_PIXELS - 32) {
        const uint32_t n = match(pixels + pos, previous + src,
                                 limit < NRP_PIXELS - src ? limit : NRP_PIXELS - src);
        if (n >= 32)
            return n;
    }
    if (pos < scroll->next_search)
        return 0;
    scroll->next_search = pos + NRP_WIDTH;
    for (int i = 1; i <= 64; ++i) {
        const int shift = (i & 1 ? (i + 1) / 2 : -i / 2) * (int)NRP_WIDTH;
        const uint32_t from = pos + shift;
        if (from > NRP_PIXELS - 32 || pixels[pos] != previous[from]
            || pixels[pos + 31] != previous[from + 31])
            continue;
        const uint32_t n = match(pixels + pos, previous + from,
                                 limit < NRP_PIXELS - from ? limit : NRP_PIXELS - from);
        if (n >= 32) {
            scroll->shift = shift;
            return n;
        }
    }
    return 0;
}

/* Two-color glyphs. Reject sparse prefixes before scanning a long flat area. */
static uint32_t mask_run(uint8_t *out, size_t space, const uint16_t *pixels,
                         uint32_t run, uint32_t limit)
{
    if (space < 10 || limit < 32 || run >= 16)
        return 0;
    const uint16_t a = pixels[0], b = pixels[run];
    unsigned changes = 0;
    for (unsigned i = run; i < 32; ++i) {
        if (pixels[i] != a && pixels[i] != b)
            return 0;
        changes += pixels[i] != pixels[i - 1];
    }
    if (changes < 8)
        return 0;
    /* Leave the next row available for a copy or a long unchanged run. */
    if (limit > NRP_WIDTH)
        limit = NRP_WIDTH;
    if ((limit + 7) / 8 > space - 6)
        limit = (uint32_t)(space - 6) * 8;
    uint32_t n = 0;
    while (n < limit && (pixels[n] == a || pixels[n] == b)) {
        if (!(n & 7))
            out[6 + n / 8] = 0;
        if (pixels[n] == b)
            out[6 + n / 8] |= (uint8_t)(1u << (n & 7));
        ++n;
    }
    nrp_put_u16(out, (uint16_t)(MASK | n));
    nrp_put_u16(out + 2, a);
    nrp_put_u16(out + 4, b);
    return n;
}

struct palette {
    uint16_t colors[128];
    uint8_t *token;
    unsigned count;
    unsigned misses;
};

static void end_indexed(struct palette *palette)
{
    if (palette->count) {
        nrp_put_u16(palette->token, (uint16_t)(INDEXED | palette->count));
        palette->count = 0;
        palette->misses = 0;
    }
}

static size_t indexed_run(struct palette *palette, uint8_t *out, size_t space,
                          uint16_t color, uint32_t skip, uint32_t run)
{
    if (palette->count + (skip ? skip : run) > PACKED_COUNT)
        end_indexed(palette);
    if (skip) {
        if (!palette->count)
            return 0;
        palette->count += skip;
        out[0] = (uint8_t)(UNCHANGED + skip - 1);
        return 1;
    }
    const unsigned slot = color_index(color);
    const int hit = palette->colors[slot] == color;
    if (run > 65 || (!hit && palette->misses >= 4))
        return 0;
    size_t used = 0;
    if (!palette->count) {
        if (space < 6)
            return 0;
        palette->token = out;
        used = 2;
    }
    if (hit) {
        out[used++] = (uint8_t)slot;
        palette->misses = 0;
    } else {
        palette->colors[slot] = color;
        out[used++] = COLOR;
        nrp_put_u16(out + used, color);
        used += 2;
        ++palette->misses;
    }
    if (run > 1)
        out[used++] = (uint8_t)(AGAIN + run - 2);
    palette->count += run;
    return used;
}

static size_t encode(uint8_t *out, size_t capacity, uint32_t id, uint32_t *offset,
                     const uint16_t *pixels, const uint16_t *previous, struct palette *palette)
{
    uint32_t pos = *offset;
    if (pos >= NRP_PIXELS || capacity < NRP_SCREEN_HEADER + 4)
        return 0;
    nrp_put_u32(out, id);
    nrp_put_u32(out + 4, pos);
    size_t used = NRP_SCREEN_HEADER;
    struct scroll scroll = {0, 0};
    while (pos < NRP_PIXELS && capacity - used >= 4) {
        const uint32_t limit = NRP_PIXELS - pos > COUNT ? COUNT : NRP_PIXELS - pos;
        const uint16_t color = pixels[pos];
        const uint32_t skip = previous ? match(pixels + pos, previous + pos, limit) : 0;
        uint32_t run = 1;
        if (!skip) {
            while (run < limit && pixels[pos + run] == color)
                ++run;
        }
        if (palette && skip < 32) {
            const uint32_t max = limit > PACKED_COUNT ? PACKED_COUNT : limit;
            uint32_t copy = previous && !skip
                ? scroll_run(&scroll, pixels, previous, pos, max) : 0;
            unsigned row = NRP_HEIGHT;
            if (copy)
                row = (pos + scroll.shift) / NRP_WIDTH;
            else if (pos >= NRP_WIDTH)
                copy = match(pixels + pos, pixels + pos - NRP_WIDTH, max);
            if (copy >= 12 && copy >= run && copy >= skip) {
                nrp_put_u16(out + used, (uint16_t)(COPY | copy));
                out[used + 2] = (uint8_t)row;
                used += 3;
                pos += copy;
                end_indexed(palette);
                continue;
            }
            const uint32_t mask = skip ? 0 : mask_run(out + used, capacity - used,
                                                      pixels + pos, run, max);
            if (mask) {
                used += 6 + (mask + 7) / 8;
                pos += mask;
                end_indexed(palette);
                continue;
            }
            const size_t n = indexed_run(palette, out + used, capacity - used, color, skip, run);
            if (n) {
                used += n;
                pos += skip ? skip : run;
                continue;
            }
        }
        if (palette)
            end_indexed(palette);
        if (skip) {
            nrp_put_u16(out + used, (uint16_t)(SKIP | skip));
            used += 2;
            pos += skip;
        } else if (run > 1) {
            nrp_put_u16(out + used, (uint16_t)(REPEAT | run));
            nrp_put_u16(out + used + 2, color);
            used += 4;
            pos += run;
        } else {
            /* Incompressible colors: send raw words, but don't miss the next row copy. */
            const uint32_t first = pos;
            uint32_t end = pos + limit;
            if (palette && limit > NRP_WIDTH - pos % NRP_WIDTH)
                end = pos + NRP_WIDTH - pos % NRP_WIDTH;
            const size_t start = used;
            used += 2;
            do {
                nrp_put_u16(out + used, pixels[pos++]);
                used += 2;
            } while (pos < end && capacity - used >= 2
                     && (!previous || previous[pos] != pixels[pos])
                     && (pos + 1 == end || pixels[pos] != pixels[pos + 1]));
            nrp_put_u16(out + start, (uint16_t)(pos - first));
        }
    }
    if (palette)
        end_indexed(palette);
    *offset = pos;
    return used;
}

size_t nrp_screen_encode(uint8_t *out, size_t capacity, uint32_t id, uint32_t *offset,
                         const uint16_t *pixels, const uint16_t *previous)
{
    return encode(out, capacity, id, offset, pixels, previous, NULL);
}

size_t nrp_screen_encode_packed(uint8_t *out, size_t capacity, uint32_t id, uint32_t *offset,
                                const uint16_t *pixels, const uint16_t *previous)
{
    struct palette palette = {0};
    return encode(out, capacity, id, offset, pixels, previous, &palette);
}

static int decode(const uint8_t *data, size_t size, uint32_t id, uint32_t *offset,
                  uint16_t *pixels, int have_previous, const uint16_t *previous, uint16_t *cache)
{
    uint32_t pos = *offset;
    if (size <= NRP_SCREEN_HEADER || pos >= NRP_PIXELS || nrp_get_u32(data) != id
        || nrp_get_u32(data + 4) != pos)
        return NRP_INVALID;
    size_t used = NRP_SCREEN_HEADER;
    while (used < size) {
        if (size - used < 2)
            return NRP_INVALID;
        const uint16_t token = nrp_get_u16(data + used);
        used += 2;
        const unsigned mask = token >= COPY ? PACKED_COUNT : COUNT;
        const unsigned kind = token & ~mask;
        const unsigned count = token & mask;
        if (!count || count > NRP_PIXELS - pos)
            return NRP_INVALID;
        if (kind == SKIP && have_previous) {
            pos += count;
        } else if (kind == REPEAT && size - used >= 2) {
            if (!pixels)
                return NRP_NO_SPACE;
            const uint16_t color = nrp_get_u16(data + used);
            used += 2;
            for (unsigned i = 0; i < count; ++i)
                pixels[pos++] = color;
        } else if (kind == LITERAL && count <= (size - used) / 2) {
            if (!pixels)
                return NRP_NO_SPACE;
            for (unsigned i = 0; i < count; ++i) {
                pixels[pos++] = nrp_get_u16(data + used);
                used += 2;
            }
        } else if (cache && kind == COPY && used < size) {
            const unsigned row = data[used++];
            if (row == NRP_HEIGHT && pos >= NRP_WIDTH) {
                if (!pixels)
                    return NRP_NO_SPACE;
                for (unsigned i = 0; i < count; ++i, ++pos)
                    pixels[pos] = pixels[pos - NRP_WIDTH];
            } else {
                const uint32_t from = row * NRP_WIDTH + pos % NRP_WIDTH;
                if (!previous || from > NRP_PIXELS - count)
                    return NRP_INVALID;
                if (!pixels)
                    return NRP_NO_SPACE;
                memcpy(pixels + pos, previous + from, count * sizeof(*pixels));
                pos += count;
            }
        } else if (cache && kind == MASK && size - used >= 4 + (count + 7) / 8) {
            if (!pixels)
                return NRP_NO_SPACE;
            const uint16_t a = nrp_get_u16(data + used);
            const uint16_t b = nrp_get_u16(data + used + 2);
            used += 4;
            for (unsigned i = 0; i < count; ++i)
                pixels[pos++] = data[used + i / 8] & (1u << (i & 7)) ? b : a;
            used += (count + 7) / 8;
        } else if (cache && kind == INDEXED) {
            if (!pixels)
                return NRP_NO_SPACE;
            const uint32_t start = pos, end = pos + count;
            while (pos < end) {
                if (used == size)
                    return NRP_INVALID;
                const unsigned code = data[used++];
                if (code < AGAIN) {
                    pixels[pos++] = cache[code];
                } else if (code < UNCHANGED) {
                    const unsigned n = code - AGAIN + 1;
                    if (pos == start || n > end - pos)
                        return NRP_INVALID;
                    const uint16_t color = pixels[pos - 1];
                    for (unsigned i = 0; i < n; ++i)
                        pixels[pos++] = color;
                } else if (code < COLOR) {
                    const unsigned n = code - UNCHANGED + 1;
                    if (!previous || n > end - pos)
                        return NRP_INVALID;
                    pos += n;
                } else {
                    if (size - used < 2)
                        return NRP_INVALID;
                    const uint16_t color = nrp_get_u16(data + used);
                    used += 2;
                    cache[color_index(color)] = color;
                    pixels[pos++] = color;
                }
            }
        } else {
            return NRP_INVALID;
        }
    }
    *offset = pos;
    return NRP_OK;
}

int nrp_screen_decode(const uint8_t *data, size_t size, uint32_t id, uint32_t *offset,
                      uint16_t *pixels, int have_previous)
{
    return decode(data, size, id, offset, pixels, have_previous, NULL, NULL);
}

int nrp_screen_decode_packed(const uint8_t *data, size_t size, uint32_t id, uint32_t *offset,
                             uint16_t *pixels, const uint16_t *previous)
{
    uint16_t cache[128] = {0};
    return decode(data, size, id, offset, pixels, previous != NULL, previous, cache);
}
