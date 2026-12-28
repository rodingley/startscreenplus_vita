/*
 * AAC frames with ADTS headers into an M4A file (ISO/IEC 14496-12 and -14,
 * with iTunes' tags). See m4a.h. Its parts, in the order written:
 *   ftyp
 *   moov: mvhd, trak (tkhd, mdia: mdhd, hdlr, minf: smhd, dinf, stbl: stsd
 *         with the decoder's settings, stts, stsc, stsz, stco), udta (meta:
 *         hdlr, ilst: the tags and the cover)
 *   mdat: the frames, without their headers
 * Every size is known before the first byte is written, so nothing is gone
 * back to, and nothing but a few numbers is kept in memory.
 */
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "m4a.h"

namespace {

// The working memory's parts: read into, written from, the chunks' places, the
// frames' sizes. Whole pieces of kPiece are read and written, at a multiple of it in
// the file, as the card likes them.
const int kChunks = 4096, kSizes = 32768, kPiece = 16 * 1024;
const int kIn = 32 * 1024, kOut = 16 * 1024;
const int kInFast = 64 * 1024, kOutFast = 64 * 1024;
static_assert(kIn + kOut + kChunks * 4 == M4A_WORK, "three parts");
static_assert(kInFast + kOutFast + kChunks * 4 + kSizes * 2 == M4A_WORK_FAST, "and four");
const int kLongest = 8191;  // an ADTS frame's, its header with it
const uint32_t kMaxFrames = 4000000;  // a day at 48 kHz: the times still fit in 32 bits
const uint32_t kMaxCover = 1024 * 1024;
const uint32_t kRates[12] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000};

// ── Reading the frames ─────────────────────────────────────────────────────
struct Frames {
    SceUID fd;
    uint8_t* buf;
    int cap, len, pos;
    bool end, failed;
    uint32_t key;      // what every frame's header says the same, 0 before the first
    uint32_t skipped;  // bytes in no frame
};

// The kind, rate and channels in the 4 bytes at p, or 0 when they don't start
// an AAC-LC frame of one or two channels at 8 to 48 kHz.
uint32_t headerKey(const uint8_t* p) {
    if (p[0] != 0xFF || (p[1] & 0xF6) != 0xF0 || p[2] >> 6 != 1) return 0;
    const int rate = p[2] >> 2 & 15, channels = (p[2] & 1) << 2 | p[3] >> 6;
    if (rate < 3 || rate > 11 || channels < 1 || channels > 2) return 0;
    return 0x100 | (uint32_t)rate << 4 | (uint32_t)channels;
}

bool rewind(Frames& f) {
    f.len = f.pos = 0;
    f.end = f.failed = false;
    f.skipped = 0;
    return sceIoLseek(f.fd, 0, SCE_SEEK_SET) == 0;
}

// The next frame's bytes, without its header, until the next call. False at
// the end (or, with f.failed, when the file can't be read). A frame counts
// when another like it, or the file's end, comes right after it: bytes between
// (a cut frame, a tag) are gone over.
bool nextFrame(Frames& f, const uint8_t*& data, int& size) {
    for (;;) {
        if (!f.end && f.len - f.pos < kLongest + 4) {
            f.len -= f.pos;
            sceClibMemmove(f.buf, f.buf + f.pos, f.len);
            f.pos = 0;
            while (!f.end && f.cap - f.len >= kPiece) {
                const int got = sceIoRead(f.fd, f.buf + f.len, (f.cap - f.len) / kPiece * kPiece);
                if (got < 0) {
                    f.failed = true;
                    return false;
                }
                f.end = got == 0;
                f.len += got;
            }
        }
        const int left = f.len - f.pos;
        if (left < 7) {
            f.skipped += left;
            f.pos = f.len;
            return false;
        }
        const uint8_t* p = f.buf + f.pos;
        const uint32_t key = headerKey(p);
        const int all = (p[3] & 3) << 11 | p[4] << 3 | p[5] >> 5, head = p[1] & 1 ? 7 : 9;
        // (p[6] & 3: more than one AAC frame behind one header, which YouTube never does)
        if (key && (!f.key || key == f.key) && all > head && !(p[6] & 3) && all <= left &&
            (left - all < 4 ? f.end : headerKey(p + all) == key)) {
            f.key = key;
            f.pos += all;
            data = p + head;
            size = all - head;
            return true;
        }
        f.pos++;
        f.skipped++;
    }
}

// ── Writing the file ───────────────────────────────────────────────────────
struct Out {
    SceUID fd;
    uint8_t* buf;
    int cap, n;
    uint32_t written;
    bool failed;
};

void flush(Out& o) {
    if (o.n && !o.failed && sceIoWrite(o.fd, o.buf, o.n) != o.n) o.failed = true;
    o.n = 0;
}
void bytes(Out& o, const void* p, int n) {
    const uint8_t* s = (const uint8_t*)p;
    o.written += n;
    while (n > 0 && !o.failed) {
        const int part = n < o.cap - o.n ? n : o.cap - o.n;
        sceClibMemcpy(o.buf + o.n, s, part);
        o.n += part;
        s += part;
        n -= part;
        if (o.n == o.cap) flush(o);
    }
}
void u32(Out& o, uint32_t v) {
    const uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    bytes(o, b, 4);
}
void zeros(Out& o, int words) {
    while (words-- > 0) u32(o, 0);
}
void box(Out& o, uint32_t size, const char* type) {
    u32(o, size);
    bytes(o, type, 4);
}
void matrix(Out& o) {  // the picture as it is; every movie and track has one
    const uint32_t m[9] = {0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000};
    for (int i = 0; i < 9; i++) u32(o, m[i]);
}
void handler(Out& o, const char* type, const char* maker) {
    box(o, 33, "hdlr");
    zeros(o, 2);
    bytes(o, type, 4);
    bytes(o, maker, 4);
    zeros(o, 2);
    bytes(o, "", 1);
}

int length(const char* s) { return (int)sceClibStrnlen(s, 1024); }
uint32_t tagSize(const char* s) { return *s ? 24 + length(s) : 0; }
void tag(Out& o, const char* type, const char* s) {
    if (!*s) return;
    const int n = length(s);
    box(o, 24 + n, type);
    box(o, 16 + n, "data");
    u32(o, 1);  // UTF-8
    u32(o, 0);
    bytes(o, s, n);
}

// A file's date in seconds since 1904, as MP4 counts them.
uint32_t since1904(const SceDateTime& d) {
    if (d.year < 1970 || d.year > 2039 || d.month < 1 || d.month > 12) return 0;
    const int y = d.month > 2 ? d.year : d.year - 1, m = d.month > 2 ? d.month - 3 : d.month + 9;
    const int days = y * 365 + y / 4 - y / 100 + y / 400 + (m * 153 + 2) / 5 + d.day - 1 - 695361;
    return (uint32_t)days * 86400u + d.hour * 3600u + d.minute * 60u + d.second;
}

// The JPEG at path: open, its size in size; -1 when it isn't one.
SceUID openCover(const char* path, uint32_t& size) {
    size = 0;
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return -1;
    uint8_t h[3];
    const SceOff n = sceIoLseek(fd, 0, SCE_SEEK_END);
    if (n > 100 && n <= (SceOff)kMaxCover && sceIoLseek(fd, 0, SCE_SEEK_SET) == 0 && sceIoRead(fd, h, 3) == 3 &&
        h[0] == 0xFF && h[1] == 0xD8 && h[2] == 0xFF && sceIoLseek(fd, 0, SCE_SEEK_SET) == 0) {
        size = (uint32_t)n;
        return fd;
    }
    sceIoClose(fd);
    return -1;
}

M4aResult make(Frames& f, SceUID coverFd, uint32_t created, const M4aTags& tags, const char* path, uint8_t* work,
               bool fast, M4aInfo& info) {
    const int in = fast ? kInFast : kIn, outCap = fast ? kOutFast : kOut;
    uint32_t* const at = (uint32_t*)(work + in + outCap);
    uint16_t* const sizes = fast ? (uint16_t*)(at + kChunks) : NULL;
    // First: how many frames, how much sound, and where each chunk of them starts.
    const uint8_t* data;
    int size;
    uint32_t total = 0, longest = 0;
    while (nextFrame(f, data, size)) {
        if (sizes && info.frames < (uint32_t)kSizes) sizes[info.frames] = (uint16_t)size;
        info.frames++;
        total += size;
        if ((uint32_t)size > longest) longest = size;
        if (info.frames > kMaxFrames || total > 0x7FFFFFFF) return M4A_NOT_AAC;
    }
    info.skipped = f.skipped;
    if (f.failed) return M4A_FILE;
    // (a few frames, or more bytes outside them than an eighth: some other file)
    if (info.frames < 10 || f.skipped > total / 8) return M4A_NOT_AAC;
    const uint32_t rateIndex = f.key >> 4 & 15, channels = f.key & 15, rate = kRates[rateIndex];
    const uint32_t samples = info.frames * 1024;
    info.rate = rate;
    info.channels = channels;
    info.seconds = samples / rate;
    const uint32_t bits = (uint32_t)((uint64_t)total * 8 * rate / samples);

    // About a second of sound in each chunk, more when that would be too many.
    uint32_t inChunk = (rate + 1023) / 1024;
    if (inChunk * kChunks < info.frames) inChunk = (info.frames + kChunks - 1) / kChunks;
    if (inChunk > info.frames) inChunk = info.frames;
    const uint32_t chunks = (info.frames + inChunk - 1) / inChunk, inLast = info.frames - (chunks - 1) * inChunk;
    const uint32_t runs = inLast == inChunk ? 1 : 2;

    const uint32_t esds = 51, mp4a = 36 + esds, stsd = 16 + mp4a, stts = 24, stsc = 16 + 12 * runs;
    const uint32_t stsz = 20 + 4 * info.frames, stco = 16 + 4 * chunks;
    const uint32_t stbl = 8 + stsd + stts + stsc + stsz + stco, minf = 8 + 16 + 36 + stbl, mdia = 8 + 32 + 33 + minf;
    const uint32_t trak = 8 + 92 + mdia;
    const uint32_t ilst = 8 + tagSize(tags.title) + tagSize(tags.artist) + tagSize(tags.album) +
                          (info.cover ? 24 + info.cover : 0);
    const uint32_t meta = 12 + 33 + ilst, udta = 8 + meta, moov = 8 + 108 + trak + udta;
    const uint32_t soundAt = 32 + moov + 8;

    const bool kept = sizes && info.frames <= (uint32_t)kSizes;
    Out o = {-1, work + in, outCap, 0, 0, false};
    o.fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (o.fd < 0) return M4A_FILE;

    box(o, 32, "ftyp");
    bytes(o, "M4A \0\0\0\0M4A mp42isom\0\0\0\0", 24);
    box(o, moov, "moov");
    box(o, 108, "mvhd");
    u32(o, 0);
    u32(o, created), u32(o, created);
    u32(o, rate), u32(o, samples);
    u32(o, 0x10000);  // speed 1
    u32(o, 0x1000000);  // full volume
    zeros(o, 2);
    matrix(o);
    zeros(o, 6);
    u32(o, 2);  // the next track's number
    box(o, trak, "trak");
    box(o, 92, "tkhd");
    u32(o, 7);  // on, and in the movie
    u32(o, created), u32(o, created);
    u32(o, 1);  // track 1
    u32(o, 0);
    u32(o, samples);
    zeros(o, 3);
    u32(o, 0x1000000);
    matrix(o);
    zeros(o, 2);
    box(o, mdia, "mdia");
    box(o, 32, "mdhd");
    u32(o, 0);
    u32(o, created), u32(o, created);
    u32(o, rate), u32(o, samples);
    u32(o, 0x55C40000);  // no language given
    handler(o, "soun", "\0\0\0\0");
    box(o, minf, "minf");
    box(o, 16, "smhd");
    zeros(o, 2);
    box(o, 36, "dinf");
    box(o, 28, "dref");
    u32(o, 0);
    u32(o, 1);
    box(o, 12, "url ");
    u32(o, 1);  // in this file
    box(o, stbl, "stbl");
    box(o, stsd, "stsd");
    u32(o, 0);
    u32(o, 1);
    box(o, mp4a, "mp4a");
    u32(o, 0);
    u32(o, 1);
    zeros(o, 2);
    u32(o, channels << 16 | 16);
    u32(o, 0);
    u32(o, rate << 16);
    box(o, esds, "esds");
    u32(o, 0);
    // The stream, its decoder (0x40: AAC; 0x15: sound) and the decoder's own
    // two bytes, the lengths in four bytes as iTunes writes them.
    const uint32_t most = longest * 8 * rate / 1024;
    const uint8_t es[13] = {3, 0x80, 0x80, 0x80, 34, 0, 0, 0, 4, 0x80, 0x80, 0x80, 20};
    bytes(o, es, 13);
    const uint8_t decoder[5] = {0x40, 0x15, 0, (uint8_t)(longest >> 8), (uint8_t)longest};
    bytes(o, decoder, 5);
    u32(o, most), u32(o, bits);
    const uint32_t config = 2 << 11 | rateIndex << 7 | channels << 3;
    const uint8_t rest[13] = {5, 0x80, 0x80, 0x80, 2, (uint8_t)(config >> 8), (uint8_t)config, 6, 0x80, 0x80, 0x80, 1, 2};
    bytes(o, rest, 13);
    box(o, stts, "stts");
    u32(o, 0);
    u32(o, 1);
    u32(o, info.frames), u32(o, 1024);
    box(o, stsc, "stsc");
    u32(o, 0);
    u32(o, runs);
    u32(o, 1), u32(o, inChunk), u32(o, 1);
    if (runs == 2) u32(o, chunks), u32(o, inLast), u32(o, 1);
    box(o, stsz, "stsz");
    u32(o, 0);
    u32(o, 0);
    u32(o, info.frames);
    // Second: every frame's size, and where each chunk starts.
    uint32_t n = 0, sum = 0;
    bool same = kept || rewind(f);
    while (same && !o.failed && (kept ? n < info.frames : nextFrame(f, data, size))) {
        if (n == info.frames) {
            same = false;
            break;
        }
        if (kept) size = sizes[n];
        if (n % inChunk == 0) at[n / inChunk] = soundAt + sum;
        u32(o, size);
        n++;
        sum += size;
    }
    // (the file changed meanwhile, or can't be read any more)
    same = same && !f.failed && n == info.frames && sum == total;
    if (same) {
        box(o, stco, "stco");
        u32(o, 0);
        u32(o, chunks);
        for (uint32_t i = 0; i < chunks; i++) u32(o, at[i]);
        box(o, udta, "udta");
        box(o, meta, "meta");
        u32(o, 0);
        handler(o, "mdir", "appl");
        box(o, ilst, "ilst");
        tag(o, "\xA9nam", tags.title);
        tag(o, "\xA9" "ART", tags.artist);
        tag(o, "\xA9" "alb", tags.album);
        if (info.cover) {
            box(o, 24 + info.cover, "covr");
            box(o, 16 + info.cover, "data");
            u32(o, 13);  // a JPEG
            u32(o, 0);
            for (uint32_t left = info.cover; left && same;) {  // (at's part is free again)
                const int part = left < (uint32_t)kChunks * 4 ? (int)left : kChunks * 4;
                same = sceIoRead(coverFd, at, part) == part;
                bytes(o, at, part);
                left -= part;
            }
        }
        box(o, 8 + total, "mdat");
        same = same && o.written == soundAt && rewind(f);
    }
    // Third: the sound.
    n = sum = 0;
    while (same && !o.failed && nextFrame(f, data, size)) {
        sum += size;
        if (sum > total) break;
        if (kept) same = n < info.frames && sizes[n] == size;  // (or the file changed meanwhile)
        n++;
        bytes(o, data, size);
    }
    flush(o);
    const bool closed = sceIoClose(o.fd) >= 0;
    info.size = soundAt + total;
    return same && closed && !o.failed && !f.failed && sum == total ? M4A_DONE : M4A_FILE;
}

}  // namespace

M4aResult makeM4a(const char* aac, const char* cover, const M4aTags& tags, const char* out, uint8_t* work,
                  int workSize, M4aInfo* info) {
    sceClibMemset(info, 0, sizeof(*info));
    Frames f;
    sceClibMemset(&f, 0, sizeof(f));
    f.fd = sceIoOpen(aac, SCE_O_RDONLY, 0);
    if (f.fd < 0) return M4A_FILE;
    const bool fast = workSize >= M4A_WORK_FAST;
    f.buf = work;
    f.cap = fast ? kInFast : kIn;
    SceIoStat st;
    sceClibMemset(&st, 0, sizeof(st));
    sceIoGetstat(aac, &st);
    const SceUID coverFd = openCover(cover, info->cover);
    const M4aResult r = make(f, coverFd, since1904(st.st_mtime), tags, out, work, fast, *info);
    if (coverFd >= 0) sceIoClose(coverFd);
    sceIoClose(f.fd);
    return r;
}
