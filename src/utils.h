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

#endif // !UTILS_H
