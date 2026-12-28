# vas-obj-flags: -Wa,--no-type-check -msimd128
	.file	"simd.c"
	.functype	saxpy (i64, i64, f32, i32) -> ()
	.functype	dot (i64, i64) -> (i32)
	.section	.text.saxpy,"",@
	.hidden	saxpy                           # -- Begin function saxpy
	.globl	saxpy
	.type	saxpy,@function
saxpy:                                  # @saxpy
	.functype	saxpy (i64, i64, f32, i32) -> ()
	.local  	i64, i64, v128, i64, i64, i64
# %bb.0:
	block   	
	local.get	3
	i32.const	1
	i32.lt_s
	br_if   	0                               # 0: down to label0
# %bb.1:
	local.get	3
	i64.extend_i32_u
	local.set	4
	i64.const	0
	local.set	5
	block   	
	local.get	3
	i32.const	4
	i32.lt_u
	br_if   	0                               # 0: down to label1
# %bb.2:
	local.get	2
	f32x4.splat
	local.set	6
	local.get	1
	local.set	7
	local.get	0
	local.set	8
	local.get	4
	i64.const	2147483644
	i64.and 
	local.tee	5
	local.set	9
.LBB0_3:                                # =>This Inner Loop Header: Depth=1
	loop    	                                # label2:
	local.get	8
	local.get	6
	local.get	7
	v128.load	0:p2align=2
	f32x4.mul
	local.get	8
	v128.load	0:p2align=2
	f32x4.add
	v128.store	0:p2align=2
	local.get	7
	i64.const	16
	i64.add 
	local.set	7
	local.get	8
	i64.const	16
	i64.add 
	local.set	8
	local.get	9
	i64.const	-4
	i64.add 
	local.tee	9
	i64.const	0
	i64.ne  
	br_if   	0                               # 0: up to label2
# %bb.4:
	end_loop
	local.get	5
	local.get	4
	i64.eq  
	br_if   	1                               # 1: down to label0
.LBB0_5:
	end_block                               # label1:
	local.get	4
	local.get	5
	i64.sub 
	local.set	9
	local.get	1
	local.get	5
	i64.const	2
	i64.shl 
	local.tee	8
	i64.add 
	local.set	7
	local.get	0
	local.get	8
	i64.add 
	local.set	8
.LBB0_6:                                # =>This Inner Loop Header: Depth=1
	loop    	                                # label3:
	local.get	8
	local.get	2
	local.get	7
	f32.load	0
	f32.mul 
	local.get	8
	f32.load	0
	f32.add 
	f32.store	0
	local.get	7
	i64.const	4
	i64.add 
	local.set	7
	local.get	8
	i64.const	4
	i64.add 
	local.set	8
	local.get	9
	i64.const	-1
	i64.add 
	local.tee	9
	i64.eqz
	i32.eqz
	br_if   	0                               # 0: up to label3
.LBB0_7:
	end_loop
	end_block                               # label0:
                                        # fallthrough-return
	end_function
                                        # -- End function
	.section	.text.dot,"",@
	.hidden	dot                             # -- Begin function dot
	.globl	dot
	.type	dot,@function
dot:                                    # @dot
	.functype	dot (i64, i64) -> (i32)
	.local  	v128
# %bb.0:
	local.get	1
	i32x4.load16x4_s	120:p2align=1
	local.get	0
	i32x4.load16x4_s	120:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	112:p2align=1
	local.get	0
	i32x4.load16x4_s	112:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	104:p2align=1
	local.get	0
	i32x4.load16x4_s	104:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	96:p2align=1
	local.get	0
	i32x4.load16x4_s	96:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	88:p2align=1
	local.get	0
	i32x4.load16x4_s	88:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	80:p2align=1
	local.get	0
	i32x4.load16x4_s	80:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	72:p2align=1
	local.get	0
	i32x4.load16x4_s	72:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	64:p2align=1
	local.get	0
	i32x4.load16x4_s	64:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	56:p2align=1
	local.get	0
	i32x4.load16x4_s	56:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	48:p2align=1
	local.get	0
	i32x4.load16x4_s	48:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	40:p2align=1
	local.get	0
	i32x4.load16x4_s	40:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	32:p2align=1
	local.get	0
	i32x4.load16x4_s	32:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	24:p2align=1
	local.get	0
	i32x4.load16x4_s	24:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	16:p2align=1
	local.get	0
	i32x4.load16x4_s	16:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	8:p2align=1
	local.get	0
	i32x4.load16x4_s	8:p2align=1
	i32x4.mul
	local.get	1
	i32x4.load16x4_s	0:p2align=1
	local.get	0
	i32x4.load16x4_s	0:p2align=1
	i32x4.mul
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	i32x4.add
	local.tee	2
	local.get	2
	local.get	2
	i8x16.shuffle	8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 0, 1, 2, 3
	i32x4.add
	local.tee	2
	local.get	2
	local.get	2
	i8x16.shuffle	4, 5, 6, 7, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3
	i32x4.add
	i32x4.extract_lane	0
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
	.section	.text.dot,"",@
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
	.int8	7
	.ascii	"simd128"
	.int8	43
	.int8	8
	.ascii	"memory64"
	.section	.text.dot,"",@
