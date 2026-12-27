# vas-obj-flags: -Wa,--no-type-check
	.file	"d.cpp"
	.globaltype	__stack_pointer, i32
	.functype	operator_delete_stub () -> ()
	.functype	_ZdlPv (i32) -> ()
	.functype	_ZdlPvm (i32, i32) -> ()
	.functype	cxx_run (i32) -> (i32)
	.functype	_ZN1VC2Ev (i32) -> (i32)
	.functype	_Z13shared_inlinei (i32) -> (i32)
	.functype	__gxx_personality_v0 (i32) -> (i32)
	.functype	_Z6from_ci (i32) -> (i32)
	.functype	_ZN1V1fEv (i32) -> (i32)
	.functype	_ZN1VD2Ev (i32) -> (i32)
	.functype	_start () -> ()
	.functype	_ZN1VD0Ev (i32) -> ()
	.section	.text.operator_delete_stub,"",@
	.hidden	operator_delete_stub            # -- Begin function operator_delete_stub
	.globl	operator_delete_stub
	.type	operator_delete_stub,@function
operator_delete_stub:                   # @operator_delete_stub
.Lfunc_begin0:
	.functype	operator_delete_stub () -> ()
# %bb.0:
	.file	1 "/vtest" "d.cpp"
	.loc	1 4 41 prologue_end             # d.cpp:4:41
	return
	end_function
.Ltmp0:
.Lfunc_end0:
                                        # -- End function
	.section	.text._ZdlPv,"",@
	.globl	_ZdlPv                          # -- Begin function _ZdlPv
	.type	_ZdlPv,@function
_ZdlPv:                                 # @_ZdlPv
.Lfunc_begin1:
	.loc	1 5 0                           # d.cpp:5:0
	.functype	_ZdlPv (i32) -> ()
	.local  	i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	1
	local.get	1
	local.get	0
	i32.store	12
.Ltmp1:
	.loc	1 5 40 prologue_end             # d.cpp:5:40
	return
	end_function
.Ltmp2:
.Lfunc_end1:
                                        # -- End function
	.section	.text._ZdlPvm,"",@
	.globl	_ZdlPvm                         # -- Begin function _ZdlPvm
	.type	_ZdlPvm,@function
_ZdlPvm:                                # @_ZdlPvm
.Lfunc_begin2:
	.loc	1 6 0                           # d.cpp:6:0
	.functype	_ZdlPvm (i32, i32) -> ()
	.local  	i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	2
	local.get	2
	local.get	0
	i32.store	12
	local.get	2
	local.get	1
	i32.store	8
.Ltmp3:
	.loc	1 6 55 prologue_end             # d.cpp:6:55
	return
	end_function
.Ltmp4:
.Lfunc_end2:
                                        # -- End function
	.section	.text.cxx_run,"",@
	.hidden	cxx_run                         # -- Begin function cxx_run
	.globl	cxx_run
	.type	cxx_run,@function
cxx_run:                                # @cxx_run
.Lfunc_begin3:
	.loc	1 7 0                           # d.cpp:7:0
	.functype	cxx_run (i32) -> (i32)
	.local  	i32, i32, i32, i32, i32, i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	1
	local.get	1
	global.set	__stack_pointer
	local.get	1
	local.get	0
	i32.store	12
.Ltmp5:
	.loc	1 7 35 prologue_end             # d.cpp:7:35
	local.get	1
	i32.const	8
	i32.add 
	call	_ZN1VC2Ev
	drop
	.loc	1 7 59 is_stmt 0                # d.cpp:7:59
	local.get	1
	i32.load	12
	.loc	1 7 45                          # d.cpp:7:45
	call	_Z13shared_inlinei
	local.set	2
# %bb.1:
	.loc	1 7 71                          # d.cpp:7:71
	local.get	1
	i32.load	12
	.loc	1 7 64                          # d.cpp:7:64
	call	_Z6from_ci
	local.set	3
# %bb.2:
	.loc	1 7 62                          # d.cpp:7:62
	local.get	2
	local.get	3
	i32.add 
	local.set	4
	.loc	1 7 78                          # d.cpp:7:78
	local.get	1
	i32.const	8
	i32.add 
	call	_ZN1V1fEv
	local.set	5
# %bb.3:
	.loc	1 7 74                          # d.cpp:7:74
	local.get	4
	local.get	5
	i32.add 
	local.set	6
	.loc	1 7 83                          # d.cpp:7:83
	local.get	1
	i32.const	8
	i32.add 
	call	_ZN1VD2Ev
	drop
	local.get	1
	i32.const	16
	i32.add 
	global.set	__stack_pointer
	local.get	6
	return
	end_function
.Ltmp6:
.Lfunc_end3:
                                        # -- End function
	.section	.text._ZN1VC2Ev,"G",@,_ZN1VC2Ev,comdat
	.hidden	_ZN1VC2Ev                       # -- Begin function _ZN1VC2Ev
	.weak	_ZN1VC2Ev
	.type	_ZN1VC2Ev,@function
_ZN1VC2Ev:                              # @_ZN1VC2Ev
.Lfunc_begin4:
	.loc	1 2 0 is_stmt 1                 # d.cpp:2:0
	.functype	_ZN1VC2Ev (i32) -> (i32)
	.local  	i32, i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	1
	local.get	1
	local.get	0
	i32.store	12
	local.get	1
	i32.load	12
	local.set	2
.Ltmp7:
	.loc	1 2 8 prologue_end              # d.cpp:2:8
	local.get	2
	i32.const	_ZTV1V
	i32.const	8
	i32.add 
	i32.store	0
	local.get	2
	return
	end_function
.Ltmp8:
.Lfunc_end4:
                                        # -- End function
	.section	.text._Z13shared_inlinei,"G",@,_Z13shared_inlinei,comdat
	.hidden	_Z13shared_inlinei              # -- Begin function _Z13shared_inlinei
	.weak	_Z13shared_inlinei
	.type	_Z13shared_inlinei,@function
_Z13shared_inlinei:                     # @_Z13shared_inlinei
.Lfunc_begin5:
	.loc	1 1 0                           # d.cpp:1:0
	.functype	_Z13shared_inlinei (i32) -> (i32)
	.local  	i32, i32, i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	1
	local.get	1
	local.get	0
	i32.store	12
.Ltmp9:
	.loc	1 1 60 prologue_end             # d.cpp:1:60
	local.get	1
	i32.load	12
	local.set	2
	.loc	1 1 64 is_stmt 0                # d.cpp:1:64
	i32.const	0
	i32.load	_ZZ13shared_inlineiE5calls
	i32.const	1
	i32.add 
	local.set	3
	i32.const	0
	local.get	3
	i32.store	_ZZ13shared_inlineiE5calls
	.loc	1 1 62                          # d.cpp:1:62
	local.get	2
	local.get	3
	i32.add 
	.loc	1 1 53                          # d.cpp:1:53
	return
	end_function
.Ltmp10:
.Lfunc_end5:
                                        # -- End function
	.section	.text._ZN1V1fEv,"G",@,_ZN1V1fEv,comdat
	.hidden	_ZN1V1fEv                       # -- Begin function _ZN1V1fEv
	.weak	_ZN1V1fEv
	.type	_ZN1V1fEv,@function
_ZN1V1fEv:                              # @_ZN1V1fEv
.Lfunc_begin6:
	.loc	1 2 0 is_stmt 1                 # d.cpp:2:0
	.functype	_ZN1V1fEv (i32) -> (i32)
	.local  	i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	1
	local.get	1
	local.get	0
	i32.store	12
.Ltmp11:
	.loc	1 2 30 prologue_end             # d.cpp:2:30
	i32.const	3
	return
	end_function
.Ltmp12:
.Lfunc_end6:
                                        # -- End function
	.section	.text._ZN1VD2Ev,"G",@,_ZN1VD2Ev,comdat
	.hidden	_ZN1VD2Ev                       # -- Begin function _ZN1VD2Ev
	.weak	_ZN1VD2Ev
	.type	_ZN1VD2Ev,@function
_ZN1VD2Ev:                              # @_ZN1VD2Ev
.Lfunc_begin7:
	.loc	1 2 0                           # d.cpp:2:0
	.functype	_ZN1VD2Ev (i32) -> (i32)
	.local  	i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	1
	local.get	1
	local.get	0
	i32.store	12
	local.get	1
	i32.load	12
.Ltmp13:
	.loc	1 2 56 prologue_end             # d.cpp:2:56
	return
	end_function
.Ltmp14:
.Lfunc_end7:
                                        # -- End function
	.section	.text._start,"",@
	.hidden	_start                          # -- Begin function _start
	.globl	_start
	.type	_start,@function
_start:                                 # @_start
.Lfunc_begin8:
	.functype	_start () -> ()
# %bb.0:
	.loc	1 8 28 prologue_end             # d.cpp:8:28
	i32.const	1
	call	cxx_run
	drop
	.loc	1 8 40 is_stmt 0                # d.cpp:8:40
	return
	end_function
.Ltmp15:
.Lfunc_end8:
                                        # -- End function
	.section	.text._ZN1VD0Ev,"G",@,_ZN1VD0Ev,comdat
	.hidden	_ZN1VD0Ev                       # -- Begin function _ZN1VD0Ev
	.weak	_ZN1VD0Ev
	.type	_ZN1VD0Ev,@function
_ZN1VD0Ev:                              # @_ZN1VD0Ev
.Lfunc_begin9:
	.loc	1 2 0 is_stmt 1                 # d.cpp:2:0
	.functype	_ZN1VD0Ev (i32) -> ()
	.local  	i32, i32
# %bb.0:
	global.get	__stack_pointer
	i32.const	16
	i32.sub 
	local.set	1
	local.get	1
	global.set	__stack_pointer
	local.get	1
	local.get	0
	i32.store	12
	local.get	1
	i32.load	12
	local.set	2
.Ltmp16:
	.loc	1 2 55 prologue_end             # d.cpp:2:55
	local.get	2
	call	_ZN1VD2Ev
	drop
	local.get	2
	i32.const	4
	call	_ZdlPvm
	.loc	1 2 56 is_stmt 0                # d.cpp:2:56
	local.get	1
	i32.const	16
	i32.add 
	global.set	__stack_pointer
	return
	end_function
.Ltmp17:
.Lfunc_end9:
                                        # -- End function
	.hidden	_ZTV1V                          # @_ZTV1V
	.type	_ZTV1V,@object
	.section	.rodata._ZTV1V,"G",@,_ZTV1V,comdat
	.weak	_ZTV1V
	.p2align	2, 0x0
_ZTV1V:
	.int32	0
	.int32	_ZTI1V
	.int32	_ZN1V1fEv
	.int32	_ZN1VD2Ev
	.int32	_ZN1VD0Ev
	.size	_ZTV1V, 20

	.hidden	_ZTI1V                          # @_ZTI1V
	.type	_ZTI1V,@object
	.section	.rodata._ZTI1V,"G",@,_ZTI1V,comdat
	.weak	_ZTI1V
	.p2align	2, 0x0
_ZTI1V:
	.int32	_ZTVN10__cxxabiv117__class_type_infoE+8
	.int32	_ZTS1V
	.size	_ZTI1V, 8

	.hidden	_ZTS1V                          # @_ZTS1V
	.type	_ZTS1V,@object
	.section	.rodata._ZTS1V,"G",@,_ZTS1V,comdat
	.weak	_ZTS1V
_ZTS1V:
	.asciz	"1V"
	.size	_ZTS1V, 3

	.hidden	_ZZ13shared_inlineiE5calls      # @_ZZ13shared_inlineiE5calls
	.type	_ZZ13shared_inlineiE5calls,@object
	.section	.bss._ZZ13shared_inlineiE5calls,"G",@,_ZZ13shared_inlineiE5calls,comdat
	.weak	_ZZ13shared_inlineiE5calls
	.p2align	2, 0x0
_ZZ13shared_inlineiE5calls:
	.int32	0                               # 0x0
	.size	_ZZ13shared_inlineiE5calls, 4

	.file	2 "<stdin>"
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
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	3                               # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	4                               # Abbreviation Code
	.int8	5                               # DW_TAG_formal_parameter
	.int8	0                               # DW_CHILDREN_no
	.int8	2                               # DW_AT_location
	.int8	24                              # DW_FORM_exprloc
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	5                               # Abbreviation Code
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
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	6                               # Abbreviation Code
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
	.int8	7                               # Abbreviation Code
	.int8	52                              # DW_TAG_variable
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
	.int8	8                               # Abbreviation Code
	.int8	19                              # DW_TAG_structure_type
	.int8	1                               # DW_CHILDREN_yes
	.int8	29                              # DW_AT_containing_type
	.int8	19                              # DW_FORM_ref4
	.int8	54                              # DW_AT_calling_convention
	.int8	11                              # DW_FORM_data1
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	11                              # DW_AT_byte_size
	.int8	11                              # DW_FORM_data1
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	9                               # Abbreviation Code
	.int8	13                              # DW_TAG_member
	.int8	0                               # DW_CHILDREN_no
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	56                              # DW_AT_data_member_location
	.int8	11                              # DW_FORM_data1
	.int8	52                              # DW_AT_artificial
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	10                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	76                              # DW_AT_virtuality
	.int8	11                              # DW_FORM_data1
	.int8	77                              # DW_AT_vtable_elem_location
	.int8	24                              # DW_FORM_exprloc
	.int8	60                              # DW_AT_declaration
	.int8	25                              # DW_FORM_flag_present
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	29                              # DW_AT_containing_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	11                              # Abbreviation Code
	.int8	5                               # DW_TAG_formal_parameter
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	52                              # DW_AT_artificial
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	12                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	76                              # DW_AT_virtuality
	.int8	11                              # DW_FORM_data1
	.int8	77                              # DW_AT_vtable_elem_location
	.int8	24                              # DW_FORM_exprloc
	.int8	60                              # DW_AT_declaration
	.int8	25                              # DW_FORM_flag_present
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	29                              # DW_AT_containing_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	13                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	60                              # DW_AT_declaration
	.int8	25                              # DW_FORM_flag_present
	.int8	52                              # DW_AT_artificial
	.int8	25                              # DW_FORM_flag_present
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	14                              # Abbreviation Code
	.int8	13                              # DW_TAG_member
	.int8	0                               # DW_CHILDREN_no
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	60                              # DW_AT_declaration
	.int8	25                              # DW_FORM_flag_present
	.int8	52                              # DW_AT_artificial
	.int8	25                              # DW_FORM_flag_present
	.int8	50                              # DW_AT_accessibility
	.int8	11                              # DW_FORM_data1
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	15                              # Abbreviation Code
	.int8	15                              # DW_TAG_pointer_type
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	16                              # Abbreviation Code
	.int8	15                              # DW_TAG_pointer_type
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	17                              # Abbreviation Code
	.int8	21                              # DW_TAG_subroutine_type
	.int8	0                               # DW_CHILDREN_no
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	18                              # Abbreviation Code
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
	.int8	19                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	100                             # DW_AT_object_pointer
	.int8	19                              # DW_FORM_ref4
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	71                              # DW_AT_specification
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	20                              # Abbreviation Code
	.int8	5                               # DW_TAG_formal_parameter
	.int8	0                               # DW_CHILDREN_no
	.int8	2                               # DW_AT_location
	.int8	24                              # DW_FORM_exprloc
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	52                              # DW_AT_artificial
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	21                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	3                               # DW_AT_name
	.int8	14                              # DW_FORM_strp
	.int8	58                              # DW_AT_decl_file
	.int8	11                              # DW_FORM_data1
	.int8	59                              # DW_AT_decl_line
	.int8	11                              # DW_FORM_data1
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	63                              # DW_AT_external
	.int8	25                              # DW_FORM_flag_present
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	22                              # Abbreviation Code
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
	.int8	23                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	100                             # DW_AT_object_pointer
	.int8	19                              # DW_FORM_ref4
	.int8	71                              # DW_AT_specification
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	24                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	100                             # DW_AT_object_pointer
	.int8	19                              # DW_FORM_ref4
	.int8	73                              # DW_AT_type
	.int8	19                              # DW_FORM_ref4
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	71                              # DW_AT_specification
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	25                              # Abbreviation Code
	.int8	46                              # DW_TAG_subprogram
	.int8	1                               # DW_CHILDREN_yes
	.int8	17                              # DW_AT_low_pc
	.int8	1                               # DW_FORM_addr
	.int8	18                              # DW_AT_high_pc
	.int8	6                               # DW_FORM_data4
	.int8	64                              # DW_AT_frame_base
	.int8	24                              # DW_FORM_exprloc
	.int8	100                             # DW_AT_object_pointer
	.int8	19                              # DW_FORM_ref4
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	71                              # DW_AT_specification
	.int8	19                              # DW_FORM_ref4
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	26                              # Abbreviation Code
	.int8	52                              # DW_TAG_variable
	.int8	0                               # DW_CHILDREN_no
	.int8	71                              # DW_AT_specification
	.int8	19                              # DW_FORM_ref4
	.ascii	"\210\001"                      # DW_AT_alignment
	.int8	15                              # DW_FORM_udata
	.int8	2                               # DW_AT_location
	.int8	24                              # DW_FORM_exprloc
	.int8	110                             # DW_AT_linkage_name
	.int8	14                              # DW_FORM_strp
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	27                              # Abbreviation Code
	.int8	15                              # DW_TAG_pointer_type
	.int8	0                               # DW_CHILDREN_no
	.int8	0                               # EOM(1)
	.int8	0                               # EOM(2)
	.int8	0                               # EOM(3)
	.section	.debug_info,"",@
.Lcu_begin0:
	.int32	.Ldebug_info_end0-.Ldebug_info_start0 # Length of Unit
.Ldebug_info_start0:
	.int16	4                               # DWARF version number
	.int32	.debug_abbrev0                  # Offset Into Abbrev. Section
	.int8	4                               # Address Size (in bytes)
	.int8	1                               # Abbrev [1] 0xb:0x24c DW_TAG_compile_unit
	.int32	.Linfo_string0                  # DW_AT_producer
	.int16	33                              # DW_AT_language
	.int32	.Linfo_string1                  # DW_AT_name
	.int32	.Lline_table_start0             # DW_AT_stmt_list
	.int32	.Linfo_string2                  # DW_AT_comp_dir
	.int32	0                               # DW_AT_low_pc
	.int32	.Ldebug_ranges0                 # DW_AT_ranges
	.int8	2                               # Abbrev [2] 0x26:0x17 DW_TAG_subprogram
	.int32	.Lfunc_begin0                   # DW_AT_low_pc
	.int32	.Lfunc_end0-.Lfunc_begin0       # DW_AT_high_pc
	.int8	7                               # DW_AT_frame_base
	.int8	237
	.int8	3
	.int32	__stack_pointer
	.int8	159
	.int32	.Linfo_string15                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	4                               # DW_AT_decl_line
                                        # DW_AT_external
	.int8	3                               # Abbrev [3] 0x3d:0x23 DW_TAG_subprogram
	.int32	.Lfunc_begin1                   # DW_AT_low_pc
	.int32	.Lfunc_end1-.Lfunc_begin1       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	.Linfo_string16                 # DW_AT_linkage_name
	.int32	.Linfo_string17                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	5                               # DW_AT_decl_line
                                        # DW_AT_external
	.int8	4                               # Abbrev [4] 0x55:0xa DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int8	1                               # DW_AT_decl_file
	.int8	5                               # DW_AT_decl_line
	.int32	585                             # DW_AT_type
	.int8	0                               # End Of Children Mark
	.int8	3                               # Abbrev [3] 0x60:0x2d DW_TAG_subprogram
	.int32	.Lfunc_begin2                   # DW_AT_low_pc
	.int32	.Lfunc_end2-.Lfunc_begin2       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	2
	.int8	159
	.int32	.Linfo_string18                 # DW_AT_linkage_name
	.int32	.Linfo_string17                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	6                               # DW_AT_decl_line
                                        # DW_AT_external
	.int8	4                               # Abbrev [4] 0x78:0xa DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int8	1                               # DW_AT_decl_file
	.int8	6                               # DW_AT_decl_line
	.int32	585                             # DW_AT_type
	.int8	4                               # Abbrev [4] 0x82:0xa DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	8
	.int8	1                               # DW_AT_decl_file
	.int8	6                               # DW_AT_decl_line
	.int32	591                             # DW_AT_type
	.int8	0                               # End Of Children Mark
	.int8	5                               # Abbrev [5] 0x8d:0x35 DW_TAG_subprogram
	.int32	.Lfunc_begin3                   # DW_AT_low_pc
	.int32	.Lfunc_end3-.Lfunc_begin3       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	.Linfo_string19                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	7                               # DW_AT_decl_line
	.int32	316                             # DW_AT_type
                                        # DW_AT_external
	.int8	6                               # Abbrev [6] 0xa5:0xe DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string27                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	7                               # DW_AT_decl_line
	.int32	316                             # DW_AT_type
	.int8	7                               # Abbrev [7] 0xb3:0xe DW_TAG_variable
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	8
	.int32	.Linfo_string28                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	7                               # DW_AT_decl_line
	.int32	194                             # DW_AT_type
	.int8	0                               # End Of Children Mark
	.int8	8                               # Abbrev [8] 0xc2:0x67 DW_TAG_structure_type
	.int32	194                             # DW_AT_containing_type
	.int8	4                               # DW_AT_calling_convention
	.int32	.Linfo_string10                 # DW_AT_name
	.int8	4                               # DW_AT_byte_size
	.int8	1                               # DW_AT_decl_file
	.int8	2                               # DW_AT_decl_line
	.int8	9                               # Abbrev [9] 0xcf:0xa DW_TAG_member
	.int32	.Linfo_string3                  # DW_AT_name
	.int32	297                             # DW_AT_type
	.int8	0                               # DW_AT_data_member_location
                                        # DW_AT_artificial
	.int8	10                              # Abbrev [10] 0xd9:0x1d DW_TAG_subprogram
	.int32	.Linfo_string6                  # DW_AT_linkage_name
	.int32	.Linfo_string7                  # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	2                               # DW_AT_decl_line
	.int32	316                             # DW_AT_type
	.int8	1                               # DW_AT_virtuality
	.int8	2                               # DW_AT_vtable_elem_location
	.int8	16
	.int8	0
                                        # DW_AT_declaration
                                        # DW_AT_external
	.int32	194                             # DW_AT_containing_type
	.int8	11                              # Abbrev [11] 0xf0:0x5 DW_TAG_formal_parameter
	.int32	323                             # DW_AT_type
                                        # DW_AT_artificial
	.int8	0                               # End Of Children Mark
	.int8	12                              # Abbrev [12] 0xf6:0x19 DW_TAG_subprogram
	.int32	.Linfo_string8                  # DW_AT_linkage_name
	.int32	.Linfo_string9                  # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	2                               # DW_AT_decl_line
	.int8	1                               # DW_AT_virtuality
	.int8	2                               # DW_AT_vtable_elem_location
	.int8	16
	.int8	0
                                        # DW_AT_declaration
                                        # DW_AT_external
	.int32	194                             # DW_AT_containing_type
	.int8	11                              # Abbrev [11] 0x109:0x5 DW_TAG_formal_parameter
	.int32	323                             # DW_AT_type
                                        # DW_AT_artificial
	.int8	0                               # End Of Children Mark
	.int8	13                              # Abbrev [13] 0x10f:0xf DW_TAG_subprogram
	.int32	.Linfo_string11                 # DW_AT_linkage_name
	.int32	.Linfo_string10                 # DW_AT_name
                                        # DW_AT_declaration
                                        # DW_AT_artificial
                                        # DW_AT_external
	.int8	11                              # Abbrev [11] 0x118:0x5 DW_TAG_formal_parameter
	.int32	323                             # DW_AT_type
                                        # DW_AT_artificial
	.int8	0                               # End Of Children Mark
	.int8	14                              # Abbrev [14] 0x11e:0xa DW_TAG_member
	.int32	.Linfo_string12                 # DW_AT_name
	.int32	585                             # DW_AT_type
                                        # DW_AT_external
                                        # DW_AT_declaration
                                        # DW_AT_artificial
	.int8	3                               # DW_AT_accessibility
                                        # DW_ACCESS_private
	.int8	0                               # End Of Children Mark
	.int8	15                              # Abbrev [15] 0x129:0x5 DW_TAG_pointer_type
	.int32	302                             # DW_AT_type
	.int8	16                              # Abbrev [16] 0x12e:0x9 DW_TAG_pointer_type
	.int32	311                             # DW_AT_type
	.int32	.Linfo_string5                  # DW_AT_name
	.int8	17                              # Abbrev [17] 0x137:0x5 DW_TAG_subroutine_type
	.int32	316                             # DW_AT_type
	.int8	18                              # Abbrev [18] 0x13c:0x7 DW_TAG_base_type
	.int32	.Linfo_string4                  # DW_AT_name
	.int8	5                               # DW_AT_encoding
	.int8	4                               # DW_AT_byte_size
	.int8	15                              # Abbrev [15] 0x143:0x5 DW_TAG_pointer_type
	.int32	194                             # DW_AT_type
	.int8	19                              # Abbrev [19] 0x148:0x29 DW_TAG_subprogram
	.int32	.Lfunc_begin4                   # DW_AT_low_pc
	.int32	.Lfunc_end4-.Lfunc_begin4       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	356                             # DW_AT_object_pointer
	.int8	1                               # DW_AT_decl_file
	.int8	2                               # DW_AT_decl_line
	.int32	.Linfo_string20                 # DW_AT_linkage_name
	.int32	271                             # DW_AT_specification
	.int8	20                              # Abbrev [20] 0x164:0xc DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string29                 # DW_AT_name
	.int32	586                             # DW_AT_type
                                        # DW_AT_artificial
	.int8	0                               # End Of Children Mark
	.int8	21                              # Abbrev [21] 0x171:0x3c DW_TAG_subprogram
	.int32	.Lfunc_begin5                   # DW_AT_low_pc
	.int32	.Lfunc_end5-.Lfunc_begin5       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	.Linfo_string21                 # DW_AT_linkage_name
	.int32	.Linfo_string22                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	1                               # DW_AT_decl_line
	.int32	316                             # DW_AT_type
                                        # DW_AT_external
	.int8	6                               # Abbrev [6] 0x18d:0xe DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string27                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	1                               # DW_AT_decl_line
	.int32	316                             # DW_AT_type
	.int8	22                              # Abbrev [22] 0x19b:0x11 DW_TAG_variable
	.int32	.Linfo_string14                 # DW_AT_name
	.int32	316                             # DW_AT_type
                                        # DW_AT_external
	.int8	1                               # DW_AT_decl_file
	.int8	1                               # DW_AT_decl_line
	.int8	5                               # DW_AT_location
	.int8	3
	.int32	_ZZ13shared_inlineiE5calls
	.int8	0                               # End Of Children Mark
	.int8	23                              # Abbrev [23] 0x1ad:0x23 DW_TAG_subprogram
	.int32	.Lfunc_begin6                   # DW_AT_low_pc
	.int32	.Lfunc_end6-.Lfunc_begin6       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	451                             # DW_AT_object_pointer
	.int32	217                             # DW_AT_specification
	.int8	20                              # Abbrev [20] 0x1c3:0xc DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string29                 # DW_AT_name
	.int32	586                             # DW_AT_type
                                        # DW_AT_artificial
	.int8	0                               # End Of Children Mark
	.int8	24                              # Abbrev [24] 0x1d0:0x2b DW_TAG_subprogram
	.int32	.Lfunc_begin7                   # DW_AT_low_pc
	.int32	.Lfunc_end7-.Lfunc_begin7       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	494                             # DW_AT_object_pointer
	.int32	586                             # DW_AT_type
	.int32	.Linfo_string23                 # DW_AT_linkage_name
	.int32	246                             # DW_AT_specification
	.int8	20                              # Abbrev [20] 0x1ee:0xc DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string29                 # DW_AT_name
	.int32	586                             # DW_AT_type
                                        # DW_AT_artificial
	.int8	0                               # End Of Children Mark
	.int8	2                               # Abbrev [2] 0x1fb:0x17 DW_TAG_subprogram
	.int32	.Lfunc_begin8                   # DW_AT_low_pc
	.int32	.Lfunc_end8-.Lfunc_begin8       # DW_AT_high_pc
	.int8	7                               # DW_AT_frame_base
	.int8	237
	.int8	3
	.int32	__stack_pointer
	.int8	159
	.int32	.Linfo_string24                 # DW_AT_name
	.int8	1                               # DW_AT_decl_file
	.int8	8                               # DW_AT_decl_line
                                        # DW_AT_external
	.int8	25                              # Abbrev [25] 0x212:0x27 DW_TAG_subprogram
	.int32	.Lfunc_begin9                   # DW_AT_low_pc
	.int32	.Lfunc_end9-.Lfunc_begin9       # DW_AT_high_pc
	.int8	4                               # DW_AT_frame_base
	.int8	237
	.int8	0
	.int8	1
	.int8	159
	.int32	556                             # DW_AT_object_pointer
	.int32	.Linfo_string25                 # DW_AT_linkage_name
	.int32	246                             # DW_AT_specification
	.int8	20                              # Abbrev [20] 0x22c:0xc DW_TAG_formal_parameter
	.int8	2                               # DW_AT_location
	.int8	145
	.int8	12
	.int32	.Linfo_string29                 # DW_AT_name
	.int32	586                             # DW_AT_type
                                        # DW_AT_artificial
	.int8	0                               # End Of Children Mark
	.int8	26                              # Abbrev [26] 0x239:0x10 DW_TAG_variable
	.int32	286                             # DW_AT_specification
	.int8	4                               # DW_AT_alignment
	.int8	5                               # DW_AT_location
	.int8	3
	.int32	_ZTV1V
	.int32	.Linfo_string13                 # DW_AT_linkage_name
	.int8	27                              # Abbrev [27] 0x249:0x1 DW_TAG_pointer_type
	.int8	15                              # Abbrev [15] 0x24a:0x5 DW_TAG_pointer_type
	.int32	194                             # DW_AT_type
	.int8	18                              # Abbrev [18] 0x24f:0x7 DW_TAG_base_type
	.int32	.Linfo_string26                 # DW_AT_name
	.int8	7                               # DW_AT_encoding
	.int8	4                               # DW_AT_byte_size
	.int8	0                               # End Of Children Mark
.Ldebug_info_end0:
	.section	.debug_ranges,"",@
.Ldebug_ranges0:
	.int32	.Lfunc_begin0
	.int32	.Lfunc_end0
	.int32	.Lfunc_begin1
	.int32	.Lfunc_end1
	.int32	.Lfunc_begin2
	.int32	.Lfunc_end2
	.int32	.Lfunc_begin3
	.int32	.Lfunc_end3
	.int32	.Lfunc_begin4
	.int32	.Lfunc_end4
	.int32	.Lfunc_begin5
	.int32	.Lfunc_end5
	.int32	.Lfunc_begin6
	.int32	.Lfunc_end6
	.int32	.Lfunc_begin7
	.int32	.Lfunc_end7
	.int32	.Lfunc_begin8
	.int32	.Lfunc_end8
	.int32	.Lfunc_begin9
	.int32	.Lfunc_end9
	.int32	0
	.int32	0
	.section	.debug_str,"S",@
.Linfo_string0:
	.asciz	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)" # string offset=0 ; Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)
.Linfo_string1:
	.asciz	"d.cpp"                         # string offset=86 ; d.cpp
.Linfo_string2:
	.asciz	"/vtest"                        # string offset=92 ; /vtest
.Linfo_string3:
	.asciz	"_vptr$V"                       # string offset=99 ; _vptr$V
.Linfo_string4:
	.asciz	"int"                           # string offset=107 ; int
.Linfo_string5:
	.asciz	"__vtbl_ptr_type"               # string offset=111 ; __vtbl_ptr_type
.Linfo_string6:
	.asciz	"_ZN1V1fEv"                     # string offset=127 ; _ZN1V1fEv
.Linfo_string7:
	.asciz	"f"                             # string offset=137 ; f
.Linfo_string8:
	.asciz	"_ZN1VD4Ev"                     # string offset=139 ; _ZN1VD4Ev
.Linfo_string9:
	.asciz	"~V"                            # string offset=149 ; ~V
.Linfo_string10:
	.asciz	"V"                             # string offset=152 ; V
.Linfo_string11:
	.asciz	"_ZN1VC4Ev"                     # string offset=154 ; _ZN1VC4Ev
.Linfo_string12:
	.asciz	"__clang_vtable"                # string offset=164 ; __clang_vtable
.Linfo_string13:
	.asciz	"_ZTV1V"                        # string offset=179 ; _ZTV1V
.Linfo_string14:
	.asciz	"calls"                         # string offset=186 ; calls
.Linfo_string15:
	.asciz	"operator_delete_stub"          # string offset=192 ; operator_delete_stub
.Linfo_string16:
	.asciz	"_ZdlPv"                        # string offset=213 ; _ZdlPv
.Linfo_string17:
	.asciz	"operator delete"               # string offset=220 ; operator delete
.Linfo_string18:
	.asciz	"_ZdlPvm"                       # string offset=236 ; _ZdlPvm
.Linfo_string19:
	.asciz	"cxx_run"                       # string offset=244 ; cxx_run
.Linfo_string20:
	.asciz	"_ZN1VC2Ev"                     # string offset=252 ; _ZN1VC2Ev
.Linfo_string21:
	.asciz	"_Z13shared_inlinei"            # string offset=262 ; _Z13shared_inlinei
.Linfo_string22:
	.asciz	"shared_inline"                 # string offset=281 ; shared_inline
.Linfo_string23:
	.asciz	"_ZN1VD2Ev"                     # string offset=295 ; _ZN1VD2Ev
.Linfo_string24:
	.asciz	"_start"                        # string offset=305 ; _start
.Linfo_string25:
	.asciz	"_ZN1VD0Ev"                     # string offset=312 ; _ZN1VD0Ev
.Linfo_string26:
	.asciz	"unsigned long"                 # string offset=322 ; unsigned long
.Linfo_string27:
	.asciz	"x"                             # string offset=336 ; x
.Linfo_string28:
	.asciz	"v"                             # string offset=338 ; v
.Linfo_string29:
	.asciz	"this"                          # string offset=340 ; this
	.ident	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.no_dead_strip	__indirect_function_table
	.size	_ZTVN10__cxxabiv117__class_type_infoE, 0
	.section	.custom_section.producers,"",@
	.int8	2
	.int8	8
	.ascii	"language"
	.int8	1
	.int8	14
	.ascii	"C_plus_plus_14"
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
	.int8	8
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
	.section	.debug_str,"S",@
	.section	.debug_line,"",@
.Lline_table_start0:
