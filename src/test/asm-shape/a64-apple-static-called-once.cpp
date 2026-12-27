/* [impl.clang] a static function whose only use is one call is inlined
 * whatever its size (clang's last-call-to-static bonus); the one use is
 * found in the directly built functions' VIR (codegen_function_once_flags).
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: __Z3runv: ^(?:(?!\tbl?\t)(?:.|\n))*$
 */
extern int sink[64];

static void large()
{
    sink[0] = sink[3] * 3 + sink[1];
    sink[1] = sink[10] * 4 + sink[6];
    sink[2] = sink[17] * 5 + sink[11];
    sink[3] = sink[24] * 6 + sink[16];
    sink[4] = sink[31] * 7 + sink[21];
    sink[5] = sink[38] * 8 + sink[26];
    sink[6] = sink[45] * 9 + sink[31];
    sink[7] = sink[52] * 10 + sink[36];
    sink[8] = sink[59] * 11 + sink[41];
    sink[9] = sink[2] * 12 + sink[46];
    sink[10] = sink[9] * 13 + sink[51];
    sink[11] = sink[16] * 14 + sink[56];
    sink[12] = sink[23] * 15 + sink[61];
    sink[13] = sink[30] * 16 + sink[2];
    sink[14] = sink[37] * 17 + sink[7];
    sink[15] = sink[44] * 18 + sink[12];
    sink[16] = sink[51] * 19 + sink[17];
    sink[17] = sink[58] * 20 + sink[22];
    sink[18] = sink[1] * 21 + sink[27];
    sink[19] = sink[8] * 22 + sink[32];
    sink[20] = sink[15] * 23 + sink[37];
    sink[21] = sink[22] * 24 + sink[42];
    sink[22] = sink[29] * 25 + sink[47];
    sink[23] = sink[36] * 26 + sink[52];
    sink[24] = sink[43] * 27 + sink[57];
    sink[25] = sink[50] * 28 + sink[62];
    sink[26] = sink[57] * 29 + sink[3];
    sink[27] = sink[0] * 30 + sink[8];
    sink[28] = sink[7] * 31 + sink[13];
    sink[29] = sink[14] * 32 + sink[18];
    sink[30] = sink[21] * 33 + sink[23];
    sink[31] = sink[28] * 34 + sink[28];
    sink[32] = sink[35] * 35 + sink[33];
    sink[33] = sink[42] * 36 + sink[38];
    sink[34] = sink[49] * 37 + sink[43];
    sink[35] = sink[56] * 38 + sink[48];
    sink[36] = sink[63] * 39 + sink[53];
    sink[37] = sink[6] * 40 + sink[58];
    sink[38] = sink[13] * 41 + sink[63];
    sink[39] = sink[20] * 42 + sink[4];
    sink[40] = sink[27] * 43 + sink[9];
    sink[41] = sink[34] * 44 + sink[14];
    sink[42] = sink[41] * 45 + sink[19];
    sink[43] = sink[48] * 46 + sink[24];
    sink[44] = sink[55] * 47 + sink[29];
    sink[45] = sink[62] * 48 + sink[34];
    sink[46] = sink[5] * 49 + sink[39];
    sink[47] = sink[12] * 50 + sink[44];
}

void run()
{
    large();
}
