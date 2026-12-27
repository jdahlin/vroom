# vas-obj-flags: -Wa,--no-type-check
	.file	"d.cpp"
	.functype	operator_delete_stub () -> ()
	.functype	_ZdlPv (i64) -> ()
	.functype	_ZdlPvm (i64, i64) -> ()
	.functype	cxx_run (i32) -> (i32)
	.functype	__gxx_personality_v0 (i64) -> (i32)
	.functype	_Z6from_ci (i32) -> (i32)
	.functype	_start () -> ()
	.section	.text.operator_delete_stub,"",@
	.hidden	operator_delete_stub            # -- Begin function operator_delete_stub
	.globl	operator_delete_stub
	.type	operator_delete_stub,@function
operator_delete_stub:                   # @operator_delete_stub
	.functype	operator_delete_stub () -> ()
# %bb.0:
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text._ZdlPv,"",@
	.globl	_ZdlPv                          # -- Begin function _ZdlPv
	.type	_ZdlPv,@function
_ZdlPv:                                 # @_ZdlPv
	.functype	_ZdlPv (i64) -> ()
# %bb.0:
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text._ZdlPvm,"",@
	.globl	_ZdlPvm                         # -- Begin function _ZdlPvm
	.type	_ZdlPvm,@function
_ZdlPvm:                                # @_ZdlPvm
	.functype	_ZdlPvm (i64, i64) -> ()
# %bb.0:
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.cxx_run,"",@
	.hidden	cxx_run                         # -- Begin function cxx_run
	.globl	cxx_run
	.type	cxx_run,@function
cxx_run:                                # @cxx_run
	.functype	cxx_run (i32) -> (i32)
	.local  	i32
# %bb.0:
	i64.const	0
	i64.const	0
	i32.load	_ZZ13shared_inlineiE5calls
	i32.const	1
	i32.add 
	local.tee	1
	i32.store	_ZZ13shared_inlineiE5calls
	local.get	0
	local.get	1
	i32.add 
	local.get	0
	call	_Z6from_ci
	i32.add 
	i32.const	3
	i32.add 
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text._start,"",@
	.hidden	_start                          # -- Begin function _start
	.globl	_start
	.type	_start,@function
_start:                                 # @_start
	.functype	_start () -> ()
# %bb.0:
	i64.const	0
	i64.const	0
	i32.load	_ZZ13shared_inlineiE5calls
	i32.const	1
	i32.add 
	i32.store	_ZZ13shared_inlineiE5calls
	i32.const	1
	call	_Z6from_ci
	drop
                                        # fallthrough-return
	end_function
                                        # -- End function
	.hidden	_ZZ13shared_inlineiE5calls      # @_ZZ13shared_inlineiE5calls
	.type	_ZZ13shared_inlineiE5calls,@object
	.section	.bss._ZZ13shared_inlineiE5calls,"G",@,_ZZ13shared_inlineiE5calls,comdat
	.weak	_ZZ13shared_inlineiE5calls
	.p2align	2, 0x0
_ZZ13shared_inlineiE5calls:
	.int32	0                               # 0x0
	.size	_ZZ13shared_inlineiE5calls, 4

	.ident	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.no_dead_strip	__indirect_function_table
	.section	.custom_section.producers,"",@
	.int8	1
	.int8	12
	.ascii	"processed-by"
	.int8	1
	.int8	12
	.ascii	"Ubuntu clang"
	.int8	64
	.ascii	"23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.section	.bss._ZZ13shared_inlineiE5calls,"G",@,_ZZ13shared_inlineiE5calls,comdat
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
	.section	.bss._ZZ13shared_inlineiE5calls,"G",@,_ZZ13shared_inlineiE5calls,comdat
