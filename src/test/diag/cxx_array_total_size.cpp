// [dcl.array], [implimits]: the whole array is too large to size, though
// each bound alone is not
typedef int big[1L << 40][1L << 40];
char ok[1L << 40][1L << 20];
