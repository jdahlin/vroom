/* A switch that chooses numbers reads a table, which is in COFF's read-only
 * section.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: chosen: \t\.section\t\.rdata,"dr"\n\t\.p2align\t3\n[^\n]*:\n\t\.long\t0x
 */
int chosen(int k)
{
    switch (k) {
    case 0: return 17;
    case 1: return 4;
    case 2: return 99;
    case 3: return 23;
    case 4: return 1000;
    case 5: return 7;
    case 6: return 351;
    case 7: return 12;
    }
    return 0;
}
