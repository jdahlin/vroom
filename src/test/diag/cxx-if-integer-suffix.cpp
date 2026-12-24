/* diag-flags: -std=c++20 */
/* An integer of #if with C++23's size_t suffix, clang's _BitInt one, and those C++ has not */
#if 1z && 1uz && 1ZU && 1__wb && 0o17 == 15
int accepted;
#endif
#if 1wb
#endif
#if 1lz
#endif
#if 1zz
#endif
