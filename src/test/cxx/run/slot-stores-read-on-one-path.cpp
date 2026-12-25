/* Stores to a local that only some paths read (unread-stores): each reader finds what was stored
   last on its way, whole or in parts. */
struct Parts {
    union {
        char none;
        int word[4];
        long long wide[2];
    };
    bool has;
};

[[gnu::noinline]] static long long read_later(int way, int rounds, const int *in)
{
    Parts p;
    p.has = false;
    p.none = 1;
    long long sum = 0;
    for (int i = 0; i < rounds; i++) {
        switch ((way >> (2 * i)) & 3) {
        case 0:
            p.none = static_cast<char>(in[i]);
            p.has = false;
            break;
        case 1:
            for (int k = 0; k < 4; k++)
                p.word[k] = in[i] + k;
            p.has = true;
            break;
        case 2:
            if (p.has)
                sum = sum * 31 + p.word[i & 3];
            p.word[1] = 5;
            break;
        case 3:
            if (p.has)
                sum = sum * 31 + (p.wide[0] ^ p.wide[1]);
            p.has = i & 1;
            break;
        }
    }
    if (p.has)
        return sum + p.word[1] * 3;
    return sum;
}

/* the same with every access made */
[[gnu::noinline]] static long long read_each(int way, int rounds, const int *in)
{
    volatile int word[4] = {};
    volatile bool has = false;
    long long sum = 0;
    for (int i = 0; i < rounds; i++) {
        switch ((way >> (2 * i)) & 3) {
        case 0:
            has = false;
            break;
        case 1:
            for (int k = 0; k < 4; k++)
                word[k] = in[i] + k;
            has = true;
            break;
        case 2:
            if (has)
                sum = sum * 31 + word[i & 3];
            word[1] = 5;
            break;
        case 3:
            if (has) {
                const long long low = static_cast<unsigned>(word[0]) | static_cast<long long>(word[1]) << 32;
                const long long high = static_cast<unsigned>(word[2]) | static_cast<long long>(word[3]) << 32;
                sum = sum * 31 + (low ^ high);
            }
            has = i & 1 && has;
            break;
        }
    }
    if (has)
        return sum + word[1] * 3;
    return sum;
}

int main()
{
    const int in[] = {3, 100, 7000, -9, 12};
    for (int way = 0; way < 1024; way++) {
        /* (a value nobody stored is not asked for) */
        bool has = false, sane = true;
        for (int i = 0; i < 5; i++) {
            const int step = (way >> (2 * i)) & 3;
            if (step == 3 && (i & 1) && !has)
                sane = false;
            has = step == 1 || (has && step == 2) || (has && step == 3 && (i & 1));
        }
        if (sane && read_later(way, 5, in) != read_each(way, 5, in))
            return 1;
    }
    return 0;
}
