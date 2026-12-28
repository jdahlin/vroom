/* wasm-module.h: the module read once, section by section. */
#include "wasm-module.h"

#include <algorithm>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "collect.h"
#include "common/leb128.h"
#include "common/vector.h"
#include "platform/wasm/wasm-format.h"

namespace vtest_suite
{

namespace
{

/* a cursor that says once what went wrong and then reads zeros */
struct Reader {
    const uint8_t *at = nullptr, *end = nullptr;
    const char *wrong = nullptr;

    void fail(const char *why)
    {
        if (!wrong)
            wrong = why;
        at = end;
    }
    uint64_t number()
    {
        uint64_t v = 0;
        if (!common::leb128_unsigned_load(&at, end, &v)) {
            fail("a number is cut");
            return 0;
        }
        return v;
    }
    int64_t signed_number()
    {
        int64_t v = 0;
        if (!common::leb128_signed_load(&at, end, &v)) {
            fail("a number is cut");
            return 0;
        }
        return v;
    }
    uint8_t byte()
    {
        if (at >= end) {
            fail("a byte is missing");
            return 0;
        }
        return *at++;
    }
    /* the next `size` bytes as a reader of their own */
    Reader part(uint64_t size)
    {
        if (size > static_cast<uint64_t>(end - at)) {
            fail("a part goes past its end");
            return {.at = end, .end = end};
        }
        Reader inner = {.at = at, .end = at + size};
        at += size;
        return inner;
    }
    char *name()
    {
        Reader text = part(number());
        return text_format(
            "%.*s", static_cast<int>(text.end - text.at),
            static_cast<const char *>(static_cast<const void *>(text.at)));
    }
    bool more() const
    {
        return at < end;
    }
};

const char *value_type_name(uint8_t type)
{
    switch (type) {
    case wasm::type_i32:
        return "i32";
    case wasm::type_i64:
        return "i64";
    case wasm::type_f32:
        return "f32";
    case wasm::type_f64:
        return "f64";
    case wasm::type_v128:
        return "v128";
    case wasm::type_funcref:
        return "funcref";
    case wasm::type_externref:
        return "externref";
    case wasm::type_exnref:
        return "exnref";
    default:
        return "?";
    }
}

struct Description {
    Reader in;
    common::vector<char *> types, functions, tags, globals, tables, memories;
    common::vector<char *> lines;

    void line(char *text)
    {
        lines.push_back(text);
    }
    const char *at(const common::vector<char *> &all, uint64_t index)
    {
        if (index >= all.size()) {
            in.fail("an index past its space");
            return "?";
        }
        return all[index];
    }
    char *type_list(Reader &r);
    char *limits(Reader &r);
    char *table_type(Reader &r);
    char *global_type(Reader &r);
    char *constant(Reader &r);
    void import_read(Reader &r);
    void export_read(Reader &r);
    void data_read(Reader &r, uint64_t number, common::vector<char *> *data);
    void elements_read(Reader &r);
    void names_read(Reader &r, common::vector<char *> *data);
    void loading_read(Reader &r);
    void custom_read(Reader &r, common::vector<char *> *data);
    void run();
};

char *Description::type_list(Reader &r)
{
    char *text = text_dup("(");
    for (uint64_t n = r.number(), i = 0; i < n && r.more(); i++) {
        const char *separator = " ";
        if (!i)
            separator = "";
        text =
            text_format("%s%s%s", text, separator, value_type_name(r.byte()));
    }
    return text_format("%s)", text);
}

char *Description::limits(Reader &r)
{
    uint8_t flags = r.byte();
    char *text =
        text_format("%llu..", static_cast<unsigned long long>(r.number()));
    if (flags & wasm::limits_has_max)
        text = text_format("%s%llu", text,
                           static_cast<unsigned long long>(r.number()));
    if (flags & wasm::limits_shared)
        text = text_format("%s shared", text);
    if (flags & wasm::limits_is_64)
        text = text_format("%s 64-bit", text);
    return text;
}

char *Description::table_type(Reader &r)
{
    const char *element = value_type_name(r.byte());
    return text_format("%s %s", element, limits(r));
}

char *Description::global_type(Reader &r)
{
    const char *type = value_type_name(r.byte());
    if (r.byte())
        return text_format("mutable %s", type);
    return text_dup(type);
}

/* a constant expression; an imported global by its name, the module's own by its value */
char *Description::constant(Reader &r)
{
    char *text = text_dup("");
    for (uint8_t op = r.byte(); op != wasm::op_end && !r.wrong; op = r.byte()) {
        char *term = nullptr;
        if (op == wasm::op_i32_const || op == wasm::op_i64_const) {
            term =
                text_format("%lld", static_cast<long long>(r.signed_number()));
        } else if (op == wasm::op_global_get) {
            term = text_format("[%s]", at(globals, r.number()));
        } else if (op == wasm::op_f32_const || op == wasm::op_f64_const) {
            r.part(4 + 4 * (op == wasm::op_f64_const));
            term = text_dup("float");
        } else if (op == wasm::op_ref_null) {
            r.byte();
            term = text_dup("null");
        } else if (op == wasm::op_ref_func) {
            term = text_format("function %s", at(functions, r.number()));
        } else {
            term = text_format("op-%02x", op);
        }
        const char *separator = " ";
        if (!*text)
            separator = "";
        text = text_format("%s%s%s", text, separator, term);
    }
    return text;
}

void Description::import_read(Reader &r)
{
    char *module = r.name();
    char *field = r.name();
    char *whole = text_format("%s.%s", module, field);
    switch (r.byte()) {
    case wasm::external_function:
        functions.push_back(text_dup(at(types, r.number())));
        line(text_format("import function %s %s", whole, functions.back()));
        return;
    case wasm::external_table:
        tables.push_back(table_type(r));
        line(text_format("import table %s %s", whole, tables.back()));
        return;
    case wasm::external_memory:
        memories.push_back(limits(r));
        line(text_format("import memory %s %s", whole, memories.back()));
        return;
    case wasm::external_global: {
        char *type = global_type(r);
        globals.push_back(whole);
        line(text_format("import global %s %s", whole, type));
        return;
    }
    case wasm::external_tag:
        r.byte();
        tags.push_back(text_dup(at(types, r.number())));
        line(text_format("import tag %s %s", whole, tags.back()));
        return;
    default:
        r.fail("an unknown kind of import");
    }
}

void Description::export_read(Reader &r)
{
    char *name = r.name();
    uint8_t kind = r.byte();
    uint64_t index = r.number();
    if (kind == wasm::external_function)
        line(text_format("export function %s %s", name, at(functions, index)));
    else if (kind == wasm::external_table)
        line(text_format("export table %s", name));
    else if (kind == wasm::external_memory)
        line(text_format("export memory %s", name));
    else if (kind == wasm::external_global)
        line(text_format("export global %s = %s", name, at(globals, index)));
    else if (kind == wasm::external_tag)
        line(text_format("export tag %s %s", name, at(tags, index)));
    else
        r.fail("an unknown kind of export");
}

void Description::data_read(Reader &r, uint64_t number,
                            common::vector<char *> *data)
{
    for (uint64_t i = 0; i < number && !r.wrong; i++) {
        uint64_t flags = r.number();
        if (flags & wasm::data_has_memory_index)
            r.number();
        char *where = text_dup("passive");
        if (!(flags & wasm::data_passive))
            where = text_format("at %s", constant(r));
        uint64_t size = r.number();
        r.part(size);
        data->push_back(text_format("%s, %llu bytes", where,
                                    static_cast<unsigned long long>(size)));
    }
}

void Description::elements_read(Reader &r)
{
    unsigned long long count = 0;
    for (uint64_t n = r.number(), i = 0; i < n && !r.wrong; i++) {
        uint64_t flags = r.number();
        if (flags & 2)
            r.number();
        char *where = constant(r);
        if (flags & 3)
            r.byte();
        uint64_t entries = r.number();
        for (uint64_t k = 0; k < entries && !r.wrong; k++)
            r.number();
        count += entries;
        line(text_format("elements at %s", where));
    }
    line(text_format("table entries %llu", count));
}

/* the "name" section: the functions' names, and the data segments' beside what they are */
void Description::names_read(Reader &r, common::vector<char *> *data)
{
    while (r.more()) {
        uint8_t id = r.byte();
        Reader part = r.part(r.number());
        if (id == 0) {
            line(text_format("module name %s", part.name()));
            continue;
        }
        if (id != 1 && id != 9)
            continue;
        for (uint64_t n = part.number(), i = 0; i < n && !part.wrong; i++) {
            uint64_t index = part.number();
            char *name = part.name();
            if (id == 1)
                line(text_format("function %s %s", name, at(functions, index)));
            else if (index < data->size())
                (*data)[index] = text_format("%s %s", name, (*data)[index]);
        }
        if (part.wrong)
            r.fail(part.wrong);
    }
}

/* "dylink.0" (tool-conventions, DynamicLinking.md) */
void Description::loading_read(Reader &r)
{
    while (r.more()) {
        uint8_t id = r.byte();
        Reader part = r.part(r.number());
        if (id == 1) {
            uint64_t memory = part.number(), memory_alignment = part.number();
            uint64_t table = part.number(), table_alignment = part.number();
            line(text_format(
                "loaded memory %llu align %llu table %llu align %llu",
                static_cast<unsigned long long>(memory),
                static_cast<unsigned long long>(memory_alignment),
                static_cast<unsigned long long>(table),
                static_cast<unsigned long long>(table_alignment)));
            continue;
        }
        for (uint64_t n = part.number(), i = 0; i < n && !part.wrong; i++) {
            char *name = part.name();
            if (id == 2)
                line(text_format("loaded needs %s", name));
            else if (id == 3)
                line(text_format(
                    "loaded export %s flags %llx", name,
                    static_cast<unsigned long long>(part.number())));
            else if (id == 4) {
                char *field = part.name();
                line(text_format(
                    "loaded import %s.%s flags %llx", name, field,
                    static_cast<unsigned long long>(part.number())));
            } else if (id == 5) {
                line(text_format("loaded path %s", name));
            } else {
                part.fail("an unknown part of dylink.0");
            }
        }
        if (part.wrong)
            r.fail(part.wrong);
    }
}

void Description::custom_read(Reader &r, common::vector<char *> *data)
{
    char *name = r.name();
    line(text_format("custom %s", name));
    if (!strcmp(name, "name")) {
        names_read(r, data);
    } else if (!strcmp(name, "dylink.0")) {
        loading_read(r);
    } else if (!strcmp(name, "target_features")) {
        for (uint64_t n = r.number(), i = 0; i < n && !r.wrong; i++) {
            uint8_t prefix = r.byte();
            line(text_format("feature %c%s", prefix, r.name()));
        }
    } else if (!strcmp(name, "producers")) {
        for (uint64_t n = r.number(), i = 0; i < n && !r.wrong; i++) {
            char *field = r.name();
            for (uint64_t m = r.number(), k = 0; k < m && !r.wrong; k++) {
                char *tool = r.name();
                line(text_format("producer %s %s %s", field, tool, r.name()));
            }
        }
    } else { /* (debug information and others: their bytes are not read) */
        r.at = r.end;
    }
}

void Description::run()
{
    common::vector<char *> data;
    Reader header = in.part(8);
    if (in.wrong || memcmp(header.at, "\0asm\1\0\0", 8) != 0) {
        in.fail("no WebAssembly header");
        return;
    }
    while (in.more()) {
        uint8_t id = in.byte();
        Reader r = in.part(in.number());
        uint64_t n = 0;
        if (id != static_cast<uint8_t>(wasm::SectionId::Custom) &&
            id != static_cast<uint8_t>(wasm::SectionId::Start) &&
            id != static_cast<uint8_t>(wasm::SectionId::Elem))
            n = r.number();
        switch (static_cast<wasm::SectionId>(id)) {
        case wasm::SectionId::Custom:
            custom_read(r, &data);
            break;
        case wasm::SectionId::Type:
            for (uint64_t i = 0; i < n && !r.wrong; i++) {
                if (r.byte() != wasm::type_func)
                    r.fail("a type that is no function's");
                char *parameters = type_list(r);
                types.push_back(
                    text_format("%s -> %s", parameters, type_list(r)));
            }
            break;
        case wasm::SectionId::Import:
            for (uint64_t i = 0; i < n && !r.wrong; i++)
                import_read(r);
            break;
        case wasm::SectionId::Function:
            for (uint64_t i = 0; i < n && !r.wrong; i++)
                functions.push_back(text_dup(at(types, r.number())));
            break;
        case wasm::SectionId::Table:
            for (uint64_t i = 0; i < n && !r.wrong; i++) {
                tables.push_back(table_type(r));
                line(text_format("table %s", tables.back()));
            }
            break;
        case wasm::SectionId::Memory:
            for (uint64_t i = 0; i < n && !r.wrong; i++) {
                memories.push_back(limits(r));
                line(text_format("memory %s", memories.back()));
            }
            break;
        case wasm::SectionId::Tag:
            for (uint64_t i = 0; i < n && !r.wrong; i++) {
                r.byte();
                tags.push_back(text_dup(at(types, r.number())));
            }
            break;
        case wasm::SectionId::Global:
            for (uint64_t i = 0; i < n && !r.wrong; i++) {
                char *type = global_type(r);
                globals.push_back(text_format("%s %s", type, constant(r)));
            }
            break;
        case wasm::SectionId::Export:
            for (uint64_t i = 0; i < n && !r.wrong; i++)
                export_read(r);
            break;
        case wasm::SectionId::Start:
            line(text_format("start %s", at(functions, r.number())));
            break;
        case wasm::SectionId::Elem:
            elements_read(r);
            break;
        case wasm::SectionId::Code:
            for (uint64_t i = 0; i < n && !r.wrong; i++)
                r.part(r.number());
            break;
        case wasm::SectionId::Data:
            data_read(r, n, &data);
            break;
        case wasm::SectionId::DataCount:
            break;
        }
        if (id > static_cast<uint8_t>(wasm::SectionId::Tag))
            r.fail("an unknown section");
        if (r.more())
            r.fail("a section with bytes left over");
        if (r.wrong)
            in.fail(r.wrong);
    }
    for (char *segment : data)
        line(text_format("data %s", segment));
}

} // namespace

char *wasm_module_describe(const uint8_t *bytes, size_t size)
{
    Description d;
    d.in = {.at = bytes, .end = bytes + size};
    d.run();
    if (d.in.wrong)
        return text_format("malformed: %s\n", d.in.wrong);
    std::sort(d.lines.begin(), d.lines.end(),
              [](const char *a, const char *b) { return strcmp(a, b) < 0; });
    char *text = text_dup("");
    for (const char *line : d.lines)
        text = text_format("%s%s\n", text, line);
    return text;
}

} // namespace vtest_suite
