	.file	"rt.c"
	.tabletype	__indirect_function_table, funcref
	.functype	t (i64) -> (i32)
	.section	.text.t,"",@
	.hidden	t                               # -- Begin function t
	.globl	t
	.type	t,@function
t:                                      # @t
	.functype	t (i64) -> (i32)
	.local  	funcref
# %bb.0:
	local.get	0
	i32.wrap_i64
	table.get	__indirect_function_table
	local.tee	1
	ref.test () -> ()
	i32.const	1
	i32.shl 
	local.get	1
	ref.test (i32, f64) -> (i32)
	i32.add 
                                        # fallthrough-return
	end_function
                                        # -- End function
	.ident	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.section	.custom_section.producers,"",@
	.int8	1
	.int8	12
	.ascii	"processed-by"
	.int8	1
	.int8	12
	.ascii	"Ubuntu clang"
	.int8	64
	.ascii	"23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.section	.text.t,"",@
	.section	.custom_section.target_features,"",@
	.int8	10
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
	.int8	2
	.ascii	"gc"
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
	.section	.text.t,"",@
