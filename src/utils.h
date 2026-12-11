#ifndef UTILS_H
#define UTILS_H 1

// Clamp v between lo and hi
static inline int iclamp(int v, int lo, int hi) {
    if(v < lo)
        return lo;
    if(v > hi)
        return hi;
    return v;
}

static inline const char* digit_to_glyph(int v) {
    static const char* d[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    return (v >= 0 && v <= 9) ? d[v] : "?";
}

#endif // !UTILS_H
