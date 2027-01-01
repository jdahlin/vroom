/* -b binary (--format=binary): a file of any content as an object that holds it in .data. */

module;

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <array>
#include <string_view>
#include "common/bytes.h"
#include "common/literal.h"
#include <stddef.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* e_machine of the objects this link makes itself, before any is parsed: what
   -m says, else the first ELF input's; 0 when neither does */
static uint16_t machine_of_inputs(const ld::Context *ctx)
{
    if (ctx->options.machine)
        return ctx->options.machine;
    for (const ld::InputArgument &input : ctx->options.inputs) {
        ld::ElfFileHeader header{};
        if (input.binary || input.size < sizeof header)
            continue;
        memcpy(&header, input.buf, sizeof header);
        if (!memcmp(header.e_ident.data(), "\177ELF\2\1", 6))
            return header.e_machine;
    }
    return 0;
}

/* The file's bytes in .data, aligned to 8, between _binary_NAME_start and
   _binary_NAME_end, and their number as the absolute _binary_NAME_size (lld's
   BinaryFile::parse); NAME is the path as given, '_' for what is not alphanumeric */
static void binary_input_wrap(ld::InputArgument &input, uint16_t machine)
{
    static constexpr std::array<const char *, 3> suffixes = {"start", "end",
                                                             "size"};
    static constexpr std::string_view section_names{
        "\0.data\0.symtab\0.strtab\0", 23};
    constexpr uint16_t section_data = 1, section_symbols = 2,
                       section_strings = 3;
    std::array<ld::ElfSectionHeader, 4> sections{};
    std::array<ld::ElfSymbol, 1 + suffixes.size()> symbols{};
    const size_t name_size = sizeof "_binary__start" + strlen(input.path);
    const size_t strings_size =
        section_names.size() + suffixes.size() * name_size;
    const size_t symbols_at =
        common::valign_up(sizeof(ld::ElfFileHeader) + sizeof sections, 8);
    const size_t data_at = symbols_at + sizeof symbols;
    const size_t strings_at = data_at + input.size;
    const size_t total = strings_at + strings_size;
    auto *bytes = static_cast<uint8_t *>(ld::region_large_alloc(total));

    size_t at = section_names.size();
    memcpy(bytes + strings_at, section_names.data(), at);
    for (uint32_t i = 0; i < suffixes.size(); i++) {
        auto *name =
            static_cast<char *>(static_cast<void *>(bytes + strings_at + at));
        const int length =
            snprintf(name, name_size, "_binary_%s_%s", input.path, suffixes[i]);
        for (char *c = name; *c; c++)
            if (!isalnum(static_cast<unsigned char>(*c)))
                *c = '_';
        ld::ElfSymbol &symbol = symbols[i + 1];
        symbol.st_name = static_cast<uint32_t>(at);
        symbol.st_info = ld::StbGlobal << 4 | ld::SttObject;
        symbol.st_shndx = section_data;
        if (i == 2) /* the size */
            symbol.st_shndx = ld::ShnAbs;
        if (i > 0)
            symbol.st_value = input.size;
        at += static_cast<size_t>(length) + 1;
    }

    sections[section_data] = VCC_LITERAL(
        ld::ElfSectionHeader, .sh_name = 1, .sh_type = ld::ShtProgbits,
        .sh_flags = ld::ShfAlloc | ld::ShfWrite, .sh_offset = data_at,
        .sh_size = input.size, .sh_addralign = 8);
    sections[section_symbols] = VCC_LITERAL(
        ld::ElfSectionHeader, .sh_name = 7, .sh_type = ld::ShtSymtab,
        .sh_offset = symbols_at, .sh_size = sizeof symbols,
        .sh_link = section_strings, .sh_info = 1, .sh_addralign = 8,
        .sh_entsize = sizeof(ld::ElfSymbol));
    sections[section_strings] = VCC_LITERAL(
        ld::ElfSectionHeader, .sh_name = 15, .sh_type = ld::ShtStrtab,
        .sh_offset = strings_at, .sh_size = strings_size, .sh_addralign = 1);

    ld::ElfFileHeader header{};
    memcpy(header.e_ident.data(), "\177ELF\2\1\1", 7);
    header.e_type = 1;
    header.e_machine = machine;
    header.e_version = 1;
    header.e_ehsize = sizeof header;
    header.e_shentsize = sizeof(ld::ElfSectionHeader);
    header.e_shoff = sizeof header;
    header.e_shnum = static_cast<uint16_t>(sections.size());
    header.e_shstrndx = section_strings;
    memcpy(bytes, &header, sizeof header);
    memcpy(bytes + sizeof header, sections.data(), sizeof sections);
    memcpy(bytes + symbols_at, symbols.data(), sizeof symbols);
    if (input.size)
        memcpy(bytes + data_at, input.buf, input.size);
    input.buf = bytes;
    input.size = total;
}

void binary_inputs_wrap(ld::Context *ctx)
{
    bool any = false;
    for (const ld::InputArgument &input : ctx->options.inputs)
        any |= input.binary;
    if (!any)
        return;
    const uint16_t machine = ld::machine_of_inputs(ctx);
    if (!machine) {
        ld::error_report(ctx, "target emulation unknown: -m or at least one .o "
                              "file required");
        ctx->options.inputs.clear();
        return;
    }
    for (ld::InputArgument &input : ctx->options.inputs)
        if (input.binary)
            ld::binary_input_wrap(input, machine);
}

} // namespace ld

} // extern "C++"
