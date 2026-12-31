#include "shared.h"
NONE long Both::name(long a, short b) { return f * 1000 + own * 100 + a * 10 + b; }
NONE long Both::other(long a, char b) { return s * 1000 + own * 100 + a * 10 + b; }
NONE long Both::plain(long a, long b) const { return own * 100 + a * 10 + b; }
NONE long added(long a, long b) { return a * 10 + b; }
