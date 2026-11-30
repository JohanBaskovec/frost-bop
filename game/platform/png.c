/* PNG decoding for the game's pictures (video.c): a small inflate (RFC
 * 1951, zlib wrapper RFC 1950) and the PNG format on top of it. Every
 * colour type and bit depth becomes 0xAARRGGBB. */
#include <stdlib.h>
#include <string.h>

#include "platform.h"

/* ---------------------------------------------------------------- inflate */
typedef struct {
    const uint8_t *p, *end;
    uint32_t bits;
    int nbits;
    bool err;
} Bits;

static uint32_t getbits(Bits *b, int n) {
    while (b->nbits < n) {
        if (b->p >= b->end) {
            b->err = true;
            return 0;
        }
        b->bits |= (uint32_t)*b->p++ << b->nbits;
        b->nbits += 8;
    }
    uint32_t v = b->bits & ((1u << n) - 1);
    b->bits >>= n;
    b->nbits -= n;
    return v;
}

/* A canonical Huffman code: how many codes of each length, and the symbols in code order. */
typedef struct {
    uint16_t count[16], symbol[288];
} Huff;

static void huff_build(Huff *h, const uint8_t *lengths, int n) {
    uint16_t offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[lengths[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + h->count[i];
    for (int i = 0; i < n; i++)
        if (lengths[i]) h->symbol[offs[lengths[i]]++] = (uint16_t)i;
}

static int huff_decode(Bits *b, const Huff *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= (int)getbits(b, 1);
        int count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    b->err = true;
    return -1;
}

static const uint16_t len_base[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t dist_base[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                       193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t dist_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

/* Inflate a zlib stream into out[0 .. size); false if it's broken or doesn't fill it. */
static bool zlib_inflate(const uint8_t *src, size_t n, uint8_t *out, size_t size) {
    if (n < 2 || (src[0] & 0x0f) != 8 || (src[0] << 8 | src[1]) % 31 || (src[1] & 0x20)) return false;
    Bits b = {src + 2, src + n, 0, 0, false};
    size_t pos = 0;
    Huff lit, dist;
    bool final;
    do {
        final = getbits(&b, 1);
        uint32_t type = getbits(&b, 2);
        if (type == 0) {   /* stored */
            b.bits = 0;
            b.nbits = 0;
            if (b.end - b.p < 4) return false;
            uint32_t len = b.p[0] | b.p[1] << 8, nlen = b.p[2] | b.p[3] << 8;
            b.p += 4;
            if ((len ^ 0xffff) != nlen || (size_t)(b.end - b.p) < len || size - pos < len) return false;
            memcpy(out + pos, b.p, len);
            b.p += len;
            pos += len;
            continue;
        }
        uint8_t lengths[288 + 32];
        if (type == 1) {   /* fixed codes */
            for (int i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            huff_build(&lit, lengths, 288);
            memset(lengths, 5, 30);
            huff_build(&dist, lengths, 30);
        } else if (type == 2) {   /* dynamic codes */
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            int nlit = (int)getbits(&b, 5) + 257, ndist = (int)getbits(&b, 5) + 1, ncode = (int)getbits(&b, 4) + 4;
            if (nlit > 286 || ndist > 30) return false;
            uint8_t code_lengths[19] = {0};
            for (int i = 0; i < ncode; i++) code_lengths[order[i]] = (uint8_t)getbits(&b, 3);
            Huff codes;
            huff_build(&codes, code_lengths, 19);
            for (int i = 0; i < nlit + ndist && !b.err;) {
                int sym = huff_decode(&b, &codes), rep = 0;
                uint8_t v = 0;
                if (sym < 16) {
                    lengths[i++] = (uint8_t)sym;
                    continue;
                }
                if (sym == 16) {
                    if (i == 0) return false;
                    v = lengths[i - 1];
                    rep = 3 + (int)getbits(&b, 2);
                } else if (sym == 17) {
                    rep = 3 + (int)getbits(&b, 3);
                } else {
                    rep = 11 + (int)getbits(&b, 7);
                }
                if (i + rep > nlit + ndist) return false;
                while (rep--) lengths[i++] = v;
            }
            huff_build(&lit, lengths, nlit);
            huff_build(&dist, lengths + nlit, ndist);
        } else {
            return false;
        }
        for (;;) {
            int sym = huff_decode(&b, &lit);
            if (b.err) return false;
            if (sym < 256) {
                if (pos >= size) return false;
                out[pos++] = (uint8_t)sym;
            } else if (sym == 256) {
                break;
            } else {
                sym -= 257;
                if (sym >= 29) return false;
                size_t len = len_base[sym] + getbits(&b, len_extra[sym]);
                int ds = huff_decode(&b, &dist);
                if (ds < 0 || ds >= 30) return false;
                size_t d = dist_base[ds] + getbits(&b, dist_extra[ds]);
                if (b.err || d > pos || size - pos < len) return false;
                for (size_t k = 0; k < len; k++, pos++) out[pos] = out[pos - d];
            }
        }
    } while (!final && !b.err);
    return !b.err && pos == size;
}

/* -------------------------------------------------------------------- PNG */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int paeth(int a, int b, int c) {
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* Undo the filter of each row (in place): `bpp` bytes per pixel (at least 1). */
static bool unfilter(uint8_t *data, int rows, size_t row_bytes, int bpp) {
    const uint8_t *prev = NULL;
    for (int y = 0; y < rows; y++) {
        uint8_t filter = data[0], *row = data + 1;
        for (size_t x = 0; x < row_bytes; x++) {
            int a = x >= (size_t)bpp ? row[x - bpp] : 0, b = prev ? prev[x] : 0, c = prev && x >= (size_t)bpp ? prev[x - bpp] : 0;
            switch (filter) {
            case 0: break;
            case 1: row[x] += (uint8_t)a; break;
            case 2: row[x] += (uint8_t)b; break;
            case 3: row[x] += (uint8_t)((a + b) / 2); break;
            case 4: row[x] += (uint8_t)paeth(a, b, c); break;
            default: return false;
            }
        }
        prev = row;
        data += 1 + row_bytes;
    }
    return true;
}

uint32_t *png_decode(const uint8_t *buf, size_t n, int *w_out, int *h_out) {
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (n < 8 + 25 || memcmp(buf, signature, 8) || be32(buf + 12) != 0x49484452 /* IHDR */) return NULL;
    const uint8_t *ihdr = buf + 16;
    uint32_t w = be32(ihdr), h = be32(ihdr + 4);
    int depth = ihdr[8], type = ihdr[9], interlace = ihdr[12];
    int channels = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
    bool depth_ok = type == 3   ? depth == 1 || depth == 2 || depth == 4 || depth == 8
                    : type == 0 ? depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16
                                : depth == 8 || depth == 16;
    if (!channels || !depth_ok || ihdr[10] || ihdr[11] || interlace > 1 || w < 1 || h < 1 || w > 16384 || h > 16384)
        return NULL;

    /* the palette (with tRNS's alphas), the transparent colour of a grey or
     * RGB picture (tRNS), and the compressed data (IDAT chunks, joined) */
    uint32_t pal[256];
    for (int i = 0; i < 256; i++) pal[i] = 0xff000000u;
    int npal = 0, key[3] = {-1, -1, -1};
    uint8_t *z = malloc(n);
    size_t zn = 0;
    for (size_t p = 8; p + 12 <= n;) {
        uint32_t len = be32(buf + p), id = be32(buf + p + 4);
        if (len > n - p - 12) break;
        const uint8_t *d = buf + p + 8;
        if (id == 0x504c5445 /* PLTE */) {
            npal = (int)(len / 3 > 256 ? 256 : len / 3);
            for (int i = 0; i < npal; i++)
                pal[i] = (pal[i] & 0xff000000u) | (uint32_t)d[3 * i] << 16 | (uint32_t)d[3 * i + 1] << 8 | d[3 * i + 2];
        } else if (id == 0x74524e53 /* tRNS */) {
            if (type == 3)
                for (uint32_t i = 0; i < len && i < 256; i++) pal[i] = (pal[i] & 0xffffff) | (uint32_t)d[i] << 24;
            else if ((type == 0 && len >= 2) || (type == 2 && len >= 6))
                for (int c = 0; c < (type == 0 ? 1 : 3); c++) key[c] = d[2 * c] << 8 | d[2 * c + 1];
        } else if (id == 0x49444154 /* IDAT */) {
            memcpy(z + zn, d, len);
            zn += len;
        } else if (id == 0x49454e44 /* IEND */) {
            break;
        }
        p += 12 + (size_t)len;
    }
    if (type == 3 && !npal) {
        free(z);
        return NULL;
    }

    /* the passes: one, or Adam7's seven */
    static const int sx[7] = {0, 4, 0, 2, 0, 1, 0}, sy[7] = {0, 0, 4, 0, 2, 0, 1};
    static const int dx[7] = {8, 8, 4, 4, 2, 2, 1}, dy[7] = {8, 8, 8, 4, 4, 2, 2};
    int passes = interlace ? 7 : 1, bits = channels * depth, bpp = bits < 8 ? 1 : bits / 8;
    int pw[7], ph[7];
    size_t raw_size = 0;
    for (int i = 0; i < passes; i++) {
        int x0 = interlace ? sx[i] : 0, y0 = interlace ? sy[i] : 0, ddx = interlace ? dx[i] : 1, ddy = interlace ? dy[i] : 1;
        pw[i] = (int)w > x0 ? ((int)w - x0 + ddx - 1) / ddx : 0;
        ph[i] = (int)h > y0 ? ((int)h - y0 + ddy - 1) / ddy : 0;
        if (pw[i] && ph[i]) raw_size += (size_t)ph[i] * (1 + ((size_t)pw[i] * bits + 7) / 8);
    }
    uint8_t *raw = malloc(raw_size);
    bool ok = zlib_inflate(z, zn, raw, raw_size);
    free(z);

    uint32_t *out = ok ? malloc((size_t)w * h * sizeof *out) : NULL;
    uint8_t *data = raw;
    for (int i = 0; i < passes && ok; i++) {
        if (!pw[i] || !ph[i]) continue;
        size_t row_bytes = ((size_t)pw[i] * bits + 7) / 8;
        if (!(ok = unfilter(data, ph[i], row_bytes, bpp))) break;
        int x0 = interlace ? sx[i] : 0, y0 = interlace ? sy[i] : 0, ddx = interlace ? dx[i] : 1, ddy = interlace ? dy[i] : 1;
        for (int py = 0; py < ph[i] && ok; py++) {
            const uint8_t *row = data + (size_t)py * (1 + row_bytes) + 1;
            for (int px = 0; px < pw[i]; px++) {
                int v[4], s[4];   /* the samples as stored, and as 8 bits */
                for (int c = 0; c < channels; c++) {
                    int k = px * channels + c;
                    if (depth == 8) v[c] = s[c] = row[k];
                    else if (depth == 16) v[c] = row[2 * k] << 8 | row[2 * k + 1], s[c] = row[2 * k];
                    else {
                        v[c] = row[k * depth / 8] >> (8 - depth - (k * depth) % 8) & ((1 << depth) - 1);
                        s[c] = v[c] * 255 / ((1 << depth) - 1);
                    }
                }
                uint32_t *o = out + (size_t)(y0 + py * ddy) * w + (size_t)(x0 + px * ddx);
                if (type == 3) {
                    if (v[0] >= npal) {   /* not in the palette */
                        ok = false;
                        break;
                    }
                    *o = pal[v[0]];
                    continue;
                }
                int r = s[0], g = s[0], b = s[0], a = 255;
                if (type == 2 || type == 6) g = s[1], b = s[2];
                if (type == 4) a = s[1];
                if (type == 6) a = s[3];
                if (type == 0 && v[0] == key[0]) a = 0;
                if (type == 2 && v[0] == key[0] && v[1] == key[1] && v[2] == key[2]) a = 0;
                *o = (uint32_t)a << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
            }
        }
        data += (size_t)ph[i] * (1 + row_bytes);
    }
    free(raw);
    if (!ok) {
        free(out);
        return NULL;
    }
    *w_out = (int)w;
    *h_out = (int)h;
    return out;
}
