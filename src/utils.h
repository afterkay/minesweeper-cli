#ifndef UTILS_H
#define UTILS_H 1

// Clamp v between lo and hi
static inline int iclamp(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

#endif // !UTILS_H
