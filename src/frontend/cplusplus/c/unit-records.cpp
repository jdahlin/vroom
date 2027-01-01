/*
 * unit-records.cpp: a unit another front end built (frontend/cplusplus/c/ast-builder.h) as bytes, and back, for an object
 * that is compiled at link time (doc/PLAN-lto.md): the tables code generation reads.
 *
 * Every table is addressed by index, so a unit read has the numbers of the one written, and VIR's references to its
 * symbols, strings and labels hold.  Only identifiers are numbered by the process: they go by their spelling.
 *
 * Each record that has padding, a pointer or an identifier is described once, for both directions.  Its description
 * names all its fields: one that is added has to be thought about here.
 *
 * Not here: the options, which the reader's unit is opened with, and what a describer of locations or a reporter
 * says (-g, -Wpsabi), which the caller hands on.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{
namespace
{

template <class Stream> struct UnitRecords {
    Stream &stream;
    Context *c;

    /* n plain elements, from the unit's heap when read */
    template <class T> void array(T *&p, uint32_t &n)
    {
        if constexpr (Stream::is_reading) {
            n = stream.count(sizeof(T));
            const size_t size = size_t{n} * sizeof(T);
            p = static_cast<T *>(heap_allocate(c, size + 1));
            if (const char *bytes = stream.take(size))
                memcpy(static_cast<void *>(p), bytes, size);
        } else {
            stream.array(p, n);
        }
    }

    /* the unit's table of plain records, which is reserved for `reserved` bytes */
    template <class T> void table(T *p, uint32_t &n, size_t reserved)
    {
        if constexpr (Stream::is_reading) {
            n = stream.count(sizeof(T));
            const size_t size = size_t{n} * sizeof(T);
            if (size > reserved)
                stream.ok = false;
            if (const char *bytes = stream.take(size))
                memcpy(static_cast<void *>(p), bytes, size);
        } else {
            stream.array(p, n);
        }
    }

    /* ... of records that are described below; the one with index 0 is none and stays */
    template <class T> void described(T *p, uint32_t &n, size_t reserved)
    {
        if constexpr (Stream::is_reading) {
            /* (a record takes more bytes than one) */
            n = stream.count(1);
            if (size_t{n} * sizeof(T) > reserved)
                stream.ok = false;
        } else {
            stream(n);
        }
        for (uint32_t i = 1; i < n && stream.ok; i++)
            record(p[i]);
    }

    void identifier(uint32_t &id)
    {
        if constexpr (Stream::is_reading) {
            const uint32_t length = stream.count(1);
            const char *spelling = stream.take(length);
            id = 0;
            if (!spelling || !length)
                return;
            /* (interning reads up to 16 bytes behind a spelling) */
            auto *copy =
                static_cast<char *>(heap_allocate(c, size_t{length} + 24));
            memset(copy, 0, size_t{length} + 24);
            memcpy(copy, spelling, length);
            id = port::intern_copy(copy, length);
        } else {
            uint32_t length = 0;
            if (id)
                length = port::intern_ents[id].len;
            /* const_cast: a writer only reads the bytes */
            stream.array(const_cast<char *>(port::intern_ents[id].s), length);
        }
    }

    void record(cc::Attrs &attributes)
    {
        auto &[x86_features, x86_target, aligned, section, alias, asmname,
               import_module, import_name, export_name, comdat, cleanup,
               catch_list, catch_count, mode, mode_loc, vecsize, extvec, depr,
               deprmsg, wur, nonnull, fmt, ifunc, counted_by, errmsg, interrupt,
               preserve, ms_struct, gcc_struct, fnabi, fnabi_loc, dll, tlsloc,
               visibility, flags, musttail, packed, transparent, used, unused,
               weak, noreturn, constructor, destructor, nonstring, may_alias,
               cold, gnu_inline, always_inline, noinline, ainline, error_fn,
               overloadable, noinstr, pure, unavail, fmtarg, enable_if, prio,
               start_order, tlsmodel, debug_name, debug_kind, debug_scope,
               debug_type, debug_class, debug_owner, emit_owner] = attributes;
        stream(x86_features, x86_target, aligned, section, alias, asmname,
               import_module, import_name, export_name, comdat, cleanup,
               catch_list, catch_count, mode, mode_loc, vecsize, extvec, depr,
               deprmsg, wur, nonnull, fmt, ifunc);
        identifier(counted_by);
        stream(errmsg, interrupt, preserve, ms_struct, gcc_struct, fnabi,
               fnabi_loc, dll, tlsloc, visibility, flags, musttail, packed,
               transparent, used, unused, weak, noreturn, constructor,
               destructor, nonstring, may_alias, cold, gnu_inline,
               always_inline, noinline, ainline, error_fn, overloadable,
               noinstr, pure, unavail, fmtarg, enable_if, prio, start_order,
               tlsmodel, debug_name, debug_kind, debug_scope, debug_type,
               debug_class, debug_owner, emit_owner);
    }

    void record(Field &field)
    {
        auto &[name, ty, off, align, width, bitfield, invalid, debug_kind,
               debug_base, debug_type, loc, counted_by, tdef, depr] = field;
        identifier(name);
        stream(ty, off, align, width, bitfield, invalid, debug_kind, debug_base,
               debug_type, loc);
        identifier(counted_by);
        stream(tdef, depr);
    }

    void record(Tag &tag)
    {
        auto &[name, loc, ty, flags, nfield, f, size, align, maxalign, ualign,
               typedef_name, enums, nenum, depr, debug_name, debug_scope,
               debug_virtual_bases, debug_virtual_base_count, debug_children,
               debug_child_count] = tag;
        identifier(name);
        stream(loc, ty, flags, size, align, maxalign, ualign);
        identifier(typedef_name);
        stream(enums, nenum, depr, debug_name, debug_scope, debug_virtual_bases,
               debug_virtual_base_count, debug_children, debug_child_count);
        if constexpr (Stream::is_reading) {
            nfield = stream.count(1);
            f = static_cast<Field *>(
                heap_allocate(c, (size_t{nfield} + 1) * sizeof(Field)));
        } else {
            stream(nfield);
        }
        for (uint32_t i = 0; i < nfield && stream.ok; i++)
            record(f[i]);
    }

    void record(cc::Cstr &string)
    {
        auto &[s, n, esz, kind] = string;
        stream(n, esz, kind);
        /* const_cast: a writer only reads them, a reader puts its own array there */
        auto *bytes = const_cast<char *>(s);
        uint32_t size = n * esz;
        array(bytes, size);
        if constexpr (Stream::is_reading) {
            s = bytes;
            if (size != uint64_t{n} * esz)
                stream.ok = false;
        }
    }

    void record(cc::Label &label)
    {
        auto &[name, loc, defined, shadow, depth, local, addr_taken] = label;
        identifier(name);
        stream(loc, defined, shadow, depth, local, addr_taken);
    }

    void record(cc::AstAsmStatement &statement)
    {
        auto &[tmpl, nout, nin, nclob, nlabel, ops, clob, labels, vol, go, inl,
               extended] = statement;
        stream(tmpl, nout, nin, vol, go, inl, extended);
        uint32_t operands = nout + nin;
        array(ops, operands);
        if (operands != uint64_t{nout} + nin)
            stream.ok = false;
        for (uint32_t i = 0; i < operands && stream.ok; i++) {
            /* (written from a copy: the unit's stays) */
            uint32_t name = ops[i].name;
            identifier(name);
            if constexpr (Stream::is_reading)
                ops[i].name = name;
        }
        array(clob, nclob);
        array(labels, nlabel);
    }

    void record(const RawData *&raw)
    {
        uint8_t exists = raw ? 1 : 0;
        stream(exists);
        if (!exists)
            return;
        RawData data{};
        if constexpr (!Stream::is_reading)
            data = *raw;
        auto &[bytes, size, relocations, relocation_count, before] = data;
        /* const_cast: as a string's bytes */
        auto *writable = const_cast<uint8_t *>(bytes);
        array(writable, size);
        bytes = writable;
        stream(before);
        /* const_cast: as a string's bytes */
        auto *relocation = const_cast<RawRelocation *>(relocations);
        if constexpr (Stream::is_reading) {
            relocation_count = stream.count(1);
            relocation = static_cast<RawRelocation *>(heap_allocate(
                c, (size_t{relocation_count} + 1) * sizeof(RawRelocation)));
            relocations = relocation;
        } else {
            stream(relocation_count);
        }
        for (uint32_t i = 0; i < relocation_count && stream.ok; i++) {
            auto &[offset, reference, addend, width, image_relative] =
                relocation[i];
            stream(offset, reference, addend, width, image_relative);
        }
        if constexpr (Stream::is_reading) {
            auto *kept =
                static_cast<RawData *>(heap_allocate(c, sizeof(RawData)));
            *kept = data;
            raw = kept;
        }
    }

    void record(Sym &symbol)
    {
        auto &[name, loc, kind, sc, nref, flags, ty, align, val, body, asmname,
               attrs, shadow, depth, next, ovl, plb, ple, psyms, tdef, defloc,
               raw, definition] = symbol;
        auto &[parameters, parameter_count, location, defined] = definition;
        identifier(name);
        stream(loc, kind, sc, nref, flags, ty, align, val, body, asmname, attrs,
               shadow, depth, next, ovl, plb, ple, psyms, tdef, defloc,
               parameters, parameter_count, location, defined);
        record(raw);
    }

    /* a scalable vector type's `aux` is an identifier */
    void type_names()
    {
        for (uint32_t i = 0; i < c->types.nty && stream.ok; i++) {
            if (c->types.ty[i].kind != AstTypeKind::SveBuiltin)
                continue;
            uint32_t name = c->types.ty[i].aux;
            identifier(name);
            if constexpr (Stream::is_reading)
                c->types.ty[i].aux = name;
        }
    }

    /* the symbols that are found by their names: most of such a unit's are not */
    void bindings()
    {
        common::vector<uint32_t> bound{};
        if constexpr (!Stream::is_reading)
            for (uint32_t s = 1; s < c->nsym; s++)
                if (c->syms[s].name &&
                    *scope_slot(c, c->odir.data(), c->syms[s].name) == s)
                    bound.push_back(s);
        stream.elements(bound);
        if constexpr (Stream::is_reading)
            for (uint32_t s : bound) {
                if (s < c->nsym && c->syms[s].name)
                    *scope_slot(c, c->odir.data(), c->syms[s].name) = s;
                else
                    stream.ok = false;
            }
        bound.release();
    }

    void psabi_sites()
    {
        uint32_t n = 0;
        if constexpr (!Stream::is_reading)
            for (const PsabiSite *s = c->psabi_sites; s; s = s->next)
                n++;
        stream(n);
        PsabiSite **link = &c->psabi_sites;
        for (; n && stream.ok; n--) {
            if constexpr (Stream::is_reading)
                *link = static_cast<PsabiSite *>(
                    heap_allocate(c, sizeof(PsabiSite)));
            auto &[kind, key, loc, callee, type, result, next] = **link;
            stream(kind, key, loc, callee, type, result);
            link = &next;
        }
        if constexpr (Stream::is_reading)
            *link = {};
    }

    void unit()
    {
        /* (the reservations of translation_unit_init) */
        constexpr size_t mebibyte = size_t{1} << 20;
        table(c->types.ty, c->types.nty, 1024 * mebibyte);
        type_names();
        table(c->types.params, c->types.nparams, 256 * mebibyte);
        described(c->types.tags, c->types.ntag, 256 * mebibyte);
        described(c->syms, c->nsym, 1024 * mebibyte);
        table(c->nodes, c->nnode, 4096 * mebibyte);
        table(c->lists, c->nlist, 1024 * mebibyte);
        table(c->ipool, c->nipool, 1024 * mebibyte);
        /* (by their bits: a double's values are not its bytes) */
        table(static_cast<uint64_t *>(static_cast<void *>(c->fpool)), c->nfpool,
              64 * mebibyte);
        described(c->strs, c->nstr, 256 * mebibyte);
        described(c->labels, c->nlabel, 64 * mebibyte);
        described(c->attr, c->nattr, 256 * mebibyte);
        statements();
        table(c->toplevel, c->ntoplevel, 64 * mebibyte);
        table(c->tlasm, c->ntlasm, 16 * mebibyte);
        stream(c->t_size, c->t_ptrdiff, c->t_wchar, c->t_char16, c->t_char32,
               c->t_valist, c->eh_resume_sym, c->eh_end_catch_sym,
               c->eh_begin_catch_sym, c->eh_terminate_sym,
               c->eh_personality_sym, c->may_alias_count,
               c->floating_environment, c->from_ast_builder, c->has_no_bodies);
        personality();
        bindings();
        psabi_sites();
    }

    /* (this table's first record is one like the others) */
    void statements()
    {
        uint32_t n = c->nasm;
        if constexpr (Stream::is_reading) {
            n = stream.count(1);
            if (size_t{n} * sizeof(cc::AstAsmStatement) > size_t{256} << 20)
                stream.ok = false;
            c->nasm = n;
        } else {
            stream(n);
        }
        for (uint32_t i = 0; i < n && stream.ok; i++)
            record(c->asms[i]);
    }

    /* the routine's name is its symbol's */
    void personality()
    {
        if constexpr (Stream::is_reading) {
            const uint32_t s = c->eh_personality_sym;
            c->eh_personality = {};
            if (s && s < c->nsym && c->syms[s].name)
                c->eh_personality = port::intern_ents[c->syms[s].name].s;
        }
    }
};

} // namespace

void ast_builder_unit_write(Unit *unit, common::RecordWriter &stream)
{
    UnitRecords<common::RecordWriter>{.stream = stream, .c = context_of(unit)}
        .unit();
}

void ast_builder_unit_read(Unit *unit, common::RecordReader &stream)
{
    UnitRecords<common::RecordReader>{.stream = stream, .c = context_of(unit)}
        .unit();
}

} // namespace cc

} // extern "C++"
