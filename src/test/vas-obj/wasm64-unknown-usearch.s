# vas-obj-flags: -Wa,--no-type-check
	.file	"usearch.c"
	.functype	go () -> (i32)
	.export_name	go, "go"
	.functype	lib_twice () -> (i32)
	.functype	useimp (i32) -> (i32)
	.functype	imported (i32) -> (i32)
	.functype	_start () -> ()
	.section	.text.go,"R",@
	.hidden	go                              # -- Begin function go
	.globl	go
	.type	go,@function
go:                                     # @go
	.functype	go () -> (i32)
# %bb.0:
	call	lib_twice
	i32.const	1
	i32.add 
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.useimp,"",@
	.hidden	useimp                          # -- Begin function useimp
	.globl	useimp
	.type	useimp,@function
useimp:                                 # @useimp
	.functype	useimp (i32) -> (i32)
# %bb.0:
	local.get	0
	call	imported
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
	call	lib_twice
	drop
                                        # fallthrough-return
	end_function
                                        # -- End function
	.no_dead_strip	go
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
	.section	.text._start,"",@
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
	.section	.text._start,"",@
