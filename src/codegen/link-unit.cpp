/*
 * link-unit.cpp: the object of v++ -c -flto (codegen/link-unit.h): its symbol table, which names what the unit
 * defines and refers to as the unit's own code would, and the section with the unit.
 *
 * The symbol table is for whoever reads objects without compiling them: ar's index, nm, and the linker, which takes
 * archive members by it.  It may name more than the code will (a function that is inlined everywhere): the link
 * goes by the code in the end (ld/link-units.cpp).
 */
#include "codegen/link-unit.h"

#include <algorithm>
#include <string.h>

#include "codegen-internal.h"
#include "codegen/emit.h"
#include "codegen/gen.h"
#include "common/hash.h"
#include "common/record-stream.h"
#include "common/scoped-cleanup.h"
#include "common/zero-squeeze.h"
#include "frontend/c/ast-builder.h"
#include "vir/vir.h"

namespace codegen
{

namespace
{

constexpr uint32_t MAGIC = 0x4c55524fU; /* "ORUL" */
constexpr uint32_t FORMAT = 2;

struct Header {
    uint32_t magic, format;
    uint64_t records; /* records_fingerprint */
    uint64_t options; /* cc::Options::link_options */
    uint64_t command_size;
    uint64_t exports_squeezed; /* their size here */
    uint64_t exports_size, places_size,
        unit_size; /* before they are squeezed */
    uint64_t hash; /* of what follows */
};

/* what a compiler with other tables or another layout differs in: the sizes of a unit's records, and the tables that
   numbers in it are places in, x86-64's operators and the builtins (VIR's part has its own) */
uint64_t records_fingerprint()
{
    const auto parts = std::to_array<uint64_t>(
        {sizeof(cc::Ctype), sizeof(cc::Sym), sizeof(cc::Tag), sizeof(cc::Field),
         sizeof(cc::Node), sizeof(Attrs), sizeof(Cstr), sizeof(Label),
         sizeof(AstAsmStatement), sizeof(AstAsmOperand),
         x64_x86_codes_fingerprint(), cc::builtin_names_fingerprint()});
    return common::hash_fnv1a(
        static_cast<const char *>(static_cast<const void *>(parts.data())),
        sizeof parts);
}

bool is_before(uint32_t a, uint32_t b)
{
    return a < b;
}

/* the locations the unit's records hold, where -g reads them */
void locations_collect(const cc::Unit *c, common::vector<uint32_t> *out)
{
    for (uint32_t s = 1; s < c->nsym; s++) {
        const cc::Sym &y = c->syms[s];
        out->push_back(y.loc);
        out->push_back(y.defloc);
        out->push_back(y.definition.location);
    }
    for (uint32_t t = 1; t < c->types.ntag; t++) {
        const cc::Tag &tag = c->types.tags[t];
        out->push_back(tag.loc);
        for (uint32_t i = 0; i < tag.nfield; i++)
            out->push_back(tag.f[i].loc);
    }
    for (uint32_t i = 1; i < c->nlabel; i++)
        out->push_back(c->labels[i].loc);
    for (uint32_t i = 1; i < c->nnode; i++)
        out->push_back(c->nodes[i].loc);
    if (c->prebuilt_functions)
        c->prebuilt_functions->locations_append(out);
    std::sort(out->begin(), out->end(), is_before);
}

/* each location's file, line and column; the files' names behind them */
void places_write(const cc::Unit *c, common::Buffer *out)
{
    common::vector<uint32_t> locations{};
    common::vector<LinkUnitPlace> table{};
    common::vector<const char *> files{};
    if (c->describe_location)
        locations_collect(c, &locations);
    uint32_t last = 0;
    for (uint32_t location : locations) {
        const char *name = nullptr;
        uint32_t line = 0, column = 0;
        if (location == last ||
            !c->describe_location(c->describe_location_context, location, &name,
                                  &line, &column))
            continue;
        last = location;
        uint32_t file = 0;
        while (file < files.size() && strcmp(files[file], name) != 0)
            file++;
        if (file == files.size())
            files.push_back(name);
        table.push_back({.location = location,
                         .file = file,
                         .line = line,
                         .column = column});
    }
    common::RecordWriter stream{.out = out};
    stream.elements(table);
    uint32_t count = files.size();
    stream(count);
    for (const char *name : files)
        common::buffer_append(out, name, strlen(name) + 1);
    files.release();
    table.release();
    locations.release();
}

/* the symbols the unit's code would define and refer to */
class LinkSymbols
{
  public:
    explicit LinkSymbols(cc::Unit *unit) : c(unit)
    {
        seen.resize(codegen_symbol_count(c) + 1);
    }
    ~LinkSymbols()
    {
        seen.release();
        work.release();
    }
    void find();
    void print(common::Buffer *out);
    const common::vector<uint8_t> &reached() const
    {
        return seen;
    }
    /* the functions that nothing here reaches go: an inline one of a header that is not called */
    void prune_functions()
    {
        if (c->prebuilt_functions)
            c->prebuilt_functions->prune(seen);
    }
    /* ... and what the unit says of the symbols nothing here reaches, which most of a header's are.  Their numbers
       stay */
    void clear_symbols();

  private:
    static constexpr uint8_t Referred = 1, Emitted = 2;
    cc::Unit *c;
    common::vector<uint8_t> seen;
    common::vector<uint32_t> work;

    void emit(uint32_t s)
    {
        if (seen[s] & Emitted)
            return;
        seen[s] |= Emitted;
        work.push_back(s);
    }
    /* whether this unit emits s where something refers to it */
    bool defines(const SymbolInfo &y) const
    {
        if (y.attributes->alias)
            return true;
        if (y.kind == cc::AstSymbolFunction)
            return (y.flags & cc::AstSymbolFlagDefined) && y.has_body &&
                   !codegen_symbol_is_inline_only(y);
        return y.kind == cc::AstSymbolVariable &&
               ((y.flags &
                 (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)) ||
                (y.local && y.storage == cc::AstStorageStatic));
    }
    void refer(uint32_t s)
    {
        if (!s || s >= codegen_symbol_count(c))
            return;
        s = codegen_symbol_canonical(c, s);
        if (seen[s])
            return;
        seen[s] |= Referred;
        if (defines(SymbolInfo::of(c, s, false)))
            emit(s);
        else
            work.push_back(s); /* (its body may be here, to be inlined) */
    }
    void reference(uint32_t of)
    {
        switch (CODEGEN_REFERENCE_KIND(of)) {
        case CodegenReferenceSymbol:
        case CodegenReferenceTlsLe:
        case CodegenReferenceTlsOffset:
        case CodegenReferenceTlsGd:
            refer(CODEGEN_REFERENCE_INDEX(of));
            break;
        default:
            break;
        }
    }
    void function(const vir::Function &f);
};

void LinkSymbols::function(const vir::Function &f)
{
    if (f.personality)
        refer(c->eh_personality_sym);
    for (uint32_t i = 0; i < f.insn_count; i++) {
        const vir::Insn &in = f.insns[i];
        if (in.op == vir::Op::Symaddr || in.op == vir::Op::Tlsaddr) {
            reference(in.a);
        } else if (in.op == vir::Op::Landingpad) {
            const uint32_t *clauses = &f.extra[in.a];
            for (uint32_t k = 0; k < clauses[1]; k++) {
                const uint32_t word = clauses[2 + k];
                if (word && !(word & vir::LANDINGPAD_FILTER))
                    reference(word - 1);
            }
        }
    }
}

void LinkSymbols::find()
{
    common::Owned<common::vector<uint32_t>> owned; /* emitted with another */
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        const uint32_t s = c->toplevel[i];
        const Attrs *a = codegen_symbol_attributes(c, s);
        if (a->emit_owner)
            owned.push_back(s);
        if (codegen_symbol_is_root(c, s) || a->alias)
            emit(s);
        if (a->alias)
            refer(cc::symbol_global_find(c, c->strs[a->alias - 1].s));
    }
    while (!work.empty()) {
        const uint32_t s = work.back();
        work.pop_back();
        if (c->prebuilt_functions)
            if (const vir::Function *f = c->prebuilt_functions->find(s))
                function(*f);
        if (const cc::RawData *raw = SymbolInfo::of(c, s, false).raw)
            for (uint32_t k = 0; k < raw->relocation_count; k++)
                reference(raw->relocations[k].reference);
        for (uint32_t with : owned)
            if (codegen_symbol_attributes(c, with)->emit_owner == s)
                emit(with);
    }
}

void LinkSymbols::clear_symbols()
{
    /* (-g tells of more than the code refers to: parameters, types' members) */
    if (c->o->debug)
        return;
    for (const uint32_t s :
         {c->eh_resume_sym, c->eh_end_catch_sym, c->eh_begin_catch_sym,
          c->eh_terminate_sym, c->eh_personality_sym})
        seen[s] |= Referred;
    for (uint32_t s = 1; s < c->nsym; s++) {
        if (seen[s])
            continue;
        if (c->syms[s].attrs)
            c->attr[c->syms[s].attrs] = {};
        c->syms[s] = {};
    }
}

void LinkSymbols::print(common::Buffer *out)
{
    /* a file-scope asm's own symbols: the text is the assembler's to read */
    for (uint32_t i = 0; i < c->ntlasm; i++) {
        const AstAsmStatement &a = c->asms[c->nodes[c->tlasm[i]].a];
        common::vtext_string_append(out, c->strs[a.tmpl - 1].s);
        common::vtext_string_append(out, "\n\t.text\n");
    }
    for (uint32_t s = 1; s < codegen_symbol_count(c); s++) {
        if (!seen[s])
            continue;
        const SymbolInfo y = SymbolInfo::of(c, s, false);
        const bool here = seen[s] & Emitted;
        const bool weak =
            y.flags & (cc::AstSymbolFlagWeak | cc::AstSymbolFlagLinkonce);
        if (!y.name || y.local || (y.storage == cc::AstStorageStatic && !weak))
            continue;
        const char *binding = "\t.globl\t";
        if (weak && (here || (y.flags & cc::AstSymbolFlagWeak)))
            binding = "\t.weak\t";
        common::vtext_string_append(out, binding);
        codegen_symbol_name_append(c, out, s);
        common::vtext_char_append(out, '\n');
        const int visibility = codegen_symbol_visibility(c, s);
        if (visibility != obj::StvDefault) {
            const char *directive = "\t.protected\t";
            if (visibility == obj::StvHidden)
                directive = "\t.hidden\t";
            common::vtext_string_append(out, directive);
            codegen_symbol_name_append(c, out, s);
            common::vtext_char_append(out, '\n');
        }
        if (here) {
            const char *section = "\t.data\n", *type = ",@object\n";
            if (y.kind == cc::AstSymbolFunction) {
                section = "\t.text\n";
                type = ",@function\n";
            } else if (y.flags & cc::AstSymbolFlagThread) {
                section = "\t.section\t.tdata,\"awT\",@progbits\n";
                type = ",@tls_object\n";
            }
            common::vtext_string_append(out, section);
            common::vtext_string_append(out, "\t.type\t");
            codegen_symbol_name_append(c, out, s);
            common::vtext_string_append(out, type);
            codegen_symbol_name_append(c, out, s);
            common::vtext_string_append(out, ":\n");
        }
    }
    /* a linker that does not know what this is says so, and does not make a program without code */
    common::vtext_string_append(
        out, "\t.globl\t__vroom_flto_object_needs_vlink\n"
             "\t.section\t\".note.GNU-stack\",\"\",@progbits\n");
}

} // namespace

VPRIV void codegen_symbols_reached(cc::Unit *c, common::vector<uint8_t> *out)
{
    LinkSymbols symbols(c);
    symbols.find();
    out->resize(symbols.reached().size());
    memcpy(out->data(), symbols.reached().data(), out->size());
}

int link_unit_emit(cc::Unit *c)
{
    const cc::Options *o = c->o;
    if (setjmp(c->bail))
        return c->errors + 1;
    if (c->errors)
        return c->errors;
    cc::ast_builder_unit_symbols_build(c);
    /* what the inliner does to every function before any code is made is done here, once: what is offered is small
       then, and what was inlined everywhere is not kept */
    if (const int errors = codegen_unit_reduce(c))
        return errors;
    LinkSymbols symbols(c);
    symbols.find();
    symbols.prune_functions();
    common::Buffer bytes{}, records{};
    Header header = {.magic = MAGIC,
                     .format = FORMAT,
                     .records = records_fingerprint(),
                     .options = o->link_options,
                     .command_size = o->link_command->n};
    common::buffer_value_append(&bytes, header);
    common::buffer_append(&bytes, o->link_command->p, o->link_command->n);
    places_write(c, &records);
    header.places_size = records.n;
    /* (the errors and the symbol table are the whole unit's) */
    const int warned = codegen_psabi_warn(c);
    common::Buffer text{};
    symbols.print(&text);
    LinkExports exports;
    exports.collect(c, common::hash_fnv1a(text.p, text.n));
    symbols.clear_symbols();
    codegen_built_unit_write(c, &records);
    header.unit_size = records.n - header.places_size;
    common::Buffer offered{};
    exports.write(&offered);
    exports.close();
    header.exports_size = offered.n;
    const size_t before = bytes.n;
    common::zero_squeeze(&bytes, offered.p, offered.n);
    header.exports_squeezed = bytes.n - before;
    common::zero_squeeze(&bytes, records.p, records.n);
    if (bytes.failed || records.failed || offered.failed)
        common::out_of_memory();
    common::buffer_release(&offered);
    common::buffer_release(&records);
    header.hash =
        common::hash_fnv1a(bytes.p + sizeof header, bytes.n - sizeof header);
    memcpy(bytes.p, &header, sizeof header);

    int errors = warned;
    const char *message = nullptr;
    codegen_object_target_set(c, o->obj);
    as::included_bytes_omit(o->as, true);
    const bool failed =
        as::run(o->as, o->obj, text.p, text.n, "<vcc>", &message) != 0;
    as::included_bytes_omit(o->as, false);
    if (failed) {
        codegen_assembler_error_report(c, "assembler: %s", message);
        errors++;
    } else {
        constexpr std::string_view name = ".vroom.unit";
        const uint32_t section =
            obj::elf_section(o->obj, name.data(), name.size(), obj::ShtProgbits,
                             obj::ShfExclude, 0, 0);
        obj::elf_bytes(o->obj, section, bytes.p, bytes.n);
    }
    common::buffer_release(&text);
    common::buffer_release(&bytes);
    return errors;
}

const char *LinkUnit::open(const char *bytes, size_t size)
{
    Header header{};
    if (size < sizeof header)
        return "a damaged object of -flto";
    memcpy(&header, bytes, sizeof header);
    if (header.magic != MAGIC)
        return "a damaged object of -flto";
    if (header.format != FORMAT || header.records != records_fingerprint())
        return "an object of -flto from another version of the compiler";
    const size_t left = size - sizeof header;
    const char *at = bytes + sizeof header;
    if (header.command_size > left ||
        header.exports_squeezed > left - header.command_size ||
        header.hash != common::hash_fnv1a(at, left))
        return "a damaged object of -flto";
    words = {at, header.command_size};
    at += header.command_size;
    squeezed = {at + header.exports_squeezed,
                left - header.command_size - header.exports_squeezed};
    options_hash = header.options;
    places_size = header.places_size;
    unit_size = header.unit_size;
    common::AutoFree exports_bytes =
        static_cast<char *>(malloc(header.exports_size + 8));
    if (!exports_bytes)
        common::out_of_memory();
    if (!common::zero_expand(at, header.exports_squeezed, exports_bytes,
                             header.exports_size))
        return "a damaged object of -flto";
    return offered.read(exports_bytes, header.exports_size);
}

const char *LinkUnit::expand()
{
    const size_t records_size = places_size + unit_size;
    expanded = static_cast<char *>(malloc(records_size + 8));
    if (!expanded)
        common::out_of_memory();
    if (!common::zero_expand(squeezed.data(), squeezed.size(), expanded,
                             records_size))
        return "a damaged object of -flto";
    common::RecordReader stream{.at = expanded, .left = places_size};
    uint32_t count = 0;
    stream.elements(places);
    stream(count);
    for (uint32_t i = 0; i < count && stream.ok; i++) {
        const size_t length = strnlen(stream.at, stream.left);
        files.push_back(stream.take(length + 1));
    }
    if (!stream.ok)
        return "a damaged object of -flto";
    image = {expanded + places_size, unit_size};
    return nullptr;
}

void LinkUnit::close()
{
    takes.release();
    given.release();
    offered.close();
    shrink();
}

void LinkUnit::shrink()
{
    places.release();
    files.release();
    free(expanded);
    expanded = nullptr;
}

bool LinkUnit::describe(void *context, uint32_t location, const char **name,
                        uint32_t *line, uint32_t *column)
{
    const auto *unit = static_cast<const LinkUnit *>(context);
    const auto *at = std::lower_bound(
        unit->places.begin(), unit->places.end(), location,
        [](const LinkUnitPlace &p, uint32_t of) { return p.location < of; });
    if (at == unit->places.end() || at->location != location)
        return false;
    *name = unit->files[at->file];
    *line = at->line;
    *column = at->column;
    return true;
}

const char *LinkUnit::read(pp::Context *p, const cc::Options *o,
                           cc::Unit **unit)
{
    *unit = cc::ast_builder_open(p, o);
    if (const char *wrong =
            codegen_built_unit_read(*unit, image.data(), image.size()))
        return wrong;
    if (o->debug)
        cc::ast_builder_location_describer(*unit, describe, this);
    /* (told of when the object was made) */
    (*unit)->psabi_sites = nullptr;
    link_symbols_give(*unit, offered, given);
    link_functions_take(*unit, takes);
    return nullptr;
}

} // namespace codegen
