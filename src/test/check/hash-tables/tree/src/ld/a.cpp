/* i = (i + 1) & mask in a comment */
const char *text = "i = (i + 1) & mask";
unsigned find(unsigned hash)
{
    unsigned i = hash & mask;
    while (slots[i])
        i = (i + 1) & mask;
    for (unsigned at_2 = 0; t[at_2]; at_2 = (at_2 + 1) &
                                            (count - 1))
        ;
    i = (j + 1) & mask;
    i = (i + 1) && mask;
    i = (i + 15) & ~15;
    i = (i + 1) & ~1;
    next = (next + 1) % count;
    return chains[name_hash & mask] + chains[ h >> 4 ] + digits[h & 15] +
           chains[height & mask];
}
