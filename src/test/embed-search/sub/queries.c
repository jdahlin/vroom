#if __has_embed("fallback.bin") == 1
1
#else
#error wrong embed query
#endif
#if __has_embed(__FILE__) == 1
1
#else
#error wrong embed query
#endif
#if __has_embed("empty.bin") == 2
2
#else
#error wrong embed query
#endif
#if __has_embed(<root-only.bin>) == 0
0
#else
#error wrong embed query
#endif
#if __has_embed("include.bin") == 0
0
#else
#error wrong embed query
#endif
#if __has_embed(<include.bin>) == 0
0
#else
#error wrong embed query
#endif
