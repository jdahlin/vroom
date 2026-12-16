/* SVE/SVE2 instructions (#included by enc.c before a64_asm): the forms
 * clang generates.  k_sve() returns 1 when the mnemonic/operands are not
 * an SVE form it knows, so a64_asm goes on with its tables. */

int a64_svepat(const char *s, size_t n)
{
	static const struct { const char *n; uint8_t v; } t[] = {
		{ .n="pow2", .v=0 }, { .n="vl1", .v=1 }, { .n="vl2", .v=2 }, { .n="vl3", .v=3 }, { .n="vl4", .v=4 }, { .n="vl5", .v=5 },
		{ .n="vl6", .v=6 }, { .n="vl7", .v=7 }, { .n="vl8", .v=8 }, { .n="vl16", .v=9 }, { .n="vl32", .v=10 }, { .n="vl64", .v=11 },
		{ .n="vl128", .v=12 }, { .n="vl256", .v=13 }, { .n="mul4", .v=29 }, { .n="mul3", .v=30 }, { .n="all", .v=31 },
	};
	if (n < 3 || n > 5) return -1;
	char c0 = static_cast<char>(s[0] | 32);
	if (c0 != 'v' && c0 != 'p' && c0 != 'm' && c0 != 'a') return -1;
	for (const auto &e : t)
		if (strlen(e.n) == n && !strncasecmp(s, e.n, n)) return e.v;
	return -1;
}

static int sz_(const A64Op *o) { if (o->arr >= A64Elb && o->arr <= A64Elq) {
return static_cast<int>(o->arr - A64Elb);
} 
return -1;
}
static int isz(const A64Op *o) { return o->kind == A64oReg && o->cls == A64Z && o->arr; }	/* Zn.T */
static int iszb(const A64Op *o) { return o->kind == A64oReg && o->cls == A64Z && !o->arr; }	/* Zn */
static int isp(const A64Op *o) { return o->kind == A64oReg && o->cls == A64P && o->arr; }	/* Pn.T */
static int ispg(const A64Op *o, int q) { return o->kind == A64oReg && o->cls == A64P && !o->arr && o->pq == q; }	/* Pg[/z|/m] */
static int zsame(const A64Op *a, const A64Op *b) { return a->arr == b->arr; }

/* shift immediates: tsz:imm3 as a 7-bit value */
static int sh7(int esz, int64_t sh, int right, unsigned *v)
{
	int es = 8 << esz;
	if (right ? (sh < 1 || sh > es) : (sh < 0 || sh >= es)) return -1;
	unsigned int selected{};
if (right) {
selected = static_cast<unsigned int>(2 * es - sh);
} else {
selected = static_cast<unsigned int>(es + sh);
}
*v = selected;
	return 0;
}

/* element-replicated bitmask immediate -> N:immr:imms */
static int sve_logimm(int esz, int64_t v)
{
	int es = 8 << esz;
	auto x = static_cast<uint64_t>(v);
	if (es < 64) {
		uint64_t m = (1ull << es) - 1, hi = x & ~m;
		if (hi && hi != (~0ull & ~m)) return -1;	/* must fit the element (or be its sign extension) */
		x &= m;
		for (int w = es; w < 64; w *= 2) x |= x << w;
	}
	return a64_logimm(x, 1);
}

/* dup/cpy immediate: imm8 with optional lsl #8 -> sh<<8 | imm8, else -1 */
static int sve_dupimm(int esz, int64_t v, const A64Op *shop)
{
	int es = 8 << esz;
	if (shop) {
		if (shop->shift != A64Lsl || (shop->imm != 0 && shop->imm != 8) || (shop->imm == 8 && esz == 0)) return -1;
		if (v < -128 || v > 255) return -1;
		int selected{};
if (shop->imm) {
selected = 0x100;
} else {
selected = 0;
}
return selected | static_cast<int>(v & 0xff);
	}
	if (es < 64) {
		int64_t lim = 1ll << es;
		if (v >= lim || v < -lim / 2) return -1;
		if (v >= lim / 2) v -= lim;
	}
	if (esz == 0) {
if (v >= -128 && v <= 255) {
return static_cast<int>(v & 0xff);
} 
return -1;

}
	if (v >= -128 && v <= 127) return static_cast<int>(v & 0xff);
	if (!(v & 0xff) && v >= -32768 && v <= 32512) return 0x100 | static_cast<int>((v >> 8) & 0xff);
	return -1;
}

/* add/sub immediate: unsigned imm8 with optional lsl #8 */
static int sve_addimm(int esz, int64_t v, const A64Op *shop)
{
	if (shop) {
		if (shop->shift != A64Lsl || (shop->imm != 0 && shop->imm != 8) || (shop->imm == 8 && esz == 0)) return -1;
		if (v < 0 || v > 255) return -1;
		int selected{};
if (shop->imm) {
selected = 0x100;
} else {
selected = 0;
}
return selected | static_cast<int>(v);
	}
	if (v >= 0 && v <= 255) return static_cast<int>(v);
	if (esz && !(v & 0xff) && v > 0 && v <= 65280) return 0x100 | static_cast<int>(v >> 8);
	return -1;
}

static int fimmv(const A64Op *o, double *d)
{
	if (o->kind == A64oFimm) { *d = o->fimm; return 1; }
	if (o->kind == A64oImm && !o->hassym && !o->mod) { *d = static_cast<double>(o->imm); return 1; }
	return 0;
}

struct SveOp { const char *n; uint32_t b; };
static int sveop(const SveOp *t, size_t nt, const char *mn, size_t n, uint32_t *b)
{
	for (size_t i = 0; i < nt; i++) if (strlen(t[i].n) == n && !memcmp(t[i].n, mn, n)) { *b = t[i].b; return 1; }
	return 0;
}
#define SVEOP(t) sveop(t, std::size(t), mn, n, &b)

/* contiguous load dtype (msz, esz, signed) -> 4-bit dtype, -1 */
static int ld_dtype(int msz, int esz, int sgn)
{
	static const int8_t u[4][4] = { { 0, 1, 2, 3 }, { -1, 5, 6, 7 }, { -1, -1, 10, 11 }, { -1, -1, -1, 15 } };
	static const int8_t s[3][4] = { { -1, 14, 13, 12 }, { -1, -1, 9, 8 }, { -1, -1, -1, 4 } };
	if (esz < 0 || esz > 3) return -1;
	if (!sgn) return u[msz][esz];
	if (msz < 3) {
return s[msz][esz];
} 
return -1;

}

static int sve_ldst(Ctx *c, const char *mn, size_t n)
{
	const A64Op *o = c->op;
	int load = mn[0] == 'l', nr{}, sgn = 0, msz{}, rep = 0;
	const char *p = mn + 2;
	if (n < 4 || (mn[1] != 'd' && mn[1] != 't')) return 1;
	if (!(load ? mn[1] == 'd' : mn[1] == 't')) return 1;
	if (*p < '1' || *p > '4') return 1;
	nr = *p++ - '0';
	if (load && nr == 1 && *p == 'r') { rep = 1; p++; }
	if (load && *p == 's') { sgn = 1; p++; }
	switch (*p++) { case 'b': msz = 0; break; case 'h': msz = 1; break; case 'w': msz = 2; break; case 'd': msz = 3; break; default: return 1; }
	if (p != mn + n) return 1;
	if (c->n != 3 || o[0].kind != A64oList || o[0].cls != A64Z) return 1;
	if (o[0].nregs != nr || (load ? !ispg(&o[1], 1) : !ispg(&o[1], 0)) || o[2].kind != A64oMem) BADOPS;
	const A64Op *mm = &o[2];
	int esz = sz_(&o[0]);
	unsigned zt = R(&o[0]), pg = R(&o[1]), rn = mm->reg;
	if (mm->mode == A64mOff) {
		if (mm->hassym || mm->mod) BADOPS;
		int64_t im = mm->imm;
		if (rep) {
			int dt = ld_dtype(msz, esz, sgn);
			if (dt < 0 || mm->mulvl || im % (1 << msz) || im < 0 || im / (1 << msz) > 63) BADOPS;
			*c->out = 0x84408000u | static_cast<unsigned>(dt >> 2) << 23 | static_cast<unsigned>(im >> msz) << 16 | static_cast<unsigned>(dt & 3) << 13 | pg << 10 | rn << 5 | zt;
			return 0;
		}
		if (im && !mm->mulvl) BADOPS;
		if (im % nr || im / nr < -8 || im / nr > 7) BADOPS;
		unsigned i4 = static_cast<unsigned>(im / nr) & 15;
		if (nr == 1) {
			if (load) {
				int dt = ld_dtype(msz, esz, sgn);
				if (dt < 0) BADOPS;
				*c->out = 0xa400a000u | static_cast<unsigned>(dt) << 21 | i4 << 16 | pg << 10 | rn << 5 | zt;
			} else {
				if (esz < msz || esz > 3) BADOPS;
				*c->out = 0xe400e000u | static_cast<unsigned>(msz) << 23 | static_cast<unsigned>(esz) << 21 | i4 << 16 | pg << 10 | rn << 5 | zt;
			}
		} else {
			if (esz != msz || sgn) BADOPS;
			*c->out = (load ? 0xa400e000u : 0xe410e000u) | static_cast<unsigned>(msz) << 23 | static_cast<unsigned>(nr - 1) << 21 | i4 << 16 | pg << 10 | rn << 5 | zt;
		}
		return 0;
	}
	if (mm->mode != A64mReg || rep || mm->idxcls != A64X || mm->index == 31) BADOPS;
	if (msz ? !(mm->hasamt == 3 && mm->shift == A64Lsl && mm->imm == msz) : mm->hasamt != 0) BADOPS;
	unsigned rm = mm->index;
	if (nr == 1) {
		if (load) {
			int dt = ld_dtype(msz, esz, sgn);
			if (dt < 0) BADOPS;
			*c->out = 0xa4004000u | static_cast<unsigned>(dt) << 21 | rm << 16 | pg << 10 | rn << 5 | zt;
		} else {
			if (esz < msz || esz > 3) BADOPS;
			*c->out = 0xe4004000u | static_cast<unsigned>(msz) << 23 | static_cast<unsigned>(esz) << 21 | rm << 16 | pg << 10 | rn << 5 | zt;
		}
	} else {
		if (esz != msz || sgn) BADOPS;
		*c->out = (load ? 0xa400c000u : 0xe4006000u) | static_cast<unsigned>(msz) << 23 | static_cast<unsigned>(nr - 1) << 21 | rm << 16 | pg << 10 | rn << 5 | zt;
	}
	return 0;
}

#define OUT2(v) do { *c->out = (v); return 0; } while (0)
/* gathers/scatters, first-fault, non-fault, non-temporal, ld1rq, prf[bhwd]:
 * returns 1 when the mnemonic is none of these */
static int sve_ldst2(Ctx *c, const char *mn, size_t n)
{
	const A64Op *o = c->op;
	int load{}, ff = 0, nf = 0, nt = 0, rq = 0, sgn = 0, msz{};
	const char *p = mn;
	if (n >= 4 && !memcmp(mn, "prf", 3)) {
		if (mn[3] == 'b') {
msz = 0;
} else if (mn[3] == 'h') {
msz = 1;
} else if (mn[3] == 'w') {
msz = 2;
} else if (mn[3] == 'd') {
msz = 3;
} else {
msz = -1;
}
		if (n != 4 || msz < 0) return 1;
		if (c->n != 3 || o[0].kind != A64oName || !ispg(&o[1], 0) || o[2].kind != A64oMem || o[2].cls == A64Z) BADOPS;
		static const char *const ops[] = { "pldl1keep", "pldl1strm", "pldl2keep", "pldl2strm", "pldl3keep", "pldl3strm", nullptr, nullptr,
						   "pstl1keep", "pstl1strm", "pstl2keep", "pstl2strm", "pstl3keep", "pstl3strm" };
		unsigned op = 16;
		for (unsigned i = 0; i < 14; i++) if (ops[i] && strlen(ops[i]) == o[0].nlen && !strncasecmp(ops[i], o[0].name, o[0].nlen)) op = i;
		if (op == 16) BADOPS;
		const A64Op *mm = &o[2];
		unsigned f = R(&o[1]) << 10 | static_cast<unsigned>(mm->reg) << 5 | op;
		if (mm->mode == A64mOff) {
			if (mm->hassym || mm->mod || (mm->imm && !mm->mulvl) || mm->imm < -32 || mm->imm > 31) BADOPS;
			OUT2(0x85c00000u | ((unsigned)mm->imm & 0x3f) << 16 | (unsigned)msz << 13 | f);
		}
		if (mm->mode != A64mReg || mm->idxcls != A64X || mm->index == 31) BADOPS;
		if (msz ? !(mm->hasamt == 3 && mm->shift == A64Lsl && mm->imm == msz) : mm->hasamt != 0) BADOPS;
		OUT2(0x8400c000u | (unsigned)msz << 23 | (unsigned)mm->index << 16 | f);
	}
	if (n < 4 || (memcmp(mn, "ld", 2) && memcmp(mn, "st", 2))) return 1;
	load = mn[0] == 'l';
	p += 2;
	if (load && !memcmp(p, "ff", 2)) { ff = 1; p += 2; }
	else if (load && !memcmp(p, "nf", 2)) { nf = 1; p += 2; }
	else if (!memcmp(p, "nt", 2)) { nt = 1; p += 2; }
	if (*p++ != '1') return 1;
	if (load && !ff && !nf && !nt && p[0] == 'r' && p[1] == 'q') { rq = 1; p += 2; }
	if (load && *p == 's' && !nt && !rq) { sgn = 1; p++; }
	switch (*p++) { case 'b': msz = 0; break; case 'h': msz = 1; break; case 'w': msz = 2; break; case 'd': msz = 3; break; default: return 1; }
	if (p != mn + n) return 1;
	if (c->n != 3 || o[0].kind != A64oList || o[0].cls != A64Z || o[0].nregs != 1 || o[2].kind != A64oMem) return 1;
	const A64Op *mm = &o[2];
	int gather = mm->cls == A64Z || (mm->mode == A64mReg && mm->idxcls == A64Z);
	if (!gather && !ff && !nf && !nt && !rq) return 1;	/* plain contiguous: sve_ldst */
	if (load ? !ispg(&o[1], 1) : !ispg(&o[1], 0)) BADOPS;
	int esz = sz_(&o[0]);
	unsigned f = R(&o[1]) << 10 | static_cast<unsigned>(mm->reg) << 5 | R(&o[0]);
	if (gather) {
		if (nf || nt || rq) BADOPS;	/* SVE2 ldnt1 gathers: not yet */
		if (esz != 2 && esz != 3) BADOPS;
		if (msz > esz || (sgn && msz == esz)) BADOPS;
		unsigned u = load && !sgn, d = esz == 3;
		if (mm->cls == A64Z) {	/* [Zn.T{, #imm}] */
			if (mm->arr != o[0].arr || mm->mode != A64mOff || mm->hassym || mm->mod || mm->mulvl) BADOPS;
			int64_t im = mm->imm;
			if (im < 0 || im % (1 << msz) || (im >> msz) > 31) BADOPS;
			unsigned i5 = static_cast<unsigned>(im >> msz) << 16;
			if (load) OUT2((d ? 0xc4208000u : 0x84208000u) | (unsigned)msz << 23 | i5 | u << 14 | (unsigned)ff << 13 | f);
			OUT2((d ? 0xe440a000u : 0xe460a000u) | (unsigned)msz << 23 | i5 | f);
		}
		/* [Xn, Zm.T{, uxtw|sxtw|lsl #msz}] */
		if (mm->idx != o[0].arr) BADOPS;
		unsigned zm = static_cast<unsigned>(mm->index) << 16, sc = 0, xs = 0, ext = 0;
		if (mm->hasamt >= 2) {
			if (mm->shift == A64Uxtw || mm->shift == A64Sxtw) { ext = 1; xs = mm->shift == A64Sxtw; }
			else if (mm->shift != A64Lsl || !d) BADOPS;
			if (mm->hasamt == 3) { if (mm->imm != msz || !msz) BADOPS; sc = 1; }
			else if (mm->shift == A64Lsl) BADOPS;
		}
		if (!d && !ext) BADOPS;
		if (load) {
			uint32_t b{};
if (!d) {
b = 0x84000000u;
} else if (ext) {
b = 0xc4000000u;
} else {
b = 0xc4408000u;
}
			OUT2(b | (unsigned)msz << 23 | (d && !ext ? 0 : xs << 22) | sc << 21 | zm | u << 14 | (unsigned)ff << 13 | f);
		}
		uint32_t b{};
if (!d) {
b = 0xe4408000u;
} else if (ext) {
b = 0xe4008000u;
} else {
b = 0xe400a000u;
}
		OUT2(b | (unsigned)msz << 23 | sc << 21 | zm | (ext ? xs << 14 : 0) | f);
	}
	/* contiguous variants */
	if (mm->cls == A64Z) BADOPS;
	int dt{};
if (sgn || (!nt && !rq)) {
dt = ld_dtype(msz, esz, sgn);
} else {
dt = -1;
}
	if ((nt || rq) && esz != msz) BADOPS;
	if (!nt && !rq && dt < 0) BADOPS;
	if (mm->mode == A64mOff) {
		if (mm->hassym || mm->mod) BADOPS;
		int64_t im = mm->imm;
		if (rq) {
			if (mm->mulvl || im % 16 || im < -128 || im > 112) BADOPS;
			OUT2(0xa4002000u | (unsigned)msz << 23 | ((unsigned)(im / 16) & 15) << 16 | f);
		}
		if ((im && !mm->mulvl) || im < -8 || im > 7) BADOPS;
		unsigned i4 = (static_cast<unsigned>(im) & 15) << 16;
		if (nf) OUT2(0xa410a000u | (unsigned)dt << 21 | i4 | f);
		if (nt) OUT2((load ? 0xa400e000u : 0xe410e000u) | (unsigned)msz << 23 | i4 | f);
		if (ff) {	/* ldff1 [Xn] is [Xn, xzr] */
			if (im) BADOPS;
			OUT2(0xa4006000u | (unsigned)dt << 21 | 31u << 16 | f);
		}
		BADOPS;
	}
	if (nf || mm->mode != A64mReg || mm->idxcls != A64X || (mm->index == 31 && !ff)) BADOPS;
	if (msz ? !(mm->hasamt == 3 && mm->shift == A64Lsl && mm->imm == msz) : mm->hasamt != 0) BADOPS;
	unsigned rm = static_cast<unsigned>(mm->index) << 16;
	if (rq) OUT2(0xa4000000u | (unsigned)msz << 23 | rm | f);
	if (nt) OUT2((load ? 0xa400c000u : 0xe4006000u) | (unsigned)msz << 23 | rm | f);
	OUT2(0xa4006000u | (unsigned)dt << 21 | rm | f);	/* ldff1 */
}
#undef OUT2

static int k_sve(Ctx *c, const char *mn, size_t n)
{
	const A64Op *o = c->op;
	int k = c->n;
	uint32_t b{};
#define MN(s) (n == sizeof s - 1 && !memcmp(mn, s, sizeof s - 1))
#undef OUT /* windows.h's */
#define OUT(v) do { *c->out = (v); return 0; } while (0)
	if ((k && o[0].kind == A64oList && o[0].cls == A64Z) || (n == 4 && mn[0] == 'p')) {
		int r = sve_ldst2(c, mn, n);
		if (r != 1) return r;
		if (k && o[0].kind == A64oList) return sve_ldst(c, mn, n);
	}

	/* element counts: cnt[bhwd] / inc / dec (scalar or vector), pattern, mul #imm */
	if (n == 4 && (!memcmp(mn, "cnt", 3) || !memcmp(mn, "inc", 3) || !memcmp(mn, "dec", 3)) && strchr("bhwd", mn[3])) {
		int es{};
if (mn[3] == 'b') {
es = 0;
} else if (mn[3] == 'h') {
es = 1;
} else if (mn[3] == 'w') {
es = 2;
} else {
es = 3;
}
		int pat = 31, mul = 1, i = 1;
		if (k < 1 || k > 3) BADOPS;
		if (i < k && o[i].kind == A64oName) { if ((pat = a64_svepat(o[i].name, o[i].nlen)) < 0) BADOPS; i++; }
		if (i < k && o[i].kind == A64oShift && o[i].shift == A64Mul) { mul = static_cast<int>(o[i].imm); i++; }
		if (i != k || mul < 1 || mul > 16) BADOPS;
		unsigned f = static_cast<unsigned>(es) << 22 | static_cast<unsigned>(mul - 1) << 16 | static_cast<unsigned>(pat) << 5 | R(&o[0]);
		if (isx(&o[0]) && !o[0].sp) {
			if (mn[0] == 'c') OUT(0x0420e000u | f);
			OUT((mn[0] == 'i' ? 0x0430e000u : 0x0430e400u) | f);
		}
		if (mn[0] != 'c' && es && isz(&o[0]) && sz_(&o[0]) == es)
			OUT((mn[0] == 'i' ? 0x0030c000u : 0x0030c400u) | 0x04000000u | f);
		BADOPS;
	}
	if (MN("addvl") || MN("addpl")) {
		if (k != 3 || !isx(&o[0]) || !isx(&o[1]) || (o[0].reg == 31 && !o[0].sp) || (o[1].reg == 31 && !o[1].sp) ||
		    !iscimm(&o[2]) || o[2].imm < -32 || o[2].imm > 31) BADOPS;
		OUT((MN("addvl") ? 0x04205000u : 0x04605000u) | R(&o[1]) << 16 | ((unsigned)o[2].imm & 0x3f) << 5 | R(&o[0]));
	}
	if (MN("ptrue") || MN("ptrues")) {
		int pat = 31;
		if (k < 1 || k > 2 || !isp(&o[0]) || sz_(&o[0]) > 3) BADOPS;
		if (k == 2) { if (o[1].kind != A64oName || (pat = a64_svepat(o[1].name, o[1].nlen)) < 0) BADOPS; }
		OUT((MN("ptrue") ? 0x2518e000u : 0x2519e000u) | (unsigned)sz_(&o[0]) << 22 | (unsigned)pat << 5 | R(&o[0]));
	}
	static const SveOp whiles[] = {
		{ .n="whilege", .b=0x25200000 }, { .n="whilegt", .b=0x25200010 }, { .n="whilelt", .b=0x25200400 }, { .n="whilele", .b=0x25200410 },
		{ .n="whilehs", .b=0x25200800 }, { .n="whilehi", .b=0x25200810 }, { .n="whilelo", .b=0x25200c00 }, { .n="whilels", .b=0x25200c10 },
	};
	if (SVEOP(whiles)) {
		if (k != 3 || !isp(&o[0]) || sz_(&o[0]) > 3 || !gpr_nosp(&o[1]) || !gpr_nosp(&o[2]) || o[1].cls != o[2].cls) BADOPS;
		OUT(b | (unsigned)sz_(&o[0]) << 22 | R(&o[2]) << 16 | (o[1].cls == A64X ? 1u << 12 : 0) | R(&o[1]) << 5 | R(&o[0]));
	}
	if (MN("index")) {
		if (k != 3 || !isz(&o[0]) || sz_(&o[0]) > 3) BADOPS;
		int es = sz_(&o[0]);
		unsigned f = static_cast<unsigned>(es) << 22 | R(&o[0]);
		int rc{};
if (es == 3) {
rc = A64X;
} else {
rc = A64W;
}
		int i1 = iscimm(&o[1]), i2 = iscimm(&o[2]);
		if (i1 && (o[1].imm < -16 || o[1].imm > 15)) BADOPS;
		if (i2 && (o[2].imm < -16 || o[2].imm > 15)) BADOPS;
		if (!i1 && !(gpr_nosp(&o[1]) && o[1].cls == rc)) BADOPS;
		if (!i2 && !(gpr_nosp(&o[2]) && o[2].cls == rc)) BADOPS;
		unsigned a = i1 ? static_cast<unsigned>(o[1].imm) & 31 : R(&o[1]), bb = i2 ? static_cast<unsigned>(o[2].imm) & 31 : R(&o[2]);
		OUT((i1 ? (i2 ? 0x04204000u : 0x04204800u) : (i2 ? 0x04204400u : 0x04204c00u)) | f | bb << 16 | a << 5);
	}
	if (MN("cntp") && k == 3 && isx(&o[0]) && !o[0].sp && ispg(&o[1], 0) && isp(&o[2]) && sz_(&o[2]) <= 3)
		OUT(0x25208000u | (unsigned)sz_(&o[2]) << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
	if ((MN("incp") || MN("decp")) && k == 2 && isx(&o[0]) && !o[0].sp && isp(&o[1]) && sz_(&o[1]) <= 3)
		OUT((MN("incp") ? 0x252c8800u : 0x252d8800u) | (unsigned)sz_(&o[1]) << 22 | R(&o[1]) << 5 | R(&o[0]));
	if (MN("ptest")) {
		if (k != 2 || !ispg(&o[0], 0) || !isp(&o[1]) || sz_(&o[1]) != 0) BADOPS;
		OUT(0x2550c000u | R(&o[0]) << 10 | R(&o[1]) << 5);
	}
	if (MN("movprfx")) {
		if (k == 2 && iszb(&o[0]) && iszb(&o[1])) OUT(0x0420bc00u | R(&o[1]) << 5 | R(&o[0]));
		if (k == 3 && isz(&o[0]) && o[1].kind == A64oReg && o[1].cls == A64P && !o[1].arr && o[1].pq && isz(&o[2]) && zsame(&o[0], &o[2]) && sz_(&o[0]) <= 3)
			OUT(0x04102000u | (unsigned)sz_(&o[0]) << 22 | (o[1].pq == 2 ? 1u << 16 : 0) | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
		BADOPS;
	}

	/* predicate destinations */
	if (k >= 1 && isp(&o[0])) {
		static const SveOp plog[] = {
			{ .n="and", .b=0x25004000 }, { .n="bic", .b=0x25004010 }, { .n="eor", .b=0x25004200 }, { .n="sel", .b=0x25004210 },
			{ .n="ands", .b=0x25404000 }, { .n="bics", .b=0x25404010 }, { .n="eors", .b=0x25404200 },
			{ .n="orr", .b=0x25804000 }, { .n="orn", .b=0x25804010 }, { .n="nor", .b=0x25804200 }, { .n="nand", .b=0x25804210 },
			{ .n="orrs", .b=0x25c04000 }, { .n="orns", .b=0x25c04010 }, { .n="nors", .b=0x25c04200 }, { .n="nands", .b=0x25c04210 },
		};
		static const SveOp pperm[] = {
			{ .n="zip1", .b=0x05204000 }, { .n="zip2", .b=0x05204400 }, { .n="uzp1", .b=0x05204800 }, { .n="uzp2", .b=0x05204c00 },
			{ .n="trn1", .b=0x05205000 }, { .n="trn2", .b=0x05205400 },
		};
		static const SveOp cmpv[] = {
			{ .n="cmphs", .b=0x24000000 }, { .n="cmphi", .b=0x24000010 }, { .n="cmpge", .b=0x24008000 }, { .n="cmpgt", .b=0x24008010 },
			{ .n="cmpeq", .b=0x2400a000 }, { .n="cmpne", .b=0x2400a010 },
			{ .n="cmpls", .b=0x80000000 | 0x24000000 }, { .n="cmplo", .b=0x80000000 | 0x24000010 },
			{ .n="cmple", .b=0x80000000 | 0x24008000 }, { .n="cmplt", .b=0x80000000 | 0x24008010 },
		};
		static const SveOp cmpi[] = {
			{ .n="cmpge", .b=0x25000000 }, { .n="cmpgt", .b=0x25000010 }, { .n="cmplt", .b=0x25002000 }, { .n="cmple", .b=0x25002010 },
			{ .n="cmpeq", .b=0x25008000 }, { .n="cmpne", .b=0x25008010 },
			{ .n="cmphs", .b=0x80000000 | 0x24200000 }, { .n="cmphi", .b=0x80000000 | 0x24200010 },
			{ .n="cmplo", .b=0x80000000 | 0x24202000 }, { .n="cmpls", .b=0x80000000 | 0x24202010 },
		};
		int es = sz_(&o[0]);
		if (k == 4 && ispg(&o[1], 1) && isz(&o[2]) && sz_(&o[2]) == es && es <= 3) {
			if (isz(&o[3]) && zsame(&o[2], &o[3]) && SVEOP(cmpv)) {
				const A64Op *zn = &o[2], *zm = &o[3];
				if (b & 0x80000000u) { zn = &o[3]; zm = &o[2]; b &= 0x7fffffffu; }
				OUT(b | (unsigned)es << 22 | R(zm) << 16 | R(&o[1]) << 10 | R(zn) << 5 | R(&o[0]));
			}
			if (iscimm(&o[3]) && SVEOP(cmpi)) {
				int64_t v = o[3].imm;
				if (b & 0x80000000u) {
					if (v < 0 || v > 127) BADOPS;
					OUT((b & 0x7fffffffu) | (unsigned)es << 22 | (unsigned)v << 14 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
				}
				if (v < -16 || v > 15) BADOPS;
				OUT(b | (unsigned)es << 22 | ((unsigned)v & 31) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
			}
		}
		static const SveOp fcmv[] = {
			{ .n="fcmge", .b=0x65004000 }, { .n="fcmgt", .b=0x65004010 }, { .n="fcmeq", .b=0x65006000 }, { .n="fcmne", .b=0x65006010 },
			{ .n="fcmuo", .b=0x6500c000 }, { .n="facge", .b=0x6500c010 }, { .n="facgt", .b=0x6500e010 },
			{ .n="fcmle", .b=0x80000000 | 0x65004000 }, { .n="fcmlt", .b=0x80000000 | 0x65004010 },
			{ .n="facle", .b=0x80000000 | 0x6500c010 }, { .n="faclt", .b=0x80000000 | 0x6500e010 },
		};
		static const SveOp fcm0[] = {
			{ .n="fcmge", .b=0x65102000 }, { .n="fcmgt", .b=0x65102010 }, { .n="fcmlt", .b=0x65112000 }, { .n="fcmle", .b=0x65112010 },
			{ .n="fcmeq", .b=0x65122000 }, { .n="fcmne", .b=0x65132000 },
		};
		if (k == 4 && ispg(&o[1], 1) && isz(&o[2]) && sz_(&o[2]) == es && es >= 1 && es <= 3) {
			double d{};
			if (isz(&o[3]) && zsame(&o[2], &o[3]) && SVEOP(fcmv)) {
				const A64Op *zn = &o[2], *zm = &o[3];
				if (b & 0x80000000u) { zn = &o[3]; zm = &o[2]; b &= 0x7fffffffu; }
				OUT(b | (unsigned)es << 22 | R(zm) << 16 | R(&o[1]) << 10 | R(zn) << 5 | R(&o[0]));
			}
			if (fimmv(&o[3], &d) && d == 0 && SVEOP(fcm0))
				OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
		}
		if (es == 0 && k == 4 && isp(&o[2]) && isp(&o[3]) && !sz_(&o[2]) && !sz_(&o[3]) && SVEOP(plog)) {
			if (MN("sel") ? !ispg(&o[1], 0) : !ispg(&o[1], 1)) BADOPS;
			OUT(b | R(&o[3]) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
		}
		static const SveOp brk[] = { { .n="brka", .b=0x25104000 }, { .n="brkb", .b=0x25904000 }, { .n="brkas", .b=0x25504000 }, { .n="brkbs", .b=0x25d04000 } };
		if (es == 0 && k == 3 && o[1].kind == A64oReg && o[1].cls == A64P && !o[1].arr && o[1].pq && isp(&o[2]) && !sz_(&o[2]) && SVEOP(brk)) {
			if (o[1].pq == 2 && n == 5) BADOPS;	/* brkas/brkbs: zeroing only */
			OUT(b | R(&o[1]) << 10 | R(&o[2]) << 5 | (o[1].pq == 2 ? 0x10u : 0) | R(&o[0]));
		}
		static const SveOp brkp[] = { { .n="brkpa", .b=0x2500c000 }, { .n="brkpb", .b=0x2500c010 }, { .n="brkpas", .b=0x2540c000 }, { .n="brkpbs", .b=0x2540c010 } };
		if (es == 0 && k == 4 && ispg(&o[1], 1) && isp(&o[2]) && isp(&o[3]) && !sz_(&o[2]) && !sz_(&o[3]) && SVEOP(brkp))
			OUT(b | R(&o[3]) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
		if (MN("mov") || MN("movs") || MN("not") || MN("nots")) {
			int s{};
if (mn[n - 1] == 's') {
s = 0x400000;
} else {
s = 0;
}
			if (es) BADOPS;
			if (MN("mov") && k == 2 && isp(&o[1]) && !sz_(&o[1]))	/* orr Pd, Pn/z, Pn, Pn */
				OUT(0x25804000u | R(&o[1]) << 16 | R(&o[1]) << 10 | R(&o[1]) << 5 | R(&o[0]));
			if (k == 3 && isp(&o[2]) && !sz_(&o[2]) && o[1].kind == A64oReg && o[1].cls == A64P && !o[1].arr) {
				if (mn[0] == 'n' && o[1].pq == 1) OUT(0x25004200u | (unsigned)s | R(&o[1]) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
				if (mn[0] == 'm' && o[1].pq == 1) OUT(0x25004000u | (unsigned)s | R(&o[2]) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
				if (MN("mov") && o[1].pq == 2) OUT(0x25004210u | R(&o[0]) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
			}
			BADOPS;
		}
		if (k == 3 && isp(&o[1]) && isp(&o[2]) && sz_(&o[1]) == es && sz_(&o[2]) == es && es <= 3 && SVEOP(pperm))
			OUT(b | (unsigned)es << 22 | R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]));
		if (MN("rev") && k == 2 && isp(&o[1]) && sz_(&o[1]) == es && es <= 3)
			OUT(0x05344000u | (unsigned)es << 22 | R(&o[1]) << 5 | R(&o[0]));
		return 1;
	}

	/* reductions and last element: Vd/Rd, Pg, Zn.T */
	static const SveOp fred[] = { { .n="faddv", .b=0x65002000 }, { .n="fmaxnmv", .b=0x65042000 }, { .n="fminnmv", .b=0x65052000 },
				      { .n="fmaxv", .b=0x65062000 }, { .n="fminv", .b=0x65072000 } };
	if (k == 3 && ispg(&o[1], 0) && isz(&o[2]) && sz_(&o[2]) >= 1 && sz_(&o[2]) <= 3 && SVEOP(fred)) {
		int es = sz_(&o[2]);
		if (!isreg(&o[0]) || o[0].cls != (es == 1 ? A64H : es == 2 ? A64S : A64D)) BADOPS;
		OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
	}
	if (MN("fadda") && k == 4 && ispg(&o[1], 0) && isz(&o[3]) && sz_(&o[3]) >= 1 && sz_(&o[3]) <= 3) {
		int es = sz_(&o[3]), want = es == 1 ? A64H : es == 2 ? A64S : A64D;
		if (!isreg(&o[0]) || o[0].cls != want || !isreg(&o[2]) || o[2].cls != want || R(&o[0]) != R(&o[2])) BADOPS;
		OUT(0x65182000u | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[3]) << 5 | R(&o[0]));
	}
	static const SveOp red[] = {
		{ .n="saddv", .b=0x04002000 }, { .n="uaddv", .b=0x04012000 }, { .n="smaxv", .b=0x04082000 }, { .n="umaxv", .b=0x04092000 },
		{ .n="sminv", .b=0x040a2000 }, { .n="uminv", .b=0x040b2000 }, { .n="orv", .b=0x04182000 }, { .n="eorv", .b=0x04192000 },
		{ .n="andv", .b=0x041a2000 },
	};
	if (k == 3 && ispg(&o[1], 0) && isz(&o[2]) && sz_(&o[2]) <= 3) {
		int es = sz_(&o[2]);
		if (SVEOP(red)) {
			int want = MN("saddv") || MN("uaddv") ? A64D : es == 0 ? A64B : es == 1 ? A64H : es == 2 ? A64S : A64D;
			if (!isreg(&o[0]) || o[0].cls != want) BADOPS;
			OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
		}
		if (MN("lasta") || MN("lastb")) {
			if (gpr_nosp(&o[0]) && o[0].cls == (es == 3 ? A64X : A64W))
				OUT((MN("lasta") ? 0x0520a000u : 0x0521a000u) | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
			int want{};
if (es == 0) {
want = A64B;
} else if (es == 1) {
want = A64H;
} else if (es == 2) {
want = A64S;
} else {
want = A64D;
}
			if (isreg(&o[0]) && o[0].cls == want)
				OUT((MN("lasta") ? 0x05228000u : 0x05238000u) | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | R(&o[0]));
			BADOPS;
		}
	}

	if (!(k >= 2 && isz(&o[0]))) return 1;
	int es = sz_(&o[0]);
	unsigned zd = R(&o[0]);

	if (n >= 2 && mn[0] == 'f' && es >= 1 && es <= 3) {
		static const SveOp fp3[] = { { .n="fadd", .b=0x65000000 }, { .n="fsub", .b=0x65000400 }, { .n="fmul", .b=0x65000800 },
					     { .n="ftsmul", .b=0x65000c00 }, { .n="frecps", .b=0x65001800 }, { .n="frsqrts", .b=0x65001c00 } };
		static const SveOp fpp[] = {
			{ .n="fadd", .b=0x65008000 }, { .n="fsub", .b=0x65018000 }, { .n="fmul", .b=0x65028000 }, { .n="fsubr", .b=0x65038000 },
			{ .n="fmaxnm", .b=0x65048000 }, { .n="fminnm", .b=0x65058000 }, { .n="fmax", .b=0x65068000 }, { .n="fmin", .b=0x65078000 },
			{ .n="fabd", .b=0x65088000 }, { .n="fscale", .b=0x65098000 }, { .n="fmulx", .b=0x650a8000 }, { .n="fdivr", .b=0x650c8000 },
			{ .n="fdiv", .b=0x650d8000 },
		};
		static const SveOp fpi[] = {	/* #imm: two choices, i1 */
			{ .n="fadd", .b=0x65188000 }, { .n="fsub", .b=0x65198000 }, { .n="fmul", .b=0x651a8000 }, { .n="fsubr", .b=0x651b8000 },
			{ .n="fmaxnm", .b=0x651c8000 }, { .n="fminnm", .b=0x651d8000 }, { .n="fmax", .b=0x651e8000 }, { .n="fmin", .b=0x651f8000 },
		};
		static const SveOp fma[] = { { .n="fmla", .b=0x65200000 }, { .n="fmls", .b=0x65202000 }, { .n="fnmla", .b=0x65204000 }, { .n="fnmls", .b=0x65206000 },
					     { .n="fmad", .b=0x65208000 }, { .n="fmsb", .b=0x6520a000 }, { .n="fnmad", .b=0x6520c000 }, { .n="fnmsb", .b=0x6520e000 } };
		static const SveOp fun[] = {
			{ .n="fabs", .b=0x041ca000 }, { .n="fneg", .b=0x041da000 },
			{ .n="frintn", .b=0x6500a000 }, { .n="frintp", .b=0x6501a000 }, { .n="frintm", .b=0x6502a000 }, { .n="frintz", .b=0x6503a000 },
			{ .n="frinta", .b=0x6504a000 }, { .n="frintx", .b=0x6506a000 }, { .n="frinti", .b=0x6507a000 },
			{ .n="frecpx", .b=0x650ca000 }, { .n="fsqrt", .b=0x650da000 },
		};
		static const SveOp fu2[] = { { .n="frecpe", .b=0x650e3000 }, { .n="frsqrte", .b=0x650f3000 } };
		double d{};
		if (k == 3 && isz(&o[1]) && isz(&o[2]) && !o[2].hasidx && zsame(&o[0], &o[1]) && zsame(&o[0], &o[2]) && SVEOP(fp3))
			OUT(b | (unsigned)es << 22 | R(&o[2]) << 16 | R(&o[1]) << 5 | zd);
		if (k == 2 && isz(&o[1]) && zsame(&o[0], &o[1]) && SVEOP(fu2))
			OUT(b | (unsigned)es << 22 | R(&o[1]) << 5 | zd);
		if (k == 4 && ispg(&o[1], 2) && isz(&o[2]) && zsame(&o[0], &o[2])) {
			if (R(&o[2]) == zd && isz(&o[3]) && zsame(&o[0], &o[3]) && SVEOP(fpp))
				OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[3]) << 5 | zd);
			if (R(&o[2]) == zd && fimmv(&o[3], &d) && SVEOP(fpi)) {
				int mul = MN("fmul"), mm = mn[1] == 'm' && !mul;	/* fmax/fmin(nm): 0.0/1.0 */
				int i1{};
if (mul) {
if (d == 2.0) {
i1 = 1;
} else if (d == 0.5) {
i1 = 0;
} else {
i1 = -1;
}
} else if (mm) {
if (d == 1.0) {
i1 = 1;
} else if (d == 0.0) {
i1 = 0;
} else {
i1 = -1;
}
} else if (d == 1.0) {
i1 = 1;
} else if (d == 0.5) {
i1 = 0;
} else {
i1 = -1;
}
				if (i1 < 0) BADOPS;
				OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | (unsigned)i1 << 5 | zd);
			}
			if (isz(&o[3]) && zsame(&o[0], &o[3]) && SVEOP(fma))	/* fmla: Zm, Zn; fmad: Za, Zm */
				OUT(b | (unsigned)es << 22 | R(&o[3]) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
		}
		if (k == 3 && ispg(&o[1], 2) && isz(&o[2])) {
			if (zsame(&o[0], &o[2]) && SVEOP(fun)) OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
			if (MN("fcvt")) {
				static const struct { uint8_t d, s; uint32_t b; } fc[] = {
					{ .d=1, .s=2, .b=0x6588a000 }, { .d=2, .s=1, .b=0x6589a000 }, { .d=1, .s=3, .b=0x65c8a000 },
					{ .d=3, .s=1, .b=0x65c9a000 }, { .d=2, .s=3, .b=0x65caa000 }, { .d=3, .s=2, .b=0x65cba000 } };
				for (const auto &e : fc)
					if (e.d == es && e.s == sz_(&o[2])) OUT(e.b | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
				BADOPS;
			}
		}
		if ((MN("fmov") || MN("fdup")) && k == 2 && fimmv(&o[1], &d)) {
			unsigned i8{};
			if (d == 0 && MN("fmov")) OUT(0x2538c000u | (unsigned)es << 22 | zd);	/* dup #0 */
			if (fp_imm8(d, &i8)) BADOPS;
			OUT(0x2539c000u | (unsigned)es << 22 | i8 << 5 | zd);
		}
		if ((MN("fmov") || MN("fcpy")) && k == 3 && ispg(&o[1], 2) && fimmv(&o[2], &d)) {
			unsigned i8{};
			if (d == 0 && MN("fmov")) OUT(0x05104000u | (unsigned)es << 22 | R(&o[1]) << 16 | zd);	/* cpy #0, /m */
			if (fp_imm8(d, &i8)) BADOPS;
			OUT(0x0510c000u | (unsigned)es << 22 | R(&o[1]) << 16 | i8 << 5 | zd);
		}
	}
	/* by element: Zd.T, Zn.T, Zm.T[i] (fmla/fmls/fmul, mla/mls/mul), and sdot/udot */
	static const SveOp byel[] = { { .n="fmla", .b=0x64200000 }, { .n="fmls", .b=0x64200400 }, { .n="fmul", .b=0x64202000 },
				      { .n="mla", .b=0x44200800 }, { .n="mls", .b=0x44200c00 }, { .n="mul", .b=0x4420f800 } };
	if (k == 3 && isz(&o[1]) && zsame(&o[0], &o[1]) && o[2].kind == A64oReg && o[2].cls == A64Z && o[2].hasidx &&
	    o[2].arr == o[0].arr && es >= 1 && es <= 3 && SVEOP(byel)) {
		unsigned i = o[2].idx, zm = R(&o[2]);
		if (es == 1) { if (i > 7 || zm > 7) BADOPS; OUT(b | (i >> 2) << 22 | (i & 3) << 19 | zm << 16 | R(&o[1]) << 5 | zd); }
		if (es == 2) { if (i > 3 || zm > 7) BADOPS; OUT(b | 0x800000u | i << 19 | zm << 16 | R(&o[1]) << 5 | zd); }
		if (i > 1 || zm > 15) BADOPS;
		OUT(b | 0xc00000u | i << 20 | zm << 16 | R(&o[1]) << 5 | zd);
	}
	if ((MN("sdot") || MN("udot")) && k == 3 && (es == 2 || es == 3) && isz(&o[1]) && sz_(&o[1]) == es - 2 &&
	    o[2].kind == A64oReg && o[2].cls == A64Z && o[2].arr == o[1].arr) {
		unsigned u = MN("udot") ? 0x400u : 0, d = es == 3, zm = R(&o[2]), i = o[2].idx;
		if (!o[2].hasidx) OUT(0x44800000u | d << 22 | zm << 16 | u | R(&o[1]) << 5 | zd);
		if (d ? (i > 1 || zm > 15) : (i > 3 || zm > 7)) BADOPS;
		OUT((d ? 0x44e00000u | i << 20 : 0x44a00000u | i << 19) | zm << 16 | u | R(&o[1]) << 5 | zd);
	}
	/* mov Zd.T, Vn | Zn.T[i]: dup (indexed) */
	if ((MN("mov") || MN("dup")) && k == 2 && es <= 4 &&
	    ((isreg(&o[1]) && o[1].cls == (es == 0 ? A64B : es == 1 ? A64H : es == 2 ? A64S : es == 3 ? A64D : A64Q) && MN("mov")) ||
	     (o[1].kind == A64oReg && o[1].cls == A64Z && o[1].hasidx && o[1].arr == o[0].arr))) {
		unsigned i{};
if (o[1].hasidx) {
i = o[1].idx;
} else {
i = 0;
}
		if (i >= (64u >> es)) BADOPS;
		unsigned v = (i << (es + 1) | 1u << es) & 0x7f;
		OUT(0x05202000u | (v >> 5) << 22 | (v & 31) << 16 | R(&o[1]) << 5 | zd);
	}

	/* predicated: Zdn, Pg/m, Zdn, Zm | #imm */
	static const SveOp pbin[] = {
		{ .n="add", .b=0x04000000 }, { .n="sub", .b=0x04010000 }, { .n="subr", .b=0x04030000 },
		{ .n="smax", .b=0x04080000 }, { .n="umax", .b=0x04090000 }, { .n="smin", .b=0x040a0000 }, { .n="umin", .b=0x040b0000 },
		{ .n="sabd", .b=0x040c0000 }, { .n="uabd", .b=0x040d0000 },
		{ .n="mul", .b=0x04100000 }, { .n="smulh", .b=0x04120000 }, { .n="umulh", .b=0x04130000 },
		{ .n="sdiv", .b=0x04140000 }, { .n="udiv", .b=0x04150000 }, { .n="sdivr", .b=0x04160000 }, { .n="udivr", .b=0x04170000 },
		{ .n="orr", .b=0x04180000 }, { .n="eor", .b=0x04190000 }, { .n="and", .b=0x041a0000 }, { .n="bic", .b=0x041b0000 },
		{ .n="asr", .b=0x04108000 }, { .n="lsr", .b=0x04118000 }, { .n="lsl", .b=0x04138000 },
		{ .n="asrr", .b=0x04148000 }, { .n="lsrr", .b=0x04158000 }, { .n="lslr", .b=0x04178000 },
	};
	static const SveOp pshi[] = { { .n="asr", .b=0x04008000 }, { .n="lsr", .b=0x04018000 }, { .n="lsl", .b=0x04038000 }, { .n="asrd", .b=0x04048000 },
				      { .n="sqshl", .b=0x04068000 }, { .n="uqshl", .b=0x04078000 }, { .n="srshr", .b=0x040c8000 }, { .n="urshr", .b=0x040d8000 } };
	static const SveOp mla[] = { { .n="mla", .b=0x04004000 }, { .n="mls", .b=0x04006000 }, { .n="mad", .b=0x0400c000 }, { .n="msb", .b=0x0400e000 } };
	if (k == 4 && ispg(&o[1], 2) && es <= 3) {
		if (isz(&o[2]) && zsame(&o[0], &o[2]) && R(&o[2]) == zd && isz(&o[3]) && zsame(&o[0], &o[3]) && SVEOP(pbin))
			OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[3]) << 5 | zd);
		if (isz(&o[2]) && zsame(&o[0], &o[2]) && R(&o[2]) == zd && iscimm(&o[3]) && SVEOP(pshi)) {
			unsigned v{};
			if (sh7(es, o[3].imm, !(MN("lsl") || MN("sqshl") || MN("uqshl")), &v)) BADOPS;
			OUT(b | (v >> 5) << 22 | R(&o[1]) << 10 | (v & 31) << 5 | zd);
		}
		if (isz(&o[2]) && isz(&o[3]) && zsame(&o[0], &o[2]) && zsame(&o[0], &o[3]) && SVEOP(mla)) {
			int ma = mn[1] == 'a' || mn[1] == 's';	/* mad/msb: Zm, Za */
			OUT(b | (unsigned)es << 22 | R(&o[ma ? 2 : 3]) << 16 | R(&o[1]) << 10 | R(&o[ma ? 3 : 2]) << 5 | zd);
		}
	}

	/* conversions: Zd, Pg/m, Zn */
	if (k == 3 && ispg(&o[1], 2) && isz(&o[2])) {
		static const struct { const char *n; uint8_t d, s; uint32_t b; } cv[] = {
			{ .n="scvtf", .d=1, .s=1, .b=0x6552a000 }, { .n="scvtf", .d=1, .s=2, .b=0x6554a000 }, { .n="scvtf", .d=1, .s=3, .b=0x6556a000 },
			{ .n="scvtf", .d=2, .s=2, .b=0x6594a000 }, { .n="scvtf", .d=3, .s=2, .b=0x65d0a000 }, { .n="scvtf", .d=2, .s=3, .b=0x65d4a000 }, { .n="scvtf", .d=3, .s=3, .b=0x65d6a000 },
			{ .n="ucvtf", .d=1, .s=1, .b=0x6553a000 }, { .n="ucvtf", .d=1, .s=2, .b=0x6555a000 }, { .n="ucvtf", .d=1, .s=3, .b=0x6557a000 },
			{ .n="ucvtf", .d=2, .s=2, .b=0x6595a000 }, { .n="ucvtf", .d=3, .s=2, .b=0x65d1a000 }, { .n="ucvtf", .d=2, .s=3, .b=0x65d5a000 }, { .n="ucvtf", .d=3, .s=3, .b=0x65d7a000 },
			{ .n="fcvtzs", .d=1, .s=1, .b=0x655aa000 }, { .n="fcvtzs", .d=2, .s=1, .b=0x655ca000 }, { .n="fcvtzs", .d=3, .s=1, .b=0x655ea000 },
			{ .n="fcvtzs", .d=2, .s=2, .b=0x659ca000 }, { .n="fcvtzs", .d=3, .s=2, .b=0x65dca000 }, { .n="fcvtzs", .d=2, .s=3, .b=0x65d8a000 }, { .n="fcvtzs", .d=3, .s=3, .b=0x65dea000 },
			{ .n="fcvtzu", .d=1, .s=1, .b=0x655ba000 }, { .n="fcvtzu", .d=2, .s=1, .b=0x655da000 }, { .n="fcvtzu", .d=3, .s=1, .b=0x655fa000 },
			{ .n="fcvtzu", .d=2, .s=2, .b=0x659da000 }, { .n="fcvtzu", .d=3, .s=2, .b=0x65dda000 }, { .n="fcvtzu", .d=2, .s=3, .b=0x65d9a000 }, { .n="fcvtzu", .d=3, .s=3, .b=0x65dfa000 },
		};
		for (const auto &e : cv)
			if (strlen(e.n) == n && !memcmp(e.n, mn, n) && e.d == es && e.s == sz_(&o[2]))
				OUT(e.b | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
		static const SveOp un[] = {
			{ .n="abs", .b=0x0416a000 }, { .n="neg", .b=0x0417a000 }, { .n="cls", .b=0x0418a000 }, { .n="clz", .b=0x0419a000 },
			{ .n="cnt", .b=0x041aa000 }, { .n="cnot", .b=0x041ba000 }, { .n="not", .b=0x041ea000 },
			{ .n="sxtb", .b=0x0410a000 }, { .n="uxtb", .b=0x0411a000 }, { .n="sxth", .b=0x0412a000 }, { .n="uxth", .b=0x0413a000 },
			{ .n="sxtw", .b=0x0414a000 }, { .n="uxtw", .b=0x0415a000 }, { .n="rbit", .b=0x05278000 },
			{ .n="revb", .b=0x05248000 }, { .n="revh", .b=0x05258000 }, { .n="revw", .b=0x05268000 },
		};
		if (zsame(&o[0], &o[2]) && es <= 3 && SVEOP(un))
			OUT(b | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
	}

	/* unpredicated three vectors */
	static const SveOp v3[] = {
		{ .n="add", .b=0x04200000 }, { .n="sub", .b=0x04200400 }, { .n="sqadd", .b=0x04201000 }, { .n="uqadd", .b=0x04201400 },
		{ .n="sqsub", .b=0x04201800 }, { .n="uqsub", .b=0x04201c00 },
		{ .n="mul", .b=0x04206000 }, { .n="pmul", .b=0x04206400 }, { .n="smulh", .b=0x04206800 }, { .n="umulh", .b=0x04206c00 },
		{ .n="zip1", .b=0x05206000 }, { .n="zip2", .b=0x05206400 }, { .n="uzp1", .b=0x05206800 }, { .n="uzp2", .b=0x05206c00 },
		{ .n="trn1", .b=0x05207000 }, { .n="trn2", .b=0x05207400 },
	};
	static const SveOp v3d[] = { { .n="and", .b=0x04203000 }, { .n="orr", .b=0x04603000 }, { .n="eor", .b=0x04a03000 }, { .n="bic", .b=0x04e03000 } };
	if (k == 3 && isz(&o[1]) && isz(&o[2]) && !o[2].hasidx && es <= 3) {
		if (zsame(&o[0], &o[1]) && zsame(&o[0], &o[2]) && SVEOP(v3))
			OUT(b | (unsigned)es << 22 | R(&o[2]) << 16 | R(&o[1]) << 5 | zd);
		if (SVEOP(v3d)) OUT(b | R(&o[2]) << 16 | R(&o[1]) << 5 | zd);
	}
	if (MN("tbl") && k == 3 && o[1].kind == A64oList && o[1].cls == A64Z && o[1].nregs == 1 && o[1].arr == o[0].arr &&
	    isz(&o[2]) && zsame(&o[0], &o[2]) && es <= 3)
		OUT(0x05203000u | (unsigned)es << 22 | R(&o[2]) << 16 | R(&o[1]) << 5 | zd);
	static const SveOp v4d[] = { { .n="eor3", .b=0x04203800 }, { .n="bcax", .b=0x04603800 }, { .n="bsl", .b=0x04203c00 },
				     { .n="bsl1n", .b=0x04603c00 }, { .n="bsl2n", .b=0x04a03c00 }, { .n="nbsl", .b=0x04e03c00 } };
	if (k == 4 && isz(&o[1]) && R(&o[1]) == zd && isz(&o[2]) && isz(&o[3]) && SVEOP(v4d))
		OUT(b | R(&o[2]) << 16 | R(&o[3]) << 5 | zd);
	if (MN("xar") && k == 4 && isz(&o[1]) && R(&o[1]) == zd && isz(&o[2]) && iscimm(&o[3]) && es <= 3) {
		unsigned v{};
		if (sh7(es, o[3].imm, 1, &v)) BADOPS;
		OUT(0x04203400u | (v >> 5) << 22 | (v & 31) << 16 | R(&o[2]) << 5 | zd);
	}

	/* vector and immediate */
	static const SveOp sra[] = { { .n="ssra", .b=0x4500e000 }, { .n="usra", .b=0x4500e400 }, { .n="srsra", .b=0x4500e800 }, { .n="ursra", .b=0x4500ec00 } };
	static const SveOp shi[] = { { .n="asr", .b=0x04209000 }, { .n="lsr", .b=0x04209400 }, { .n="lsl", .b=0x04209c00 } };
	static const SveOp addi[] = { { .n="add", .b=0x2520c000 }, { .n="sub", .b=0x2521c000 }, { .n="subr", .b=0x2523c000 },
				      { .n="sqadd", .b=0x2524c000 }, { .n="uqadd", .b=0x2525c000 }, { .n="sqsub", .b=0x2526c000 }, { .n="uqsub", .b=0x2527c000 } };
	static const SveOp mmi[] = { { .n="smax", .b=0x2528c000 }, { .n="umax", .b=0x2529c000 }, { .n="smin", .b=0x252ac000 }, { .n="umin", .b=0x252bc000 } };
	static const SveOp logi[] = { { .n="orr", .b=0x05000000 }, { .n="eor", .b=0x05400000 }, { .n="and", .b=0x05800000 } };
	if ((k == 3 || k == 4) && isz(&o[1]) && zsame(&o[0], &o[1]) && iscimm(&o[2]) && es <= 3) {
		const A64Op *shop{};
if (k == 4) {
shop = &o[3];
} else {
shop = nullptr;
}
		if (shop && shop->kind != A64oShift) BADOPS;
		int64_t v = o[2].imm;
		unsigned sv{};
		if (!shop && SVEOP(shi)) { if (sh7(es, v, !MN("lsl"), &sv)) BADOPS; OUT(b | (sv >> 5) << 22 | (sv & 31) << 16 | R(&o[1]) << 5 | zd); }
		if (!shop && SVEOP(sra)) { if (sh7(es, v, 1, &sv)) BADOPS; OUT(b | (sv >> 5) << 22 | (sv & 31) << 16 | R(&o[1]) << 5 | zd); }
		if (R(&o[1]) != zd) BADOPS;
		if (SVEOP(addi)) { int e = sve_addimm(es, v, shop); if (e < 0) BADOPS; OUT(b | (unsigned)es << 22 | (unsigned)e << 5 | zd); }
		if (shop) BADOPS;
		if (SVEOP(mmi)) {
			int u = MN("umax") || MN("umin");
			if (u ? (v < 0 || v > 255) : (v < -128 || v > 127)) BADOPS;
			OUT(b | (unsigned)es << 22 | ((unsigned)v & 0xff) << 5 | zd);
		}
		if (MN("mul")) { if (v < -128 || v > 127) BADOPS; OUT(0x2530c000u | (unsigned)es << 22 | ((unsigned)v & 0xff) << 5 | zd); }
		if (SVEOP(logi)) { int e = sve_logimm(es, v); if (e < 0) BADOPS; OUT(b | (unsigned)e << 5 | zd); }
	}

	if (MN("splice") && k == 4 && ispg(&o[1], 0) && isz(&o[2]) && R(&o[2]) == zd && isz(&o[3]) && zsame(&o[0], &o[2]) && zsame(&o[0], &o[3]) && es <= 3)
		OUT(0x052c8000u | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[3]) << 5 | zd);
	static const SveOp unpk[] = { { .n="sunpklo", .b=0x05303800 }, { .n="sunpkhi", .b=0x05313800 }, { .n="uunpklo", .b=0x05323800 }, { .n="uunpkhi", .b=0x05333800 } };
	if (k == 2 && isz(&o[1]) && es >= 1 && es <= 3 && sz_(&o[1]) == es - 1 && SVEOP(unpk))
		OUT(b | (unsigned)es << 22 | R(&o[1]) << 5 | zd);
	if (MN("sel") && k == 4 && ispg(&o[1], 0) && isz(&o[2]) && isz(&o[3]) && zsame(&o[0], &o[2]) && zsame(&o[0], &o[3]) && es <= 3)
		OUT(0x0520c000u | (unsigned)es << 22 | R(&o[3]) << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
	if (MN("rev") && k == 2 && isz(&o[1]) && zsame(&o[0], &o[1]) && es <= 3)
		OUT(0x05383800u | (unsigned)es << 22 | R(&o[1]) << 5 | zd);
	if (MN("dupm") && k == 2 && iscimm(&o[1]) && es <= 3) {
		int e = sve_logimm(es, o[1].imm);
		if (e < 0) BADOPS;
		OUT(0x05c00000u | (unsigned)e << 5 | zd);
	}
	if ((MN("mov") || MN("dup")) && es <= 3) {
		if (k == 2 && isgpr(&o[1]) && o[1].cls == (es == 3 ? A64X : A64W))	/* dup Zd, Rn|SP */
			OUT(0x05203800u | (unsigned)es << 22 | R(&o[1]) << 5 | zd);
		if ((k == 2 || k == 3) && iscimm(&o[1])) {
			const A64Op *shop{};
if (k == 3) {
shop = &o[2];
} else {
shop = nullptr;
}
			if (shop && shop->kind != A64oShift) BADOPS;
			int e = sve_dupimm(es, o[1].imm, shop);
			if (e >= 0) OUT(0x2538c000u | (unsigned)es << 22 | (unsigned)(e >> 8) << 13 | (unsigned)(e & 0xff) << 5 | zd);
			if (MN("mov") && !shop && (e = sve_logimm(es, o[1].imm)) >= 0) OUT(0x05c00000u | (unsigned)e << 5 | zd);
			BADOPS;
		}
		if (MN("mov") && k == 2 && isz(&o[1]) && zsame(&o[0], &o[1]))	/* orr Zd.d, Zn.d, Zn.d */
			OUT(0x04603000u | R(&o[1]) << 16 | R(&o[1]) << 5 | zd);
		if (MN("mov") && (k == 3 || k == 4) && o[1].kind == A64oReg && o[1].cls == A64P && !o[1].arr && o[1].pq) {
			if (isz(&o[2]) && zsame(&o[0], &o[2]) && o[1].pq == 2 && k == 3)	/* sel Zd, Pg, Zn, Zd */
				OUT(0x0520c000u | (unsigned)es << 22 | zd << 16 | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
			if (isgpr(&o[2]) && o[1].pq == 2 && k == 3 && o[2].cls == (es == 3 ? A64X : A64W))	/* cpy Zd, Pg/m, Rn|SP */
				OUT(0x0528a000u | (unsigned)es << 22 | R(&o[1]) << 10 | R(&o[2]) << 5 | zd);
			if (iscimm(&o[2])) {	/* cpy Zd, Pg/zm, #imm */
				const A64Op *shop{};
if (k == 4) {
shop = &o[3];
} else {
shop = nullptr;
}
				if (shop && shop->kind != A64oShift) BADOPS;
				int e = sve_dupimm(es, o[2].imm, shop);
				if (e < 0) BADOPS;
				OUT(0x05100000u | (unsigned)es << 22 | R(&o[1]) << 16 | (o[1].pq == 2 ? 1u << 14 : 0) |
				    (unsigned)(e >> 8) << 13 | (unsigned)(e & 0xff) << 5 | zd);
			}
		}
		BADOPS;
	}
	return 1;
#undef MN
#undef OUT
}

/* any SVE operand, or a mnemonic only SVE has */
static int sve_insn(const char *mn, size_t n, const A64Op *op, int nop)
{
	for (int i = 0; i < nop && i < 2; i++)	/* an SVE form has its Z/P operand first or second */
		if ((op[i].kind == A64oReg || op[i].kind == A64oList) && (op[i].cls == A64Z || op[i].cls == A64P)) return 1;
	return (n == 4 && !memcmp(mn, "prf", 3) && nop == 3 && op[0].kind == A64oName && op[2].kind == A64oMem && op[1].kind == A64oReg && op[1].cls == A64P) ||
	       (n == 5 && (!memcmp(mn, "addvl", 5) || !memcmp(mn, "addpl", 5))) ||
	       (n == 4 && (!memcmp(mn, "cnt", 3) || !memcmp(mn, "inc", 3) || !memcmp(mn, "dec", 3)) && strchr("bhwd", mn[3]));
}
