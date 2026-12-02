/* Generates arch/a64/isa.h from LLVM's AArch64 .td (contrib/llvm-td): an
 * enum class of the mnemonics, their names, and one row per instruction form
 * (the bits the form fixes, and their values).  See
 * doc/PLAN-instruction-bindings.md (IB1).
 *   a64-isa-gen [-I DIR]... [--extra FILE]... TARGET.td OUTPUT.h */
#include "tools/tablegen/tablegen.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <tuple>

using namespace tablegen;

namespace
{
/* a run of bits of the word that an operand supplies: bits lsb..lsb+width of
 * the word are the operand's bits shift..shift+width */
struct Field {
    std::string name;
    unsigned lsb, width, shift;
    auto key() const
    {
        return std::tie(name, lsb, width, shift);
    }
    bool operator==(const Field &o) const
    {
        return key() == o.key();
    }
};

/* one operand of a simple form, in assembly order: its register class or an
 * immediate range */
struct Arg {
    std::string name, slot, suffix; /* suffix: the arrangement (".16b") */
    int64_t lo = 0, hi = 0;
    bool operator==(const Arg &o) const
    {
        return name == o.name && slot == o.slot && lo == o.lo && hi == o.hi;
    }
};

struct Form {
    uint32_t mask, value;
    std::vector<Field> fields;
    bool simple = false; /* args below describe the whole assembly syntax */
    std::vector<Arg> args;
    auto key() const
    {
        return std::make_tuple(value, mask, fields.size(), simple, args.size());
    }
    bool operator<(const Form &o) const
    {
        if (key() != o.key())
            return key() < o.key();
        for (size_t i = 0; i < fields.size(); ++i)
            if (!(fields[i] == o.fields[i]))
                return fields[i].key() < o.fields[i].key();
        return false;
    }
    bool operator==(const Form &o) const
    {
        return mask == o.mask && value == o.value && fields == o.fields &&
               simple == o.simple && args == o.args;
    }
};

/* the slot an operand type stands for: a general or FP register class, or an
 * immediate that is stored as it is (range lo..hi); false for the rest */
bool classify(const Database &db, const Record &type, Arg &arg)
{
    static const std::map<std::string, std::set<std::string>> arrangements = {
        {"V64", {"8b", "4h", "2s", "1d"}}, {"V128", {"16b", "8h", "4s", "2d"}}};
    auto vector_type = arrangements.find(type.name);
    if (vector_type != arrangements.end()) {
        if (!vector_type->second.contains(arg.suffix))
            return false;
        arg.slot = "vec_" + arg.suffix;
        return true;
    }
    if (!arg.suffix.empty())
        return false;
    static const std::map<std::string, std::string> registers = {
        {"GPR32", "gpr32"},  {"GPR32common", "gpr32"},
        {"GPR32z", "gpr32"}, {"GPR32sp", "gpr32sp"},
        {"GPR64", "gpr64"},  {"GPR64common", "gpr64"},
        {"GPR64z", "gpr64"}, {"GPR64sp", "gpr64sp"},
        {"FPR8", "fpr8"},    {"FPR16", "fpr16"},
        {"FPR32", "fpr32"},  {"FPR64", "fpr64"},
        {"FPR128", "fpr128"}};
    auto found = registers.find(type.name);
    if (found == registers.end() && db.has_field(type, "RegClass")) {
        Value cls = db.field(type, "RegClass");
        if (cls.record)
            found = registers.find(cls.record->name);
    }
    if (found != registers.end()) {
        arg.slot = found->second;
        return true;
    }
    if (!db.derives(type, "Operand") || !db.has_field(type, "EncoderMethod") ||
        !db.field(type, "EncoderMethod").text.empty())
        return false;
    Value match = db.field(type, "ParserMatchClass");
    if (!match.record)
        return false;
    std::string predicate = db.field(*match.record, "PredicateMethod").text;
    long a, b;
    if (std::sscanf(predicate.c_str(), "isImmInRange<%ld,%ld>", &a, &b) == 2) {
        arg.lo = a, arg.hi = b;
    } else if (std::sscanf(predicate.c_str(), "isUImm<%ld>", &a) == 1) {
        arg.lo = 0, arg.hi = (1L << a) - 1;
    } else if (std::sscanf(predicate.c_str(), "isSImm<%ld>", &a) == 1) {
        arg.lo = -(1L << (a - 1)), arg.hi = (1L << (a - 1)) - 1;
    } else {
        return false;
    }
    arg.slot = "imm";
    return true;
}

bool operand_names(const std::string &text, std::vector<std::string> &names,
                   std::map<std::string, std::string> &suffixes);

/* fills form.args when the record's whole syntax is a list of registers and
 * plain immediates whose bits are the operands' fields */
bool describe(const Database &db, const Record &r, Form &form,
              const std::string &text)
{
    std::vector<std::string> names;
    std::map<std::string, std::string> suffixes;
    if (!operand_names(text, names, suffixes))
        return false;
    std::map<std::string, const Record *> types;
    for (const char *list : {"OutOperandList", "InOperandList"}) {
        Value dag = db.field(r, list);
        for (size_t i = 1; i < dag.elements.size(); ++i) {
            if (!dag.elements[i].record)
                return false;
            types[dag.names[i]] = dag.elements[i].record;
        }
    }
    if (types.size() != names.size())
        return false;
    std::set<std::string> fixed;
    for (const std::string &n : names) {
        auto t = types.find(n);
        if (t == types.end())
            return false;
        Arg arg;
        arg.name = n;
        if (suffixes.contains(n))
            arg.suffix = suffixes[n];
        if (!classify(db, *t->second, arg))
            return false;
        unsigned width = 0;
        for (const Field &f : form.fields)
            if (f.name == n)
                width += f.width;
        if (!width)
            return false;
        if (arg.slot == "imm") {
            int64_t top = (int64_t{1} << width) - 1;
            int64_t low = 0, high = top;
            if (arg.lo < 0) {
                low = -(top + 1) / 2;
                high = top / 2;
            }
            if (arg.lo < low || arg.hi > high)
                return false;
        }
        form.args.push_back(arg);
        fixed.insert(n);
    }
    for (const Field &f : form.fields)
        if (!fixed.contains(f.name))
            return false;
    return true;
}

/* a register's number or a constant, for an alias's fixed operand */
bool constant_of(const Database &db, const Value &v, uint32_t &number)
{
    if (v.kind == Value::integer) {
        number = static_cast<uint32_t>(v.number);
        return true;
    }
    if (v.kind == Value::bits) {
        number = 0;
        for (size_t i = 0; i < v.bit_values.size(); ++i) {
            if (v.bit_values[i] < 0)
                return false;
            number |= static_cast<uint32_t>(v.bit_values[i]) << i;
        }
        return true;
    }
    if (v.record && db.derives(*v.record, "Register") &&
        db.has_field(*v.record, "HWEncoding")) {
        Value hw = db.field(*v.record, "HWEncoding");
        if (hw.kind == Value::integer) {
            number = static_cast<uint32_t>(hw.number);
            return true;
        }
        if (hw.kind == Value::bits)
            return constant_of(db, hw, number);
    }
    return false;
}

/* an InstAlias that spells an instruction with registers, plain immediates
 * and fixed operands: the target's form with the fixed operands folded in
 * and the alias's operands in the alias's order; false for the rest */
bool alias_form(const Database &db, const Record &alias,
                const std::map<std::string, std::vector<Form>> &by_record,
                Form &result)
{
    std::vector<std::string> names;
    std::map<std::string, std::string> suffixes;
    if (!operand_names(db.field(alias, "AsmString").text, names, suffixes))
        return false;
    Value dag = db.field(alias, "ResultInst");
    if (dag.kind != Value::dag || dag.elements.empty() ||
        !dag.elements[0].record)
        return false;
    const Record &target = *dag.elements[0].record;
    auto forms = by_record.find(target.name);
    if (forms == by_record.end() || forms->second.size() != 1)
        return false;
    Form form = forms->second[0];
    std::vector<std::string> target_operands;
    std::map<std::string, const Record *> target_types;
    for (const char *list : {"OutOperandList", "InOperandList"}) {
        Value ops = db.field(target, list);
        for (size_t i = 1; i < ops.elements.size(); ++i)
            target_operands.push_back(ops.names[i]);
        for (size_t i = 1; i < ops.elements.size(); ++i)
            if (ops.elements[i].record)
                target_types[ops.names[i]] = ops.elements[i].record;
    }
    if (target_operands.size() + 1 != dag.elements.size())
        return false;
    std::map<std::string, Arg> by_alias_name;
    std::set<std::string> placed;
    std::vector<Field> remaining;
    for (size_t i = 1; i < dag.elements.size(); ++i) {
        const std::string &operand = target_operands[i - 1];
        unsigned width = 0;
        for (const Field &f : form.fields)
            if (f.name == operand)
                width += f.width;
        if (!width)
            return false;
        const Value &element = dag.elements[i];
        /* a stored-as-it-is operand: no encoder method of its own */
        auto type = target_types.find(operand);
        if (type == target_types.end() ||
            (db.has_field(*type->second, "EncoderMethod") &&
             !db.field(*type->second, "EncoderMethod").text.empty()))
            return false;
        if (dag.names[i].empty()) {
            uint32_t number;
            if (!constant_of(db, element, number))
                return false;
            for (const Field &f : form.fields)
                if (f.name == operand)
                    form.value |= ((number >> f.shift) & ((1u << f.width) - 1))
                                  << f.lsb;
            continue;
        }
        if (!element.record || by_alias_name.contains(dag.names[i]))
            return false;
        Arg arg;
        arg.name = operand;
        if (suffixes.contains(dag.names[i]))
            arg.suffix = suffixes[dag.names[i]];
        if (!classify(db, *element.record, arg))
            return false;
        if (arg.slot == "imm") {
            int64_t top = (int64_t{1} << width) - 1;
            int64_t low = 0, high = top;
            if (arg.lo < 0) {
                low = -(top + 1) / 2;
                high = top / 2;
            }
            if (arg.lo < low || arg.hi > high)
                return false;
        }
        by_alias_name[dag.names[i]] = arg;
        placed.insert(operand);
    }
    if (by_alias_name.size() != names.size())
        return false;
    form.args.clear();
    for (const std::string &n : names) {
        auto found = by_alias_name.find(n);
        if (found == by_alias_name.end())
            return false;
        form.args.push_back(found->second);
    }
    for (const Field &f : form.fields)
        if (placed.contains(f.name))
            remaining.push_back(f);
    form.fields = remaining;
    form.simple = true;
    result = form;
    return true;
}

/* "$Rd, $Rn, $Rm": the operand names, or false when the syntax has anything
 * else (brackets, shifts, fixed text) */
bool operand_names(const std::string &text, std::vector<std::string> &names,
                   std::map<std::string, std::string> &suffixes)
{
    size_t at = 0;
    while (at < text.size() && text[at] != '\t')
        ++at;
    if (at == text.size())
        return text.find_first_of(" ${[") == std::string::npos; /* none */
    ++at;
    while (at < text.size()) {
        if (text[at] != '$')
            return false;
        size_t end = at + 1;
        while (end < text.size() &&
               (std::isalnum(static_cast<unsigned char>(text[end])) ||
                text[end] == '_'))
            ++end;
        names.push_back(text.substr(at + 1, end - at - 1));
        at = end;
        if (at < text.size() && text[at] == '.') {
            end = at + 1;
            while (end < text.size() &&
                   std::isalnum(static_cast<unsigned char>(text[end])))
                ++end;
            suffixes[names.back()] = text.substr(at + 1, end - at - 1);
            at = end;
        }
        if (at == text.size())
            break;
        if (text.compare(at, 2, ", ") != 0)
            return false;
        at += 2;
    }
    return true;
}

/* the instruction's name: "aesd{\t$Rd.16b...}" is aesd, "b.$cond" is b.cond */
std::string mnemonic_of(const std::string &asm_string)
{
    std::string name;
    for (char c : asm_string) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.')
            name +=
                static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else
            break;
    }
    if (!name.empty() && name.back() == '.')
        name += "cond";
    return name;
}

std::string enumerator(const std::string &mnemonic)
{
    static const std::set<std::string> reserved = {
        "and",    "or",    "not",    "xor",    "bitand", "bitor",    "compl",
        "and_eq", "or_eq", "xor_eq", "not_eq", "asm",    "register", "int",
        "if",     "else",  "for",    "do",     "new",    "delete"};
    std::string name = mnemonic;
    for (char &c : name)
        if (c == '.')
            c = '_';
    if (reserved.contains(name) ||
        std::isdigit(static_cast<unsigned char>(name[0])))
        name += '_';
    return name;
}
} // namespace

int main(int argc, char **argv)
{
    Database db;
    db.skip_missing_includes = true;
    std::string input, output;
    std::vector<std::string> extra_files; /* our records (A64Alias) */
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--extra" && i + 1 < argc)
            extra_files.push_back(argv[++i]);
        else if (a == "-I" && i + 1 < argc)
            db.include_dirs.push_back(argv[++i]);
        else if (input.empty())
            input = a;
        else
            output = a;
    }
    if (output.empty()) {
        std::fprintf(stderr, "usage: a64-isa-gen [-I DIR]... [--extra FILE]... "
                             "TARGET.td OUTPUT.h\n");
        return 2;
    }
    try {
        db.read(input);
        for (const std::string &path : extra_files)
            db.read(path);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "a64-isa-gen: %s\n", e.what());
        return 1;
    }
    std::map<std::string, std::vector<Form>> by_mnemonic;
    std::map<std::string, std::vector<Form>> by_record;
    std::vector<const Record *> aliases;
    size_t records = 0;
    for (size_t index = 0; index < db.records().size(); ++index) {
        const Record &r = *db.records()[index];
        if (db.derives(r, "InstAlias")) {
            /* an alias is a mnemonic of its own, with the forms of what it
             * stands for */
            try {
                std::string mnemonic =
                    mnemonic_of(db.field(r, "AsmString").text);
                if (!mnemonic.empty())
                    by_mnemonic[mnemonic];
                aliases.push_back(&r);
            } catch (const std::exception &) {
            }
            continue;
        }
        if (!db.derives(r, "Instruction"))
            continue;
        try {
            if (db.field(r, "isPseudo").number ||
                db.field(r, "isCodeGenOnly").number)
                continue;
            Value inst = db.field(r, "Inst");
            Value text = db.field(r, "AsmString");
            if (inst.kind != Value::bits || inst.bit_values.size() != 32)
                continue;
            std::string mnemonic = mnemonic_of(text.text);
            if (mnemonic.empty())
                continue;
            Form form{0, 0, {}, false, {}};
            for (size_t i = 0; i < 32; ++i) {
                if (inst.bit_values[i] < 0) {
                    if (i < inst.bit_vars.size() &&
                        !inst.bit_vars[i].name.empty()) {
                        VarBit v = inst.bit_vars[i];
                        if (v.index < 0)
                            v.index = 0; /* a single bit, not a bits<n> */
                        std::vector<Field> &f = form.fields;
                        if (!f.empty() && f.back().name == v.name &&
                            f.back().lsb + f.back().width == i &&
                            f.back().shift + f.back().width ==
                                static_cast<unsigned>(v.index))
                            ++f.back().width;
                        else
                            f.push_back({v.name, static_cast<unsigned>(i), 1,
                                         static_cast<unsigned>(v.index)});
                    }
                    continue;
                }
                form.mask |= 1u << i;
                if (inst.bit_values[i])
                    form.value |= 1u << i;
            }
            form.simple = describe(db, r, form, text.text);
            by_mnemonic[mnemonic].push_back(form);
            by_record[r.name].push_back(form);
            ++records;
        } catch (const std::exception &e) {
            std::fprintf(stderr, "a64-isa-gen: %s: %s\n", r.name.c_str(),
                         e.what());
            return 1;
        }
    }
    for (const Record *r : aliases) {
        Form form;
        if (alias_form(db, *r, by_record, form)) {
            std::vector<Form> &forms =
                by_mnemonic[mnemonic_of(db.field(*r, "AsmString").text)];
            forms.push_back(form);
        }
    }
    for (const Record *r : db.records()) {
        if (!db.derives(*r, "A64Alias"))
            continue;
        std::vector<Form> &forms = by_mnemonic[db.field(*r, "Mnemonic").text];
        for (const Value &target : db.field(*r, "Targets").elements)
            for (Form f : by_record[target.record->name]) {
                f.simple = false; /* the alias's syntax is not the target's */
                f.args.clear();
                forms.push_back(f);
            }
    }
    std::set<std::string> names;
    for (auto &[mnemonic, forms] : by_mnemonic) {
        std::sort(forms.begin(), forms.end());
        forms.erase(std::unique(forms.begin(), forms.end()), forms.end());
        if (!names.insert(enumerator(mnemonic)).second) {
            std::fprintf(stderr,
                         "a64-isa-gen: two mnemonics make the name %s\n",
                         enumerator(mnemonic).c_str());
            return 1;
        }
    }
    std::string out;
    out += "/* Generated by src/bindings/generate/a64-isa.cpp from LLVM's "
           "AArch64\n"
           " * TableGen files (contrib/llvm-td).  Do not edit. */\n"
           "#pragma once\n\n#include <cstddef>\n#include <cstdint>\n"
           "#include <string_view>\n\n";
    out += "enum class a64_op : uint16_t {\n";
    for (auto &[mnemonic, forms] : by_mnemonic)
        out += "    " + enumerator(mnemonic) + ",\n";
    out += "};\n\n";
    out += "inline constexpr size_t a64_op_count = " +
           std::to_string(by_mnemonic.size()) + ";\n\n";
    out += "/* the mnemonics, sorted: a64_op's value indexes it */\n"
           "inline constexpr std::string_view a64_op_names[a64_op_count] = {\n";
    for (auto &[mnemonic, forms] : by_mnemonic)
        out += "    \"" + mnemonic + "\",\n";
    out += "};\n\n";
    size_t total = 0;
    for (auto &[mnemonic, forms] : by_mnemonic)
        total += forms.size();
    std::set<std::string> operand_names;
    size_t field_total = 0;
    for (auto &[mnemonic, forms] : by_mnemonic)
        for (const Form &f : forms) {
            field_total += f.fields.size();
            for (const Field &x : f.fields)
                operand_names.insert(x.name);
        }
    std::vector<std::string> operands(operand_names.begin(),
                                      operand_names.end());
    out +=
        "/* the operands the forms name (the .td's field names: Rd, Rn, imm12, "
        "...) */\nenum class a64_operand : uint16_t {\n";
    for (const std::string &n : operands)
        out += "    " + n + ",\n";
    out += "};\n\ninline constexpr std::string_view a64_operand_names[] = {\n";
    for (const std::string &n : operands)
        out += "    \"" + n + "\",\n";
    out += "};\n\n";
    out += "/* bits lsb..lsb+width of the word are bits shift.. of the operand "
           "*/\n"
           "struct a64_field {\n    a64_operand operand;\n"
           "    uint8_t lsb, width, shift;\n};\n\n";
    out += "inline constexpr size_t a64_field_count = " +
           std::to_string(field_total) + ";\n\n";
    out +=
        "/* an instruction form: the bits it fixes (mask) and their values, "
        "and "
        "its\n * operand fields a64_fields[first_field ...][field_count] */\n"
        "struct a64_form {\n    uint32_t mask, value;\n"
        "    uint32_t first_field;\n    uint32_t field_count;\n"
        "    uint32_t first_arg;\n    uint16_t arg_count;\n"
        "    uint16_t simple; /* args are the whole syntax */\n};\n\n";
    out +=
        "/* what an operand of the assembly syntax is */\n"
        "enum class a64_slot : uint8_t {\n"
        "    gpr32, gpr32sp, gpr64, gpr64sp, fpr8, fpr16, fpr32, fpr64, "
        "fpr128, imm,\n"
        "    vec_8b, vec_16b, vec_4h, vec_8h, vec_2s, vec_4s, vec_1d, vec_2d\n"
        "};\n\n"
        "/* a simple form's operands in assembly order: [first_arg, "
        "+arg_count) "
        "of\n * a64_args; an immediate is stored as it is, lo..hi */\n"
        "struct a64_arg {\n    a64_operand operand;\n    a64_slot slot;\n"
        "    int32_t lo, hi;\n};\n\n";
    size_t arg_total = 0;
    for (auto &[mnemonic, forms] : by_mnemonic)
        for (const Form &f : forms)
            arg_total += f.args.size();
    out +=
        "inline constexpr size_t a64_arg_count = " + std::to_string(arg_total) +
        ";\n\n";
    out += "inline constexpr size_t a64_form_count = " + std::to_string(total) +
           ";\n\n";
    out += "/* the forms of each mnemonic, in a64_op order: a64_form_first[op] "
           "up to\n"
           " * a64_form_first[op + 1] */\n"
           "inline constexpr a64_form a64_forms[a64_form_count] = {\n";
    char buffer[96];
    size_t next_field = 0, next_arg = 0;
    for (auto &[mnemonic, forms] : by_mnemonic)
        for (const Form &f : forms) {
            std::snprintf(buffer, sizeof buffer,
                          "    {0x%08x, 0x%08x, %zu, %zu, %zu, %zu, %d},\n",
                          f.mask, f.value, next_field, f.fields.size(),
                          next_arg, f.args.size(), f.simple ? 1 : 0);
            out += buffer;
            next_field += f.fields.size();
            next_arg += f.args.size();
        }
    out += "};\n\n";
    out += "inline constexpr a64_arg a64_args[a64_arg_count + 1] = {\n";
    for (auto &[mnemonic, forms] : by_mnemonic)
        for (const Form &f : forms)
            for (const Arg &x : f.args) {
                size_t id =
                    std::lower_bound(operands.begin(), operands.end(), x.name) -
                    operands.begin();
                std::snprintf(
                    buffer, sizeof buffer,
                    "    {static_cast<a64_operand>(%zu), a64_slot::%s, "
                    "%ld, %ld},\n",
                    id, x.slot.c_str(), static_cast<long>(x.lo),
                    static_cast<long>(x.hi));
                out += buffer;
            }
    out += "    {static_cast<a64_operand>(0), a64_slot::imm, 0, 0},\n};\n\n";
    out += "inline constexpr a64_field a64_fields[a64_field_count] = {\n";
    for (auto &[mnemonic, forms] : by_mnemonic)
        for (const Form &f : forms)
            for (const Field &x : f.fields) {
                size_t id =
                    std::lower_bound(operands.begin(), operands.end(), x.name) -
                    operands.begin();
                std::snprintf(
                    buffer, sizeof buffer,
                    "    {static_cast<a64_operand>(%zu), %u, %u, %u},\n", id,
                    x.lsb, x.width, x.shift);
                out += buffer;
            }
    out += "};\n\n";
    out += "inline constexpr uint32_t a64_form_first[a64_op_count + 1] = {\n";
    size_t at = 0;
    for (auto &[mnemonic, forms] : by_mnemonic) {
        out += "    " + std::to_string(at) + ",\n";
        at += forms.size();
    }
    out += "    " + std::to_string(at) + ",\n};\n\n";
    out += "/* the mnemonic's op (the one place text becomes an op) */\n"
           "inline bool a64_op_find(std::string_view name, a64_op &op)\n{\n"
           "    size_t low = 0, high = a64_op_count;\n"
           "    while (low < high) {\n"
           "        size_t middle = (low + high) / 2;\n"
           "        if (a64_op_names[middle] < name) {\n"
           "            low = middle + 1;\n"
           "        } else if (name < a64_op_names[middle]) {\n"
           "            high = middle;\n"
           "        } else {\n"
           "            op = static_cast<a64_op>(middle);\n"
           "            return true;\n"
           "        }\n"
           "    }\n"
           "    return false;\n}\n";
    std::ofstream file(output, std::ios::binary);
    file << out;
    if (!file) {
        std::fprintf(stderr, "a64-isa-gen: cannot write %s\n", output.c_str());
        return 1;
    }
    std::fprintf(stderr, "a64-isa-gen: %zu records, %zu mnemonics, %zu forms\n",
                 records, by_mnemonic.size(), total);
    return 0;
}
