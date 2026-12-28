# vas-obj-flags: -Wa,--no-type-check
	.file	"a.c"
	.functype	weak_default () -> (i32)
	.functype	pick (i32) -> (i32)
	.functype	add (i32, i32) -> (i32)
	.functype	sub (i32, i32) -> (i32)
	.functype	init () -> ()
	.functype	init_early () -> ()
	.functype	run (i32) -> (i32)
	.export_name	run, "run"
	.functype	msg () -> (i32)
	.functype	weak_undefined () -> (i32)
	.functype	_start () -> ()
	.section	.text.weak_default,"",@
	.hidden	weak_default                    # -- Begin function weak_default
	.weak	weak_default
	.type	weak_default,@function
weak_default:                           # @weak_default
	.functype	weak_default () -> (i32)
# %bb.0:
	i32.const	7
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.pick,"",@
	.hidden	pick                            # -- Begin function pick
	.globl	pick
	.type	pick,@function
pick:                                   # @pick
	.functype	pick (i32) -> (i32)
# %bb.0:
	i32.const	add
	i32.const	sub
	local.get	0
	i32.select
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.sub,"",@
	.type	sub,@function                   # -- Begin function sub
sub:                                    # @sub
	.functype	sub (i32, i32) -> (i32)
# %bb.0:
	local.get	0
	local.get	1
	i32.sub 
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.init,"",@
	.type	init,@function                  # -- Begin function init
init:                                   # @init
	.functype	init () -> ()
# %bb.0:
	i32.const	0
	i32.const	0
	i32.load	counter
	i32.const	100
	i32.add 
	i32.store	counter
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.init_early,"",@
	.type	init_early,@function            # -- Begin function init_early
init_early:                             # @init_early
	.functype	init_early () -> ()
# %bb.0:
	i32.const	0
	i32.const	5
	i32.store	counter
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.run,"R",@
	.hidden	run                             # -- Begin function run
	.globl	run
	.type	run,@function
run:                                    # @run
	.functype	run (i32) -> (i32)
	.local  	i32
# %bb.0:
	i32.const	0
	local.get	0
	i32.store	zeros.0
	call	msg
	local.set	1
	local.get	0
	local.get	0
	i32.const	0
	i32.load	table+8
	call	add
	i32.add 
	i32.const	0
	i32.load	zeros.0
	i32.add 
	i32.const	0
	i32.load	counter
	i32.add 
	local.get	1
	i32.load8_s	0
	i32.add 
	call	weak_default
	i32.add 
	i32.const	-1
	i32.add 
	local.set	0
	block   	
	i32.const	weak_undefined
	i32.eqz
	br_if   	0                               # 0: down to label0
# %bb.1:
	call	weak_undefined
	local.get	0
	i32.add 
	local.set	0
.LBB5_2:
	end_block                               # label0:
	local.get	0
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
	i32.const	0
	i32.const	1
	i32.store	zeros.0
	call	msg
	drop
	i32.const	1
	i32.const	0
	i32.load	table+8
	call	add
	drop
	call	weak_default
	drop
	block   	
	i32.const	weak_undefined
	i32.eqz
	br_if   	0                               # 0: down to label1
# %bb.1:
	call	weak_undefined
	drop
.LBB6_2:
	end_block                               # label1:
                                        # fallthrough-return
	end_function
                                        # -- End function
	.hidden	table                           # @table
	.type	table,@object
	.section	.data.table,"",@
	.globl	table
	.p2align	4, 0x0
table:
	.int32	1                               # 0x1
	.int32	2                               # 0x2
	.int32	3                               # 0x3
	.int32	4                               # 0x4
	.size	table, 16

	.type	zeros.0,@object                 # @zeros.0
	.section	.bss.zeros.0,"",@
	.p2align	2, 0x0
zeros.0:
	.int32	0                               # 0x0
	.size	zeros.0, 4

	.section	.init_array.101,"",@
	.p2align	2, 0x0
	.int32	init_early
	.section	.init_array,"",@
	.p2align	2, 0x0
	.int32	init
	.no_dead_strip	run
	.weak	weak_undefined
	.ident	"Ubuntu clang version 23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.no_dead_strip	__indirect_function_table
	.size	counter, 4
	.section	.custom_section.producers,"",@
	.int8	1
	.int8	12
	.ascii	"processed-by"
	.int8	1
	.int8	12
	.ascii	"Ubuntu clang"
	.int8	64
	.ascii	"23.1.8 (++20261215074230+8bd1f7f0e771-1~exp1~20261215074251.108)"
	.section	.init_array,"",@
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
	.section	.init_array,"",@
