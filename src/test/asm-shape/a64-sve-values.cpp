/* SVE values in the registers of AAPCS64's variant for them: z0-z7 and p0-p3, the result in z0 or p0; a function
 * of one keeps z8-z23 and p4-p15 where it calls one that does not, and only there, and makes no sibling call.  Its
 * symbol says so (.variant_pcs), which ld.so asks.  (.inst: str and ldr of a z or p register at [x16].)
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: _Z6secondu12__SVUint32_tS_u10__SVBool_t: (?!(.*\n)*?\t\.inst\t0xe5800204\n)(.*\n)*?\t\.inst\t0xe5804200\n(.*\n)*?\t\.inst\t0xe5804201\n(.*\n)*?\t\.inst\t0xe5800200\n(.*\n)*?\t\.inst\t0x85804200\n(.*\n)*?\tret\n
 * MATCH: _Z4bothu12__SVUint32_tu10__SVBool_t: (?!(.*\n)*?\t\.inst\t0xe5800204\n)(.*\n)*?\t\.inst\t0x8580\w+\n(.*\n)*?\t\.inst\t0x8580\w+\n(.*\n)*?\tbl\t_Z5otheru12__SVUint32_tu10__SVBool_t\n(.*\n)*?\t\.inst\t0xe5800200\n
 * MATCH: _Z5keepsu10__SVBool_t: (.*\n)*?\t\.inst\t0xe5800204\n(.*\n)*?\t\.inst\t0xe5810e0f\n\t\.inst\t0xe5804a08\n(.*\n)*?\t\.inst\t0xe5824617\n(.*\n)*?\tbl\t_Z8ordinaryv\n(.*\n)*?\t\.inst\t0x85800204\n(.*\n)*?\t\.inst\t0x85824617\n(.*\n)*?\tret\n
 * MATCH: _Z5bytesv: (.*\n)*?\s*cntb x0, #31\n
 * MATCH: _Z4someu10__SVBool_tPKj: (.*\n)*?\s*ld1w \{z31\.s\}, p0/z, \[x\d+\]\n(.*\n)*?\s*cmpeq p0\.s, p0/z, z30\.s, z31\.s\n(.*\n)*?\s*brkb p0\.b, p0/z, p1\.b\n(.*\n)*?\s*cntp x0, p0, p1\.s\n
 */
#define SVE __attribute__((target("sve")))
void ordinary();
SVE __SVBool_t other(__SVUint32_t, __SVBool_t);
SVE __SVUint32_t second(__SVUint32_t, __SVUint32_t b, __SVBool_t)
{
    return b;
}
SVE __SVBool_t both(__SVUint32_t a, __SVBool_t p)
{
    return other(a, p);
}
SVE void keeps(__SVBool_t)
{
    ordinary();
}
SVE unsigned long bytes()
{
    return __builtin_sve_svcntb_pat(31);
}
SVE unsigned long some(__SVBool_t p, const unsigned *from)
{
    __SVUint32_t v = __builtin_sve_svld1_u32(p, from);
    __SVBool_t found = __builtin_sve_svcmpeq_n_u32(p, v, 7);
    return __builtin_sve_svcntp_b32(p, __builtin_sve_svbrkb_b_z(p, found));
}
