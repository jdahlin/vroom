/* vcc front end: the VCC_FIELD_USES test aid.  The parser calls the hooks below at every
   place it resolves a name to a struct or union field (declaration, `.`, `->`, designator,
   offsetof); at the end of the TU the uses of the selected fields are printed, one line
   each, with the bytes a rename has to edit (doc/quality/DESIGN-field-uses.md). */
#include <algorithm>
#include <array>
#include "common/attributes.h"
#include "port/fd.h"
#include "common/literal.h"
#include "cc-internal.h"
#include <errno.h>
#include "common/span.h"
#include "common/fail.h"

namespace cc
{

struct FuSel {
    char *owner, *field, *neu;
    uint32_t fid;
    bool star;
};

struct FuUse {
    pp::Ptok t;
    uint32_t tag, idx;
    uint8_t role;
};

struct FieldUses {
    FuSel *sel;
    uint32_t nsel;
    uint32_t *fids; /* the selected field-name ids, sorted */
    uint32_t nfids;
    bool any_star;
    pp::Ptok pend;   /* the name token of the member access being parsed */
    pp::Ptok *names; /* declarator names seen inside struct bodies */
    size_t nnames, capnames;
    FuUse *use;
    size_t nuse, capuse;
    struct {
        uint32_t tag, loc;
    } *defs; /* where each record's '{' is */
    size_t ndefs, capdefs;
    uint32_t *defloc; /* at the end: by tag */
    uint32_t *cont_tag,
        *cont_fld; /* at the end: the record an untagged record is a member of */
    char *out;
    size_t nout, capout;

    /* the nsel elements at sel */
    auto sel_range() const
    {
        return common::vspan(sel, nsel);
    }
};

using Fu = cc::FieldUses;

#define FU_NONE UINT32_MAX

/* room for element n (doubles *cap) */
static void *fu_grow(void *p, size_t n, size_t *cap, size_t sz)
{
    while (n >= *cap) {
        if (*cap) {
            *cap = *cap * 2;
        } else {
            *cap = 256;
        }
        p = realloc(p, *cap * sz);
        if (!p) {
            common::out_of_memory();
        }
    }
    return p;
}

static VFORMAT(2, 3) void fu_printf(Fu *u, const char *f, ...)
{
    va_list ap;
    int n = 0;

    for (;;) {
        va_start(ap, f);
        n = vsnprintf(u->out + u->nout, u->capout - u->nout, f, ap);
        va_end(ap);
        if (n >= 0 && u->nout + static_cast<size_t>(n) < u->capout) {
            u->nout += static_cast<size_t>(n);
            return;
        }
        u->out = static_cast<char *>(fu_grow(u->out, u->capout, &u->capout, 1));
    }
}

CC_PRIVATE void field_uses_begin(cc::Context *c, const char *path)
{
    FILE *f = fopen(path, "r");
    char *line = nullptr;
    size_t cap = 0;
    Fu *u = static_cast<Fu *>(calloc(1, sizeof *u));
    size_t scap = 0;

    c->field_uses = u;
    pp::macro_text_keep(c->p);
    if (!f) {
        dprintf(pp::diagnostic_fd(c->p),
                "vcc: error: VCC_FIELD_USES: cannot read %s: %s\n", path,
                strerror(errno));
        c->errors++;
        return;
    }
    while (getline(&line, &cap, f) > 0) {
        char *s = line, *e = nullptr, *spec = nullptr, *neu = nullptr,
             *dot = nullptr;
        FuSel *x = nullptr;

        if ((e = strchr(s, '#')))
            *e = 0;
        while (*s == ' ' || *s == '\t')
            s++;
        spec = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '\n')
            s++;
        if (spec == s)
            continue;
        if (*s) {
            *s++ = 0;
            while (*s == ' ' || *s == '\t')
                s++;
            neu = s;
            while (*s && *s != ' ' && *s != '\t' && *s != '\n')
                s++;
            *s = 0;
            if (neu == s)
                neu = nullptr;
        }
        dot = strrchr(spec, '.');
        if (!dot || dot == spec || !dot[1]) {
            dprintf(pp::diagnostic_fd(c->p),
                    "vcc: error: VCC_FIELD_USES: bad line '%s' (want "
                    "OWNER.FIELD [NEW])\n",
                    spec);
            c->errors++;
            continue;
        }
        u->sel = static_cast<FuSel *>(
            fu_grow(u->sel, u->nsel, &scap, sizeof *u->sel));
        x = &u->sel[u->nsel++];
        x->owner = strndup(spec, static_cast<size_t>(dot - spec));
        x->field = strdup(dot + 1);
        if (neu) {
            x->neu = strdup(neu);
        } else {
            x->neu = nullptr;
        }
        x->star = !strcmp(x->field, "*");
        if (x->star)
            u->any_star = true;
        else
            x->fid = common::intern_cstr(x->field);
    }
    free(line);
    fclose(f);
    u->fids = static_cast<uint32_t *>(malloc((u->nsel + 1) * sizeof(uint32_t)));
    for (const auto &sel : u->sel_range())
        if (!sel.star)
            u->fids[u->nfids++] = sel.fid;
    std::sort(u->fids, u->fids + u->nfids,
              [](uint32_t left, uint32_t right) { return left < right; });
}

static bool fu_wanted(const Fu *u, uint32_t id)
{
    return u->any_star || std::binary_search(u->fids, u->fids + u->nfids, id,
                                             [](uint32_t left, uint32_t right) {
                                                 return left < right;
                                             });
}

/* a record's body starts: tok(c) is its '{' */
CC_PRIVATE void field_uses_def(cc::Context *c, uint32_t ti)
{
    Fu *u = c->field_uses;

    u->defs = static_cast<decltype(u->defs)>(
        fu_grow(u->defs, u->ndefs, &u->capdefs, sizeof *u->defs));
    u->defs[u->ndefs].tag = ti;
    u->defs[u->ndefs++].loc = cc::tok(c)->loc;
}

CC_PRIVATE void field_uses_name_keep(cc::Context *c)
{
    Fu *u = c->field_uses;

    u->pend = *cc::tok(c);
    if (c->in_struct) {
        u->names = static_cast<pp::Ptok *>(
            fu_grow(u->names, u->nnames, &u->capnames, sizeof *u->names));
        u->names[u->nnames++] = *cc::tok(c);
    }
}

static void fu_add(cc::Context *c, int role, uint32_t tag, uint32_t idx,
                   const pp::Ptok *t)
{
    Fu *u = c->field_uses;

    u->use = static_cast<FuUse *>(
        fu_grow(u->use, u->nuse, &u->capuse, sizeof *u->use));
    u->use[u->nuse++] = VCC_LITERAL(FuUse, .t = *t, .tag = tag, .idx = idx,
                                    .role = (uint8_t)role);
}

/* a member declaration: the declarator's name token is the one kept at loc */
CC_PRIVATE void field_uses_decl(cc::Context *c, uint32_t tag, uint32_t idx,
                                uint32_t name, uint32_t loc)
{
    Fu *u = c->field_uses;

    if (!fu_wanted(u, name))
        return;
    for (auto i = static_cast<uint32_t>(u->nnames); i-- > 0;)
        if (u->names[i].loc == loc && u->names[i].id == name) {
            fu_add(c, cc::FuDecl, tag, idx, &u->names[i]);
            return;
        }
}

/* n: the node member() returned for the name kept by cc_field_uses_name_keep */
CC_PRIVATE void field_uses_member(cc::Context *c, uint32_t n, uint32_t id)
{
    Fu *u = c->field_uses;

    if (AST_NODE(n)->op != cc::AstNodeMember || !fu_wanted(u, id))
        return;
    if (AST_NODE(n)->b < c->types.ntag &&
        AST_NODE(n)->c < c->types.tags[AST_NODE(n)->b].nfield &&
        c->types.tags[AST_NODE(n)->b].f[AST_NODE(n)->c].name == id)
        fu_add(c, cc::FuMember, AST_NODE(n)->b, AST_NODE(n)->c, &u->pend);
}

/* cc_member_find's result for the name at tok(c): the last step of the path is the named field */
CC_PRIVATE void field_uses_path_record(cc::Context *c, int role, uint32_t tag,
                                       const uint32_t *path, int depth)
{
    Fu *u = c->field_uses;
    uint32_t ti = tag;

    for (int i = 0; i + 1 < depth; i++)
        ti = AST_TYPE(c, c->types.tags[ti].f[path[i]].ty)->aux;
    if (fu_wanted(u, cc::tok(c)->id))
        fu_add(c, role, ti, path[depth - 1], cc::tok(c));
}

/* ---- the end of the TU ---- */

static bool fu_complete(const cc::Context *c, uint32_t ti)
{
    return ti < c->types.ntag &&
           (c->types.tags[ti].flags & cc::AstRecordFlagComplete) &&
           !(c->types.tags[ti].flags & cc::AstRecordFlagEnum);
}

static void fu_where(cc::Context *c, uint32_t loc, char *b, size_t n,
                     bool with_col)
{
    const char *name = nullptr;
    uint32_t nl = 0, line = 0, col = 0;

    pp::location_describe(c->p, loc, &name, &nl, &line, &col);
    if (with_col)
        snprintf(b, n, "%.*s:%u:%u", static_cast<int>(nl), name, line, col);
    else
        snprintf(b, n, "%.*s:%u", static_cast<int>(nl), name, line);
}

static void fu_owner(cc::Context *c, uint32_t ti, char *b, size_t n, int depth)
{
    Fu *u = c->field_uses;
    const cc::Tag *r = &c->types.tags[ti];

    if (r->name)
        snprintf(b, n, "%.*s", CC_IDENTIFIER(r->name));
    else if (r->typedef_name)
        snprintf(b, n, "%.*s", CC_IDENTIFIER(r->typedef_name));
    else if (u->cont_tag[ti] != FU_NONE && depth < 64) {
        uint32_t ct = u->cont_tag[ti];
        const cc::Field *f = &c->types.tags[ct].f[u->cont_fld[ti]];

        fu_owner(c, ct, b, n, depth + 1);
        if (f->name) {
            size_t l = strlen(b);

            snprintf(b + l, n - l, ".%.*s", CC_IDENTIFIER(f->name));
        }
    } else {
        std::array<char, 600> w;

        uint32_t selected = 0;
        if (u->defloc[ti]) {
            selected = u->defloc[ti];
        } else {
            selected = r->loc;
        }
        fu_where(c, selected, w.data(), sizeof w, true);
        snprintf(b, n, "(anonymous at %s)", w.data());
    }
}

/* the names cc_member_find finds from a record: its fields and its anonymous members' */
static void fu_names(cc::Context *c, uint32_t ti, char *b, size_t n, int depth)
{
    const cc::Tag *r = &c->types.tags[ti];

    for (const auto &entry : r->fields_range()) {
        const cc::Field *f = &entry;
        size_t l = strlen(b);

        if (f->name)
            snprintf(b + l, n - l, "%s%.*s", l ? "," : "",
                     CC_IDENTIFIER(f->name));
        else if (!f->bitfield && cc::type_is_record(c, f->ty) && depth < 64)
            fu_names(c, AST_TYPE(c, f->ty)->aux, b, n, depth + 1);
    }
}

static void fu_line(cc::Context *c, const char *kind, const FuUse *x,
                    const char *owner, const char *def, const char *field)
{
    Fu *u = c->field_uses;
    static const auto roles = std::to_array<const char *const>(
        {"decl", "member", "designator", "offsetof"});
    static const auto wheres =
        std::to_array<const char *const>({"file", "macro", "none", "dirty"});
    const lex::File *f = nullptr;
    const char *name = nullptr;
    uint32_t off = 0, line = 1, col = 0, b = 0, nl = 0, el = 0, ec = 0;
    char ex[600];
    int rc = pp::token_spelling_find(c->p, &x->t, &f, &off);

    pp::location_describe(c->p, x->t.loc, &name, &nl, &el, &ec);
    snprintf(ex, sizeof ex, "%.*s:%u:%u", static_cast<int>(nl), name, el, ec);
    if (rc == pp::PpSpellingFile || rc == pp::PpSpellingMacro) {
        for (uint32_t i = 0; i < off; i++)
            if (f->src[i] == '\n')
                line++, b = i + 1;
        col = off - b + 1;
        fu_printf(u, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%u\t%u\t%u\t%d\t%s\n", kind,
                  roles[x->role], owner, field, def,
                  wheres[static_cast<size_t>(rc)], f->path, off, line, col,
                  cc::identifier_length(c->types.tags[x->tag].f[x->idx].name),
                  rc == pp::PpSpellingFile ? "-" : ex);
    } else {
        fu_printf(
            u, "%s\t%s\t%s\t%s\t%s\t%s\t%.*s\t-1\t%u\t%u\t%d\t%s\n", kind,
            roles[x->role], owner, field, def, wheres[static_cast<size_t>(rc)],
            static_cast<int>(nl), name, el, ec,
            cc::identifier_length(c->types.tags[x->tag].f[x->idx].name), ex);
    }
}

CC_PRIVATE void field_uses_finish(cc::Context *c)
{
    Fu *u = c->field_uses;
    uint32_t n = c->types.ntag;
    std::array<char, 600> main_name;

    u->defloc = static_cast<uint32_t *>(calloc(n + 1, sizeof(uint32_t)));
    u->cont_tag = static_cast<uint32_t *>(malloc((n + 1) * sizeof(uint32_t)));
    u->cont_fld = static_cast<uint32_t *>(calloc(n + 1, sizeof(uint32_t)));
    for (uint32_t i = 0; i <= n; i++)
        u->cont_tag[i] = FU_NONE;
    const char *selected = nullptr;
    if (c->o->dbg_name) {
        selected = c->o->dbg_name;
    } else {
        selected = "?";
    }
    snprintf(main_name.data(), sizeof main_name, "%s", selected);
    if (c->errors || pp::error_count(c->p)) {
        fu_printf(u, "tu\t%s\terrors\n", main_name.data());
        goto out;
    }
    for (const auto &entry : common::vspan(u->defs, u->ndefs))
        if (entry.tag < n && !u->defloc[entry.tag])
            u->defloc[entry.tag] = entry.loc;
    /* the container of an untagged record: the first record with a member of that type */
    for (uint32_t ti = 1; ti < n; ti++) {
        if (!fu_complete(c, ti))
            continue;
        for (uint32_t i = 0; i < c->types.tags[ti].nfield; i++) {
            cc::AstQualifiedType t = c->types.tags[ti].f[i].ty;

            while (cc::type_is_array(c, t))
                t = AST_TYPE(c, t)->base;
            if (cc::type_is_record(c, t)) {
                uint32_t t2 = AST_TYPE(c, t)->aux;

                if (!c->types.tags[t2].name &&
                    !c->types.tags[t2].typedef_name && t2 != ti &&
                    u->cont_tag[t2] == FU_NONE)
                    u->cont_tag[t2] = ti, u->cont_fld[t2] = i;
            }
        }
    }
    fu_printf(u, "tu\t%s\tok\n", main_name.data());
    for (const auto &use : common::vspan(u->use, u->nuse)) {
        const FuUse *x = &use;
        uint32_t name = c->types.tags[x->tag].f[x->idx].name;
        std::array<char, 600> owner;
        std::array<char, 600> def;
        bool sel = false;

        fu_owner(c, x->tag, owner.data(), sizeof owner, 0);
        uint32_t selected_2 = 0;
        if (u->defloc[x->tag]) {
            selected_2 = u->defloc[x->tag];
        } else {
            selected_2 = c->types.tags[x->tag].loc;
        }
        fu_where(c, selected_2, def.data(), sizeof def, false);
        for (const auto &entry : u->sel_range())
            if (!strcmp(entry.owner, owner.data()) &&
                (entry.star || entry.fid == name))
                sel = true;
        if (sel || std::binary_search(u->fids, u->fids + u->nfids, name,
                                      [](uint32_t left, uint32_t right) {
                                          return left < right;
                                      })) {
            std::array<char, 256> fld;

            snprintf(fld.data(), sizeof fld, "%.*s", CC_IDENTIFIER(name));
            const char *kind = nullptr;
            if (sel) {
                kind = "use";
            } else {
                kind = "other";
            }
            fu_line(c, kind, x, owner.data(), def.data(), fld.data());
        }
    }
    for (uint32_t ti = 1; ti < n; ti++) {
        std::array<char, 600> owner;
        bool sel = false;

        if (!fu_complete(c, ti))
            continue;
        if (!c->types.tags[ti].name && !c->types.tags[ti].typedef_name &&
            u->cont_tag[ti] != FU_NONE &&
            !c->types.tags[u->cont_tag[ti]].f[u->cont_fld[ti]].name)
            continue; /* an anonymous member: its container's members include its names */
        fu_owner(c, ti, owner.data(), sizeof owner, 0);
        for (const auto &entry : u->sel_range())
            sel |= !strcmp(entry.owner, owner.data());
        if (sel) {
            char def[600], *nm = static_cast<char *>(calloc(1, 1 << 16));

            uint32_t selected_3 = 0;
            if (u->defloc[ti]) {
                selected_3 = u->defloc[ti];
            } else {
                selected_3 = c->types.tags[ti].loc;
            }
            fu_where(c, selected_3, def, sizeof def, false);
            fu_names(c, ti, nm, 1 << 16, 0);
            fu_printf(u, "members\t%s\t%s\t%s\n", owner.data(), def, nm);
            free(nm);
        }
    }
    for (uint32_t i = 0; i < u->nsel; i++) {
        const char *names[2] = {u->sel[i].star ? nullptr : u->sel[i].field,
                                u->sel[i].neu};

        for (auto &name : names) {
            bool dup = false;

            if (!name)
                continue;
            for (const auto &entry : common::vspan(u->sel, i))
                dup |= (!entry.star && !strcmp(entry.field, name)) ||
                       (entry.neu && !strcmp(entry.neu, name));
            if (!dup &&
                pp::macro_id_is_defined(c->p, common::intern_cstr(name)))
                fu_printf(u, "macro\t%s\n", name);
        }
    }
out:
    {
        int fd = 0;
        if (c->o->outfd) {
            fd = c->o->outfd;
        } else {
            fd = 1;
        }
        size_t done = 0;

        while (done < u->nout) {
            ptrdiff_t w =
                port::file_write_bytes(fd, u->out + done, u->nout - done);

            if (w <= 0)
                break;
            done += static_cast<size_t>(w);
        }
    }
    for (const auto &entry : u->sel_range())
        free(entry.owner), free(entry.field), free(entry.neu);
    free(u->sel), free(u->fids), free(u->names), free(u->use), free(u->defs);
    free(u->defloc), free(u->cont_tag), free(u->cont_fld), free(u->out);
    free(u);
    c->field_uses = nullptr;
}

} // namespace cc
