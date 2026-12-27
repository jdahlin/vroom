# vas-obj-flags: -Wa,--no-type-check
	.file	"b.c"
	.globaltype	__stack_pointer, i64
	.functype	add (i32, i32) -> (i32)
	.functype	weak_default () -> (i32)
	.functype	msg () -> (i64)
	.functype	msg2 () -> (i64)
	.functype	unused_function (i32) -> (i32)
	.section	.text.add,"",@
	.hidden	add                             # -- Begin function add
	.globl	add
	.type	add,@function
add:                                    # @add
.Lfunc_begin0:
	.file	1 "/vtest" "b.c"
	.loc	1 2 0                           # b.c:2:0
	.functype	add (i32, i32) -> (i32)
	.local  	i64
# %bb.0:
	global.get	__stack_pointer
	i64.const	16
	i64.sub 
	local.set	2
	local.get	2
	local.get	0
	i32.store	12
	local.get	2
	local.get	1
	i32.store	8
.Ltmp0:
	.loc	1 2 32 prologue_end             # b.c:2:32
	local.get	2
	i32.load	12
	.loc	1 2 36 is_stmt 0                # b.c:2:36
	local.get	2
	i32.load	8
	.loc	1 2 34                          # b.c:2:34
	i32.add 
	.loc	1 2 25                          # b.c:2:25
	return
	end_function
.Ltmp1:
.Lfunc_end0:
                                        # -- End function
	.section	.text.weak_default,"",@
	.hidden	weak_default                    # -- Begin function weak_default
	.globl	weak_default
	.type	weak_default,@function
weak_default:                           # @weak_default
.Lfunc_begin1:
	.functype	weak_default () -> (i32)
# %bb.0:
	.loc	1 3 26 prologue_end is_stmt 1   # b.c:3:26
	i32.const	9
	return
	end_function
.Ltmp2:
.Lfunc_end1:
                                        # -- End function
	.section	.text.msg,"",@
	.hidden	msg                             # -- Begin function msg
	.globl	msg
	.type	msg,@function
msg:                                    # @msg
.Lfunc_begin2:
	.functype	msg () -> (i64)
# %bb.0:
	.loc	1 4 25 prologue_end             # b.c:4:25
	i64.const	.L.str
	return
	end_function
.Ltmp3:
.Lfunc_end2:
                                        # -- End function
	.section	.text.msg2,"",@
	.hidden	msg2                            # -- Begin function msg2
	.globl	msg2
	.type	msg2,@function
msg2:                                   # @msg2
.Lfunc_begin3:
	.functype	msg2 () -> (i64)
# %bb.0:
	.loc	1 5 26 prologue_end             # b.c:5:26
	i64.const	.L.str
	return
	end_function
.Ltmp4:
.Lfunc_end3:
                                        # -- End function
	.section	.text.unused_function,"",@
	.hidden	unused_function                 # -- Begin function unused_function
	.globl	unused_function
	.type	unused_function,@function
unused_function:                        # @unused_function
.Lfunc_begin4:
	.loc	1 6 0                           # b.c:6:0
	.functype	unused_function (i32) -> (i32)
	.local  	i64
# %bb.0:
	global.get	__stack_pointer
	i64.const	16
	i64.sub 
	local.set	1
	local.get	1
	local.get	0
	i32.store	12
.Ltmp5:
	.loc	1 6 37 prologue_end             # b.c:6:37
	local.get	1
	i32.load	12
	.loc	1 6 39 is_stmt 0                # b.c:6:39
	i32.const	3
	i32.mul 
	.loc	1 6 30                          # b.c:6:30
	return
	end_function
.Ltmp6:
.Lfunc_end4:
                                        # -- End function
	.hidden	counter                         # @counter
	.type	counter,@object
	.section	.data.counter,"",@
	.globl	counter
	.p2align	2, 0x0
counter:
	.int32	1                               # 0x1
	.size	counter, 4

	.type	.L.str,@object                  # @.str
	.section	.rodata..L.str,"S",@
.L.str:
	.asciz	"hello"
	.size	.L.str, 6

	.hidden	big                             # @big
	.type	big,@object
	.section	.data.big,"",@
	.globl	big
	.p2align	3, 0x0
big:
	.int64	81985529216486895               # 0x123456789abcdef
	.size	big, 8

	.hidden	pcounter                        # @pcounter
	.type	pcounter,@object
	.section	.data.pcounter,"",@
	.globl	pcounter
	.p2align	3, 0x0
pcounter:
	.int64	counter
	.size	pcounter, 8

	.hidden	padd                            # @padd
	.type	padd,@object
	.section	.data.padd,"",@
	.globl	padd
	.p2align	3, 0x0
padd:
	.int64	add
	.size	padd, 8

	.section	.debug_abbrev,"",@
	.int8	1                               # Abbreviation Code
	.int8	17                              # DW_TAG_compile_unit
	.int8	1                               # DW_CHILDREN_yes
	.int8	37                              # DW_AT_producer
	.int8	14                              # DW_FORM_strp
	.int8	19                              # DW_AT_language
	.int8	5                               # DW_FORM_data2
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	16                              # DW_AT_stmt_list
	.int8	23                              # DW_FORM_sec_offset
	.int8	27                              # DW_AT_comp_dir
	.int8	14                              # DW_FORM_strp
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	85                              # DW_AT_ranges
	.int8	23                              # DW_FORM_sec_offset
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	2                               # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	39                              # DW_AT_prototyped
	.int8	25                              # DW_FORM_flag_present
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	3                               # Abbreviation Code
	.int8	5                               # DW_TAG_formal_parameter
	.int8	0                               # DW_CHILDREN_no
	.int8	2                               # DW_AT_location
	.int8	24                              # DW_FORM_exprloc
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	4                               # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	0                               # DW_CHILDREN_no
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	39                              # DW_AT_prototyped
	.int8	25                              # DW_FORM_flag_present
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	5                               # Abbreviation Code
	.int8	52                              # DW_TAG_variable
	.int8	0                               # DW_CHILDREN_no
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	2                               # DW_AT_location
	.int8	24                              # DW_FORM_exprloc
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	6                               # Abbreviation Code
	.int8	36                              # DW_TAG_base_type
	.int8	0                               # DW_CHILDREN_no
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	62                              # DW_AT_encoding
	.int8	11                              # DW_FORM_data1
	.int8	11                              # DW_AT_byte_size
	.int8	11                              # DW_FORM_data1
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	7                               # Abbreviation Code
	.int8	52                              # DW_TAG_variable
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	2                               # DW_AT_location
	.int8	24                              # DW_FORM_exprloc
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	8                               # Abbreviation Code
	.int8	1                               # DW_TAG_array_type
	.int8	1                               # DW_CHILDREN_yes
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	9                               # Abbreviation Code
	.int8	33                              # DW_TAG_subrange_type
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	55                              # DW_AT_count
	.int8	11                              # DW_FORM_data1
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	10                              # Abbreviation Code
	.int8	36                              # DW_TAG_base_type
	.int8	0                               # DW_CHILDREN_no
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	11                              # DW_AT_byte_size
	.int8	11                              # DW_FORM_data1
	.int8	62                              # DW_AT_encoding
	.int8	11                              # DW_FORM_data1
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	11                              # Abbreviation Code
	.int8	15                              # DW_TAG_pointer_type
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	12                              # Abbreviation Code
	.int8	21                              # DW_TAG_subroutine_type
	.int8	1                               # DW_CHILDREN_yes
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	39                              # DW_AT_prototyped
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	13                              # Abbreviation Code
	.int8	5                               # DW_TAG_formal_parameter
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	14                              # Abbreviation Code
	.int8	38                              # DW_TAG_const_type
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	0                               # EOM(3)
	.section	.debug_info,"",@
.Lcu_begin0:
	.int32	.Ldebug_info_end0-.Ldebug_info_start0 # Length of Unit
.Ldebug_info_start0:
	.int16	4                               # DWARF version number
	.int32	.debug_abbrev0                  # Offset Into Abbrev. Section
	.int8	8                               # Address Size (in bytes)
	.int8	1                               # Abbrev [1] 0xb:0x192 DW_TAG_compile_unit
	.int32	.Linfo_string0                  # DW_AT_producer
	.int16	29                              # DW_AT_language
	.int32	.Linfo_string1                  # DW_AT_name
	.int32	.Lline_table_start0             # DW_AT_stmt_list
	.int32	.Linfo_string2                  # DW_AT_comp_dir
	.int64	0                               # DW_AT_low_pc
	.int32	.Ldebug_ranges0                 # DW_AT_ranges
	.int8	2                               # Abbrev [2] 0x2a:0x39 DW_TAG_subprogram
	.int64	.Lfunc_begin0                   # DW_AT_low_pc
	.int32	.Lfunc_end0-.Lfunc_begin0       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	2
	.int8	159
	.int32	.Linfo_string11                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	2                               # DW_AT_decl_line
                                        # DW_AT_prototyped
	.int32	256                             # DW_AT_type
                                        # DW_AT_external
	.int8	3                               # Abbrev [3] 0x46:0xe DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string16                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	2                               # DW_AT_decl_line
	.int32	256                             # DW_AT_type
	.int8	3                               # Abbrev [3] 0x54:0xe DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	8
	.int32	.Linfo_string17                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	2                               # DW_AT_decl_line
	.int32	256                             # DW_AT_type
	.int8	0                               # End Of Children Mark
	.int8	4                               # Abbrev [4] 0x63:0x1f DW_TAG_subprogram
	.int64	.Lfunc_begin1                   # DW_AT_low_pc
	.int32	.Lfunc_end1-.Lfunc_begin1       # DW_AT_high_pc
	.int8	7                               # DW_AT_frame_base
	.int8	237
	.int8	3
	.int32	__stack_pointer
	.int8	159
	.int32	.Linfo_string12                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	3                               # DW_AT_decl_line
                                        # DW_AT_prototyped
	.int32	256                             # DW_AT_type
                                        # DW_AT_external
	.int8	4                               # Abbrev [4] 0x82:0x1f DW_TAG_subprogram
	.int64	.Lfunc_begin2                   # DW_AT_low_pc
	.int32	.Lfunc_end2-.Lfunc_begin2       # DW_AT_high_pc
	.int8	7                               # DW_AT_frame_base
	.int8	237
	.int8	3
	.int32	__stack_pointer
	.int8	159
	.int32	.Linfo_string13                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	4                               # DW_AT_decl_line
                                        # DW_AT_prototyped
	.int32	402                             # DW_AT_type
                                        # DW_AT_external
	.int8	4                               # Abbrev [4] 0xa1:0x1f DW_TAG_subprogram
	.int64	.Lfunc_begin3                   # DW_AT_low_pc
	.int32	.Lfunc_end3-.Lfunc_begin3       # DW_AT_high_pc
	.int8	7                               # DW_AT_frame_base
	.int8	237
	.int8	3
	.int32	__stack_pointer
	.int8	159
	.int32	.Linfo_string14                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	5                               # DW_AT_decl_line
                                        # DW_AT_prototyped
	.int32	402                             # DW_AT_type
                                        # DW_AT_external
	.int8	2                               # Abbrev [2] 0xc0:0x2b DW_TAG_subprogram
	.int64	.Lfunc_begin4                   # DW_AT_low_pc
	.int32	.Lfunc_end4-.Lfunc_begin4       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	.Linfo_string15                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	6                               # DW_AT_decl_line
                                        # DW_AT_prototyped
	.int32	256                             # DW_AT_type
                                        # DW_AT_external
	.int8	3                               # Abbrev [3] 0xdc:0xe DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string18                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	6                               # DW_AT_decl_line
	.int32	256                             # DW_AT_type
	.int8	0                               # End Of Children Mark
	.int8	5                               # Abbrev [5] 0xeb:0x15 DW_TAG_variable
	.int32	.Linfo_string3                  # DW_AT_name
	.int32	256                             # DW_AT_type
                                        # DW_AT_external
	.int8	1                               # DW_AT_decl_file
	.int8	1                               # DW_AT_decl_line
	.int8	9                               # DW_AT_location
	.int8	3
	.int64	counter
	.int8	6                               # Abbrev [6] 0x100:0x7 DW_TAG_base_type
	.int32	.Linfo_string4                  # DW_AT_name
	.int8	5                               # DW_AT_encoding
	.int8	4                               # DW_AT_byte_size
	.int8	7                               # Abbrev [7] 0x107:0x11 DW_TAG_variable
	.int32	280                             # DW_AT_type
	.int8	1                               # DW_AT_decl_file
	.int8	4                               # DW_AT_decl_line
	.int8	9                               # DW_AT_location
	.int8	3
	.int64	.L.str
	.int8	8                               # Abbrev [8] 0x118:0xc DW_TAG_array_type
	.int32	292                             # DW_AT_type
	.int8	9                               # Abbrev [9] 0x11d:0x6 DW_TAG_subrange_type
	.int32	299                             # DW_AT_type
	.int8	6                               # DW_AT_count
	.int8	0                               # End Of Children Mark
	.int8	6                               # Abbrev [6] 0x124:0x7 DW_TAG_base_type
	.int32	.Linfo_string5                  # DW_AT_name
	.int8	6                               # DW_AT_encoding
	.int8	1                               # DW_AT_byte_size
	.int8	10                              # Abbrev [10] 0x12b:0x7 DW_TAG_base_type
	.int32	.Linfo_string6                  # DW_AT_name
	.int8	8                               # DW_AT_byte_size
	.int8	7                               # DW_AT_encoding
	.int8	5                               # Abbrev [5] 0x132:0x15 DW_TAG_variable
	.int32	.Linfo_string7                  # DW_AT_name
	.int32	327                             # DW_AT_type
                                        # DW_AT_external
	.int8	1                               # DW_AT_decl_file
	.int8	7                               # DW_AT_decl_line
	.int8	9                               # DW_AT_location
	.int8	3
	.int64	big
	.int8	6                               # Abbrev [6] 0x147:0x7 DW_TAG_base_type
	.int32	.Linfo_string8                  # DW_AT_name
	.int8	5                               # DW_AT_encoding
	.int8	8                               # DW_AT_byte_size
	.int8	5                               # Abbrev [5] 0x14e:0x15 DW_TAG_variable
	.int32	.Linfo_string9                  # DW_AT_name
	.int32	355                             # DW_AT_type
                                        # DW_AT_external
	.int8	1                               # DW_AT_decl_file
	.int8	8                               # DW_AT_decl_line
	.int8	9                               # DW_AT_location
	.int8	3
	.int64	pcounter
	.int8	11                              # Abbrev [11] 0x163:0x5 DW_TAG_pointer_type
	.int32	256                             # DW_AT_type
	.int8	5                               # Abbrev [5] 0x168:0x15 DW_TAG_variable
	.int32	.Linfo_string10                 # DW_AT_name
	.int32	381                             # DW_AT_type
                                        # DW_AT_external
	.int8	1                               # DW_AT_decl_file
	.int8	9                               # DW_AT_decl_line
	.int8	9                               # DW_AT_location
	.int8	3
	.int64	padd
	.int8	11                              # Abbrev [11] 0x17d:0x5 DW_TAG_pointer_type
	.int32	386                             # DW_AT_type
	.int8	12                              # Abbrev [12] 0x182:0x10 DW_TAG_subroutine_type
	.int32	256                             # DW_AT_type
                                        # DW_AT_prototyped
	.int8	13                              # Abbrev [13] 0x187:0x5 DW_TAG_formal_parameter
	.int32	256                             # DW_AT_type
	.int8	13                              # Abbrev [13] 0x18c:0x5 DW_TAG_formal_parameter
	.int32	256                             # DW_AT_type
	.int8	0                               # End Of Children Mark
	.int8	11                              # Abbrev [11] 0x192:0x5 DW_TAG_pointer_type
	.int32	407                             # DW_AT_type
	.int8	14                              # Abbrev [14] 0x197:0x5 DW_TAG_const_type
	.int32	292                             # DW_AT_type
	.int8	0                               # End Of Children Mark
.Ldebug_info_end0:
	.section	.debug_ranges,"",@
.Ldebug_ranges0:
	.int64	.Lfunc_begin0
	.int64	.Lfunc_end0
	.int64	.Lfunc_begin1
	.int64	.Lfunc_end1
	.int64	.Lfunc_begin2
	.int64	.Lfunc_end2
	.int64	.Lfunc_begin3
	.int64	.Lfunc_end3
	.int64	.Lfunc_begin4
	.int64	.Lfunc_end4
	.int64	0
	.int64	0
	.section	.debug_str,"S",@
.Linfo_string0:
	.asciz	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)" # string offset=0 ; Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)
.Linfo_string1:
	.asciz	"b.c"                           # string offset=86 ; b.c
.Linfo_string2:
	.asciz	"/vtest"                        # string offset=90 ; /vtest
.Linfo_string3:
	.asciz	"counter"                       # string offset=97 ; counter
.Linfo_string4:
	.asciz	"int"                           # string offset=105 ; int
.Linfo_string5:
	.asciz	"char"                          # string offset=109 ; char
.Linfo_string6:
	.asciz	"__ARRAY_SIZE_TYPE__"           # string offset=114 ; __ARRAY_SIZE_TYPE__
.Linfo_string7:
	.asciz	"big"                           # string offset=134 ; big
.Linfo_string8:
	.asciz	"long long"                     # string offset=138 ; long long
.Linfo_string9:
	.asciz	"pcounter"                      # string offset=148 ; pcounter
.Linfo_string10:
	.asciz	"padd"                          # string offset=157 ; padd
.Linfo_string11:
	.asciz	"add"                           # string offset=162 ; add
.Linfo_string12:
	.asciz	"weak_default"                  # string offset=166 ; weak_default
.Linfo_string13:
	.asciz	"msg"                           # string offset=179 ; msg
.Linfo_string14:
	.asciz	"msg2"                          # string offset=183 ; msg2
.Linfo_string15:
	.asciz	"unused_function"               # string offset=188 ; unused_function
.Linfo_string16:
	.asciz	"a"                             # string offset=204 ; a
.Linfo_string17:
	.asciz	"b"                             # string offset=206 ; b
.Linfo_string18:
	.asciz	"x"                             # string offset=208 ; x
	.ident	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.no_dead_strip	__indirect_function_table
	.section	.custom_section.producers,"",@
	.int8	2
	.int8	8
	.ascii	"language"
	.int8	1
	.int8	3
	.ascii	"C11"
	.int8	0
	.int8	12
	.ascii	"processed-by"
	.int8	1
	.int8	12
	.ascii	"Ubuntu clang"
	.int8	64
	.ascii	"23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.section	.debug_str,"S",@
	.section	.custom_section.target_features,"",@
	.int8	9
	.int8	43
	.int8	11
	.ascii	"bulk-memory"
	.int8	43
	.int8	15
	.ascii	"bulk-memory-opt"
	.int8	43
	.int8	22
	.ascii	"call-indirect-overlong"
	.int8	43
	.int8	10
	.ascii	"multivalue"
	.int8	43
	.int8	15
	.ascii	"mutable-globals"
	.int8	43
	.int8	19
	.ascii	"nontrapping-fptoint"
	.int8	43
	.int8	15
	.ascii	"reference-types"
	.int8	43
	.int8	8
	.ascii	"sign-ext"
	.int8	43
	.int8	8
	.ascii	"memory64"
	.section	.debug_str,"S",@
	.section	.debug_line,"",@
.Lline_table_start0:
