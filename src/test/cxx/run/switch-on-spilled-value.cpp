/* A switch on a value that has only a slot: the selector's reload is read by every compare, or by
   the bound check and the table's jump, so no one of them may read the slot instead */
using u = unsigned long long;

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

[[gnu::noinline]] static u ext(u x)
{
    asm volatile("" : : : "memory");
    return x + 1;
}

/* the table form: the bound check and the jump both read the selector */
[[gnu::noinline]] static u dense(const u *p)
{
    u a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6],
      h = p[7], i = p[8], s = p[9], j = p[10], k = p[11], l = p[12], m = p[13];
    u r = ext(a);
    for (u q = 0; q < 3; q++) {
        a += b;
        b ^= c;
        c += d;
        d ^= e;
        e += f;
        f ^= g;
        g += h;
        h ^= i;
        i += j;
        j ^= k;
        k += l;
        l ^= m;
        m += q;
        switch (s) {
        case 0:
            r += b;
            break;
        case 1:
            r *= c;
            break;
        case 2:
            r ^= d;
            break;
        case 3:
            r -= e;
            break;
        case 4:
            r += f * 3;
            break;
        case 5:
            r = g;
            break;
        default:
            r = h;
        }
    }
    return r + a + b * 2 + c * 3 + d * 5 + e * 7 + f * 11 + g * 13 + h * 17 +
           i * 19 + j * 23 + k * 29 + l * 31 + m * 37;
}

int main()
{
    u table[14] = {3, 5, 7, 11, 13, 17, 19, 23, 29, 2, 31, 37, 41, 43};

    if (dense(table) != 14418)
        return 2;
    table[9] = 4;
    if (dense(table) != 14598)
        return 3;
    u values[16], hash = 0;

    for (u s = 0; s < 60; s++) {
        for (u i = 0; i < 16; i++)
            values[i] = (i * 7 + s) % 9;
        values[10] = s;
        hash = hash * 31 + f(values, 5);
    }
    return hash != 1226075855153567527ull;
}
