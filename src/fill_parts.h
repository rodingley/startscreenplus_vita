#pragma once

// The notification panel's background in parts, one a notification: the line between two is
// Sony's own, in the outline's colour over the wallpaper, as Sony's rows have it (each its
// 68 px of background, then 2 px of line) and as the outline is. A clear outline leaves the
// wallpaper there. All from the top inside the panel's border. No system calls: tests/slots.

const int kFillParts = 3;  // three rows are 208 high: no more than two lines between, away from the ends
struct FillPart {
    float top, high;
};
const float kFillLine = 2;
// The first and the last part are Sony's box with two round corners, no lower than half a row
// (34, as with one row). A line on its way past an end as the list moves closes up to that.
const float kFillEnd = 34, kFillFade = 10;

inline float fillGap(float line, float high) {
    const float under = high - line - kFillLine, d = line < under ? line : under;
    return d <= kFillEnd ? 0 : d >= kFillEnd + kFillFade ? kFillLine : kFillLine * (d - kFillEnd) / kFillFade;
}

// lines: how far down each one is, going down. How many parts; one alone is given in two
// halves, as it has round corners at both its ends.
inline int fillParts(const float* lines, int count, float high, FillPart* parts) {
    int n = 0;
    float from = 0;
    for (int i = 0; i < count && n < kFillParts - 1; i++) {
        const float gap = fillGap(lines[i], high), at = lines[i] + (kFillLine - gap) / 2;
        if (gap <= 0 || at - from < kFillEnd) continue;
        parts[n].top = from;
        parts[n++].high = at - from;
        from = at + gap;
    }
    if (!n) {
        parts[0].top = 0;
        parts[0].high = from = high / 2;
        n = 1;
    }
    parts[n].top = from;
    parts[n].high = high - from;
    return n + 1;
}
