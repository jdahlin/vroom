/* An integer of #if with a suffix it cannot have, or no digits after 0x or 0b */
#if 0x
#endif
#if 1ulul
#endif
#if 1lul
#endif
#if 1lL
#endif
#if 1ull && 1LLU && 0x10u && 0b1 && 07l
int accepted;
#endif
