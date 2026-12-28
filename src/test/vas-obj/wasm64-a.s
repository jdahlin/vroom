# vas-obj-flags: -Wa,--no-type-check
	.file	"a.c"
	.tabletype	__indirect_function_table, funcref
	.globaltype	__stack_pointer, i64
	.functype	weak_default () -> (i32)
	.functype	pick (i32) -> (i64)
	.functype	add (i32, i32) -> (i32)
	.functype	sub (i32, i32) -> (i32)
	.functype	init () -> ()
	.functype	init_early () -> ()
	.functype	run (i32) -> (i32)
	.export_name	run, "run"
	.functype	msg () -> (i64)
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
	return
	end_function
                                        # -- End function
	.section	.text.pick,"",@
	.hidden	pick                            # -- Begin function pick
	.globl	pick
	.type	pick,@function
pick:                                   # @pick
	.functype	pick (i32) -> (i64)
	.local  	i64, i32
# %bb.0:
	global.get	__stack_pointer
	i64.const	16
	i64.sub 
	local.set	1
	local.get	1
	local.get	0
	i32.store	12
	local.get	1
	i32.load	12
	local.set	2
	i64.const	add
	i64.const	sub
	local.get	2
	i64.select
	return
	end_function
                                        # -- End function
	.section	.text.sub,"",@
	.type	sub,@function                   # -- Begin function sub
sub:                                    # @sub
	.functype	sub (i32, i32) -> (i32)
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
	local.get	2
	i32.load	12
	local.get	2
	i32.load	8
	i32.sub 
	return
	end_function
                                        # -- End function
	.section	.text.init,"",@
	.type	init,@function                  # -- Begin function init
init:                                   # @init
	.functype	init () -> ()
	.local  	i32
# %bb.0:
	i64.const	0
	i32.load	counter
	i32.const	100
	i32.add 
	local.set	0
	i64.const	0
	local.get	0
	i32.store	counter
	return
	end_function
                                        # -- End function
	.section	.text.init_early,"",@
	.type	init_early,@function            # -- Begin function init_early
init_early:                             # @init_early
	.functype	init_early () -> ()
	.local  	i32
# %bb.0:
	i32.const	5
	local.set	0
	i64.const	0
	local.get	0
	i32.store	counter
	return
	end_function
                                        # -- End function
	.section	.text.run,"R",@
	.hidden	run                             # -- Begin function run
	.globl	run
	.type	run,@function
run:                                    # @run
	.functype	run (i32) -> (i32)
	.local  	i64, i32, i64, i32, i64, i32
# %bb.0:
	global.get	__stack_pointer
	i64.const	32
	i64.sub 
	local.set	1
	local.get	1
	global.set	__stack_pointer
	local.get	1
	local.get	0
	i32.store	28
	local.get	1
	i32.load	28
	local.set	2
	i64.const	0
	local.get	2
	i32.store	zeros+12
	local.get	1
	call	msg
	i64.store	16
	i32.const	1
	call	pick
	local.set	3
	local.get	1
	i32.load	28
	i64.const	0
	i32.load	table+8
	local.get	3
	call_indirect	 __indirect_function_table, (i32, i32) -> (i32)
	local.set	4
	i32.const	0
	call	pick
	local.set	5
	local.get	1
	local.get	4
	local.get	1
	i32.load	28
	i32.const	1
	local.get	5
	call_indirect	 __indirect_function_table, (i32, i32) -> (i32)
	i32.add 
	i64.const	0
	i32.load	zeros+12
	i32.add 
	i64.const	0
	i32.load	counter
	i32.add 
	local.get	1
	i64.load	16
	i32.load8_s	0
	i32.add 
	call	weak_default
	i32.add 
	i32.store	12
	block   	
	i64.const	weak_undefined
	i64.const	0
	i64.ne  
	i32.const	1
	i32.and 
	i32.eqz
	br_if   	0                               # 0: down to label0
# %bb.1:
	local.get	1
	call	weak_undefined
	local.get	1
	i32.load	12
	i32.add 
	i32.store	12
.LBB5_2:
	end_block                               # label0:
	local.get	1
	i32.load	12
	local.set	6
	local.get	1
	i64.const	32
	i64.add 
	global.set	__stack_pointer
	local.get	6
	return
	end_function
                                        # -- End function
	.section	.text._start,"",@
	.hidden	_start                          # -- Begin function _start
	.globl	_start
	.type	_start,@function
_start:                                 # @_start
	.functype	_start () -> ()
# %bb.0:
	i32.const	1
	call	run
	drop
	return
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

	.type	zeros,@object                   # @zeros
	.section	.bss.zeros,"",@
	.p2align	4, 0x0
zeros:
	.skip	400
	.size	zeros, 400

	.section	.init_array.101,"",@
	.p2align	3, 0x0
	.int64	init_early
	.section	.init_array,"",@
	.p2align	3, 0x0
	.int64	init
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
	.section	.init_array,"",@
