/* symbol.c: the assembler's symbols: lookup and creation by name, temporaries (.L names and the
 * assembler's own), numeric labels (1: 1b 1f), .set/.equ variables, the attribute directives (.globl,
 * .weak, .hidden, .type, .size, .comm's relatives), .symver, .weakref and .addrsig_sym.
 *
 * Symbols live in the ElfObj; this file only keeps the assembler's view: the numeric-label table and
 * the variable table (a .set whose value is not absolute is substituted where it is read and
 * materialised at as_end), both in the context's definitions region.  Redefinition and a bad attribute
 * fail the assembly.  .symver is applied at the end (as_symver_finish) because the versioned name may
 * be defined after it. */
#include "common/literal.h"
#include "as-internal.h"
#include "common/span.h"

namespace as
{

/* ---------------------------------------------------------------- symbols */

VPRIV uint32_t symbol_intern(as::Context *a, const char *s, size_t n)
{
    uint32_t y = obj::elf_sym(a->object, s, static_cast<uint32_t>(n));
    obj::ElfSym *p = obj::elf_symp(a->object, y);
    if (!p->flags && n >= 2 && s[0] == '.' && s[1] == 'L')
        p->flags |= obj::ESYM_TEMP;
    return y;
}

VPRIV uint32_t symbol_temporary(as::Context *a)
{
    uint32_t y = obj::elf_sym_anon(a->object, "", 0);
    obj::elf_symp(a->object, y)->flags |= obj::ESYM_TEMP;
    return y;
}

VPRIV uint32_t label_temporary_define(as::Context *a)
{
    uint32_t y = as::symbol_temporary(a);
    obj::elf_define(a->object, y, a->fragment_current,
                    obj::elf_frag(a->object, a->fragment_current)->size);
    return y;
}

VPRIV as::NumericLabel *numeric_label_find(as::Context *a, uint32_t num)
{
    if (a->numeric_label_count * 2 >= a->numeric_label_mask) {
        uint32_t nm = a->numeric_label_mask * 2 + 1;
        auto *t = static_cast<as::NumericLabel *>(as::region_alloc(
            &a->definitions, sizeof(as::NumericLabel) * (nm + 1)));
        memset(t, 0, sizeof *t * (nm + 1));
        for (uint32_t i = 0; i <= a->numeric_label_mask; i++) {
            if (!a->numeric_labels[i].current && !a->numeric_labels[i].forward)
                continue;
            uint32_t j = (a->numeric_labels[i].number * 2654435761u) & nm;
            while (t[j].current || t[j].forward)
                j = (j + 1) & nm;
            t[j] = a->numeric_labels[i];
        }
        a->numeric_labels = t;
        a->numeric_label_mask = nm;
    }
    uint32_t j = (num * 2654435761u) & a->numeric_label_mask;
    while (a->numeric_labels[j].current || a->numeric_labels[j].forward) {
        if (a->numeric_labels[j].number == num)
            return &a->numeric_labels[j];
        j = (j + 1) & a->numeric_label_mask;
    }
    a->numeric_labels[j].number = num;
    a->numeric_label_count++;
    return &a->numeric_labels[j];
}

VPRIV as::Variable *variable_slot_find(as::Context *a, uint32_t y, int create)
{
    if (create && a->variable_count * 2 >= a->variable_mask) {
        uint32_t nm = a->variable_mask * 2 + 1;
        auto *t = static_cast<as::Variable *>(
            as::region_alloc(&a->definitions, sizeof(as::Variable) * (nm + 1)));
        memset(t, 0, sizeof *t * (nm + 1));
        for (uint32_t i = 0; i <= a->variable_mask; i++) {
            if (!a->variables[i].symbol)
                continue;
            uint32_t j = (a->variables[i].symbol * 2654435761u) & nm;
            while (t[j].symbol)
                j = (j + 1) & nm;
            t[j] = a->variables[i];
        }
        a->variables = t;
        a->variable_mask = nm;
    }
    uint32_t j = (y * 2654435761u) & a->variable_mask;
    while (a->variables[j].symbol) {
        if (a->variables[j].symbol == y)
            return &a->variables[j];
        j = (j + 1) & a->variable_mask;
    }
    if (!create)
        return nullptr;
    a->variables[j].symbol = y;
    a->variable_count++;
    return &a->variables[j];
}

/* ---------------------------------------------------------------- symbols directives */

VPRIV int directive_symbol_attribute(as::Context *a, const char *p,
                                     const char *e, int what)
{
    for (;;) {
        as::Text n;
        if (as::name_parse(a, &p, e, &n))
            return -1;
        uint32_t y = as::symbol_intern(a, n.text, n.length);
        if (what != 'e')
            obj::elf_reg(a->object, y);
        obj::ElfSym *s = obj::elf_symp(a->object, y);
        switch (what) {
        case 'g':
            obj::elf_bind(a->object, y, obj::STB_GLOBAL);
            break;
        case 'w':
            obj::elf_bind(a->object, y, obj::STB_WEAK);
            break;
        case 'l':
            obj::elf_bind(a->object, y, obj::STB_LOCAL);
            break;
        case 'h':
            obj::elf_vis(a->object, y, obj::STV_HIDDEN);
            if (!(s->flags & obj::ESYM_BINDSET) && false) {
            }
            break;
        case 'p':
            obj::elf_vis(a->object, y, obj::STV_PROTECTED);
            break;
        case 'i':
            obj::elf_vis(a->object, y, obj::STV_INTERNAL);
            break;
        case 'e':
            break;
        }
        if (what != 'e' && what != 'l')
            s->flags &= ~obj::ESYM_TEMP; /* .globl .Lx makes it real */
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p++;
    }
}

VPRIV int directive_type(as::Context *a, const char *p, const char *e)
{
    as::Text n;
    if (as::name_parse(a, &p, e, &n))
        return -1;
    uint32_t y = as::symbol_intern(a, n.text, n.length);
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',')
        p = as::whitespace_skip(p + 1, e);
    if (p < e && (*p == '%' || *p == '@'))
        p++;
    const char *s = p;
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
        p++;
    as::Text t = {.text = s, .length = static_cast<uint32_t>(p - s)};
    int ty;
    if (as::text_equals(t, "function") || as::text_equals(t, "STT_FUNC"))
        ty = obj::STT_FUNC;
    else if (as::text_equals(t, "object") || as::text_equals(t, "STT_OBJECT"))
        ty = obj::STT_OBJECT;
    else if (as::text_equals(t, "notype") || as::text_equals(t, "STT_NOTYPE"))
        ty = obj::STT_NOTYPE;
    else if (as::text_equals(t, "tls_object") || as::text_equals(t, "STT_TLS"))
        ty = obj::STT_TLS;
    else if (as::text_equals(t, "gnu_indirect_function") ||
             as::text_equals(t, "STT_GNU_IFUNC"))
        ty = obj::STT_GNU_IFUNC;
    else if (as::text_equals(t, "common") || as::text_equals(t, "STT_COMMON"))
        ty = obj::STT_OBJECT; /* MC: STT_COMMON is written as OBJECT */
    else if (as::text_equals(t, "gnu_unique_object")) {
        ty = obj::STT_OBJECT;
        obj::elf_bind(a->object, y, 10);
    } /* STB_GNU_UNIQUE */
    else
        return as::error_report(a,
                                "unsupported attribute in '.type' directive");
    obj::elf_reg(a->object, y);
    obj::elf_type(a->object, y, ty);
    return 0;
}

VPRIV int directive_size(as::Context *a, const char *p, const char *e)
{
    as::Text n;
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
        obj::elf_symp(a->object, y)->flags &= ~obj::ESYM_SIZE_EXPR;
    } else
        obj::elf_size_expr(a->object, y, v);
    return 0;
}

/* x86: the register sym was made an alias of, or NULL */
VPRIV const char *register_alias_find(as::Context *a, uint32_t y)
{
    for (uint32_t i = a->register_alias_count; i-- > 0;)
        if (a->register_aliases[i].sym == y) {
            if (a->register_aliases[i].reg[0]) {
                return a->register_aliases[i].reg;
            } else {
                return nullptr;
            }
        }
    return nullptr;
}

/* .symver orig, name@[@[@]]ver[, remove|local|hidden]: an alias defined at
   the end (MC's ELFObjectWriter::executePostLayoutBinding) */
VPRIV int directive_symver(as::Context *a, const char *p, const char *e)
{
    as::Text o, v;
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
    if (a->symver_count == a->symver_capacity) {
        uint32_t nc;
        if (a->symver_capacity) {
            nc = a->symver_capacity * 2;
        } else {
            nc = 16;
        }
        void *t = as::region_alloc(&a->definitions, sizeof *a->symvers * nc);
        if (a->symver_count)
            memcpy(t, a->symvers, sizeof *a->symvers * a->symver_count);
        a->symvers = static_cast<__typeof__(a->symvers)>(t);
        a->symver_capacity = nc;
    }
    a->symvers[a->symver_count].orig = yo;
    a->symvers[a->symver_count].ver = yv;
    a->symvers[a->symver_count].rm = static_cast<uint32_t>(rm);
    a->symver_count++;
    return 0;
}

VPRIV void symver_finish(as::Context *a)
{
    obj::ElfObj *o = a->object;
    for (const auto &symver : common::vspan(a->symvers, a->symver_count)) {
        uint32_t yo = symver.orig, yv = symver.ver;
        obj::ElfSym *s = obj::elf_symp(o, yo), *t = obj::elf_symp(o, yv);
        if (symver.rm == 2) { /* .weakref yo -> yv */
            if (t->flags & obj::ESYM_DEFINED) {
                obj::elf_define(o, yo, t->frag, t->value);
                s->flags |= (t->flags & obj::ESYM_ABS) | obj::ESYM_NOSYMTAB;
                s->flags &= static_cast<uint8_t>(~obj::ESYM_USED);
                if (t->alias) {
                    s->alias = t->alias;
                } else {
                    s->alias = yv;
                }
                continue;
            }
            /* only referenced through the alias: weak */
            if (!t->reg && !(t->flags & obj::ESYM_BINDSET))
                t->bind = obj::STB_WEAK;
            auto *fx = reinterpret_cast<obj::ElfFix *>(o->fixes.base);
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
            s->flags = static_cast<uint8_t>((s->flags & ~obj::ESYM_USED) |
                                            obj::ESYM_NOSYMTAB);
            continue;
        }
        int def = (s->flags & obj::ESYM_DEFINED) != 0,
            rm = static_cast<int>(symver.rm);
        const char *at =
            static_cast<const char *>(memchr(t->name, '@', t->len));
        if (at && t->len - static_cast<size_t>(at - t->name) >= 3 &&
            !memcmp(at, "@@@", 3)) {
            /* name@@@v: @@ when defined here, @ otherwise */
            auto k = static_cast<size_t>(at - t->name);
            char *n =
                static_cast<char *>(as::region_alloc(&a->definitions, t->len));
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
            t->flags |= s->flags & obj::ESYM_ABS;
            t->bind = s->bind;
            t->type = s->type;
            t->vis = s->vis;
            if (s->alias) {
                t->alias = s->alias;
            } else {
                t->alias = yo;
            }
            t->flags |= obj::ESYM_BINDSET;
        }
        if (!def || rm) {
            /* references go to the versioned name; the original disappears */
            auto *fx = reinterpret_cast<obj::ElfFix *>(o->fixes.base);
            for (auto &elffix : common::vspan(fx, o->nfix)) {
                if (elffix.v.add == yo)
                    elffix.v.add = yv;
                if (elffix.v.sub == yo)
                    elffix.v.sub = yv;
            }
            if (s->flags & obj::ESYM_USED)
                t->flags |= obj::ESYM_USED;
            s->flags = static_cast<uint8_t>((s->flags & ~obj::ESYM_USED) |
                                            obj::ESYM_NOSYMTAB);
        }
    }
}

} // namespace as
