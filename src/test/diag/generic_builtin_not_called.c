int f(void) { return _Generic(1, int: __builtin_bswap32) != 0; }
