# vas-obj-flags: -Wa,--no-type-check -matomics -mbulk-memory
	.file	"tls.c"
	.globaltype	__tls_base, i64
	.globaltype	__stack_pointer, i64
	.functype	tls_run (i32) -> (i32)
	.export_name	tls_run, "tls_run"
	.functype	tls_addr () -> (i64)
	.export_name	tls_addr, "tls_addr"
	.functype	_start () -> ()
	.section	.text.tls_run,"R",@
	.hidden	tls_run                         # -- Begin function tls_run
	.globl	tls_run
	.type	tls_run,@function
tls_run:                                # @tls_run
	.functype	tls_run (i32) -> (i32)
	.local  	i64, i32, i64, i64, i64, i64, i64, i32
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
	i64.const	tl_b@TLSREL
	local.set	3
	global.get	__tls_base
	local.set	4
	local.get	4
	local.get	3
	i64.add 
	local.set	5
	local.get	5
	local.get	2
	local.get	5
	i32.load	0
	i32.add 
	i32.store	0
	local.get	4
	i64.const	tl_a@TLSREL
	i64.add 
	i64.load32_s	0
	local.set	6
	local.get	4
	i64.const	tl_c@TLSREL
	i64.add 
	local.set	7
	local.get	7
	local.get	6
	local.get	7
	i64.load	0
	i64.add 
	i64.store	0
	local.get	1
	i32.const	1
	i32.store	8
	local.get	1
	i32.load	8
	local.set	8
	local.get	1
	i64.const	0
	local.get	8
	i32.atomic.rmw.add	 shared_counter
	i32.store	4
	i64.const	tl_a@TLSREL
	global.get	__tls_base
	i64.add 
	i32.load	0
	i64.const	tl_b@TLSREL
	global.get	__tls_base
	i64.add 
	i32.load	0
	i32.add 
	i64.const	tl_c@TLSREL
	global.get	__tls_base
	i64.add 
	i64.load	0
	i32.wrap_i64
	i32.add 
	i64.const	0
	i32.load	plain
	i32.add 
	return
	end_function
                                        # -- End function
	.section	.text.tls_addr,"R",@
	.hidden	tls_addr                        # -- Begin function tls_addr
	.globl	tls_addr
	.type	tls_addr,@function
tls_addr:                               # @tls_addr
	.functype	tls_addr () -> (i64)
# %bb.0:
	i64.const	tl_b@TLSREL
	global.get	__tls_base
	i64.add 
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
	return
	end_function
                                        # -- End function
	.hidden	tl_a                            # @tl_a
	.type	tl_a,@object
	.section	.tdata.tl_a,"T",@
	.globl	tl_a
	.p2align	2, 0x0
tl_a:
	.int32	11                              # 0xb
	.size	tl_a, 4

	.hidden	plain                           # @plain
	.type	plain,@object
	.section	.data.plain,"",@
	.globl	plain
	.p2align	2, 0x0
plain:
	.int32	3                               # 0x3
	.size	plain, 4

	.hidden	tl_b                            # @tl_b
	.type	tl_b,@object
	.section	.tbss.tl_b,"T",@
	.globl	tl_b
	.p2align	2, 0x0
tl_b:
	.int32	0                               # 0x0
	.size	tl_b, 4

	.type	tl_c,@object                    # @tl_c
	.section	.tdata.tl_c,"T",@
	.p2align	3, 0x0
tl_c:
	.int64	5                               # 0x5
	.size	tl_c, 8

	.hidden	shared_counter                  # @shared_counter
	.type	shared_counter,@object
	.section	.bss.shared_counter,"",@
	.globl	shared_counter
	.p2align	2, 0x0
shared_counter:
	.int32	0                               # 0x0
	.size	shared_counter, 4

	.no_dead_strip	tls_run
	.no_dead_strip	tls_addr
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
	.section	.bss.shared_counter,"",@
	.section	.custom_section.target_features,"",@
	.int8	10
	.int8	43
	.int8	7
	.ascii	"atomics"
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
	.section	.bss.shared_counter,"",@
