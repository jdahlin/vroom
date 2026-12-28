/* vcc front end: parser recovery, the jump out of a parse error and the delayed bugs */
#include "port/jump.h"
#include "cc-internal.h"

namespace cc
{

/* after a parse error was reported: to the innermost recovery point, or out of the TU */
CC_PRIVATE void recovery_jump(cc::Context *c)
{
    if (c->rec)
        VLONGJMP(c->rec->jb, 1);
    longjmp(c->bail, 1);
}

/* clang's "expected ')'" with "to match this '('" at open */
CC_PRIVATE void recovery_expect_match_fail(cc::Context *c, int kind,
                                           uint32_t open)
{
    const char *cl = nullptr;
    if (kind == lex::LexTokenRightParen) {
        cl = ")";
    } else if (kind == lex::LexTokenRightSquare) {
        cl = "]";
    } else {
        cl = "}";
    }
    const char *op = nullptr;
    if (kind == lex::LexTokenRightParen) {
        op = "(";
    } else if (kind == lex::LexTokenRightSquare) {
        op = "[";
    } else {
        op = "{";
    }

    if (c->miss_loc !=
        cc::tok(c)->loc) { /* nested ones missing at the same token: once */
        c->miss_loc = cc::tok(c)->loc;
        cc::report(c, "error",
                   cc::tok(c)->kind == lex::LexTokenEof
                       ? pp::main_file_end(c->p)
                       : cc::tok(c)->loc,
                   nullptr, 0, nullptr, 0, "expected '%s'", cl);
        cc::report_note(c, open, "to match this '%s'", op);
    }
    cc::recovery_skip_close(c, kind);
}

/* clang's BalancedDelimiterTracker: on as if the closer were there, after skipping up
   to it (balanced, stopping before a ';' or a stray closer) */
CC_PRIVATE void recovery_skip_close(cc::Context *c, int kind)
{
    int k = 0, depth = 0;

    for (;; cc::next(c)) {
        k = cc::tok(c)->kind;
        if (k == lex::LexTokenEof || (!depth && k == lex::LexTokenSemicolon))
            return;
        if (k == lex::LexTokenLeftParen || k == lex::LexTokenLeftSquare ||
            k == lex::LexTokenLeftBrace) {
            depth++;
        } else if (k == lex::LexTokenRightParen ||
                   k == lex::LexTokenRightSquare ||
                   k == lex::LexTokenRightBrace) {
            if (depth--)
                continue;
            if (k == kind)
                cc::next(c);
            return;
        }
    }
}

/* ---------------- delayed bugs (D2.1) ---------------- */

CC_PRIVATE void report_delayed_bug(cc::Context *c, uint32_t loc,
                                   const char *what)
{
    if (!c->dbug)
        c->dbug = what, c->dbug_loc = loc;
}

/* at the end of the TU: a delayed bug with no error reported is vcc's bug */
CC_PRIVATE void report_delayed_bug_check(cc::Context *c)
{
    diag::Record *d = nullptr;

    if (!c->dbug || c->errors || pp::error_count(c->p))
        return;
    d = diag::record_begin(
        pp::diagnostics(c->p), diag::LevelError, c->dbug_loc,
        "internal error: %s (vcc stopped short here, expecting an error)",
        c->dbug);
    d->id = "vcc_internal_delayed_bug";
    diag::record_help_set(pp::diagnostics(c->p), d,
                          "this is a bug in vcc, not in your code: please "
                          "report it with this file (vcc -E output)");
    diag::record_emit(pp::diagnostics(c->p), d);
    c->errors++;
}

/* ---------------- parser recovery ---------------- */

CC_PRIVATE void recovery_save(cc::Context *c, cc::RecoveryPoint *r)
{
    r->prev = c->rec;
    r->depth = c->depth, r->ndops = c->ndops, r->ncase = c->cases.size(),
    r->case_base = c->case_base;
    r->dead = c->dead, r->fn = c->fn, r->constexpr_init = c->constexpr_init;
    r->in_loop = c->in_loop, r->in_switch = c->in_switch,
    r->in_stmtexpr = c->in_stmtexpr;
    r->unevaluated = c->unevaluated, r->in_struct = c->in_struct,
    r->ibr = c->ibr, r->in_tyname = c->in_tyname,
    r->in_extension = c->in_extension;
    r->switch_cases = c->switch_cases, r->switch_ty = c->switch_ty;
    r->sw_default = c->sw_default, r->has_pend = c->has_pend,
    r->for_head = c->for_head;
    r->fp_state = c->fp_state, r->open_tags = c->open_tags;
    r->again = UINT32_MAX;
    c->rec = r;
}

/* GCC's c_parser_skip_to_end_of_block_or_statement: through a ';' or a block it opens,
   or up to a '}' that closes the enclosing one (top: at file scope, past it) */
/* blk: a block closed at nest 0 ends the skip (GCC); else it goes on to a ';' (clang's
   SkipUntil(r_brace, StopAtSemi), as for a member: "int f() { ... } int x;") */
static void recovery_skip_nested(cc::Context *c, bool top, int nest, bool blk)
{
    int par =
        0; /* braces; parentheses and brackets (a ';' in them is skipped, as clang's SkipUntil) */

    for (;;) {
        switch (cc::tok(c)->kind) {
        case lex::LexTokenEof:
            return;
        case lex::LexTokenLeftParen:
        case lex::LexTokenLeftSquare:
            par++;
            break;
        case lex::LexTokenRightParen:
        case lex::LexTokenRightSquare:
            par -= par > 0;
            break;
        case lex::LexTokenSemicolon:
            if (!nest && !par) {
                cc::next(c);
                return;
            }
            break;
        case lex::LexTokenLeftBrace:
            nest++;
            break;
        case lex::LexTokenRightBrace:
            if (!nest) {
                if (top)
                    cc::next(c);
                return;
            }
            if (!--nest && blk) {
                cc::next(c);
                return;
            }
            break;
        default:
            break;
        }
        cc::next(c);
    }
}

CC_PRIVATE void recovery_skip_statement(cc::Context *c, bool top)
{
    cc::recovery_skip_nested(c, top, 0, true);
}
CC_PRIVATE void recovery_skip_semicolon(cc::Context *c)
{
    cc::recovery_skip_nested(c, false, 0, false);
}

/* the rest of a for header: balanced, through a ')' that closes nothing (the header's,
   or a nested one's when the error was deeper), or up to a brace */
static void recovery_skip_for_head(cc::Context *c)
{
    int depth = 0;

    for (;; cc::next(c)) {
        int k = cc::tok(c)->kind;

        if (k == lex::LexTokenEof || k == lex::LexTokenLeftBrace ||
            k == lex::LexTokenRightBrace)
            return;
        if (k == lex::LexTokenLeftParen || k == lex::LexTokenLeftSquare)
            depth++;
        else if ((k == lex::LexTokenRightParen ||
                  k == lex::LexTokenRightSquare) &&
                 !depth--) {
            cc::next(c);
            return;
        }
    }
}

/* the '}' an error stopped at closes nothing: it follows neither a statement (';',
   '}'), a '{', a ',' nor a label ("abort (});", "if }(x)"); skipped like clang's SkipUntil */
static bool recovery_is_stray_right_brace(cc::Context *c)
{
    size_t n = 0;
    const char *s = pp::source_text(c->p, c->prevloc, c->prevloc + 1, &n);

    return s && n == 1 && !strchr(";{}:,", *s);
}

/* after a parse error: the state at r, then the rest of the statement or declaration
   skipped: through a ';' or a block ('{ ... }') it opened, or up to a '}' that closes
   the one r is in (CC_RECOVERY_TOP_LEVEL: at file scope that '}' is skipped too; CC_RECOVERY_FOR_HEAD: in a for
   header, through its ')': the body is parsed) */
CC_PRIVATE void recovery_restore(cc::Context *c, cc::RecoveryPoint *r, int mode)
{
    bool top = mode == cc::CcRecoveryTopLevel;

    while (c->depth > r->depth)
        cc::scope_close(c);
    c->ndops = r->ndops, c->cases.resize(r->ncase), c->case_base = r->case_base;
    c->dead = r->dead, c->fn = r->fn, c->constexpr_init = r->constexpr_init;
    c->in_loop = r->in_loop, c->in_switch = r->in_switch,
    c->in_stmtexpr = r->in_stmtexpr;
    c->unevaluated = r->unevaluated, c->in_struct = r->in_struct,
    c->in_tyname = r->in_tyname;
    c->in_extension = r->in_extension;
    c->fp_state = r->fp_state, c->open_tags = r->open_tags;
    int open = 0;
    if (cc::token_is(c, lex::LexTokenSemicolon)) {
        open = 0;
    } else {
        open = c->ibr - r->ibr;
    } /* initializer braces left open, unless a ';' ends them */

    c->ibr = r->ibr;
    c->switch_cases = r->switch_cases, c->switch_ty = r->switch_ty;
    c->sw_default = r->sw_default, c->has_pend = r->has_pend,
    c->for_head = r->for_head;
    c->rec = r;
    if (c->decl_name && c->decl_depth == c->depth && !c->in_struct) {
        /* clang: a declaration that failed after its name still declares it, invalid,
		   so its uses say nothing more */
        uint32_t s = cc::symbol_lookup(c, c->decl_name);

        if (!s || c->syms[s].depth != c->depth) {
            s = cc::symbol_new(c, cc::AstSymbolVariable, c->decl_name,
                               cc::type_basic(cc::AstTypeInt), c->decl_loc);
            c->syms[s].flags |= cc::AstSymbolFlagInvalid;
            cc::report_delayed_bug(c, c->decl_loc,
                                   "an invalid declaration without an error");
            cc::symbol_bind(c, s);
        }
    }
    c->decl_name = 0;
    cc::declaration_cache_kill(c); /* no declaration snapshots after an error */
    if (cc::tok(c)->loc ==
        r->again) { /* no progress since the last one: past this token */
        if (cc::token_is(c, lex::LexTokenEof))
            longjmp(c->bail, 1);
        cc::next(c);
    }
    if (mode == cc::CcRecoveryForHead)
        cc::recovery_skip_for_head(c);
    else {
        if (cc::token_is(c, lex::LexTokenRightBrace) && !top &&
            cc::recovery_is_stray_right_brace(c))
            cc::next(c);
        cc::recovery_skip_nested(c, top, open, true);
        if (!top && cc::token_is_keyword(c, cc::KW_else))
            cc::next(
                c); /* the skipped statement was an if (or its body): on with its else branch */
    }
    r->again = cc::tok(c)->loc; /* where parsing resumes */
}

} // namespace cc
