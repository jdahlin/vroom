/* symbol.c: the assembler's symbols: lookup and creation by name, temporaries (.L names and the
 * assembler's own), numeric labels (1: 1b 1f), .set/.equ variables, the attribute directives (.globl,
 * .weak, .hidden, .type, .size, .comm's relatives), .symver, .weakref and .addrsig_sym.
 *
 * Symbols live in the ElfObj; this file only keeps the assembler's view: the numeric-label table and
 * the variable table (a .set whose value is not absolute is substituted where it is read and
 * materialised at as_end), both in the context's definitions region.  Redefinition and a bad attribute
 * fail the assembly.  .symver is applied at the end (as_symver_finish) because the versioned name may
 * be defined after it. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/bytes.h"
#include "common/literal.h"

module as;

import :internal;

extern "C++" {

namespace as
{

/* ---------------------------------------------------------------- symbols */

uint32_t symbol_intern(as::Context *a, const char *s, size_t n)
{
    uint32_t y = obj::elf_sym(a->object, s, static_cast<uint32_t>(n));
    obj::ElfSym *p = obj::elf_symp(a->object, y);
    if (!p->flags && n >= 2 && s[0] == '.' && s[1] == 'L')
        p->flags |= obj::EsymTemp;
    return y;
}

uint32_t symbol_temporary(as::Context *a)
{
    uint32_t y = obj::elf_sym_anon(a->object, "", 0);
    obj::elf_symp(a->object, y)->flags |= obj::EsymTemp;
    return y;
}

uint32_t label_temporary_define(as::Context *a)
{
    uint32_t y = as::symbol_temporary(a);
    obj::elf_define(a->object, y, a->fragment_current,
                    obj::elf_frag(a->object, a->fragment_current)->size);
    return y;
}

as::Variable *variable_slot_find(as::Context *a, uint32_t y, int create)
{
    uint32_t hash = common::hash_u64(y);
    auto same = [&](uint32_t i) { return a->variables[i].symbol == y; };

    if (!create) {
        uint32_t at = a->variable_index.find(hash, same);
        if (at == common::no_index)
            return nullptr;
        return &a->variables[at];
    }
    auto [at, added] =
        a->variable_index.try_emplace(hash, a->variables.size(), same);
    if (!added)
        return &a->variables[at];
    as::Variable *added_variable = &a->variables.emplace_back();
    added_variable->symbol = y;
    return added_variable;
}

/* ---------------------------------------------------------------- symbols directives */

int directive_symbol_attribute(as::Context *a, const char *p, const char *e,
                               int what)
{
    for (;;) {
        as::Text n{};
        if (as::name_parse(a, &p, e, &n))
            return -1;
        uint32_t y = as::symbol_intern(a, n.text, n.length);
        if (what != 'e')
            obj::elf_reg(a->object, y);
        obj::ElfSym *s = obj::elf_symp(a->object, y);
        switch (what) {
        case 'g':
            obj::elf_bind(a->object, y, obj::StbGlobal);
            break;
        case 'w':
            obj::elf_bind(a->object, y, obj::StbWeak);
            break;
        case 'l':
            obj::elf_bind(a->object, y, obj::StbLocal);
            break;
        case 'h':
            obj::elf_vis(a->object, y, obj::StvHidden);
            break;
        case 'p':
            obj::elf_vis(a->object, y, obj::StvProtected);
            break;
        case 'i':
            obj::elf_vis(a->object, y, obj::StvInternal);
            break;
        case 'n':
            s->no_dead_strip = true;
            break;
        case 'e':
            break;
        }
        if (what != 'e' && what != 'l' && what != 'n')
            s->flags &= ~obj::EsymTemp; /* .globl .Lx makes it real */
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p++;
    }
}

int directive_type(as::Context *a, const char *p, const char *e)
{
    as::Text n{};
    if (as::name_parse(a, &p, e, &n))
        return -1;
    uint32_t y = as::symbol_intern(a, n.text, n.length);
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',')
        p = as::whitespace_skip(p + 1, e);
    if (p < e && (*p == '%' || *p == '@' || *p == '#'))
        p++;
    const char *s = p;
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
        p++;
    as::Text t = {.text = s, .length = static_cast<uint32_t>(p - s)};
    int ty = 0;
    if (as::text_equals(t, "function") || as::text_equals(t, "STT_FUNC"))
        ty = obj::SttFunc;
    else if (as::text_equals(t, "object") || as::text_equals(t, "STT_OBJECT") ||
             /* (MC writes STT_COMMON as OBJECT) */
             as::text_equals(t, "common") || as::text_equals(t, "STT_COMMON"))
        ty = obj::SttObject;
    else if (as::text_equals(t, "notype") || as::text_equals(t, "STT_NOTYPE"))
        ty = obj::SttNotype;
    else if (as::text_equals(t, "tls_object") || as::text_equals(t, "STT_TLS"))
        ty = obj::SttTls;
    else if (as::text_equals(t, "gnu_indirect_function") ||
             as::text_equals(t, "STT_GNU_IFUNC"))
        ty = obj::SttGnuIfunc;
    else if (as::text_equals(t, "gnu_unique_object")) {
        ty = obj::SttObject;
        obj::elf_bind(a->object, y, 10);
    } /* STB_GNU_UNIQUE */
    else
        return as::error_report(a,
                                "unsupported attribute in '.type' directive");
    obj::elf_reg(a->object, y);
    obj::elf_type(a->object, y, ty);
    return 0;
}

int directive_size(as::Context *a, const char *p, const char *e)
{
    as::Text n{};
    if (as::name_parse(a, &p, e, &n))
        return -1;
    uint32_t y = as::symbol_intern(a, n.text, n.length);
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ',')
        return as::error_report(a, "expected comma in '.size' directive");
    p++;
    as::Value v;
    if (as::expression_value_parse(a, &p, e, &v))
        return -1;
    as::value_fold(a, &v);
    if (as::value_is_absolute(a, &v)) {
        obj::elf_symp(a->object, y)->size = static_cast<uint64_t>(v.c);
        obj::elf_symp(a->object, y)->flags &= ~obj::EsymSizeExpr;
    } else
        obj::elf_size_expr(a->object, y, v);
    return 0;
}

/* x86: the register sym was made an alias of, or NULL */
const char *register_alias_find(as::Context *a, uint32_t y)
{
    for (uint32_t i = a->register_aliases.size(); i-- > 0;)
        if (a->register_aliases[i].sym == y) {
            if (a->register_aliases[i].reg[0]) {
                return a->register_aliases[i].reg;
            }
            return nullptr;
        }
    return nullptr;
}

/* .symver orig, name@[@[@]]ver[, remove|local|hidden]: an alias defined at
   the end (MC's ELFObjectWriter::executePostLayoutBinding) */
int directive_symver(as::Context *a, const char *p, const char *e)
{
    as::Text o{}, v{};
    if (as::name_parse(a, &p, e, &o))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ',')
        return as::error_report(a, "expected a comma");
    p = as::whitespace_skip(p + 1, e);
    const char *q = p;
    while (q < e && *q != ',' && *q != ' ' && *q != '\t')
        q++;
    v = VCC_LITERAL(as::Text, p, (uint32_t)((size_t)(q - p)));
    const char *at = static_cast<const char *>(memchr(v.text, '@', v.length));
    if (!at)
        return as::error_report(a, "expected a '@' in the name");
    int rm = 0;
    p = as::whitespace_skip(q, e);
    if (p < e && *p == ',') {
        as::Text w = as::text_trim(p + 1, e);
        if (w.length == 6 && !memcmp(w.text, "remove", 6))
            rm = 1;
        else if (!(w.length == 5 && !memcmp(w.text, "local", 5)) &&
                 !(w.length == 6 && !memcmp(w.text, "hidden", 6)))
            return as::error_report(a, "expected 'remove'");
    }
    uint32_t yo = as::symbol_intern(a, o.text, o.length);
    obj::elf_reg(a->object, yo);
    uint32_t yv = as::symbol_intern(a, v.text, v.length);
    obj::elf_reg(a->object, yv);
    a->symvers.push_back(
        {.orig = yo, .ver = yv, .rm = static_cast<uint32_t>(rm)});
    return 0;
}

void symver_finish(as::Context *a)
{
    obj::ElfObj *o = a->object;
    for (const auto &symver : a->symvers) {
        uint32_t yo = symver.orig, yv = symver.ver;
        obj::ElfSym *s = obj::elf_symp(o, yo), *t = obj::elf_symp(o, yv);
        if (symver.rm == 2) { /* .weakref yo -> yv */
            if (t->flags & obj::EsymDefined) {
                obj::elf_define(o, yo, t->frag, t->value);
                s->flags |= (t->flags & obj::EsymAbs) | obj::EsymNosymtab;
                s->flags &= static_cast<uint8_t>(~obj::EsymUsed);
                if (t->alias) {
                    s->alias = t->alias;
                } else {
                    s->alias = yv;
                }
                continue;
            }
            /* only referenced through the alias: weak */
            if (!t->reg && !(t->flags & obj::EsymBindset))
                t->bind = obj::StbWeak;
            auto *fx = common::object_at<obj::ElfFix>(o->fixes.base);
            for (uint32_t k = 0; k < o->nfix; k++) {
                if (fx[k].v.add == yo) {
                    fx[k].v.add = yv;
                    obj::elf_reg(o, yv);
                }
                if (fx[k].v.sub == yo) {
                    fx[k].v.sub = yv;
                    obj::elf_reg(o, yv);
                }
            }
            s->flags = static_cast<uint8_t>((s->flags & ~obj::EsymUsed) |
                                            obj::EsymNosymtab);
            continue;
        }
        /* (written again: glibc-style macros name the default version beside
           each older one, as LLVM's OpenMP runtime does) */
        bool again = false;
        for (const auto &earlier : a->symvers) {
            if (&earlier == &symver)
                break;
            again = again || (earlier.orig == yo && earlier.ver == yv &&
                              earlier.rm == symver.rm);
        }
        if (again)
            continue;
        int def = (s->flags & obj::EsymDefined) != 0,
            rm = static_cast<int>(symver.rm);
        const char *at =
            static_cast<const char *>(memchr(t->name, '@', t->len));
        if (at && t->len - static_cast<size_t>(at - t->name) >= 3 &&
            !memcmp(at, "@@@", 3)) {
            /* name@@@v: @@ when defined here, @ otherwise */
            auto k = static_cast<size_t>(at - t->name);
            char *n = static_cast<char *>(
                common::region_push(&a->definitions, t->len, 8));
            memcpy(n, t->name, k + 1);
            if (def) {
                memcpy(n + k + 1, at + 2, t->len - k - 2);
            } else {
                memcpy(n + k + 1, at + 3, t->len - k - 3);
            }
            t->name = n;
            if (def) {
                t->len -= 1;
            } else {
                t->len -= 2;
            }
            rm = 1;
        }
        if (def) {
            obj::elf_define(o, yv, s->frag, s->value);
            t->flags |= s->flags & obj::EsymAbs;
            t->bind = s->bind;
            t->type = s->type;
            t->vis = s->vis;
            if (s->alias) {
                t->alias = s->alias;
            } else {
                t->alias = yo;
            }
            t->flags |= obj::EsymBindset;
        }
        if (!def || rm) {
            /* references go to the versioned name; the original disappears */
            auto *fx = common::object_at<obj::ElfFix>(o->fixes.base);
            for (auto &elffix : common::vspan(fx, o->nfix)) {
                if (elffix.v.add == yo)
                    elffix.v.add = yv;
                if (elffix.v.sub == yo)
                    elffix.v.sub = yv;
            }
            if (s->flags & obj::EsymUsed)
                t->flags |= obj::EsymUsed;
            s->flags = static_cast<uint8_t>((s->flags & ~obj::EsymUsed) |
                                            obj::EsymNosymtab);
        }
    }
}

} // namespace as

} // extern "C++"
