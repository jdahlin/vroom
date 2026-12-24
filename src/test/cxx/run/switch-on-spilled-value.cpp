/* A switch on a value that has only a slot: the selector's reload is read by every compare, or by
   the bound check and the table's jump, so no one of them may read the slot instead */
using u = unsigned long;

[[gnu::noinline]] static u f(const u *p, int n)
{
    u v0 = p[0], v1 = p[1], v2 = p[2], v3 = p[3], v4 = p[4], v5 = p[5],
      v6 = p[6], v7 = p[7], v8 = p[8], v9 = p[9], v10 = p[10], v11 = p[11],
      v12 = p[12], v13 = p[13], v14 = p[14], v15 = p[15];
    u r = 0;
    for (int q = 0; q < n; q++) {
        switch (v10) {
        case 0:
            r ^= v1;
            v11 += r;
            break;
        case 1:
            r -= v1;
            v5 += r;
            break;
        case 2:
            r ^= v6;
            v11 += r;
            break;
        case 3:
            r -= v11;
            v8 += r;
            break;
        default:
            r += 7;
        }
        v2 += r + q;
        v11 -= r + q;
        v15 -= r + q;
        v1 += r + q;
        v7 += r + q;
        v14 += r + q;
        v5 += r + q;
        v3 -= r + q;
        v0 += r + q;
        v6 += r + q;
        v13 ^= r + q;
        v8 ^= r + q;
        v4 += r + q;
        v12 -= r + q;
        v9 += r + q;
    }
    return r + 1 * v0 + 2 * v1 + 3 * v2 + 4 * v3 + 5 * v4 + 6 * v5 + 7 * v6 +
           8 * v7 + 9 * v8 + 10 * v9 + 11 * v10 + 12 * v11 + 13 * v12 +
           14 * v13 + 15 * v14 + 16 * v15;
}

int main()
{
    u values[16], hash = 0;

    for (u s = 0; s < 60; s++) {
        for (u i = 0; i < 16; i++)
            values[i] = (i * 7 + s) % 9;
        values[10] = s;
        hash = hash * 31 + f(values, 5);
    }
    return hash != 1226075855153567527ul;
}
