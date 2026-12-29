/*
 * dwarf.h: the encodings of DWARF and of .eh_frame under the names the specifications give them.
 * The names are the specifications' own (not this tree's style), so that a reader can search for them.
 *
 *   DWARF 5:  https://dwarfstd.org/doc/DWARF5.pdf  (section numbers below, "DWARF5 7.5.4")
 *   DWARF 4:  https://dwarfstd.org/doc/DWARF4.pdf
 *   DW_EH_PE_*, .eh_frame: Linux Standard Base Core, "Exception Frames",
 *     https://refspecs.linuxfoundation.org/LSB_5.0.0/LSB-Core-generic/LSB-Core-generic/ehframechpt.html
 *   DW_OP_GNU_*, DW_CFA_AARCH64_negate_ra_state: extensions, not in DWARF 5;
 *     https://github.com/ARM-software/abi-aa/blob/main/aadwarf64/aadwarf64.rst
 */
#ifndef VCC_COMMON_DWARF_H
#define VCC_COMMON_DWARF_H

#include <cstdint>

namespace dwarf
{

/* DWARF5 7.5.3, table 7.3: tag encodings */
inline constexpr uint16_t DW_TAG_array_type = 0x01;
inline constexpr uint16_t DW_TAG_enumeration_type = 0x04;
inline constexpr uint16_t DW_TAG_formal_parameter = 0x05;
inline constexpr uint16_t DW_TAG_label = 0x0a;
inline constexpr uint16_t DW_TAG_lexical_block = 0x0b;
inline constexpr uint16_t DW_TAG_member = 0x0d;
inline constexpr uint16_t DW_TAG_pointer_type = 0x0f;
inline constexpr uint16_t DW_TAG_reference_type = 0x10;
inline constexpr uint16_t DW_TAG_compile_unit = 0x11;
inline constexpr uint16_t DW_TAG_structure_type = 0x13;
inline constexpr uint16_t DW_TAG_subroutine_type = 0x15;
inline constexpr uint16_t DW_TAG_typedef = 0x16;
inline constexpr uint16_t DW_TAG_union_type = 0x17;
inline constexpr uint16_t DW_TAG_unspecified_parameters = 0x18;
inline constexpr uint16_t DW_TAG_inheritance = 0x1c;
inline constexpr uint16_t DW_TAG_inlined_subroutine = 0x1d;
inline constexpr uint16_t DW_TAG_subrange_type = 0x21;
inline constexpr uint16_t DW_TAG_base_type = 0x24;
inline constexpr uint16_t DW_TAG_const_type = 0x26;
inline constexpr uint16_t DW_TAG_enumerator = 0x28;
inline constexpr uint16_t DW_TAG_subprogram = 0x2e;
inline constexpr uint16_t DW_TAG_variable = 0x34;
inline constexpr uint16_t DW_TAG_volatile_type = 0x35;
inline constexpr uint16_t DW_TAG_restrict_type = 0x37;
inline constexpr uint16_t DW_TAG_namespace = 0x39;
inline constexpr uint16_t DW_TAG_unspecified_type = 0x3b;
inline constexpr uint16_t DW_TAG_template_type_parameter = 0x2f;
inline constexpr uint16_t DW_TAG_template_value_parameter = 0x30;
inline constexpr uint16_t DW_TAG_GNU_template_template_param = 0x4106;
inline constexpr uint16_t DW_TAG_GNU_template_parameter_pack = 0x4107;
inline constexpr uint16_t DW_TAG_rvalue_reference_type = 0x42;
inline constexpr uint16_t DW_TAG_atomic_type = 0x47;

/* DWARF5 7.5.4, table 7.5: attribute encodings */
inline constexpr uint16_t DW_AT_location = 0x02;
inline constexpr uint16_t DW_AT_name = 0x03;
inline constexpr uint16_t DW_AT_byte_size = 0x0b;
inline constexpr uint16_t DW_AT_bit_size = 0x0d;
inline constexpr uint16_t DW_AT_stmt_list = 0x10;
inline constexpr uint16_t DW_AT_low_pc = 0x11;
inline constexpr uint16_t DW_AT_high_pc = 0x12;
inline constexpr uint16_t DW_AT_language = 0x13;
inline constexpr uint16_t DW_AT_comp_dir = 0x1b;
inline constexpr uint16_t DW_AT_const_value = 0x1c;
inline constexpr uint16_t DW_AT_inline = 0x20;
inline constexpr uint16_t DW_AT_producer = 0x25;
inline constexpr uint16_t DW_AT_prototyped = 0x27;
inline constexpr uint16_t DW_AT_abstract_origin = 0x31;
inline constexpr uint16_t DW_AT_artificial = 0x34;
inline constexpr uint16_t DW_AT_count = 0x37;
inline constexpr uint16_t DW_AT_decl_file = 0x3a;
inline constexpr uint16_t DW_AT_decl_line = 0x3b;
inline constexpr uint16_t DW_AT_data_member_location = 0x38;
inline constexpr uint16_t DW_AT_declaration = 0x3c;
inline constexpr uint16_t DW_AT_encoding = 0x3e;
inline constexpr uint16_t DW_AT_external = 0x3f;
inline constexpr uint16_t DW_AT_frame_base = 0x40;
inline constexpr uint16_t DW_AT_specification = 0x47;
inline constexpr uint16_t DW_AT_type = 0x49;
inline constexpr uint16_t DW_AT_virtuality = 0x4c;
inline constexpr uint16_t DW_AT_ranges = 0x55;
inline constexpr uint16_t DW_AT_call_column = 0x57;
inline constexpr uint16_t DW_AT_call_file = 0x58;
inline constexpr uint16_t DW_AT_call_line = 0x59;
inline constexpr uint16_t DW_AT_data_bit_offset = 0x6b;
inline constexpr uint16_t DW_AT_enum_class = 0x6d;
inline constexpr uint16_t DW_AT_export_symbols = 0x89;
inline constexpr uint16_t DW_AT_GNU_template_name = 0x2110;
inline constexpr uint16_t DW_AT_linkage_name = 0x6e;
inline constexpr uint16_t DW_AT_GNU_vector = 0x2107;

/* DWARF5 7.5.6, table 7.6: form encodings */
inline constexpr uint8_t DW_FORM_addr = 0x01;
inline constexpr uint8_t DW_FORM_block2 = 0x03;
inline constexpr uint8_t DW_FORM_block4 = 0x04;
inline constexpr uint8_t DW_FORM_data2 = 0x05;
inline constexpr uint8_t DW_FORM_data4 = 0x06;
inline constexpr uint8_t DW_FORM_data8 = 0x07;
inline constexpr uint8_t DW_FORM_string = 0x08;
inline constexpr uint8_t DW_FORM_block = 0x09;
inline constexpr uint8_t DW_FORM_block1 = 0x0a;
inline constexpr uint8_t DW_FORM_data1 = 0x0b;
inline constexpr uint8_t DW_FORM_flag = 0x0c;
inline constexpr uint8_t DW_FORM_sdata = 0x0d;
inline constexpr uint8_t DW_FORM_strp = 0x0e;
inline constexpr uint8_t DW_FORM_udata = 0x0f;
inline constexpr uint8_t DW_FORM_ref4 = 0x13;
inline constexpr uint8_t DW_FORM_sec_offset = 0x17;
inline constexpr uint8_t DW_FORM_exprloc = 0x18;
inline constexpr uint8_t DW_FORM_flag_present = 0x19;
inline constexpr uint8_t DW_FORM_strx = 0x1a;
inline constexpr uint8_t DW_FORM_addrx = 0x1b;
inline constexpr uint8_t DW_FORM_data16 = 0x1e;
inline constexpr uint8_t DW_FORM_line_strp = 0x1f;
inline constexpr uint8_t DW_FORM_implicit_const = 0x21;
inline constexpr uint8_t DW_FORM_loclistx = 0x22;
inline constexpr uint8_t DW_FORM_rnglistx = 0x23;
inline constexpr uint8_t DW_FORM_strx1 = 0x25;
inline constexpr uint8_t DW_FORM_strx2 = 0x26;
inline constexpr uint8_t DW_FORM_strx3 = 0x27;
inline constexpr uint8_t DW_FORM_strx4 = 0x28;
inline constexpr uint8_t DW_FORM_addrx1 = 0x29;
inline constexpr uint8_t DW_FORM_addrx4 = 0x2c;

/* DWARF5 7.7.1, table 7.9: operation encodings (the operations: 2.5, 2.6) */
inline constexpr uint8_t DW_OP_addr = 0x03;
inline constexpr uint8_t DW_OP_deref = 0x06;
inline constexpr uint8_t DW_OP_const8u = 0x0e;
inline constexpr uint8_t DW_OP_constu = 0x10;
inline constexpr uint8_t DW_OP_consts = 0x11;
inline constexpr uint8_t DW_OP_dup = 0x12;
inline constexpr uint8_t DW_OP_minus = 0x1c;
inline constexpr uint8_t DW_OP_plus = 0x22;
inline constexpr uint8_t DW_OP_plus_uconst = 0x23;
inline constexpr uint8_t DW_OP_reg0 = 0x50;
inline constexpr uint8_t DW_OP_breg0 = 0x70;
inline constexpr uint8_t DW_OP_regx = 0x90;
inline constexpr uint8_t DW_OP_fbreg = 0x91;
inline constexpr uint8_t DW_OP_call_frame_cfa = 0x9c;
inline constexpr uint8_t DW_OP_stack_value = 0x9f;
inline constexpr uint8_t DW_OP_form_tls_address = 0x9b;
inline constexpr uint8_t DW_OP_GNU_push_tls_address = 0xe0;

/* DWARF5 7.8, table 7.11: base type attribute encodings */
inline constexpr uint8_t DW_ATE_boolean = 0x02;
inline constexpr uint8_t DW_ATE_complex_float = 0x03;
inline constexpr uint8_t DW_ATE_float = 0x04;
inline constexpr uint8_t DW_ATE_signed = 0x05;
inline constexpr uint8_t DW_ATE_signed_char = 0x06;
inline constexpr uint8_t DW_ATE_unsigned = 0x07;
inline constexpr uint8_t DW_ATE_unsigned_char = 0x08;
inline constexpr uint8_t DW_ATE_UTF = 0x10;
inline constexpr uint8_t DW_ATE_lo_user = 0x80;

/* DWARF5 7.12, table 7.17: source language encodings */
inline constexpr uint16_t DW_LANG_C11 = 0x1d;
inline constexpr uint16_t DW_LANG_C_plus_plus_14 = 0x21;
inline constexpr uint16_t DW_LANG_Mips_Assembler = 0x8001;

/* DWARF5 7.5.4: inline codes (3.3.8) */
inline constexpr uint8_t DW_INL_inlined = 0x01;

/* DWARF5 7.5.1, table 7.2: unit header unit type */
inline constexpr uint8_t DW_UT_compile = 0x01;

/* DWARF5 7.22, table 7.25: line number standard opcodes (6.2.5.2) */
inline constexpr uint8_t DW_LNS_copy = 0x01;
inline constexpr uint8_t DW_LNS_advance_pc = 0x02;
inline constexpr uint8_t DW_LNS_advance_line = 0x03;
inline constexpr uint8_t DW_LNS_set_file = 0x04;
inline constexpr uint8_t DW_LNS_set_column = 0x05;
inline constexpr uint8_t DW_LNS_negate_stmt = 0x06;
inline constexpr uint8_t DW_LNS_set_basic_block = 0x07;
inline constexpr uint8_t DW_LNS_const_add_pc = 0x08;
inline constexpr uint8_t DW_LNS_fixed_advance_pc = 0x09;
inline constexpr uint8_t DW_LNS_set_prologue_end = 0x0a;
inline constexpr uint8_t DW_LNS_set_epilogue_begin = 0x0b;
inline constexpr uint8_t DW_LNS_set_isa = 0x0c;

/* table 7.26: line number extended opcodes (6.2.5.3) */
inline constexpr uint8_t DW_LNE_end_sequence = 0x01;
inline constexpr uint8_t DW_LNE_set_address = 0x02;
inline constexpr uint8_t DW_LNE_set_discriminator = 0x04;

/* table 7.27: line number header entry formats (6.2.4) */
inline constexpr uint8_t DW_LNCT_path = 0x1;
inline constexpr uint8_t DW_LNCT_directory_index = 0x2;
inline constexpr uint8_t DW_LNCT_MD5 = 0x5;

/* DWARF5 7.29, table 7.10: location list entries (2.6.2) */
inline constexpr uint8_t DW_LLE_end_of_list = 0x00;
inline constexpr uint8_t DW_LLE_start_end = 0x07;

/* DWARF5 7.25, table 7.30: range list entries (2.17.3) */
inline constexpr uint8_t DW_RLE_end_of_list = 0x00;
inline constexpr uint8_t DW_RLE_start_end = 0x06;
inline constexpr uint8_t DW_RLE_start_length = 0x07;

/* DWARF5 7.24, table 7.29: call frame instructions (6.4.2).  The first three carry their first
   operand in the opcode's low six bits */
inline constexpr uint8_t DW_CFA_advance_loc = 0x40;
inline constexpr uint8_t DW_CFA_offset = 0x80;
inline constexpr uint8_t DW_CFA_restore = 0xc0;
inline constexpr uint8_t DW_CFA_nop = 0x00;
inline constexpr uint8_t DW_CFA_advance_loc1 = 0x02;
inline constexpr uint8_t DW_CFA_advance_loc2 = 0x03;
inline constexpr uint8_t DW_CFA_advance_loc4 = 0x04;
inline constexpr uint8_t DW_CFA_offset_extended = 0x05;
inline constexpr uint8_t DW_CFA_restore_extended = 0x06;
inline constexpr uint8_t DW_CFA_undefined = 0x07;
inline constexpr uint8_t DW_CFA_same_value = 0x08;
inline constexpr uint8_t DW_CFA_register = 0x09;
inline constexpr uint8_t DW_CFA_remember_state = 0x0a;
inline constexpr uint8_t DW_CFA_restore_state = 0x0b;
inline constexpr uint8_t DW_CFA_def_cfa = 0x0c;
inline constexpr uint8_t DW_CFA_def_cfa_register = 0x0d;
inline constexpr uint8_t DW_CFA_def_cfa_offset = 0x0e;
inline constexpr uint8_t DW_CFA_expression = 0x10;
inline constexpr uint8_t DW_CFA_offset_extended_sf = 0x11;
inline constexpr uint8_t DW_CFA_AARCH64_negate_ra_state = 0x2d;

/* LSB "DWARF Extensions", DWARF Exception Header Encoding: a value format or'ed with an application */
inline constexpr uint8_t DW_EH_PE_absptr = 0x00;
inline constexpr uint8_t DW_EH_PE_uleb128 = 0x01;
inline constexpr uint8_t DW_EH_PE_udata2 = 0x02;
inline constexpr uint8_t DW_EH_PE_udata4 = 0x03;
inline constexpr uint8_t DW_EH_PE_udata8 = 0x04;
inline constexpr uint8_t DW_EH_PE_signed = 0x08;
inline constexpr uint8_t DW_EH_PE_sdata2 = 0x0a;
inline constexpr uint8_t DW_EH_PE_sdata4 = 0x0b;
inline constexpr uint8_t DW_EH_PE_sdata8 = 0x0c;
inline constexpr uint8_t DW_EH_PE_pcrel = 0x10;
inline constexpr uint8_t DW_EH_PE_datarel = 0x30;
inline constexpr uint8_t DW_EH_PE_indirect = 0x80;
inline constexpr uint8_t DW_EH_PE_omit = 0xff;

} // namespace dwarf

#endif
