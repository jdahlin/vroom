/* An integer of #if with a suffix it cannot have, or no digits after 0x or 0b */
#if 0x
#endif
#if 1ulul
#endif
#if 1lul
#endif
#if 1lL
#endif
#if 1z
#endif
#if 1wB
#endif
#if 0o
#endif
#if 0o18
#endif
#if 1wb && 1uwb && 1WBu && 0o17 == 15 && 0O7
int bit_precise;
#endif
#if 1ull && 1LLU && 0x10u && 0b1 && 07l
int accepted;
#endif
