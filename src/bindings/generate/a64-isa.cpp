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
    std::string base; /* memory operands: the base register's operand */
    int64_t lo = 0, hi = 0, scale = 1; /* an immediate is stored / scale */
    bool operator==(const Arg &o) const
    {
        return name == o.name && slot == o.slot && base == o.base &&
               lo == o.lo && hi == o.hi && scale == o.scale;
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
    /* operands the assembler spells in several parts (an immediate and its
     * shift, a register and its shift): one slot each */
    static const std::map<std::string, std::string> specials = {
        {"addsub_shifted_imm32", "addsub_imm"},
        {"addsub_shifted_imm64", "addsub_imm"},
        {"logical_imm32", "logical_imm32"},
        {"logical_imm64", "logical_imm64"},
        {"arith_shifted_reg32", "shreg_arith32"},
        {"arith_shifted_reg64", "shreg_arith64"},
        {"logical_shifted_reg32", "shreg_logic32"},
        {"logical_shifted_reg64", "shreg_logic64"},
        {"arith_extended_reg32_i32", "ext_w"},
        {"arith_extended_reg32to64_i64", "ext_x_w"},
        {"arith_extendlsl64", "ext_x_x"},
        {"ccode", "cond"},
        {"movimm32_shift", "mov_wide32"},
        {"movimm64_shift", "mov_wide64"}};
    auto special = specials.find(type.name);
    if (special != specials.end()) {
        arg.slot = special->second;
        return true;
    }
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
    if (!db.derives(type, "Operand") || !db.has_field(type, "EncoderMethod"))
        return false;
    /* the unsigned scaled offset has an encoder that only divides */
    std::string encoder = db.field(type, "EncoderMethod").text;
    if (!encoder.empty() && encoder.rfind("getLdStUImm12OpValue", 0) != 0)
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
    } else if (std::sscanf(predicate.c_str(), "isUImm12Offset<%ld>", &a) == 1) {
        arg.lo = 0, arg.hi = 4095, arg.scale = a;
    } else if (std::sscanf(predicate.c_str(), "isSImmScaled<%ld, %ld>", &a,
                           &b) == 2) {
        arg.lo = -(1L << (a - 1)), arg.hi = (1L << (a - 1)) - 1, arg.scale = b;
    } else if (std::sscanf(predicate.c_str(), "isSImm<%ld>", &a) == 1) {
        arg.lo = -(1L << (a - 1)), arg.hi = (1L << (a - 1)) - 1;
    } else {
        return false;
    }
    arg.slot = "imm";
    return true;
}

/* one operand of an assembly syntax: a plain "$Rd" or "$Rd.16b", or a memory
 * operand "[$Rn]", "[$Rn, $off]", "[$Rn, $off]!" or "[$Rn], $off" */
struct Syn {
    enum Kind { plain, mem_base, mem_off, mem_pre, mem_post };
    Kind kind = plain;
    std::string name, base, suffix;
};

/* the syntax after the mnemonic; false when it has anything else */
bool parse_syntax(const std::string &text, std::vector<Syn> &result)
{
    size_t tab = text.find('\t');
    if (tab == std::string::npos)
        return text.find_first_of(" ${[") == std::string::npos;
    std::vector<std::string> parts;
    size_t depth = 0, from = tab + 1;
    for (size_t i = tab + 1; i <= text.size(); ++i) {
        if (i < text.size() && text[i] == '[')
            ++depth;
        if (i < text.size() && text[i] == ']')
            --depth;
        if (i == text.size() || (depth == 0 && text.compare(i, 2, ", ") == 0)) {
            parts.push_back(text.substr(from, i - from));
            from = i + 2;
            ++i;
        }
    }
    auto identifier = [](const std::string &t, size_t &at, std::string &out) {
        if (at >= t.size() || t[at] != '$')
            return false;
        size_t end = at + 1;
        while (
            end < t.size() &&
            (std::isalnum(static_cast<unsigned char>(t[end])) || t[end] == '_'))
            ++end;
        out = t.substr(at + 1, end - at - 1);
        at = end;
        return true;
    };
    for (size_t k = 0; k < parts.size(); ++k) {
        const std::string &part = parts[k];
        Syn syn;
        size_t at = 0;
        if (part.empty())
            return false;
        if (part[0] == '[') {
            at = 1;
            if (!identifier(part, at, syn.base))
                return false;
            syn.kind = Syn::mem_base;
            if (part.compare(at, 2, ", ") == 0) {
                at += 2;
                if (!identifier(part, at, syn.name))
                    return false;
                syn.kind = Syn::mem_off;
            }
            if (at >= part.size() || part[at] != ']')
                return false;
            ++at;
            if (at < part.size() && part[at] == '!') {
                if (syn.kind != Syn::mem_off)
                    return false;
                syn.kind = Syn::mem_pre;
                ++at;
            }
            if (at != part.size())
                return false;
            if (syn.kind == Syn::mem_base && k + 1 < parts.size() &&
                parts[k + 1].size() > 1 && parts[k + 1][0] == '$' &&
                parts[k + 1].find('.') == std::string::npos) {
                size_t next = 0;
                if (!identifier(parts[k + 1], next, syn.name) ||
                    next != parts[k + 1].size())
                    return false;
                syn.kind = Syn::mem_post;
                ++k;
            }
        } else {
            if (!identifier(part, at, syn.name))
                return false;
            if (at < part.size() && part[at] == '$' &&
                !identifier(part, at, syn.base))
                return false;
            if (at < part.size() && part[at] == '.') {
                syn.suffix = part.substr(at + 1);
                at = part.size();
            }
            if (at != part.size())
                return false;
        }
        result.push_back(syn);
    }
    return true;
}

/* where a syntax name's operand lives: its type, and its field's name in the
 * instruction being encoded */
struct Binding {
    const Record *type;
    std::string field;
};

/* does the value range of an immediate fit its field of `width` bits? */
bool range_fits(const Arg &arg, unsigned width)
{
    int64_t top = (int64_t{1} << width) - 1;
    int64_t low = 0, high = top;
    if (arg.lo < 0) {
        low = -(top + 1) / 2;
        high = top / 2;
    }
    return arg.lo >= low && arg.hi <= high;
}

unsigned field_width(const Form &form, const std::string &name)
{
    unsigned width = 0;
    for (const Field &f : form.fields)
        if (f.name == name)
            width += f.width;
    return width;
}

/* the form's args from its syntax; `used` gets the field names they place */
bool make_args(const Database &db, const std::vector<Syn> &syntax,
               const std::map<std::string, Binding> &bindings, Form &form,
               std::set<std::string> &used)
{
    static const char *const slots[] = {"", "mem_base", "mem_off", "mem_pre",
                                        "mem_post"};
    for (const Syn &syn : syntax) {
        Arg arg;
        if (syn.kind == Syn::plain) {
            auto b = bindings.find(syn.name);
            if (b == bindings.end())
                return false;
            arg.name = b->second.field;
            arg.suffix = syn.suffix;
            Arg probe;
            if (!syn.base.empty()) {
                /* "$imm$shift": the type of the second names the slot */
                auto second = bindings.find(syn.base);
                if (second == bindings.end() ||
                    !classify(db, *second->second.type, arg))
                    return false;
                arg.base = second->second.field;
                if (arg.slot.rfind("mov_wide", 0) == 0) {
                    if (field_width(form, arg.name) != 16 ||
                        field_width(form, arg.base) != 2)
                        return false;
                } else if (arg.slot == "ext_x_x") {
                    if (field_width(form, arg.name) != 5 ||
                        field_width(form, arg.base) != 6)
                        return false;
                } else {
                    return false;
                }
                used.insert(arg.name);
                used.insert(arg.base);
                form.args.push_back(arg);
                continue;
            }
            if (!classify(db, *b->second.type, arg))
                return false;
            if (arg.slot.rfind("shreg_", 0) == 0 || arg.slot == "ext_w" ||
                arg.slot == "ext_x_w") {
                /* "$Rm_and_shift" / "$Rm_and_extend": two fields */
                bool extend = arg.slot.rfind("ext_", 0) == 0;
                std::string tail = "_and_shift";
                if (extend)
                    tail = "_and_extend";
                if (arg.name.size() <= tail.size() ||
                    arg.name.compare(arg.name.size() - tail.size(), tail.size(),
                                     tail) != 0)
                    return false;
                arg.name = arg.name.substr(0, arg.name.size() - tail.size());
                arg.base = "shift";
                unsigned aux_width = 8;
                if (extend) {
                    arg.base = "extend";
                    aux_width = 6;
                }
                if (field_width(form, arg.name) != 5 ||
                    field_width(form, arg.base) != aux_width)
                    return false;
                used.insert(arg.name);
                used.insert(arg.base);
                form.args.push_back(arg);
                continue;
            }
            unsigned width = field_width(form, arg.name);
            unsigned wanted = 0;
            if (arg.slot == "addsub_imm")
                wanted = 13;
            else if (arg.slot == "logical_imm32")
                wanted = 12;
            else if (arg.slot == "logical_imm64")
                wanted = 13;
            else if (arg.slot == "cond")
                wanted = 4;
            if (wanted && width != wanted)
                return false;
            if (!width || (arg.slot == "imm" && !range_fits(arg, width)))
                return false;
            used.insert(arg.name);
        } else {
            auto b = bindings.find(syn.base);
            if (b == bindings.end())
                return false;
            Arg base;
            if (!classify(db, *b->second.type, base) || base.slot != "gpr64sp")
                return false;
            arg.base = b->second.field;
            if (!field_width(form, arg.base))
                return false;
            used.insert(arg.base);
            arg.name = arg.base;
            if (syn.kind != Syn::mem_base) {
                auto o = bindings.find(syn.name);
                if (o == bindings.end())
                    return false;
                Arg off;
                if (!classify(db, *o->second.type, off) || off.slot != "imm")
                    return false;
                unsigned width = field_width(form, o->second.field);
                if (!width || !range_fits(off, width))
                    return false;
                arg.name = o->second.field;
                arg.lo = off.lo, arg.hi = off.hi, arg.scale = off.scale;
                used.insert(arg.name);
            }
            arg.slot = slots[syn.kind];
        }
        form.args.push_back(arg);
    }
    return true;
}

/* fills form.args when the record's whole syntax is a list of registers,
 * plain immediates and memory operands whose bits are the operands' fields */
bool describe(const Database &db, const Record &r, Form &form,
              const std::string &text)
{
    std::vector<Syn> syntax;
    if (!parse_syntax(text, syntax))
        return false;
    std::map<std::string, Binding> bindings;
    for (const char *list : {"OutOperandList", "InOperandList"}) {
        Value dag = db.field(r, list);
        for (size_t i = 1; i < dag.elements.size(); ++i) {
            const Record *type = dag.elements[i].record;
            /* a composite operand "(shifted_reg $Rm, $shift):$Rm_and_shift"
             * is a dag whose operator is its type */
            if (!type && dag.elements[i].kind == Value::dag &&
                !dag.elements[i].elements.empty())
                type = dag.elements[i].elements[0].record;
            if (!type)
                return false;
            bindings[dag.names[i]] = {type, dag.names[i]};
        }
    }
    std::set<std::string> used;
    if (!make_args(db, syntax, bindings, form, used))
        return false;
    for (const Field &f : form.fields)
        if (!used.contains(f.name))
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

/* an InstAlias that spells an instruction with registers, plain immediates,
 * memory operands and fixed operands: the target's form with the fixed
 * operands folded in and the alias's operands in the alias's order; false for
 * the rest */
bool alias_form(const Database &db, const Record &alias,
                const std::map<std::string, std::vector<Form>> &by_record,
                Form &result)
{
    std::vector<Syn> syntax;
    if (!parse_syntax(db.field(alias, "AsmString").text, syntax))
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
        for (size_t i = 1; i < ops.elements.size(); ++i) {
            target_operands.push_back(ops.names[i]);
            if (ops.elements[i].record)
                target_types[ops.names[i]] = ops.elements[i].record;
        }
    }
    if (target_operands.size() + 1 != dag.elements.size())
        return false;
    std::map<std::string, Binding> bindings;
    std::set<std::string> folded;
    for (size_t i = 1; i < dag.elements.size(); ++i) {
        const std::string &operand = target_operands[i - 1];
        const Value &element = dag.elements[i];
        bool composite = operand.find("_and_") != std::string::npos;
        if (!field_width(form, operand) && !composite)
            return false;
        /* a stored-as-it-is operand: no encoder method of its own (but the
         * scaled offsets' dividing one) */
        auto type = target_types.find(operand);
        if (type == target_types.end())
            return false;
        if (db.has_field(*type->second, "EncoderMethod")) {
            std::string encoder = db.field(*type->second, "EncoderMethod").text;
            if (!encoder.empty() &&
                encoder.rfind("getLdStUImm12OpValue", 0) != 0)
                return false;
        }
        if (dag.names[i].empty()) {
            if (composite)
                return false;
            uint32_t number;
            if (!constant_of(db, element, number))
                return false;
            if (number != 0 && db.has_field(*type->second, "EncoderMethod") &&
                !db.field(*type->second, "EncoderMethod").text.empty())
                return false; /* a constant is not divided here */
            for (const Field &f : form.fields)
                if (f.name == operand)
                    form.value |= ((number >> f.shift) & ((1u << f.width) - 1))
                                  << f.lsb;
            folded.insert(operand);
            continue;
        }
        if (!element.record || bindings.contains(dag.names[i]))
            return false;
        bindings[dag.names[i]] = {element.record, operand};
    }
    std::vector<Field> remaining;
    for (const Field &f : form.fields)
        if (!folded.contains(f.name))
            remaining.push_back(f);
    form.fields = remaining;
    form.args.clear();
    std::set<std::string> used;
    if (!make_args(db, syntax, bindings, form, used))
        return false;
    for (const Field &f : form.fields)
        if (!used.contains(f.name))
            return false;
    form.simple = true;
    result = form;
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
        /* in the order made (a real instruction before its aliases: the
         * first form an instruction fits is its encoding), once each */
        std::vector<Form> once;
        for (const Form &f : forms)
            if (std::find(once.begin(), once.end(), f) == once.end())
                once.push_back(f);
        forms = once;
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
        "    vec_8b, vec_16b, vec_4h, vec_8h, vec_2s, vec_4s, vec_1d, vec_2d,\n"
        "    addsub_imm, logical_imm32, logical_imm64, shreg_arith32,\n"
        "    shreg_arith64, shreg_logic32, shreg_logic64, ext_w, ext_x_w,\n"
        "    ext_x_x, mov_wide32,\n"
        "    mov_wide64, cond,\n"
        "    mem_base, mem_off, mem_pre, mem_post\n"
        "};\n\n"
        "/* a simple form's operands in assembly order: [first_arg, "
        "+arg_count) "
        "of\n * a64_args; an immediate is stored as it is, lo..hi */\n"
        "struct a64_arg {\n    a64_operand operand;\n    a64_slot slot;\n"
        "    int32_t lo, hi;\n"
        "    a64_operand base; /* memory: the base register's operand */\n"
        "    int32_t scale;    /* an offset is stored divided by this "
        "*/\n};\n\n";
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
    char buffer[256];
    size_t next_field = 0, next_arg = 0;
    for (auto &[mnemonic, forms] : by_mnemonic)
        for (const Form &f : forms) {
            std::snprintf(buffer, sizeof buffer,
                          "    {0x%08x, 0x%08x, %zu, %zu, %zu, %zu, %d},\n",
                          f.mask, f.value, next_field, f.fields.size(),
                          next_arg, f.args.size(), static_cast<int>(f.simple));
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
                size_t base_id = id;
                if (!x.base.empty())
                    base_id = std::lower_bound(operands.begin(), operands.end(),
                                               x.base) -
                              operands.begin();
                std::snprintf(
                    buffer, sizeof buffer,
                    "    {static_cast<a64_operand>(%zu), a64_slot::%s, "
                    "%ld, %ld, static_cast<a64_operand>(%zu), %ld},\n",
                    id, x.slot.c_str(), static_cast<long>(x.lo),
                    static_cast<long>(x.hi), base_id,
                    static_cast<long>(x.scale));
                out += buffer;
            }
    out += "    {static_cast<a64_operand>(0), a64_slot::imm, 0, 0, "
           "static_cast<a64_operand>(0), 1},\n};\n\n";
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

    /* arch/a64/encode.h: typed registers and immediates, one function per
     * simple form (in namespace a64_encode, by mnemonic), and constexpr checks
     * that each agrees with the table-driven reference */
    std::string enc;
    enc +=
        "/* Generated by src/bindings/generate/a64-isa.cpp.  Do not edit.\n"
        " * Typed encoders: a64_encode::add(a64_reg<...> rd, ...) returns the\n"
        " * instruction word; a64_encoders_agree_N() checks them against the\n"
        " * forms' tables (static_assert in src/test/bindings). */\n"
        "#pragma once\n\n#include \"arch/a64/forms.h\"\n\n"
        "/* a register of a class (a64_slot::gpr32 ...) */\n"
        "template <a64_slot Slot>\nstruct a64_reg {\n    uint8_t n;\n};\n\n"
        "/* an immediate stored as value / Scale, in Lo..Hi once divided */\n"
        "template <int64_t Lo, int64_t Hi, int64_t Scale>\nstruct a64_imm {\n"
        "    int64_t v;\n};\n\n"
        "/* an operand stored as one field value (a64_slot::addsub_imm: imm12 "
        "and\n"
        " * the shift as bits 11:0 and 12; logical_imm*: N:immr:imms; cond) "
        "*/\n"
        "template <a64_slot Slot>\nstruct a64_value {\n    uint32_t v;\n};\n\n"
        "/* a register and its shift (shreg_*: shift = type << 6 | amount) or\n"
        " * extend (ext_*: shift = option << 3 | amount) */\n"
        "template <a64_slot Slot>\nstruct a64_shifted {\n    uint8_t n;\n"
        "    uint8_t shift;\n};\n\n"
        "/* a 16-bit immediate and its left shift in bits (0, 16, 32, 48) */\n"
        "template <a64_slot Slot>\nstruct a64_movimm {\n    uint16_t imm;\n"
        "    uint8_t shift;\n};\n\n"
        "/* [base, #offset] and its pre-, post-index and no-offset forms */\n"
        "template <a64_slot Slot, int64_t Lo, int64_t Hi, int64_t Scale>\n"
        "struct a64_mem {\n    uint8_t base;\n    int64_t offset;\n};\n\n"
        "constexpr uint32_t a64_bits(uint64_t value, unsigned shift, "
        "unsigned width,\n                            unsigned lsb)\n{\n"
        "    return static_cast<uint32_t>((value >> shift) & ((1u << width) - "
        "1))\n           << lsb;\n}\n\n";
    auto is_mem = [](const Arg &a) { return a.slot.rfind("mem_", 0) == 0; };
    auto is_shifted = [](const Arg &a) {
        return a.slot.rfind("shreg_", 0) == 0 || a.slot.rfind("ext_", 0) == 0;
    };
    auto is_movimm = [](const Arg &a) {
        return a.slot.rfind("mov_wide", 0) == 0;
    };
    auto type_of = [&](const Arg &a) {
        if (a.slot == "imm")
            return "a64_imm<" + std::to_string(a.lo) + ", " +
                   std::to_string(a.hi) + ", " + std::to_string(a.scale) + ">";
        if (is_mem(a))
            return "a64_mem<a64_slot::" + a.slot + ", " + std::to_string(a.lo) +
                   ", " + std::to_string(a.hi) + ", " +
                   std::to_string(a.scale) + ">";
        if (a.slot == "addsub_imm" || a.slot.rfind("logical_imm", 0) == 0 ||
            a.slot == "cond")
            return "a64_value<a64_slot::" + a.slot + ">";
        if (is_shifted(a))
            return "a64_shifted<a64_slot::" + a.slot + ">";
        if (is_movimm(a))
            return "a64_movimm<a64_slot::" + a.slot + ">";
        return "a64_reg<a64_slot::" + a.slot + ">";
    };
    auto puts = [&](const Form &f, const std::string &operand,
                    const std::string &value) {
        std::string r;
        for (const Field &x : f.fields)
            if (x.name == operand)
                r += " |\n           a64_bits(" + value + ", " +
                     std::to_string(x.shift) + ", " + std::to_string(x.width) +
                     ", " + std::to_string(x.lsb) + ")";
        return r;
    };
    auto separator = [](size_t k) {
        std::string s;
        if (k)
            s = ", ";
        return s;
    };
    std::string functions, checks;
    size_t index = 0, emitted = 0, chunks = 0;
    auto close_chunk = [&]() {
        if (checks.empty())
            return;
        enc += "constexpr bool a64_encoders_agree_" + std::to_string(chunks++) +
               "()\n{\n    bool ok = true;\n" + checks +
               "    return ok;\n}\n\n";
        checks.clear();
    };
    std::string encoders;
    for (auto &[mnemonic, forms] : by_mnemonic) {
        std::set<std::string> seen;
        for (const Form &f : forms) {
            size_t number = index++;
            if (!f.simple)
                continue;
            std::string signature, params, body;
            char hex[32];
            std::snprintf(hex, sizeof hex, "0x%08xu", f.value);
            body = hex;
            for (size_t k = 0; k < f.args.size(); ++k) {
                const Arg &a = f.args[k];
                std::string n = a.name;
                if (is_mem(a))
                    n = a.base + "_" + a.name;
                signature += type_of(a) + ",";
                params += separator(k) + type_of(a) + " " + n;
                if (is_mem(a)) {
                    body += puts(f, a.base, n + ".base");
                    if (a.slot != "mem_base")
                        body +=
                            puts(f, a.name,
                                 "static_cast<uint64_t>(" + n + ".offset / " +
                                     std::to_string(a.scale) + ")");
                } else if (a.slot == "imm") {
                    body += puts(f, a.name,
                                 "static_cast<uint64_t>(" + n + ".v / " +
                                     std::to_string(a.scale) + ")");
                } else if (is_shifted(a)) {
                    body += puts(f, a.name, n + ".n");
                    body += puts(f, a.base, n + ".shift");
                } else if (is_movimm(a)) {
                    body += puts(f, a.name, n + ".imm");
                    body += puts(f, a.base, n + ".shift");
                } else if (type_of(a).rfind("a64_value", 0) == 0) {
                    body += puts(f, a.name, n + ".v");
                } else {
                    body += puts(f, a.name, n + ".n");
                }
            }
            if (!seen.insert(signature).second)
                continue;
            std::string name = enumerator(mnemonic);
            functions += "constexpr uint32_t " + name + "(" + params +
                         ")\n{\n    return " + body + ";\n}\n\n";
            /* the check: one sample through both */
            std::string call, values;
            for (size_t k = 0; k < f.args.size(); ++k) {
                const Arg &a = f.args[k];
                std::string first = "5", second = "0";
                if (a.slot == "imm")
                    first = std::to_string(a.scale * a.hi);
                if (is_mem(a) && a.slot != "mem_base")
                    second = std::to_string(a.scale * a.lo);
                if (is_mem(a))
                    first = "7";
                if (is_shifted(a))
                    second = "1";
                if (is_movimm(a))
                    second = "16";
                if (is_mem(a) || is_shifted(a) || is_movimm(a))
                    call += separator(k) + type_of(a) + "{" + first + ", " +
                            second + "}";
                else
                    call += separator(k) + type_of(a) + "{" + first + "}";
                values += separator(k) + "{" + first + ", " + second + "}";
            }
            if (f.args.empty())
                values = "{0, 0}";
            checks += "    {\n        constexpr int64_t v[][2] = {" + values +
                      "};\n        ok = ok && a64_encode::" + name + "(" +
                      call + ") == a64_reference(" + std::to_string(number) +
                      ", v);\n    }\n";
            if (++emitted % 60 == 0) {
                /* a constexpr function of its own keeps each under the
                 * compiler's step limit; flushed after the encoders */
                encoders += "constexpr bool a64_encoders_agree_" +
                            std::to_string(chunks++) +
                            "()\n{\n    bool ok = "
                            "true;\n" +
                            checks + "    return ok;\n}\n\n";
                checks.clear();
            }
        }
    }
    enc += "namespace a64_encode\n{\n" + functions +
           "} // namespace a64_encode\n\n";
    enc += "/* the table-driven encoding of form `form` for the given operands "
           "(value, offset) */\n"
           "template <size_t N>\nconstexpr uint32_t a64_reference(size_t form, "
           "const int64_t (&v)[N][2])\n{\n"
           "    const a64_form &f = a64_forms[form];\n    uint32_t word = "
           "f.value;\n"
           "    for (unsigned k = 0; k < f.arg_count; ++k) {\n"
           "        const a64_arg &a = a64_args[f.first_arg + k];\n"
           "        if (a.slot >= a64_slot::mem_base) {\n"
           "            word |= a64_put(f, a.base, "
           "static_cast<uint32_t>(v[k][0]));\n"
           "            if (a.slot != a64_slot::mem_base)\n"
           "                word |= a64_put(f, a.operand,\n"
           "                                static_cast<uint32_t>(v[k][1] / "
           "a.scale));\n"
           "        } else if (a.slot >= a64_slot::shreg_arith32 &&\n"
           "                   a.slot <= a64_slot::mov_wide64) {\n"
           "            word |= a64_put(f, a.operand, "
           "static_cast<uint32_t>(v[k][0]));\n"
           "            word |= a64_put(f, a.base, "
           "static_cast<uint32_t>(v[k][1]));\n"
           "        } else if (a.slot == a64_slot::imm) {\n"
           "            word |= a64_put(f, a.operand,\n"
           "                            static_cast<uint32_t>(v[k][0] / "
           "a.scale));\n"
           "        } else {\n"
           "            word |= a64_put(f, a.operand, "
           "static_cast<uint32_t>(v[k][0]));\n"
           "        }\n    }\n    return word;\n}\n\n";
    enc += encoders;
    close_chunk();
    enc +=
        "inline constexpr unsigned a64_encoder_checks = " +
        std::to_string(chunks) +
        ";\n\n"
        "/* check number i of a64_encoder_checks: the typed encoders against "
        "the "
        "tables */\n"
        "constexpr bool a64_encoders_agree(unsigned i)\n{\n    switch (i) {\n";
    for (size_t i = 0; i < chunks; ++i)
        enc += "    case " + std::to_string(i) +
               ":\n        return a64_encoders_agree_" + std::to_string(i) +
               "();\n";
    enc += "    }\n    return false;\n}\n";
    {
        std::string path = output;
        size_t slash = path.rfind('/');
        if (slash != std::string::npos)
            path = path.substr(0, slash + 1) + "encode.h";
        else
            path = "encode.h";
        std::ofstream encode_file(path, std::ios::binary);
        encode_file << enc;
        if (!encode_file) {
            std::fprintf(stderr, "a64-isa-gen: cannot write %s\n",
                         path.c_str());
            return 1;
        }
    }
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
