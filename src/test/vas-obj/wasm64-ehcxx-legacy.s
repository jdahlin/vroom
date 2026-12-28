# vas-obj-flags: -Wa,--no-type-check -mexception-handling
	.file	"ehcxx.cpp"
	.globaltype	__stack_pointer, i64
	.tagtype	__cpp_exception i64
	.functype	_Z7countedi (i32) -> (i32)
	.functype	_Z9may_throwi (i32) -> ()
	.functype	__gxx_wasm_personality_v0 (i64) -> (i32)
	.functype	__cxa_begin_catch (i64) -> (i64)
	.functype	__cxa_end_catch () -> ()
	.functype	_Unwind_CallPersonality (i64) -> (i32)
	.section	.text._Z7countedi,"",@
	.hidden	_Z7countedi                     # -- Begin function _Z7countedi
	.globl	_Z7countedi
	.type	_Z7countedi,@function
_Z7countedi:                            # @_Z7countedi
.Lfunc_begin0:
	.functype	_Z7countedi (i32) -> (i32)
	.local  	i64, i64
# %bb.0:
	global.get	__stack_pointer
	local.set	1
	try     	
.Ltmp0:                                 # EH_LABEL
	local.get	0
	call	_Z9may_throwi
.Ltmp1:                                 # EH_LABEL
	i32.const	1
	local.set	0
.LBB0_1:
.Ltmp2:                                 # EH_LABEL
	catch   	__cpp_exception                 # catch0:
	local.set	2
	local.get	1
	global.set	__stack_pointer
	i64.const	8
	i64.const	GCC_except_table0
	i64.store	__wasm_lpad_context
	i64.const	0
	i32.const	0
	i32.store	__wasm_lpad_context
	local.get	2
	call	_Unwind_CallPersonality
	drop
	i64.const	16
	i32.load	__wasm_lpad_context
	local.set	0
	local.get	2
	call	__cxa_begin_catch
	local.set	1
	block   	
	local.get	0
	i32.const	2
	i32.ne  
	br_if   	0                               # 0: down to label1
# %bb.2:
	local.get	1
	i32.load	0
	local.set	0
	call	__cxa_end_catch
	local.get	0
	i32.const	1
	i32.add 
	local.set	0
	br      	1                               # 1: down to label0
.LBB0_3:
	end_block                               # label1:
	call	__cxa_end_catch
	i32.const	-1
	local.set	0
.LBB0_4:
	end_try                                 # label0:
	local.get	0
                                        # fallthrough-return
	end_function
.Lfunc_end0:
	.section	.rodata.gcc_except_table,"",@
	.p2align	2, 0x0
GCC_except_table0:
.Lexception0:
	.int8	255                             # @LPStart Encoding = omit
	.int8	0                               # @TType Encoding = absptr
	.uleb128 .Lttbase0-.Lttbaseref0
.Lttbaseref0:
	.int8	1                               # Call site Encoding = uleb128
	.uleb128 .Lcst_end0-.Lcst_begin0
.Lcst_begin0:
	.int8	0                               # >> Call Site 0 <<
                                        #   On exception at call site 0
	.int8	3                               #   Action: 2
.Lcst_end0:
	.int8	1                               # >> Action Record 1 <<
                                        #   Catch TypeInfo 1
	.int8	0                               #   No further actions
	.int8	2                               # >> Action Record 2 <<
                                        #   Catch TypeInfo 2
	.int8	125                             #   Continue to action 1
	.p2align	2, 0x0
                                        # >> Catch TypeInfos <<
	.int64	_ZTIi                           # TypeInfo 2
	.int64	0                               # TypeInfo 1
.Lttbase0:
	.p2align	2, 0x0
.LGCC_except_table_end0:
	.size	GCC_except_table0, .LGCC_except_table_end0-GCC_except_table0
                                        # -- End function
	.ident	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.no_dead_strip	__indirect_function_table
	.size	_ZTIi, 8
	.size	__wasm_lpad_context, 24
	.section	.custom_section.producers,"",@
	.int8	1
	.int8	12
	.ascii	"processed-by"
	.int8	1
	.int8	12
	.ascii	"Ubuntu clang"
	.int8	64
	.ascii	"23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.section	.rodata.gcc_except_table,"",@
	.section	.custom_section.target_features,"",@
	.int8	11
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
	.int8	18
	.ascii	"exception-handling"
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
	.int8	45
	.int8	10
	.ascii	"shared-mem"
	.int8	43
	.int8	8
	.ascii	"memory64"
	.section	.rodata.gcc_except_table,"",@
