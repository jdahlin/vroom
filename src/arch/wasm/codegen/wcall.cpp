/* vcc code generator for WebAssembly: calls, variadic arguments, builtins (wimpl.h) */
#include "common/literal.h"
#include "wimpl.h"
#include "common/softfloat.h"

/* the direct callee of a call: its reference (0: an indirect call) */
static uint32_t wcallee(cc *c, uint32_t fn)
{
    for (;;) {
        const node *x = N(fn);

        if (x->op == AST_NODE_CAST &&
            (x->aux == AST_CAST_FUNCTION_DECAY || x->aux == AST_CAST_NOP)) {
            fn = x->a;
            continue;
        }
        if (x->op == AST_NODE_ADDRESS && is_func(c, N(x->a)->ty)) {
            fn = x->a;
            continue;
        }
        if (x->op == AST_NODE_VARIABLE &&
            c->syms[x->a].kind == AST_SYMBOL_FUNCTION)
            return REF(RK_SYM, canon_sym(c, x->a));
        if (x->op == AST_NODE_VARIABLE &&
            c->syms[x->a].kind == AST_SYMBOL_BUILTIN)
            return REF(RK_NAME, (uint32_t)c->syms[x->a].val);
        return 0;
    }
}

/* an implicitly declared library function: clang's prototype for it, as wasm types */
typedef struct wlsig {
    uint32_t np;
    uint8_t p[16], r;
    bool va;
} wlsig;

static bool wlib_type(cc *c, const char **pp, int enc, uint8_t *out)
{
    const char *s = *pp;
    int lng = 0;

    if (!enc) {
        switch (*s++) {
        case 'v':
            *out = WT_NONE;
            break;
        case 'b':
        case 'C':
        case 'h':
        case 'i':
        case 'u':
            *out = WT_I32;
            break;
        case 'w':
        case 'W':
            *out = WT_I64;
            break;
        case 'l':
        case 'L':
        case 'z':
        case 'p':
        case 'P':
        case 's':
        case 'S':
        case 'V':
            *out = (uint8_t)WPT(c); /* long, size_t, pointers */
            break;
        case 'd':
            *out = WT_F64;
            break;
        case 'f':
            *out = WT_F32;
            break;
        default:
            return false;
        }
        *pp = s;
        return true;
    }
    for (;; s++) {
        if (*s == 'L')
            lng++;
        else if (*s != 'S' && *s != 'U' && *s != 'I')
            break;
    }
    switch (*s++) {
    case 'v':
        *out = WT_NONE;
        break;
    case 'b':
    case 'c':
    case 's':
    case 'w':
    case 'Z':
        *out = WT_I32;
        break;
    case 'i':
        if (lng > 2)
            return false;
        *out = lng == 2 ? WT_I64 : lng ? (uint8_t)WPT(c) : WT_I32;
        break;
    case 'f':
        *out = WT_F32;
        break;
    case 'd':
        if (lng)
            return false;
        *out = WT_F64;
        break;
    case 'W':
        *out = WT_I64;
        break;
    case 'z':
    case 'Y':
    case 'P':
        *out = (uint8_t)WPT(c);
        break;
    default:
        return false;
    }
    for (; *s == '*' || *s == 'C' || *s == 'D' || *s == 'R' ||
           (*s >= '0' && *s <= '9');
         s++)
        if (*s == '*')
            *out = (uint8_t)WPT(c);
    if (*s == '&')
        return false;
    *pp = s;
    return true;
}

static bool wlib_named(cc *c, const char *nm, wlsig *g);

static bool wlib(cc *c, uint32_t ref, wlsig *g)
{
    const sym *y;
    char nm[128];

    if (RKIND(ref) != RK_SYM)
        return false;
    y = &c->syms[RIDX(ref)];
    if (!y->name || y->body || sym_attrs(c, RIDX(ref))->asmname ||
        vintern_ents[y->name].len >= sizeof nm)
        return false;
    memcpy(nm, vintern_ents[y->name].s, vintern_ents[y->name].len);
    nm[vintern_ents[y->name].len] = 0;
    return wlib_named(c, nm, g);
}

/* the library function nm's prototype (cc_builtin_library_signature) as wasm types */
static bool wlib_named(cc *c, const char *nm, wlsig *g)
{
    const char *p;
    int enc;

    p = cc_builtin_library_signature(nm, &enc);
    if (!p || !wlib_type(c, &p, enc, &g->r))
        return false;
    g->np = 0;
    g->va = false;
    while (*p) {
        if (*p == '.') {
            g->va = true;
            break;
        }
        if (g->np == 16 || !wlib_type(c, &p, enc, &g->p[g->np]) ||
            g->p[g->np] == WT_NONE)
            return false;
        g->np++;
    }
    return true;
}

/* the value on the stack from wasm type a to b (an argument to a library prototype) */
static void wretype(ecx *e, int a, int b, bool sgn)
{
    if (a == b)
        return;
    if (a == WT_I32 && b == WT_I64)
        wi(e, sgn ? "i64.extend_i32_s" : "i64.extend_i32_u");
    else if (a == WT_I64 && b == WT_I32)
        wi(e, "i32.wrap_i64");
    else if (a == WT_F32 && b == WT_F64)
        wi(e, "f64.promote_f32");
    else if (a == WT_F64 && b == WT_F32)
        wi(e, "f32.demote_f64");
    else if ((a == WT_I32 || a == WT_I64) && (b == WT_F32 || b == WT_F64)) {
        char op[32];

        snprintf(op, sizeof op, "%s.convert_%s_%c", wt_name[b], wt_name[a],
                 sgn ? 's' : 'u');
        wi(e, op);
    } else if ((a == WT_F32 || a == WT_F64) && (b == WT_I32 || b == WT_I64)) {
        char op[32];

        snprintf(op, sizeof op, "%s.trunc_sat_%s_s", wt_name[b], wt_name[a]);
        wi(e, op);
    }
}

/* a variadic argument's place in the buffer: size and alignment (clang's emitVoidPtrVAArg) */
static void wva_slot(cc *c, ast_qualified_type t, uint64_t *size,
                     uint32_t *align, bool *ind)
{
    wabi a = wclassify(c, t);

    *ind = a.k == WA_IND;
    if (*ind) {
        *size = *align = WASM32(c) ? 4 : 8;
        return;
    }
    /* slots of at least 4 bytes (clang's SlotSize: a 2-byte record takes 4) */
    *size = (tsize(c, t) + 3) & ~(uint64_t)3;
    *align = talign(c, t) < 4 ? 4 : talign(c, t);
}

/* push an argument of type t passed as a (the value of node n) */
static void warg(ecx *e, uint32_t n, ast_qualified_type t, wabi a)
{
    cc *c = e->c;

    switch (a.k) {
    case WA_IGNORE:
        wexpr(e, n, false);
        return;
    case WA_SCALAR:
        wexpr(e, n, true);
        if (is_record(c, t)) {
            wlv l = {.k = WL_MEM};

            wload(e, &l, a.ft);
        }
        return;
    case WA_PAIR: {
        uint32_t ta = wtmp(e, WPT(c));
        ast_qualified_type pt = wpart_ty(c, a);
        uint64_t es = tsize(c, pt);

        wexpr(e, n, true);
        wset(e, ta);
        for (uint32_t j = 0; j < a.n; j++) {
            wlv l = {.k = WL_MEM, .off = j * es};

            if (is_bvec(c, a.ft))
                l.off = j / 8, l.bf = 1, l.width = 1, l.bitoff = j % 8;
            wget(e, ta);
            wload(e, &l, pt);
            wretype(e, wty(c, pt), a.st, is_signed(c, pt));
        }
        wfree(e, ta);
        return;
    }
    default: {
        /* a copy the callee may change */
        uint64_t sl =
            wslot(e, tsize(c, t), talign(c, t) > 8 ? talign(c, t) : 8);

        wslot_addr(e, sl);
        wexpr(e, n, true);
        wcopy(e, tsize(c, t));
        wslot_addr(e, sl);
        return;
    }
    }
}

/* alloca(a): below __stack_pointer, given back on return */
static int walloca(ecx *e, uint32_t a)
{
    cc *c = e->c;
    uint32_t t = wtmp(e, WPT(c));

    e->w->dyn = true;
    wi(e, "global.get\t__stack_pointer");
    wexpr(e, a, true);
    wconv(e, N(a)->ty, prim(AST_TYPE_UNSIGNED_LONG));
    wpconst(e, 15);
    wpop(e, "add");
    wpconst(e, -16);
    wpop(e, "and");
    wpop(e, "sub");
    wtee(e, t);
    wi(e, "global.set\t__stack_pointer");
    wget(e, t);
    wfree(e, t);
    return WPT(c);
}

/* with -mllvm -wasm-enable-sjlj: 1 a call to setjmp (_setjmp), 2 to longjmp (_longjmp), else 0 */
VPRIV int wsjlj_kind(cc *c, uint32_t n)
{
    uint32_t ref;
    const sym *y;

    if (!c->o->wasm_sjlj || N(n)->op != AST_NODE_CALL ||
        !(ref = wcallee(c, N(n)->a)) || RKIND(ref) != RK_SYM)
        return 0;
    y = &c->syms[RIDX(ref)];
    if (!y->name || y->sc == AST_STORAGE_STATIC)
        return 0;
    return EM_IDENT_IS(y->name, "setjmp") || EM_IDENT_IS(y->name, "_setjmp") ? 1
           : EM_IDENT_IS(y->name, "longjmp") || EM_IDENT_IS(y->name, "_longjmp")
               ? 2
               : 0;
}

/* setjmp(env) at site k: the value a longjmp resumed with, else __wasm_setjmp and 0 */
static int wsetjmp(ecx *e, uint32_t n, bool want)
{
    cc *c = e->c;
    wst *W = e->w;
    const node *x = N(n);
    uint32_t k = 0;

    while (k < W->nsj && W->sj[k] != n)
        k++;
    if (k == W->nsj || x->c != 1)
        efatal(e, x->loc, "wasm: setjmp here is not supported");
    wget(e, W->sjl);
    wconst(e, WT_I32, k + 1);
    wi(e, "i32.eq");
    wblock(e, "if\ti32", WF_IF);
    wconst(e, WT_I32, 0);
    wset(e, W->sjl);
    wget(e, W->sjv);
    wboundary(e, "else", WF_ELSE);
    wexpr(e, c->lists[x->b], true);
    wconst(e, WT_I32, k + 1);
    wslot_addr(e, W->sjfid);
    wi(e, "call\t__wasm_setjmp");
    wconst(e, WT_I32, 0);
    wend(e, "end_if");
    if (!want) {
        wi(e, "drop");
        return WT_NONE;
    }
    return WT_I32;
}

/* longjmp(env, val): __wasm_longjmp throws __c_longjmp */
static int wlongjmp(ecx *e, uint32_t n)
{
    cc *c = e->c;
    const node *x = N(n);
    uint32_t a1;

    if (x->c != 2)
        efatal(e, x->loc, "wasm: longjmp with %u arguments", x->c);
    a1 = c->lists[x->b + 1];
    wexpr(e, c->lists[x->b], true);
    wexpr(e, a1, true);
    if (wty(c, N(a1)->ty) != WT_I32)
        wconv(e, N(a1)->ty, prim(AST_TYPE_INT));
    vtext_string_append(&e->w->decl,
                        WASM32(c) ? "__wasm_longjmp\t(i32, i32) -> ()\n"
                                  : "__wasm_longjmp\t(i64, i32) -> ()\n");
    wi(e, "call\t__wasm_longjmp");
    wflow_reject(e);
    wi(e, "unreachable");
    return WT_NONE;
}

/*
 * A call to a C library function that is one wasm instruction: clang makes
 * these its intrinsics at every -O (emscripten has no math errno), unless
 * -fno-builtin.  Returns the instruction ("f64.floor"), NULL: not one.
 */
static const char *wmath_insn(cc *c, uint32_t ref, const ctype *f)
{
    static const struct {
        const char *name, *op[2];
        uint8_t ar;
    } tab[] = {
        {"sqrt", {"f64.sqrt", "f32.sqrt"}, 1},
        {"floor", {"f64.floor", "f32.floor"}, 1},
        {"ceil", {"f64.ceil", "f32.ceil"}, 1},
        {"trunc", {"f64.trunc", "f32.trunc"}, 1},
        {"fabs", {"f64.abs", "f32.abs"}, 1},
        {"rint", {"f64.nearest", "f32.nearest"}, 1},
        {"nearbyint", {"f64.nearest", "f32.nearest"}, 1},
        {"roundeven", {"f64.nearest", "f32.nearest"}, 1},
        {"copysign", {"f64.copysign", "f32.copysign"}, 2},
    };
    const sym *y;
    const char *nm;
    uint32_t len;
    int fk;

    if (c->o->no_builtin || !ref || RKIND(ref) != RK_SYM)
        return NULL;
    y = &c->syms[RIDX(ref)];
    if (!y->name || y->sc == AST_STORAGE_STATIC ||
        sym_attrs(c, RIDX(ref))->asmname ||
        (f->flags & (AST_TYPE_FLAG_NO_PROTOTYPE | AST_TYPE_FLAG_VARIADIC)))
        return NULL;
    nm = vintern_ents[y->name].s;
    len = vintern_ents[y->name].len;
    fk = KIND(c, f->base);
    if (fk != AST_TYPE_DOUBLE && fk != AST_TYPE_FLOAT)
        return NULL;
    for (uint32_t i = 0; i < sizeof tab / sizeof *tab; i++) {
        size_t tl = strlen(tab[i].name);

        if (len != tl + (fk == AST_TYPE_FLOAT) || memcmp(nm, tab[i].name, tl) ||
            (fk == AST_TYPE_FLOAT && nm[tl] != 'f'))
            continue;
        if (f->n != tab[i].ar)
            return NULL;
        for (uint32_t j = 0; j < f->n; j++)
            if (KIND(c, c->params[f->aux + j]) != fk)
                return NULL;
        return tab[i].op[fk == AST_TYPE_FLOAT];
    }
    return NULL;
}

/*
 * __builtin_constant_p, as the arm64 generator without its inliner: 1 if the
 * front end folds the operand (a pointer only as a string literal at offset
 * 0) or it reads a character of a literal; at -O1 and up also a local never
 * written after its constant initializer; else 0.
 */
VPRIV int wconstant_p(ecx *e, uint32_t a)
{
    cc *c = e->c;
    cc_value cv;
    ast_qualified_type at = N(a)->ty;
    uint32_t r = a;

    if (cc_eval(c, a, &cv) &&
        (cv.kind == CC_VALUE_INTEGER || cv.kind == CC_VALUE_FLOAT ||
         (cv.kind == CC_VALUE_ADDRESS && cv.str && cv.i == 0 && !cv.sym &&
          !cv.label)))
        return 1;
    if (side_effects(c, a) || !(is_integer(c, at) || is_flt(c, at)))
        return 0;
    while (N(r)->op == AST_NODE_CAST &&
           (N(r)->aux == AST_CAST_INTEGER || N(r)->aux == AST_CAST_NOP))
        r = N(r)->a;
    if (N(r)->op == AST_NODE_INDEX && cc_eval(c, N(r)->b, &cv) &&
        cv.kind == CC_VALUE_INTEGER) {
        uint32_t s = N(r)->a;

        while (N(s)->op == AST_NODE_CAST &&
               (N(s)->aux == AST_CAST_ARRAY_DECAY || N(s)->aux == AST_CAST_NOP))
            s = N(s)->a;
        if (N(s)->op == AST_NODE_STRING && cv.i >= 0 &&
            (uint64_t)cv.i < c->strs[N(s)->a].n)
            return 1;
    }
    if (c->o->opt && N(r)->op == AST_NODE_VARIABLE) {
        uint32_t s = N(r)->a;
        const sym *y = &c->syms[s];

        if (is_local_var(c, s) && y->sc != AST_STORAGE_STATIC &&
            !(AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) & AST_QUALIFIER_VOLATILE) &&
            !(y->flags & AST_SYMBOL_FLAG_ADDRESS_TAKEN) &&
            !(e->E->sflags[s] & (SA_WRITTEN | SA_CWRITE)) && y->body &&
            cc_eval(c, y->body, &cv) && cv.kind == CC_VALUE_INTEGER)
            return 1;
    }
    return 0;
}

VPRIV int wcall(ecx *e, uint32_t n, bool want)
{
    cc *c = e->c;
    const node *x = N(n);
    ast_qualified_type ct = N(x->a)->ty,
                       ft = is_ptr(c, ct) ? T(c, ct)->base : ct;
    const ctype *f = T(c, ft);
    uint32_t ref = wcallee(c, x->a);
    wabi r = wclassify_ret(c, f->base);
    bool va = (f->flags & AST_TYPE_FLAG_VARIADIC) != 0,
         noproto = (f->flags & AST_TYPE_FLAG_NO_PROTOTYPE) != 0;
    uint64_t rsl = 0, vbuf_slot = 0, vsize = 0;
    tbuf *sig = &e->w->sig;
    const char *sp;
    int k;

    if (x->aux == AST_CALL_MUSTTAIL)
        efatal(
            e, x->loc,
            "cannot guarantee the tail call 'musttail' requires: WebAssembly");
    uint32_t nfix = f->n;
    wlsig lg;
    bool
        lib = false,
        chk =
            false; /* chk: a fortified call as the plain one, lg its prototype */

    uint32_t def = 0;
    uint32_t na =
        x->c; /* the arguments passed (a fortified call drops the object size) */
    i128 constant;

    if (c->o->opt && !e->E->noopt && em_const_strcmp(c, n, &constant)) {
        if (want)
            wconst(e, WT_I32, (int64_t)constant);
        return want ? WT_I32 : WT_NONE;
    }

    if (ref && RKIND(ref) == RK_NAME && na >= 3 &&
        cc_builtin_library_kind(RIDX(ref)) == CC_LIBRARY_KIND_CHECKED) {
        /* __builtin___X_chk whose check cannot fail: the plain X, as clang */
        cc_value ov, lv;
        bool oc = cc_eval(c, c->lists[x->b + na - 1], &ov) &&
                  ov.kind == CC_VALUE_INTEGER;
        bool lc = na >= 4 && cc_eval(c, c->lists[x->b + na - 2], &lv) &&
                  lv.kind == CC_VALUE_INTEGER;
        uint64_t osz = oc ? (uint64_t)ov.i : 0;
        int64_t p;

        if (WASM32(c) && osz == 0xffffffffu)
            osz = ~(uint64_t)0; /* (size_t)-1: the unknown object size */
        p = cc_builtin_checked_simplify(RIDX(ref), (int)na, oc, osz, lc,
                                        lc ? (uint64_t)lv.i : 0);

        /* (called with the plain function's prototype: the builtin's type has the object size) */
        if (p >= 0 && !side_effects(c, c->lists[x->b + na - 1]) &&
            wlib_named(c, cc_builtin_name_get(p) + 10, &lg) && !lg.va &&
            lg.np == na - 1) {
            ref = REF(RK_NAME, (uint32_t)p);
            na--;
            chk = true;
        }
    }
    if (ref && RKIND(ref) == RK_SYM && na == 1 &&
        !(c->syms[RIDX(ref)].flags & AST_SYMBOL_FLAG_DEFINED) &&
        EM_IDENT_IS(c->syms[RIDX(ref)].name, "alloca"))
        return walloca(
            e,
            c->lists[x->b]); /* clang: alloca is a builtin, declared or not */
    switch (wsjlj_kind(c, n)) {
    case 1:
        return wsetjmp(e, n, want);
    case 2:
        return wlongjmp(e, n);
    }
    {
        const char *mi = wmath_insn(c, ref, f);

        if (mi && na == f->n) {
            /* sqrt(x): f64.sqrt; the arguments converted to the parameters' type */
            for (uint32_t i = 0; i < na; i++) {
                uint32_t a = c->lists[x->b + i];

                wexpr(e, a, true);
                if (AST_QUALIFIED_TYPE_UNQUALIFIED(N(a)->ty) !=
                    AST_QUALIFIED_TYPE_UNQUALIFIED(f->base))
                    wconv(e, N(a)->ty, f->base);
            }
            wi(e, mi);
            if (!want) {
                wi(e, "drop");
                return WT_NONE;
            }
            return wty(c, f->base);
        }
    }
    if (noproto && ref && RKIND(ref) == RK_SYM && c->syms[RIDX(ref)].body &&
        N(c->syms[RIDX(ref)].body)->op == AST_NODE_BLOCK &&
        c->syms[RIDX(ref)].kind == AST_SYMBOL_FUNCTION)
        def = RIDX(
            ref); /* a K&R definition here: its parameters, extra arguments dropped */
    if (chk || (!def && noproto && ref && wlib(c, ref, &lg) &&
                (lg.va ? na >= lg.np : na == lg.np))) {
        /* clang: an implicitly declared library function has its library prototype */
        bool ok = true;

        for (uint32_t i = 0; i < na; i++) {
            int ak = wty(c, N(c->lists[x->b + i])->ty);

            ok &= ak != WT_MEM && ak != WT_NONE;
        }
        if (ok) {
            lib = true;
            va = lg.va;
            nfix = lg.np;
            r = VCC_LITERAL(wabi,
                            (uint8_t)(lg.r == WT_NONE ? WA_IGNORE : WA_SCALAR),
                            lg.r, f->base, 0);
        }
    }

    if (r.k == WA_IND) {
        rsl = wslot(e, tsize(c, f->base),
                    talign(c, f->base) > 8 ? talign(c, f->base) : 8);
        wslot_addr(e, rsl);
    }
    if (va) {
        /* the variadic arguments' buffer, laid out first */
        uint32_t mal = 1;

        for (uint32_t i = nfix; i < na; i++) {
            uint64_t sz;
            uint32_t al;
            bool ind;

            wva_slot(c, N(c->lists[x->b + i])->ty, &sz, &al, &ind);
            vsize = (vsize + al - 1) & ~(uint64_t)(al - 1);
            vsize += sz;
            if (al > mal)
                mal = al;
        }
        if (na > nfix)
            vbuf_slot = wslot(e, vsize, mal > 16 ? mal : 16);
    }
    {
        uint64_t vo = 0;

        for (uint32_t i = 0; i < na; i++) {
            uint32_t an = c->lists[x->b + i];
            ast_qualified_type at = N(an)->ty;

            if (va && i >= nfix) {
                uint64_t sz;
                uint32_t al;
                bool ind;
                wlv l = {.k = WL_MEM};

                wva_slot(c, at, &sz, &al, &ind);
                vo = (vo + al - 1) & ~(uint64_t)(al - 1);
                wslot_addr(e, vbuf_slot + vo);
                if (ind) {
                    warg(e, an, at,
                         VCC_LITERAL(wabi, WA_IND, (uint8_t)WPT(c), at, 0));
                    wiu(e, WASM32(c) ? "i32.store" : "i64.store", 0);
                } else {
                    wexpr(e, an, true);
                    wstore(e, &l, at);
                }
                vo += sz;
                continue;
            }
            if (def) {
                const node *bd = N(c->syms[def].body);

                if (i >= bd->aux) {
                    wexpr(e, an, false);
                    continue;
                }
                {
                    ast_qualified_type pt =
                        wpromote(c, c->syms[c->lists[bd->a + i]].ty);
                    wabi pa = wclassify(c, pt), aa = wclassify(c, at);

                    warg(e, an, at, aa);
                    if (pa.k == WA_SCALAR && aa.k == WA_SCALAR)
                        wretype(e, aa.st, pa.st, is_signed(c, at));
                    else if (pa.k != aa.k ||
                             (pa.k == WA_SCALAR && pa.st != aa.st))
                        efatal(e, x->loc,
                               "wasm: argument %u does not match the K&R "
                               "definition's parameter",
                               i + 1);
                }
                continue;
            }
            warg(e, an, at, wclassify(c, at));
            if (lib)
                wretype(e, wty(c, at), lg.p[i], is_signed(c, at));
        }
    }
    if (def) {
        /* parameters the call does not pass: zero */
        const node *bd = N(c->syms[def].body);

        for (uint32_t i = na; i < bd->aux; i++) {
            wabi pa =
                wclassify(c, wpromote(c, c->syms[c->lists[bd->a + i]].ty));

            for (uint32_t j = 0; j < wparts(pa); j++) {
                if (pa.st == WT_F32 || pa.st == WT_F64)
                    wfconst(e, pa.st, 0);
                else
                    wconst(e, pa.st, 0);
            }
        }
    }
    if (va) {
        if (na > nfix)
            wslot_addr(e, vbuf_slot);
        else
            wpconst(e, 0);
    }
    /* the signature as called */
    sig->n = 0;
    if (lib) {
        vtext_char_append(sig, '(');
        for (uint32_t i = 0; i < lg.np; i++) {
            if (i)
                vtext_string_append(sig, ", ");
            vtext_string_append(sig, wt_name[lg.p[i]]);
        }
        if (lg.va) {
            if (lg.np)
                vtext_string_append(sig, ", ");
            vtext_string_append(sig, wt_name[WPT(c)]);
        }
        vtext_string_append(sig, ") -> (");
        vtext_string_append(sig, wt_name[lg.r]);
        vtext_char_append(sig, ')');
    } else {
        wsig(e, sig, ft, noproto && !def ? n : 0, def, NULL);
    }
    vtext_char_append(sig, 0);
    sp = sig->p;
    if (ref) {
        tbuf *b = &e->w->b;

        claim_ref(e, ref);
        wdecl(e, ref, ft, noproto || lib ? sp : NULL);
        vtext_string_append(b, "\tcall\t");
        wfname(c, b, ref);
        vtext_char_append(b, '\n');
    } else {
        tbuf *b = &e->w->b;

        wexpr(e, x->a, true);
        vtext_string_append(b, "\tcall_indirect\t__indirect_function_table, ");
        vtext_string_append(b, sp);
        vtext_char_append(b, '\n');
    }
    if (r.k == WA_IND) {
        if (!want)
            return WT_NONE;
        wslot_addr(e, rsl);
        return WPT(c);
    }
    if (lib) {
        /* the library's result as the implicit declaration's int */
        int fk = wty(c, f->base);

        if (!want) {
            if (lg.r != WT_NONE)
                wi(e, "drop");
            return WT_NONE;
        }
        if (lg.r == WT_NONE) {
            if (fk == WT_NONE)
                return WT_NONE;
            wconst(e, fk, 0);
            return fk;
        }
        wretype(e, lg.r, fk, true);
        return fk;
    }
    if (r.k == WA_IGNORE) {
        if (want && is_record(c, f->base)) {
            wslot_addr(e, wslot(e, 1, 1)); /* an empty record: any address */
            return WPT(c);
        }
        return WT_NONE;
    }
    if (is_record(c, f->base) || is_vec(c, f->base)) {
        /* a single-element record or one-lane vector: back into memory */
        uint64_t sl = wslot(e, tsize(c, f->base), talign(c, f->base));
        uint32_t t = wtmp(e, r.st);
        wlv l = {.k = WL_MEM};

        wset(e, t);
        if (!want) {
            wfree(e, t);
            return WT_NONE;
        }
        wslot_addr(e, sl);
        wget(e, t);
        wstore(e, &l, r.ft);
        wfree(e, t);
        wslot_addr(e, sl);
        return WPT(c);
    }
    k = r.st;
    return k;
}

/* ---------------- va_arg ---------------- */

static int wvaarg(ecx *e, uint32_t n)
{
    cc *c = e->c;
    const node *x = N(n);
    ast_qualified_type t = x->ty, vt = N(x->a)->ty;
    uint64_t sz;
    uint32_t al;
    bool ind;
    uint32_t tp = wtmp(e, WPT(c)), ta = UINT32_MAX;
    wlv l;
    int k = wty(c, t);

    wva_slot(c, t, &sz, &al, &ind);
    wlval(e, x->a, &l, vt);
    if (l.k == WL_MEM) {
        ta = wtmp(e, WPT(c));
        wtee(e, ta);
        wget(e, ta);
    }
    wload(e, &l, vt);
    if (al > 4) {
        wpconst(e, al - 1);
        wpop(e, "add");
        wpconst(e, -(int64_t)al);
        wpop(e, "and");
    }
    wtee(e, tp);
    wpconst(e, (int64_t)((sz + 3) & ~(uint64_t)3));
    wpop(e, "add");
    wstore(e, &l, vt);
    if (ta != UINT32_MAX)
        wfree(e, ta);
    wget(e, tp);
    wfree(e, tp);
    if (ind) {
        wiu(e, WASM32(c) ? "i32.load" : "i64.load", 0);
        return WPT(c);
    }
    if (k == WT_MEM)
        return WPT(c);
    {
        wlv m = {.k = WL_MEM};

        wload(e, &m, t);
    }
    return k;
}

/* ---------------- builtins ---------------- */

static uint32_t warg_n(cc *c, uint32_t n, uint32_t i)
{
    return c->lists[N(n)->b + i];
}

/* bits of a 16/32/64-bit value reversed bytewise, the value on the stack as k (i32/i64) */
static void wbswap(ecx *e, int k, int bytes)
{
    uint32_t t = wtmp(e, k), r = wtmp(e, k);

    wset(e, t);
    wconst(e, k, 0);
    wset(e, r);
    for (int i = 0; i < bytes; i++) {
        /* r |= ((t >> 8i) & 0xff) << 8(bytes-1-i) */
        wget(e, r);
        wget(e, t);
        if (i) {
            wconst(e, k, 8 * i);
            wop(e, k, "shr_u");
        }
        wconst(e, k, 0xff);
        wop(e, k, "and");
        if (bytes - 1 - i) {
            wconst(e, k, 8 * (bytes - 1 - i));
            wop(e, k, "shl");
        }
        wop(e, k, "or");
        wset(e, r);
    }
    wget(e, r);
    wfree(e, t);
    wfree(e, r);
}

/* ---------------- builtins: overflow, atomics, vectors ---------------- */

/* __builtin_{add,sub,mul}_overflow(a, b, &r): exact in 128 bits, then does r hold it */
static int wbi_overflow(ecx *e, uint32_t n)
{
    cc *c = e->c;
    const node *x = N(n);
    uint32_t a = warg_n(c, n, 0), b = warg_n(c, n, 1), p = warg_n(c, n, 2);
    ast_qualified_type ta = N(a)->ty, tb = N(b)->ty, rt = T(c, N(p)->ty)->base;
    int op = x->aux == CC_BUILTIN_ADD_OVERFLOW   ? LEX_TOKEN_PLUS
             : x->aux == CC_BUILTIN_SUB_OVERFLOW ? LEX_TOKEN_MINUS
                                                 : LEX_TOKEN_STAR;
    /* u64 * u64 needs all 128 bits unsigned; every other case fits signed */
    ast_qualified_type v =
        op == LEX_TOKEN_STAR && !is_signed(c, ta) && !is_signed(c, tb)
            ? prim(AST_TYPE_UINT128)
            : prim(AST_TYPE_INT128);
    uint32_t tr = wtmp(e, WPT(c)), tp = wtmp(e, WPT(c));
    wlv l = {.k = WL_MEM};

    if (w16(c, ta) || w16(c, tb))
        efatal(e, x->loc,
               "wasm: overflow builtins with __int128 operands are not "
               "supported yet");
    wexpr(e, a, true);
    w16conv(e, ta, v);
    wexpr(e, b, true);
    w16conv(e, tb, v);
    wexpr(e, p, true);
    wset(e, tp);
    w16arith(e, op, v, 0);
    wset(e, tr);
    wget(e, tp);
    wget(e, tr);
    w16conv(e, v, rt);
    wstore(e, &l, rt);
    wget(e, tr);
    w16conv(e, v, rt);
    w16conv(e, rt, v);
    wget(e, tr);
    w16cmp(e, LEX_TOKEN_EXCLAMATION_EQUAL, v);
    if (w16(c, rt) && is_signed(c, rt) != is_signed(c, v)) {
        /* the same 128 bits, the other signedness: the top bit set is out of range */
        wget(e, tr);
        wiu(e, "i64.load", 8);
        wconst(e, WT_I64, 0);
        wi(e, "i64.lt_s");
        wi(e, "i32.or");
    }
    wfree(e, tr);
    wfree(e, tp);
    return WT_I32;
}

/* the unsigned integer type of n bytes */
static ast_qualified_type wuint_n(ecx *e, uint64_t n)
{
    switch (n) {
    case 1:
        return prim(AST_TYPE_UNSIGNED_CHAR);
    case 2:
        return prim(AST_TYPE_UNSIGNED_SHORT);
    case 4:
        return prim(AST_TYPE_UNSIGNED_INT);
    case 8:
        return prim(AST_TYPE_UNSIGNED_LONG_LONG);
    default:
        efatal(e, e->curloc, "wasm: %llu-byte atomics are not supported",
               (unsigned long long)n);
    }
}

/*
 * __atomic_* and __sync_*: plain loads and stores, as clang does for wasm
 * without the atomics feature (one thread).
 */
static int wbi_atomic(ecx *e, uint32_t n, bool want)
{
    cc *c = e->c;
    const node *x = N(n);
    int id = x->aux;
    ast_qualified_type t =
        AST_QUALIFIED_TYPE_UNQUALIFIED(T(c, N(warg_n(c, n, 0))->ty)->base);
    uint64_t sz = tsize(c, t);
    bool gen = id == CC_BUILTIN_ATOMIC_LOAD || id == CC_BUILTIN_ATOMIC_STORE ||
               id == CC_BUILTIN_ATOMIC_EXCHANGE ||
               id == CC_BUILTIN_ATOMIC_CMPXCHG;
    ast_qualified_type vt = gen || !(is_integer(c, t) || is_ptr(c, t))
                                ? wuint_n(e, sz)
                                : t; /* the type moved */
    int nmo =
        id == CC_BUILTIN_ATOMIC_CMPXCHG_N || id == CC_BUILTIN_ATOMIC_CMPXCHG ? 2
        : id == CC_BUILTIN_SYNC_VAL_CAS || id == CC_BUILTIN_SYNC_BOOL_CAS ||
                id == CC_BUILTIN_SYNC_LOCK_RELEASE
            ? 0
            : 1;
    int nargs = (int)x->c, k = wty(c, vt);
    uint32_t tp = wtmp(e, WPT(c)), v1 = UINT32_MAX, v2 = UINT32_MAX, cur;
    wlv l = {.k = WL_MEM};

    wexpr(e, warg_n(c, n, 0), true);
    wset(e, tp);
    /* the operands (a pointer for the generic forms), then the orders and weak */
    for (int i = 1; i < nargs; i++) {
        uint32_t a = warg_n(c, n, (uint32_t)i);
        bool opnd = i < nargs - nmo && i <= 2;

        if (id == CC_BUILTIN_ATOMIC_CMPXCHG_N ||
            id == CC_BUILTIN_ATOMIC_CMPXCHG)
            opnd = i <= 2;
        if (!opnd) {
            wexpr(e, a, false);
            continue;
        }
        {
            /* the generic forms and cmpxchg's expected: pointers */
            bool ptr = gen || ((id == CC_BUILTIN_ATOMIC_CMPXCHG_N) && i == 1);
            uint32_t tv = wtmp(e, ptr ? WPT(c) : k);

            wexpr(e, a, true);
            if (!ptr && AST_QUALIFIED_TYPE_UNQUALIFIED(N(a)->ty) !=
                            AST_QUALIFIED_TYPE_UNQUALIFIED(vt))
                wconv(e, N(a)->ty, vt);
            wset(e, tv);
            if (i == 1)
                v1 = tv;
            else
                v2 = tv;
        }
    }
    cur = wtmp(e, k);
    switch (id) {
    case CC_BUILTIN_ATOMIC_LOAD_N:
        wget(e, tp);
        wload(e, &l, vt);
        break;
    case CC_BUILTIN_ATOMIC_LOAD:
        wget(e, v1);
        wget(e, tp);
        wcopy(e, sz);
        break;
    case CC_BUILTIN_ATOMIC_STORE_N:
    case CC_BUILTIN_SYNC_LOCK_RELEASE:
        wget(e, tp);
        if (id == CC_BUILTIN_SYNC_LOCK_RELEASE)
            wconst(e, k, 0);
        else
            wget(e, v1);
        wstore(e, &l, vt);
        break;
    case CC_BUILTIN_ATOMIC_STORE:
        wget(e, tp);
        wget(e, v1);
        wcopy(e, sz);
        break;
    case CC_BUILTIN_ATOMIC_EXCHANGE_N:
    case CC_BUILTIN_ATOMIC_EXCHANGE:
        wget(e, tp);
        wload(e, &l, vt);
        wset(e, cur);
        wget(e, tp);
        wget(e, v1);
        if (gen)
            wload(e, &l, vt);
        wstore(e, &l, vt);
        if (gen) {
            wget(e, v2);
            wget(e, cur);
            wstore(e, &l, vt);
        } else {
            wget(e, cur);
        }
        break;
    case CC_BUILTIN_ATOMIC_CMPXCHG_N:
    case CC_BUILTIN_ATOMIC_CMPXCHG:
    case CC_BUILTIN_SYNC_VAL_CAS:
    case CC_BUILTIN_SYNC_BOOL_CAS: {
        bool sync =
            id == CC_BUILTIN_SYNC_VAL_CAS || id == CC_BUILTIN_SYNC_BOOL_CAS;

        wget(e, tp);
        wload(e, &l, vt);
        wtee(e, cur);
        wget(e, v1);
        if (!sync)
            wload(e, &l, vt);
        wop(e, k, "eq");
        wblock(e, "if\ti32", WF_IF);
        wget(e, tp);
        wget(e, v2);
        if (gen)
            wload(e, &l, vt);
        wstore(e, &l, vt);
        wconst(e, WT_I32, 1);
        wboundary(e, "else", WF_ELSE);
        if (!sync) {
            wget(e, v1);
            wget(e, cur);
            wstore(e, &l, vt);
        }
        wconst(e, WT_I32, 0);
        wend(e, "end_if");
        if (id == CC_BUILTIN_SYNC_VAL_CAS) {
            wi(e, "drop");
            wget(e, cur);
        }
        break;
    }
    default: {
        /* fetch_op / op_fetch: add sub and or xor nand max min */
        int base = id >= CC_BUILTIN_ATOMIC_ADD_FETCH
                       ? id - CC_BUILTIN_ATOMIC_ADD_FETCH
                       : id - CC_BUILTIN_ATOMIC_FETCH_ADD;
        static const int bop[] = {LEX_TOKEN_PLUS, LEX_TOKEN_MINUS,
                                  LEX_TOKEN_AMPERSAND, LEX_TOKEN_PIPE,
                                  LEX_TOKEN_CARET};
        ast_qualified_type at = is_ptr(c, vt) ? prim(AST_TYPE_UNSIGNED_LONG)
                                : k == WT_I32 ? prim(AST_TYPE_INT)
                                              : vt;
        uint32_t nv = wtmp(e, k);

        wget(e, tp);
        wload(e, &l, vt);
        wtee(e, cur);
        wget(e, v1);
        if (base == 5) { /* nand: ~(cur & v) */
            warith(e, LEX_TOKEN_AMPERSAND, at, 0);
            wconst(e, wty(c, at), -1);
            warith(e, LEX_TOKEN_CARET, at, 0);
        } else if (base >= 6) { /* max/min: select(cur, v, cur > v) */
            bool sg = is_signed(c, vt);

            wget(e, cur);
            wget(e, v1);
            wop(e, k,
                base == 6 ? (sg ? "gt_s" : "gt_u") : (sg ? "lt_s" : "lt_u"));
            wop(e, k, "select");
        } else {
            warith(e, bop[base], at, 0);
        }
        if (base < 6)
            wconv(e, at, vt);
        wset(e, nv);
        wget(e, tp);
        wget(e, nv);
        wstore(e, &l, vt);
        wget(e, id >= CC_BUILTIN_ATOMIC_ADD_FETCH ? nv : cur);
        wfree(e, nv);
        break;
    }
    }
    wfree(e, cur);
    wfree(e, tp);
    if (v1 != UINT32_MAX)
        wfree(e, v1);
    if (v2 != UINT32_MAX)
        wfree(e, v2);
    {
        int rk = wty(c, x->ty);

        if (rk == WT_NONE)
            return WT_NONE;
        if (id == CC_BUILTIN_ATOMIC_CMPXCHG_N ||
            id == CC_BUILTIN_ATOMIC_CMPXCHG || id == CC_BUILTIN_SYNC_BOOL_CAS)
            return WT_I32;
        if (AST_QUALIFIED_TYPE_UNQUALIFIED(vt) !=
            AST_QUALIFIED_TYPE_UNQUALIFIED(x->ty))
            wconv(e, vt, x->ty);
        (void)want;
        return rk;
    }
}

/* __builtin_shufflevector / __builtin_convertvector: lane by lane */
static int wbi_vector(ecx *e, uint32_t n)
{
    cc *c = e->c;
    const node *x = N(n);
    uint32_t a0 = warg_n(c, n, 0);
    ast_qualified_type at = N(a0)->ty, ae = T(c, at)->base,
                       re = T(c, x->ty)->base;
    uint32_t na = T(c, at)->ext ?: T(c, at)->n,
             nr = T(c, x->ty)->ext ?: T(c, x->ty)->n;
    bool sh = x->aux == CC_BUILTIN_SHUFFLEVECTOR;
    uint32_t ta = wtmp(e, WPT(c)), tb = wtmp(e, WPT(c));
    uint64_t sl = wslot(e, tsize(c, x->ty), 16);

    wexpr(e, a0, true);
    wset(e, ta);
    if (sh) {
        wexpr(e, warg_n(c, n, 1), true);
        wset(e, tb);
    }
    for (uint32_t i = 0; i < nr; i++) {
        wlv d = {.k = WL_MEM, .off = i * tsize(c, re)};

        if (is_bvec(c, x->ty))
            d.off = i / 8, d.bf = 1, d.width = 1, d.bitoff = i % 8;
        wslot_addr(e, sl);
        if (sh) {
            int64_t kx = (int64_t)c->ipool[N(warg_n(c, n, 2 + i))->a];

            if (kx < 0) {
                int rk = wty(c, re);

                if (rk == WT_F32 || rk == WT_F64)
                    wfconst(e, rk, 0);
                else if (rk == WT_MEM) {
                    wget(e, ta);
                } else
                    wconst(e, rk, 0);
            } else {
                wlv s = {
                    .k = WL_MEM,
                    .off =
                        (uint64_t)(kx < (int64_t)na ? kx : kx - (int64_t)na) *
                        tsize(c, ae)};

                if (is_bvec(c, at)) {
                    unsigned j = kx < (int64_t)na ? kx : kx - na;
                    s.off = j / 8, s.bf = 1, s.width = 1, s.bitoff = j % 8;
                }
                wget(e, kx < (int64_t)na ? ta : tb);
                wload(e, &s, ae);
            }
        } else {
            wlv s = {.k = WL_MEM, .off = i * tsize(c, ae)};

            if (is_bvec(c, at))
                s.off = i / 8, s.bf = 1, s.width = 1, s.bitoff = i % 8;
            wget(e, ta);
            wload(e, &s, ae);
            wconv(e, ae, re);
        }
        wstore(e, &d, re);
    }
    wfree(e, ta);
    wfree(e, tb);
    wslot_addr(e, sl);
    return WPT(c);
}

VPRIV int wbuiltin(ecx *e, uint32_t n, bool want)
{
    cc *c = e->c;
    const node *x = N(n);
    int k = wty(c, x->ty);
    cc_value cv;

    if (x->op == AST_NODE_VA_ARG)
        return wvaarg(e, n);
    switch (x->aux) {
    case CC_BUILTIN_VA_START: {
        wlv l;

        if (e->w->vap == UINT32_MAX)
            efatal(e, x->loc,
                   "va_start in a function without variable arguments");
        wlval(e, warg_n(c, n, 0), &l, c->t_valist);
        wget(e, e->w->vap);
        wstore(e, &l, c->t_valist);
        return WT_NONE;
    }
    case CC_BUILTIN_VA_END:
        wexpr(e, warg_n(c, n, 0), false);
        return WT_NONE;
    case CC_BUILTIN_VA_COPY: {
        wlv l;

        wlval(e, warg_n(c, n, 0), &l, c->t_valist);
        wexpr(e, warg_n(c, n, 1), true);
        wstore(e, &l, c->t_valist);
        return WT_NONE;
    }
    case CC_BUILTIN_EXPECT:
    case CC_BUILTIN_EXPECT_PROB:
        for (uint32_t i = 1; i < x->c; i++)
            wexpr(e, warg_n(c, n, i), false);
        return wexpr(e, warg_n(c, n, 0), want);
    case CC_BUILTIN_ASSUME_ALIGNED:
    case CC_BUILTIN_EXTRACT_RETURN_ADDRESS:
        for (uint32_t i = 1; i < x->c; i++)
            wexpr(e, warg_n(c, n, i), false);
        return wexpr(e, warg_n(c, n, 0), want);
    case CC_BUILTIN_ASSUME:
        return WT_NONE;
    case CC_BUILTIN_ASSUME_SEPARATE_STORAGE:
    case CC_BUILTIN_PREFETCH:
        for (uint32_t i = 0; i < x->c; i++)
            wexpr(e, warg_n(c, n, i), false);
        return WT_NONE;
    case CC_BUILTIN_UNREACHABLE:
    case CC_BUILTIN_TRAP:
    case CC_BUILTIN_DEBUGTRAP:
        wflow_reject(e);
        wi(e, "unreachable");
        return WT_NONE;
    case CC_BUILTIN_RETURN_ADDRESS:
    case CC_BUILTIN_FRAME_ADDRESS: {
        /* level 0: the frame (on the shadow stack, below the caller's); others: 0 */
        cc_value lv;

        if (cc_eval(c, warg_n(c, n, 0), &lv) && lv.kind == CC_VALUE_INTEGER &&
            lv.i == 0) {
            wget(e, wfp(e));
            return WPT(c);
        }
        wexpr(e, warg_n(c, n, 0), false);
        wpconst(e, 0);
        return WPT(c);
    }
    case CC_BUILTIN_ALLOCA:
    case CC_BUILTIN_ALLOCA_UNINITIALIZED: {
        int kind = walloca(e, warg_n(c, n, 0));

        for (uint32_t i = 0; i < e->w->nvb; ++i) {
            wi(e, "global.get\t__stack_pointer");
            wset(e, e->w->vb[i].sp);
        }
        return kind;
    }
    case CC_BUILTIN_CLZ:
    case CC_BUILTIN_CLZL:
    case CC_BUILTIN_CLZLL:
    case CC_BUILTIN_CTZ:
    case CC_BUILTIN_CTZL:
    case CC_BUILTIN_CTZLL:
    case CC_BUILTIN_POPCOUNT:
    case CC_BUILTIN_POPCOUNTL:
    case CC_BUILTIN_POPCOUNTLL:
    case CC_BUILTIN_PARITY:
    case CC_BUILTIN_PARITYL:
    case CC_BUILTIN_PARITYLL: {
        uint32_t a = warg_n(c, n, 0);
        ast_qualified_type at = N(a)->ty;
        int ak = wty(c, at);
        int b = x->aux;
        const char *op = (b == CC_BUILTIN_CLZ || b == CC_BUILTIN_CLZL ||
                          b == CC_BUILTIN_CLZLL)
                             ? "clz"
                         : (b == CC_BUILTIN_CTZ || b == CC_BUILTIN_CTZL ||
                            b == CC_BUILTIN_CTZLL)
                             ? "ctz"
                             : "popcnt";

        wexpr(e, a, true);
        if (ak == WT_MEM)
            efatal(e, x->loc,
                   "wasm: 128-bit bit counting is not supported yet");
        wop(e, ak, op);
        if (b == CC_BUILTIN_PARITY || b == CC_BUILTIN_PARITYL ||
            b == CC_BUILTIN_PARITYLL) {
            wconst(e, ak, 1);
            wop(e, ak, "and");
        }
        if (ak == WT_I64 && k == WT_I32)
            wi(e, "i32.wrap_i64");
        return k;
    }
    case CC_BUILTIN_FFS:
    case CC_BUILTIN_FFSL:
    case CC_BUILTIN_FFSLL: {
        uint32_t a = warg_n(c, n, 0);
        int ak = wty(c, N(a)->ty);
        uint32_t t = wtmp(e, ak);

        /* x ? ctz(x) + 1 : 0 */
        wexpr(e, a, true);
        wtee(e, t);
        wop(e, ak, "ctz");
        wconst(e, ak, 1);
        wop(e, ak, "add");
        wconst(e, ak, 0);
        wget(e, t);
        wop(e, ak, "eqz");
        wi(e, "i32.eqz");
        wop(e, ak, "select");
        if (ak == WT_I64)
            wi(e, "i32.wrap_i64");
        wfree(e, t);
        return WT_I32;
    }
    case CC_BUILTIN_CLRSB:
    case CC_BUILTIN_CLRSBL:
    case CC_BUILTIN_CLRSBLL: {
        uint32_t a = warg_n(c, n, 0);
        int ak = wty(c, N(a)->ty);
        uint32_t t = wtmp(e, ak);

        /* clz(x ^ (x >> (bits-1))) - 1 */
        wexpr(e, a, true);
        wtee(e, t);
        wget(e, t);
        wconst(e, ak, ak == WT_I64 ? 63 : 31);
        wop(e, ak, "shr_s");
        wop(e, ak, "xor");
        wop(e, ak, "clz");
        wconst(e, ak, 1);
        wop(e, ak, "sub");
        if (ak == WT_I64)
            wi(e, "i32.wrap_i64");
        wfree(e, t);
        return WT_I32;
    }
    case CC_BUILTIN_BSWAP16:
    case CC_BUILTIN_BSWAP32:
    case CC_BUILTIN_BSWAP64: {
        int bytes = x->aux == CC_BUILTIN_BSWAP16   ? 2
                    : x->aux == CC_BUILTIN_BSWAP32 ? 4
                                                   : 8;

        wexpr(e, warg_n(c, n, 0), true);
        wbswap(e, bytes == 8 ? WT_I64 : WT_I32, bytes);
        return k;
    }
    case CC_BUILTIN_BITREVERSE8:
    case CC_BUILTIN_BITREVERSE16:
    case CC_BUILTIN_BITREVERSE32:
    case CC_BUILTIN_BITREVERSE64: {
        /* the bytes reversed, then the nibbles, bit pairs and bits in each byte */
        int bytes = x->aux == CC_BUILTIN_BITREVERSE8    ? 1
                    : x->aux == CC_BUILTIN_BITREVERSE16 ? 2
                    : x->aux == CC_BUILTIN_BITREVERSE32 ? 4
                                                        : 8;
        int ak = bytes == 8 ? WT_I64 : WT_I32;
        static const uint64_t mask[3] = {0x0f0f0f0f0f0f0f0full,
                                         0x3333333333333333ull,
                                         0x5555555555555555ull};
        uint32_t t = wtmp(e, ak);

        wexpr(e, warg_n(c, n, 0), true);
        if (bytes > 1) {
            wbswap(e, ak, bytes);
        } else {
            wconst(e, ak, 0xff);
            wop(e, ak, "and");
        }
        for (int i = 0, sh = 4; i < 3; i++, sh >>= 1) {
            int64_t m = (int64_t)(ak == WT_I64 ? mask[i] : (uint32_t)mask[i]);

            if (ak == WT_I32)
                m = (int32_t)m;
            wtee(e, t);
            wconst(e, ak, sh);
            wop(e, ak, "shr_u");
            wconst(e, ak, m);
            wop(e, ak, "and");
            wget(e, t);
            wconst(e, ak, m);
            wop(e, ak, "and");
            wconst(e, ak, sh);
            wop(e, ak, "shl");
            wop(e, ak, "or");
        }
        wfree(e, t);
        return k;
    }
    case CC_BUILTIN_ROTL32:
    case CC_BUILTIN_ROTR32:
    case CC_BUILTIN_ROTL64:
    case CC_BUILTIN_ROTR64: {
        int ak = x->aux == CC_BUILTIN_ROTL32 || x->aux == CC_BUILTIN_ROTR32
                     ? WT_I32
                     : WT_I64;
        uint32_t b = warg_n(c, n, 1);

        wexpr(e, warg_n(c, n, 0), true);
        wexpr(e, b, true);
        if (wrep(c, wty(c, N(b)->ty)) != ak)
            wi(e, ak == WT_I64 ? "i64.extend_i32_u" : "i32.wrap_i64");
        wop(e, ak,
            x->aux == CC_BUILTIN_ROTL32 || x->aux == CC_BUILTIN_ROTL64
                ? "rotl"
                : "rotr");
        return k;
    }
    case CC_BUILTIN_ISGREATER:
    case CC_BUILTIN_ISGREATEREQUAL:
    case CC_BUILTIN_ISLESS:
    case CC_BUILTIN_ISLESSEQUAL:
    case CC_BUILTIN_ISLESSGREATER:
    case CC_BUILTIN_ISUNORDERED: {
        uint32_t a = warg_n(c, n, 0), b = warg_n(c, n, 1);
        ast_qualified_type at = N(a)->ty, bt = N(b)->ty;
        int ak = wty(c, at), bk = wty(c, bt);
        if (ak == WT_MEM || bk == WT_MEM)
            break;
        ast_qualified_type ty = prim(
            ak == WT_F64 || bk == WT_F64 ? AST_TYPE_DOUBLE : AST_TYPE_FLOAT);
        int k = wty(c, ty);
        uint32_t left = wtmp(e, k), right = wtmp(e, k);
        wexpr(e, a, true);
        wconv(e, at, ty);
        wset(e, left);
        wexpr(e, b, true);
        wconv(e, bt, ty);
        wset(e, right);
        if (x->aux == CC_BUILTIN_ISUNORDERED) {
            wget(e, left);
            wget(e, left);
            wop(e, k, "ne");
            wget(e, right);
            wget(e, right);
            wop(e, k, "ne");
            wi(e, "i32.or");
        } else {
            wget(e, left);
            wget(e, right);
            const char *op = x->aux == CC_BUILTIN_ISGREATER        ? "gt"
                             : x->aux == CC_BUILTIN_ISGREATEREQUAL ? "ge"
                             : x->aux == CC_BUILTIN_ISLESSEQUAL    ? "le"
                                                                   : "lt";
            wop(e, k, op);
            if (x->aux == CC_BUILTIN_ISLESSGREATER) {
                wget(e, left);
                wget(e, right);
                wop(e, k, "gt");
                wi(e, "i32.or");
            }
        }
        wfree(e, left);
        wfree(e, right);
        return WT_I32;
    }
    case CC_BUILTIN_ISNAN: {
        uint32_t a = warg_n(c, n, 0);
        int ak = wty(c, N(a)->ty);
        uint32_t t = wtmp(e, ak);

        if (ak != WT_F32 && ak != WT_F64)
            break;
        wexpr(e, a, true);
        wtee(e, t);
        wget(e, t);
        wop(e, ak, "ne");
        wfree(e, t);
        return WT_I32;
    }
    case CC_BUILTIN_ISINF:
    case CC_BUILTIN_ISINF_SIGN:
    case CC_BUILTIN_ISFINITE: {
        /* |x| == inf, |x| < inf (false for a NaN) */
        uint32_t a = warg_n(c, n, 0);
        int ak = wty(c, N(a)->ty);

        if (ak != WT_F32 && ak != WT_F64)
            break;
        uint32_t t = x->aux == CC_BUILTIN_ISINF_SIGN ? wtmp(e, ak) : 0;
        wexpr(e, a, true);
        if (x->aux == CC_BUILTIN_ISINF_SIGN)
            wtee(e, t);
        wop(e, ak, "abs");
        wfconst(e, ak, __builtin_inf());
        wop(e, ak, x->aux == CC_BUILTIN_ISFINITE ? "lt" : "eq");
        if (x->aux == CC_BUILTIN_ISINF_SIGN) {
            /* isinf(x) * (1 - 2 * (x < 0)), with one argument evaluation. */
            wconst(e, WT_I32, 1);
            wget(e, t);
            wfconst(e, ak, 0);
            wop(e, ak, "lt");
            wconst(e, WT_I32, 1);
            wi(e, "i32.shl");
            wi(e, "i32.sub");
            wi(e, "i32.mul");
            wfree(e, t);
        }
        return WT_I32;
    }
    case CC_BUILTIN_ADD_OVERFLOW:
    case CC_BUILTIN_SUB_OVERFLOW:
    case CC_BUILTIN_MUL_OVERFLOW:
        return wbi_overflow(e, n);
    case CC_BUILTIN_ATOMIC_LOAD_N:
    case CC_BUILTIN_ATOMIC_STORE_N:
    case CC_BUILTIN_ATOMIC_EXCHANGE_N:
    case CC_BUILTIN_ATOMIC_CMPXCHG_N:
    case CC_BUILTIN_ATOMIC_LOAD:
    case CC_BUILTIN_ATOMIC_STORE:
    case CC_BUILTIN_ATOMIC_EXCHANGE:
    case CC_BUILTIN_ATOMIC_CMPXCHG:
    case CC_BUILTIN_ATOMIC_FETCH_ADD:
    case CC_BUILTIN_ATOMIC_FETCH_SUB:
    case CC_BUILTIN_ATOMIC_FETCH_AND:
    case CC_BUILTIN_ATOMIC_FETCH_OR:
    case CC_BUILTIN_ATOMIC_FETCH_XOR:
    case CC_BUILTIN_ATOMIC_ADD_FETCH:
    case CC_BUILTIN_ATOMIC_SUB_FETCH:
    case CC_BUILTIN_ATOMIC_AND_FETCH:
    case CC_BUILTIN_ATOMIC_OR_FETCH:
    case CC_BUILTIN_ATOMIC_XOR_FETCH:
    case CC_BUILTIN_ATOMIC_FETCH_NAND:
    case CC_BUILTIN_ATOMIC_FETCH_MAX:
    case CC_BUILTIN_ATOMIC_FETCH_MIN:
    case CC_BUILTIN_ATOMIC_NAND_FETCH:
    case CC_BUILTIN_ATOMIC_MAX_FETCH:
    case CC_BUILTIN_ATOMIC_MIN_FETCH:
    case CC_BUILTIN_SYNC_VAL_CAS:
    case CC_BUILTIN_SYNC_BOOL_CAS:
    case CC_BUILTIN_SYNC_LOCK_RELEASE:
        return wbi_atomic(e, n, want);
    case CC_BUILTIN_FLT_ROUNDS: /* wasm rounds to nearest only, as clang: 1 */
        wconst(e, WT_I32, 1);
        return WT_I32;
    case CC_BUILTIN_ATOMIC_LOCK_FREE:
        for (uint32_t i = 0; i < x->c; i++)
            wexpr(e, warg_n(c, n, i), false);
        wconst(e, WT_I32, 1);
        return WT_I32;
    case CC_BUILTIN_SHUFFLEVECTOR:
    case CC_BUILTIN_CONVERTVECTOR:
        return wbi_vector(e, n);
    case CC_BUILTIN_SIGNBIT: {
        uint32_t a = warg_n(c, n, 0);
        int ak = wty(c, N(a)->ty);

        wexpr(e, a, true);
        if (ak == WT_F32) {
            wi(e, "i32.reinterpret_f32");
            wconst(e, WT_I32, 31);
            wi(e, "i32.shr_u");
        } else {
            if (ak == WT_F64)
                wi(e, "i64.reinterpret_f64");
            else
                wiu(e, "i64.load", 8);
            wconst(e, WT_I64, 63);
            wi(e, "i64.shr_u");
            wi(e, "i32.wrap_i64");
        }
        if (k == WT_I64)
            wi(e, "i64.extend_i32_u");
        return k;
    }
    case CC_BUILTIN_ATOMIC_THREAD_FENCE:
    case CC_BUILTIN_ATOMIC_SIGNAL_FENCE:
    case CC_BUILTIN_SYNC_SYNCHRONIZE:
        for (uint32_t i = 0; i < x->c; i++)
            wexpr(e, warg_n(c, n, i), false);
        return WT_NONE;
    case CC_BUILTIN_CONSTANT_P:
        /* before the front end's fold, which says 0 for what the optimizer folds */
        if (want)
            wconst(e, WT_I32, wconstant_p(e, warg_n(c, n, 0)));
        return want ? WT_I32 : WT_NONE;
    }
    if (cc_eval(c, n, &cv) &&
        (cv.kind == CC_VALUE_INTEGER || cv.kind == CC_VALUE_FLOAT)) {
        if (cv.kind == CC_VALUE_FLOAT && k == WT_MEM) {
            /* Binary128 builtins use the same address-valued representation
			   as AST_NODE_FLOAT_NUMBER, including infinities and exact NaN payloads. */
            u128 q = cv.ld ? cv.q : vsoftfloat_of_double(cv.f);
            uint64_t sl = wslot(e, 16, 16);
            wslot_addr(e, sl);
            wconst(e, WT_I64, (int64_t)(uint64_t)q);
            wiu(e, "i64.store", 0);
            wslot_addr(e, sl);
            wconst(e, WT_I64, (int64_t)(uint64_t)(q >> 64));
            wiu(e, "i64.store", 8);
            wslot_addr(e, sl);
            return WPT(c);
        }
        if (cv.kind == CC_VALUE_FLOAT && cv.ld && vsoftfloat_is_nan(cv.q) &&
            (k == WT_F32 || k == WT_F64)) {
            /* Host floating conversions can quiet a signaling NaN. */
            wconst(e, k == WT_F32 ? WT_I32 : WT_I64,
                   (int64_t)vsoftfloat_nan_storage(cv.q, k == WT_F32 ? 23 : 52,
                                                   k == WT_F32 ? 8 : 11));
            wi(e, k == WT_F32 ? "f32.reinterpret_i32" : "f64.reinterpret_i64");
        } else if (k == WT_F32 || k == WT_F64)
            wfconst(e, k,
                    cv.kind == CC_VALUE_FLOAT
                        ? cv.ld ? vsoftfloat_to_double(cv.q) : cv.f
                        : (double)cv.i);
        else if (k == WT_I32 || k == WT_I64)
            wconst(e, k, (int64_t)em_trunc_to(c, cv.i, x->ty));
        else if (k == WT_NONE)
            return WT_NONE;
        else
            efatal(e, x->loc, "wasm: 128-bit builtin constant");
        return k;
    }
    if (x->aux == CC_BUILTIN_OBJECT_SIZE ||
        x->aux == CC_BUILTIN_DYNAMIC_OBJECT_SIZE) {
        int64_t ty = 0;

        if (x->c > 1 && cc_eval(c, warg_n(c, n, 1), &cv) &&
            cv.kind == CC_VALUE_INTEGER)
            ty = (int64_t)cv.i;
        wexpr(e, warg_n(c, n, 0), false);
        wpconst(e, ty & 2 ? 0 : -1);
        return WPT(c);
    }
    efatal(e, x->loc, "wasm: builtin %d is not supported yet (PLAN-wasm.md W4)",
           x->aux);
}
