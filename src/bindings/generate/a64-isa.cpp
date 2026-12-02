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

struct Form {
    uint32_t mask, value;
    std::vector<Field> fields;
    auto key() const
    {
        return std::make_tuple(value, mask, fields.size());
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
        return mask == o.mask && value == o.value && fields == o.fields;
    }
};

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
            Form form{0, 0, {}};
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
            by_mnemonic[mnemonic].push_back(form);
            by_record[r.name].push_back(form);
            ++records;
        } catch (const std::exception &e) {
            std::fprintf(stderr, "a64-isa-gen: %s: %s\n", r.name.c_str(),
                         e.what());
            return 1;
        }
    }
    for (const Record *r : db.records()) {
        if (!db.derives(*r, "A64Alias"))
            continue;
        std::vector<Form> &forms = by_mnemonic[db.field(*r, "Mnemonic").text];
        for (const Value &target : db.field(*r, "Targets").elements)
            for (const Form &f : by_record[target.record->name])
                forms.push_back(f);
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
        out += "    " + n + (n == "register" ? "_" : "") + ",\n";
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
        "    uint32_t first_field;\n    uint32_t field_count;\n};\n\n";
    out += "inline constexpr size_t a64_form_count = " + std::to_string(total) +
           ";\n\n";
    out += "/* the forms of each mnemonic, in a64_op order: a64_form_first[op] "
           "up to\n"
           " * a64_form_first[op + 1] */\n"
           "inline constexpr a64_form a64_forms[a64_form_count] = {\n";
    char buffer[96];
    size_t next_field = 0;
    for (auto &[mnemonic, forms] : by_mnemonic)
        for (const Form &f : forms) {
            std::snprintf(buffer, sizeof buffer,
                          "    {0x%08x, 0x%08x, %zu, %zu},\n", f.mask, f.value,
                          next_field, f.fields.size());
            out += buffer;
            next_field += f.fields.size();
        }
    out += "};\n\n";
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
