	.text
	.text
	.globl	vx_shift
	.p2align	4
	.type	vx_shift,@function
vx_shift:
	.cfi_startproc
.LBB6_1:
	movq	%rsi, %rcx
	movq	%rdi, %rax
	shll	%cl, %eax
	xorl	$31, %esi
	movq	%rsi, %rcx
	shrl	%cl, %edi
	xorl	%edi, %eax
	movq	%rax, %rdi
.LBB6_2:
	movq	%rdi, %rax
.LBB6_3:
	retq
	.cfi_endproc
.Lfunc_end6:
	.size	vx_shift, .Lfunc_end6-vx_shift
	.text
	.globl	vx_stack
	.p2align	4
	.type	vx_stack,@function
vx_stack:
	.cfi_startproc
.LBB15_1:
	movq	8(%rsp), %rax
	movq	16(%rsp), %r10
	leaq	(%rsi,%rsi,2), %rsi
	leaq	(%rdi,%rsi,1), %rsi
	leaq	(%rdx,%rdx,4), %rdx
	leaq	(%rsi,%rdx,1), %rdx
	imulq	$7, %rcx, %rcx
	leaq	(%rdx,%rcx,1), %rcx
	leaq	(%r8,%r8,8), %r8
	leaq	(%rcx,%r8,1), %rcx
	imulq	$11, %r9, %r9
	leaq	(%rcx,%r9,1), %rcx
	imulq	$13, %rax, %rax
	leaq	(%rcx,%rax,1), %rax
	imulq	$17, %r10, %r10
	leaq	(%rax,%r10,1), %rax
.LBB15_2:
.LBB15_3:
	retq
	.cfi_endproc
.Lfunc_end15:
	.size	vx_stack, .Lfunc_end15-vx_stack
	.text
	.globl	vx_fp
	.p2align	4
	.type	vx_fp,@function
vx_fp:
	.cfi_startproc
.LBB26_1:
	movsd	8(%rsp), %xmm8
	movsd	16(%rsp), %xmm9
	subsd	%xmm1, %xmm0
	addsd	%xmm3, %xmm2
	mulsd	%xmm2, %xmm0
	subsd	%xmm5, %xmm4
	addsd	%xmm7, %xmm6
	mulsd	%xmm6, %xmm4
	addsd	%xmm4, %xmm0
	addsd	%xmm8, %xmm0
	subsd	%xmm9, %xmm0
.LBB26_2:
.LBB26_3:
	retq
	.cfi_endproc
.Lfunc_end26:
	.size	vx_fp, .Lfunc_end26-vx_fp
	.text
	.globl	vx_rotate
	.p2align	4
	.type	vx_rotate,@function
vx_rotate:
	.cfi_startproc
	subq	$24, %rsp
	.cfi_def_cfa_offset 32
	movq	%rbx, 8(%rsp)
	.cfi_offset %rbx, -24
.LBB31_1:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB31_2:
	cmpl	%ecx, %eax
	jge	.LBB31_7
.LBB31_4:
	movq	%rdx, %rbx
	movq	%rdi, %rdx
	movq	%rsi, %rdi
	movq	%rbx, %rsi
.LBB31_5:
.LBB31_6:
	leal	1(%rax), %eax
	jmp	.LBB31_2
.LBB31_7:
	leaq	(%rsi,%rsi,2), %rsi
	leaq	(%rdi,%rsi,1), %rax
	imulq	$7, %rdx, %rdx
	leaq	(%rax,%rdx,1), %rax
.LBB31_8:
.LBB31_9:
	movq	8(%rsp), %rbx
	.cfi_same_value %rbx
	addq	$24, %rsp
	.cfi_def_cfa_offset 8
	retq
	.cfi_endproc
.Lfunc_end31:
	.size	vx_rotate, .Lfunc_end31-vx_rotate
	.text
	.globl	vx_f32
	.p2align	4
	.type	vx_f32,@function
vx_f32:
	.cfi_startproc
.LBB38_1:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB38_2:
	cmpq	%rcx, %rax
	jge	.LBB38_7
.LBB38_4:
	movss	(%rsi,%rax,4), %xmm0
	movss	(%rdx,%rax,4), %xmm1
	mulss	%xmm1, %xmm0
	movss	.LCPI38_0(%rip), %xmm1
	addss	%xmm1, %xmm0
	movss	%xmm0, (%rdi,%rax,4)
.LBB38_5:
	leaq	1(%rax), %rax
	jmp	.LBB38_2
.LBB38_7:
.LBB38_8:
	retq
	.cfi_endproc
.Lfunc_end38:
	.size	vx_f32, .Lfunc_end38-vx_f32
	.pushsection	.rodata.cst8,"aM",@progbits,8
	.p2align	3
.LCPI38_0:
	.quad	0x3fc00000
	.popsection
	.text
	.globl	vx_f64
	.p2align	4
	.type	vx_f64,@function
vx_f64:
	.cfi_startproc
.LBB44_1:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB44_2:
	cmpq	%rcx, %rax
	jge	.LBB44_7
.LBB44_4:
	movsd	(%rsi,%rax,8), %xmm0
	movsd	(%rdx,%rax,8), %xmm1
	movsd	.LCPI44_0(%rip), %xmm2
	mulsd	%xmm2, %xmm1
	subsd	%xmm1, %xmm0
	movsd	%xmm0, (%rdi,%rax,8)
.LBB44_5:
	leaq	1(%rax), %rax
	jmp	.LBB44_2
.LBB44_7:
.LBB44_8:
	retq
	.cfi_endproc
.Lfunc_end44:
	.size	vx_f64, .Lfunc_end44-vx_f64
	.pushsection	.rodata.cst8,"aM",@progbits,8
	.p2align	3
.LCPI44_0:
	.quad	0x4000000000000000
	.popsection
	.text
	.globl	vx_i32
	.p2align	4
	.type	vx_i32,@function
vx_i32:
	.cfi_startproc
.LBB50_1:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB50_2:
	cmpq	%rcx, %rax
	jge	.LBB50_7
.LBB50_4:
	movl	(%rsi,%rax,4), %r8d
	movl	(%rdx,%rax,4), %r9d
	leal	(%r8,%r9,1), %r8d
	xorl	$123, %r8d
	movl	%r8d, (%rdi,%rax,4)
.LBB50_5:
	leaq	1(%rax), %rax
	jmp	.LBB50_2
.LBB50_7:
.LBB50_8:
	retq
	.cfi_endproc
.Lfunc_end50:
	.size	vx_i32, .Lfunc_end50-vx_i32
	.text
	.globl	vx_sum
	.p2align	4
	.type	vx_sum,@function
vx_sum:
	.cfi_startproc
.LBB54_1:
	movl	$0, %eax
	movl	$7, %ecx
#APP
	.p2align	4

#NO_APP
.LBB54_2:
	cmpq	%rsi, %rax
	jge	.LBB54_7
.LBB54_5:
	movq	(%rdi,%rax,8), %rdx
	leaq	(%rcx,%rdx,1), %rcx
.LBB54_6:
	leaq	1(%rax), %rax
	jmp	.LBB54_2
.LBB54_7:
	movq	%rcx, %rax
.LBB54_8:
.LBB54_9:
	retq
	.cfi_endproc
.Lfunc_end54:
	.size	vx_sum, .Lfunc_end54-vx_sum
	.text
	.globl	vx_series
	.p2align	4
	.type	vx_series,@function
vx_series:
	.cfi_startproc
.LBB59_1:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB59_2:
	cmpq	%rsi, %rax
	jge	.LBB59_7
.LBB59_4:
	leaq	3(%rax), %rcx
	movq	%rcx, (%rdi,%rax,8)
.LBB59_5:
	leaq	1(%rax), %rax
	jmp	.LBB59_2
.LBB59_7:
.LBB59_8:
	retq
	.cfi_endproc
.Lfunc_end59:
	.size	vx_series, .Lfunc_end59-vx_series
	.text
	.globl	vx_division
	.p2align	4
	.type	vx_division,@function
vx_division:
	.cfi_startproc
.LBB63_1:
	movq	%rdi, %rax
	movq	%rsi, %r11
	cqto
	idivq	%r11
.LBB63_2:
.LBB63_3:
	retq
	.cfi_endproc
.Lfunc_end63:
	.size	vx_division, .Lfunc_end63-vx_division
	.text
	.globl	vx_srem
	.p2align	4
	.type	vx_srem,@function
vx_srem:
	.cfi_startproc
.LBB67_1:
	movq	%rdi, %rax
	movq	%rdx, %rcx
	movq	%rsi, %r11
	cqto
	idivq	%r11
	leaq	(%rax,%rax,2), %rax
	movq	%rax, %r8
	movq	%rdi, %rax
	movq	%rsi, %r11
	cqto
	idivq	%r11
	imulq	$7, %rdx, %rdx
	leaq	(%r8,%rdx,1), %rdx
	leaq	(%rdx,%rcx,1), %rcx
.LBB67_2:
	movq	%rcx, %rax
.LBB67_3:
	retq
	.cfi_endproc
.Lfunc_end67:
	.size	vx_srem, .Lfunc_end67-vx_srem
	.text
	.globl	vx_udiv64
	.p2align	4
	.type	vx_udiv64,@function
vx_udiv64:
	.cfi_startproc
.LBB71_1:
	movq	%rdi, %rax
	movq	%rdx, %rcx
	movq	%rsi, %r11
	xorl	%edx, %edx
	divq	%r11
	movq	%rax, %r8
	movq	%rdi, %rax
	movq	%rsi, %r11
	xorl	%edx, %edx
	divq	%r11
	imulq	$7, %rdx, %rdx
	leaq	(%r8,%rdx,1), %rdx
	leaq	(%rdx,%rcx,1), %rcx
.LBB71_2:
	movq	%rcx, %rax
.LBB71_3:
	retq
	.cfi_endproc
.Lfunc_end71:
	.size	vx_udiv64, .Lfunc_end71-vx_udiv64
	.text
	.globl	vx_udiv32
	.p2align	4
	.type	vx_udiv32,@function
vx_udiv32:
	.cfi_startproc
.LBB75_1:
	movq	%rdi, %rax
	movq	%rdx, %rcx
	movl	%esi, %r11d
	xorl	%edx, %edx
	divl	%r11d
	movq	%rax, %r8
	movq	%rdi, %rax
	movl	%esi, %r11d
	xorl	%edx, %edx
	divl	%r11d
	leal	(%r8,%rdx,1), %edx
	leal	(%rdx,%rcx,1), %ecx
.LBB75_2:
	movq	%rcx, %rax
.LBB75_3:
	retq
	.cfi_endproc
.Lfunc_end75:
	.size	vx_udiv32, .Lfunc_end75-vx_udiv32
	.text
	.globl	vx_index_reuse
	.p2align	4
	.type	vx_index_reuse,@function
vx_index_reuse:
	.cfi_startproc
.LBB81_1:
	movl	%edx, %eax
	imulq	$80, %rax, %rax
	movl	8(%rdi,%rax,1), %eax
	cmpl	$5, %eax
	jne	.LBB81_5
.LBB81_4:
	movl	%edx, %edx
	imulq	$80, %rdx, %rdx
	movl	(%rsi,%rdx,1), %eax
	leal	4(%rax), %eax
	jmp	.LBB81_11
.LBB81_5:
	cmpl	$4, %eax
	jge	.LBB81_9
.LBB81_7:
	movq	%rdi, %rax
.LBB81_8:
	movl	%edx, %edx
	imulq	$80, %rdx, %rdx
	movl	(%rax,%rdx,1), %eax
	jmp	.LBB81_11
.LBB81_9:
	movl	%edx, %eax
	imulq	$80, %rax, %rax
	movl	%ecx, (%rsi,%rax,1)
	movl	%edx, %eax
	imulq	$80, %rax, %rax
	movl	(%rdi,%rax,1), %eax
	movl	%edx, %edx
	imulq	$80, %rdx, %rdx
	movl	4(%rsi,%rdx,1), %ecx
	leal	(%rax,%rcx,1), %eax
.LBB81_10:
.LBB81_11:
	retq
	.cfi_endproc
.Lfunc_end81:
	.size	vx_index_reuse, .Lfunc_end81-vx_index_reuse
	.text
	.globl	vx_index_siblings
	.p2align	4
	.type	vx_index_siblings,@function
vx_index_siblings:
	.cfi_startproc
.LBB86_1:
	testl	%edx, %edx
	jne	.LBB86_5
.LBB86_3:
	movq	%rdi, %rax
	movq	%rsi, %rcx
.LBB86_4:
	movl	%ecx, %edx
	imulq	$80, %rdx, %rdx
	leaq	(%rax,%rdx,1), %rdx
	addl	$3, (%rdx)
	movl	%ecx, %edx
	imulq	$80, %rdx, %rdx
	movl	(%rax,%rdx,1), %edx
	jmp	.LBB86_6
.LBB86_5:
	movl	%esi, %eax
	imulq	$80, %rax, %rax
	leaq	(%rdi,%rax,1), %rax
	addl	$2, (%rax)
	movl	%esi, %eax
	imulq	$80, %rax, %rax
	movl	(%rdi,%rax,1), %edx
	movq	%rdi, %rax
	movq	%rsi, %rcx
.LBB86_6:
	movl	%ecx, %ecx
	imulq	$80, %rcx, %rcx
	movl	4(%rax,%rcx,1), %eax
	leal	(%rdx,%rax,1), %eax
.LBB86_7:
.LBB86_8:
	retq
	.cfi_endproc
.Lfunc_end86:
	.size	vx_index_siblings, .Lfunc_end86-vx_index_siblings
	.text
	.globl	vx_index_loop
	.p2align	4
	.type	vx_index_loop,@function
vx_index_loop:
	.cfi_startproc
.LBB91_1:
	movl	$0, %eax
	movl	$0, %ecx
#APP
	.p2align	4

#NO_APP
.LBB91_2:
	cmpl	%edx, %eax
	jae	.LBB91_12
.LBB91_5:
	movq	%rax, %r8
	imulq	$80, %r8, %r8
	movl	(%rdi,%r8,1), %r8d
	movq	%r8, %r9
	andl	$1, %r9d
	jne	.LBB91_9
.LBB91_8:
	movq	%rax, %r9
	imulq	$80, %r9, %r9
	leaq	(%rsi,%r9,1), %r9
	addl	$3, (%r9)
	jmp	.LBB91_10
.LBB91_9:
	movq	%rax, %r9
	imulq	$80, %r9, %r9
	leaq	(%rsi,%r9,1), %r9
	addl	$2, (%r9)
.LBB91_10:
	movq	%rax, %r9
	imulq	$80, %r9, %r9
	movl	(%rdi,%r9,1), %r9d
	leal	(%r9,%r8,1), %r8d
	leal	(%rcx,%r8,1), %ecx
.LBB91_11:
	leal	1(%rax), %eax
	jmp	.LBB91_2
.LBB91_12:
.LBB91_13:
	movq	%rcx, %rax
.LBB91_14:
	retq
	.cfi_endproc
.Lfunc_end91:
	.size	vx_index_loop, .Lfunc_end91-vx_index_loop
	.text
	.globl	main
	.p2align	4
	.type	main,@function
main:
	.cfi_startproc
	subq	$4680, %rsp
	.cfi_def_cfa_offset 4688
	movq	%rbx, 24(%rsp)
	.cfi_offset %rbx, -4664
	movq	%rbp, 16(%rsp)
	.cfi_offset %rbp, -4672
	movq	%r12, 8(%rsp)
	.cfi_offset %r12, -4680
	movq	%r13, (%rsp)
	.cfi_offset %r13, -4688
.LBB95_1:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB95_2:
	cmpl	$80, %eax
	jge	.LBB95_6
.LBB95_4:
	cvtsi2ssl	%eax, %xmm0
	movss	.LCPI95_0(%rip), %xmm1
	mulss	%xmm1, %xmm0
	movslq	%eax, %rdx
	leaq	352(%rsp), %rsi
	movss	%xmm0, (%rsi,%rdx,4)
	movq	%rax, %rdx
	subl	$20, %edx
	cvtsi2ssl	%edx, %xmm0
	movslq	%eax, %rdx
	leaq	672(%rsp), %rdi
	movss	%xmm0, (%rdi,%rdx,4)
	cvtsi2sdl	%eax, %xmm0
	movsd	.LCPI95_1(%rip), %xmm1
	mulsd	%xmm1, %xmm0
	movslq	%eax, %rdx
	leaq	1632(%rsp), %r8
	movsd	%xmm0, (%r8,%rdx,8)
	movq	%rax, %rdx
	subl	$30, %edx
	cvtsi2sdl	%edx, %xmm0
	movslq	%eax, %rdx
	leaq	2272(%rsp), %r9
	movsd	%xmm0, (%r9,%rdx,8)
	imull	$37, %eax, %edx
	subl	$100, %edx
	movslq	%eax, %r10
	leaq	3232(%rsp), %rbx
	movl	%edx, (%rbx,%r10,4)
	movq	%rax, %rdx
	xorl	$11, %edx
	movslq	%eax, %r10
	leaq	3552(%rsp), %rbp
	movl	%edx, (%rbp,%r10,4)
	movslq	%eax, %rdx
	imulq	$1000000003, %rdx, %rdx
	movslq	%eax, %r10
	leaq	3872(%rsp), %r12
	movq	%rdx, (%r12,%r10,8)
.LBB95_5:
	leal	1(%rax), %eax
	jmp	.LBB95_2
.LBB95_6:
	movl	$0, %ebx
#APP
	.p2align	4

#NO_APP
.LBB95_7:
	cmpl	$32, %ebx
	jae	.LBB95_17
.LBB95_8:
	movq	%rbx, %rbp
	movl	$0, %ebx
#APP
	.p2align	4

#NO_APP
.LBB95_9:
	cmpl	$257, %ebx
	jae	.LBB95_15
.LBB95_11:
	movq	%rbx, %rdi
	movq	%rbp, %rsi
	callq	vx_shift
	movq	%rbp, %rcx
	movq	%rbx, %rdx
	shll	%cl, %edx
	movq	%rbp, %rcx
	xorl	$31, %ecx
	movq	%rbx, %rsi
	shrl	%cl, %esi
	xorl	%esi, %edx
	cmpl	%edx, %eax
	je	.LBB95_14
.LBB95_12:
	movl	$1, %eax
	jmp	.LBB95_114
.LBB95_14:
	leal	13(%rbx), %ebx
	jmp	.LBB95_9
.LBB95_15:
	movq	%rbp, %rbx
.LBB95_16:
	leal	1(%rbx), %ebx
	jmp	.LBB95_7
.LBB95_17:
	movq	$-1, %rdi
	movl	$2, %esi
	movq	$-3, %rdx
	movl	$4, %ecx
	movq	$-5, %r8
	movl	$6, %r9d
	subq	$16, %rsp
	.cfi_adjust_cfa_offset 16
	movq	$-7, %r11
	movq	%r11, (%rsp)
	movl	$8, %r11d
	movq	%r11, 8(%rsp)
	callq	vx_stack
	addq	$16, %rsp
	.cfi_adjust_cfa_offset -16
	cmpq	$84, %rax
	je	.LBB95_19
.LBB95_18:
	movl	$2, %eax
	jmp	.LBB95_114
.LBB95_19:
	movsd	.LCPI95_2(%rip), %xmm0
	movsd	.LCPI95_3(%rip), %xmm1
	movsd	.LCPI95_4(%rip), %xmm2
	movsd	.LCPI95_5(%rip), %xmm3
	movsd	.LCPI95_6(%rip), %xmm4
	movsd	.LCPI95_7(%rip), %xmm5
	movsd	.LCPI95_8(%rip), %xmm6
	movsd	.LCPI95_9(%rip), %xmm7
	subq	$16, %rsp
	.cfi_adjust_cfa_offset 16
	movsd	.LCPI95_10(%rip), %xmm14
	movsd	%xmm14, (%rsp)
	movsd	.LCPI95_11(%rip), %xmm14
	movsd	%xmm14, 8(%rsp)
	callq	vx_fp
	addq	$16, %rsp
	.cfi_adjust_cfa_offset -16
	movsd	.LCPI95_12(%rip), %xmm1
	ucomisd	%xmm1, %xmm0
	jne	.LBB95_112
	jp	.LBB95_112
.LBB95_20:
	movl	$0, %ebx
#APP
	.p2align	4

#NO_APP
.LBB95_21:
	cmpl	$20, %ebx
	jge	.LBB95_32
.LBB95_22:
	movl	$0, %eax
	movl	$2, %ebp
	movl	$5, %r12d
	movl	$9, %r13d
#APP
	.p2align	4

#NO_APP
.LBB95_23:
	cmpl	%ebx, %eax
	jge	.LBB95_28
.LBB95_25:
	movq	%r13, %rcx
	movq	%rbp, %r13
	movq	%r12, %rbp
	movq	%rcx, %r12
.LBB95_26:
.LBB95_27:
	leal	1(%rax), %eax
	jmp	.LBB95_23
.LBB95_28:
	movl	%ebx, %ecx
	movl	$2, %edi
	movl	$5, %esi
	movl	$9, %edx
	callq	vx_rotate
	leaq	(%r12,%r12,2), %r12
	leaq	(%rbp,%r12,1), %rdx
	imulq	$7, %r13, %r13
	leaq	(%rdx,%r13,1), %rdx
	cmpq	%rdx, %rax
	je	.LBB95_31
.LBB95_29:
	movl	$4, %eax
	jmp	.LBB95_114
.LBB95_31:
	leal	1(%rbx), %ebx
	jmp	.LBB95_21
.LBB95_32:
	movl	$0, %ebx
#APP
	.p2align	4

#NO_APP
.LBB95_33:
	cmpl	$65, %ebx
	jge	.LBB95_72
.LBB95_34:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB95_35:
	cmpl	$80, %eax
	jge	.LBB95_40
.LBB95_38:
	movslq	%eax, %rdx
	leaq	32(%rsp), %rsi
	movss	.LCPI95_13(%rip), %xmm0
	movss	%xmm0, (%rsi,%rdx,4)
	movslq	%eax, %rdx
	leaq	992(%rsp), %rdi
	movsd	.LCPI95_14(%rip), %xmm1
	movsd	%xmm1, (%rdi,%rdx,8)
	movslq	%eax, %rdx
	leaq	2912(%rsp), %r8
	movq	$-777, %r11
	movl	%r11d, (%r8,%rdx,4)
.LBB95_39:
	leal	1(%rax), %eax
	jmp	.LBB95_35
.LBB95_40:
	movslq	%ebx, %rcx
	leaq	36(%rsp), %rdi
	leaq	356(%rsp), %rsi
	leaq	676(%rsp), %rdx
	callq	vx_f32
	movslq	%ebx, %rcx
	leaq	1000(%rsp), %rdi
	leaq	1640(%rsp), %rsi
	leaq	2280(%rsp), %rdx
	callq	vx_f64
	movslq	%ebx, %rcx
	leaq	2916(%rsp), %rdi
	leaq	3236(%rsp), %rsi
	leaq	3556(%rsp), %rdx
	callq	vx_i32
	movl	$1, %eax
#APP
	.p2align	4

#NO_APP
.LBB95_41:
	cmpl	%ebx, %eax
	jg	.LBB95_53
.LBB95_43:
	movslq	%eax, %rdx
	leaq	32(%rsp), %rsi
	movss	(%rsi,%rdx,4), %xmm0
	movslq	%eax, %rdx
	leaq	352(%rsp), %rdi
	movss	(%rdi,%rdx,4), %xmm1
	movslq	%eax, %rdx
	leaq	672(%rsp), %r8
	movss	(%r8,%rdx,4), %xmm2
	mulss	%xmm2, %xmm1
	movss	.LCPI95_15(%rip), %xmm2
	addss	%xmm2, %xmm1
	ucomiss	%xmm1, %xmm0
	jne	.LBB95_52
	jp	.LBB95_52
.LBB95_45:
	movslq	%eax, %rdx
	leaq	992(%rsp), %rdi
	movsd	(%rdi,%rdx,8), %xmm0
	movslq	%eax, %rdx
	leaq	1632(%rsp), %r9
	movsd	(%r9,%rdx,8), %xmm1
	movslq	%eax, %rdx
	leaq	2272(%rsp), %r9
	movsd	(%r9,%rdx,8), %xmm3
	movsd	.LCPI95_3(%rip), %xmm4
	mulsd	%xmm4, %xmm3
	subsd	%xmm3, %xmm1
	ucomisd	%xmm1, %xmm0
	jne	.LBB95_51
	jp	.LBB95_51
.LBB95_47:
	movslq	%eax, %rdx
	leaq	2912(%rsp), %r9
	movl	(%r9,%rdx,4), %edx
	movslq	%eax, %r10
	leaq	3232(%rsp), %rbp
	movl	(%rbp,%r10,4), %r10d
	movslq	%eax, %rbp
	leaq	3552(%rsp), %r12
	movl	(%r12,%rbp,4), %ebp
	leal	(%r10,%rbp,1), %r10d
	xorl	$123, %r10d
	cmpl	%r10d, %edx
	je	.LBB95_50
.LBB95_48:
	movl	$7, %eax
	jmp	.LBB95_114
.LBB95_50:
	leal	1(%rax), %eax
	jmp	.LBB95_41
.LBB95_51:
	movl	$6, %eax
	jmp	.LBB95_114
.LBB95_52:
	movl	$5, %eax
	jmp	.LBB95_114
.LBB95_53:
	movss	32(%rsp), %xmm0
	movss	.LCPI95_13(%rip), %xmm1
	ucomiss	%xmm1, %xmm0
	jne	.LBB95_71
	jp	.LBB95_71
.LBB95_55:
	leal	1(%rbx), %eax
	movslq	%eax, %rax
	leaq	32(%rsp), %rdx
	movss	(%rdx,%rax,4), %xmm0
	ucomiss	%xmm1, %xmm0
	jne	.LBB95_71
	jp	.LBB95_71
.LBB95_57:
	leal	1(%rbx), %eax
	movslq	%eax, %rax
	leaq	992(%rsp), %rsi
	movsd	(%rsi,%rax,8), %xmm0
	movsd	.LCPI95_14(%rip), %xmm1
	ucomisd	%xmm1, %xmm0
	jne	.LBB95_71
	jp	.LBB95_71
.LBB95_59:
	leal	1(%rbx), %eax
	movslq	%eax, %rax
	leaq	2912(%rsp), %rsi
	cmpl	$-777, (%rsi,%rax,4)
	jne	.LBB95_71
.LBB95_61:
	movl	$0, %eax
	movl	$7, %ebp
#APP
	.p2align	4

#NO_APP
.LBB95_62:
	cmpl	%ebx, %eax
	jge	.LBB95_67
.LBB95_65:
	movslq	%eax, %rdx
	leaq	3872(%rsp), %r8
	movq	(%r8,%rdx,8), %rdx
	leaq	(%rbp,%rdx,1), %rbp
.LBB95_66:
	leal	1(%rax), %eax
	jmp	.LBB95_62
.LBB95_67:
	movslq	%ebx, %rsi
	leaq	3872(%rsp), %rdi
	callq	vx_sum
	cmpq	%rbp, %rax
	je	.LBB95_70
.LBB95_68:
	movl	$9, %eax
	jmp	.LBB95_114
.LBB95_70:
	leal	1(%rbx), %ebx
	jmp	.LBB95_33
.LBB95_71:
	movl	$8, %eax
	jmp	.LBB95_114
.LBB95_72:
	leaq	3872(%rsp), %rdi
	movl	$65, %esi
	callq	vx_series
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB95_73:
	cmpl	$65, %eax
	jge	.LBB95_79
.LBB95_75:
	movslq	%eax, %rdx
	leaq	3872(%rsp), %rsi
	movq	(%rsi,%rdx,8), %rdx
	leal	3(%rax), %esi
	movslq	%esi, %rsi
	cmpq	%rsi, %rdx
	je	.LBB95_78
.LBB95_76:
	movl	$10, %eax
	jmp	.LBB95_114
.LBB95_78:
	leal	1(%rax), %eax
	jmp	.LBB95_73
.LBB95_79:
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB95_80:
	cmpl	$80, %eax
	jge	.LBB95_84
.LBB95_82:
	cvtsi2ssl	%eax, %xmm0
	movslq	%eax, %rdx
	leaq	32(%rsp), %r8
	movss	%xmm0, (%r8,%rdx,4)
.LBB95_83:
	leal	1(%rax), %eax
	jmp	.LBB95_80
.LBB95_84:
	leaq	36(%rsp), %rdi
	leaq	32(%rsp), %rsi
	leaq	672(%rsp), %rdx
	movl	$63, %ecx
	callq	vx_f32
	movl	$0, %eax
	xorps	%xmm0, %xmm0
#APP
	.p2align	4

#NO_APP
.LBB95_85:
	cmpl	$63, %eax
	jge	.LBB95_91
.LBB95_87:
	movslq	%eax, %rdx
	leaq	672(%rsp), %rsi
	movss	(%rsi,%rdx,4), %xmm1
	mulss	%xmm1, %xmm0
	movss	.LCPI95_15(%rip), %xmm1
	addss	%xmm1, %xmm0
	leal	1(%rax), %edx
	movslq	%edx, %rdx
	leaq	32(%rsp), %rsi
	movss	(%rsi,%rdx,4), %xmm1
	ucomiss	%xmm0, %xmm1
	jne	.LBB95_90
	jp	.LBB95_90
.LBB95_89:
	leal	1(%rax), %eax
	jmp	.LBB95_85
.LBB95_90:
	movl	$11, %eax
	jmp	.LBB95_114
.LBB95_91:
	movq	$-19, %rdi
	movl	$3, %esi
	callq	vx_division
	cmpq	$-6, %rax
	je	.LBB95_93
.LBB95_92:
	movl	$12, %eax
	jmp	.LBB95_114
.LBB95_93:
	movq	$-19, %rdi
	movl	$3, %esi
	movl	$100, %edx
	callq	vx_srem
	cmpq	$75, %rax
	je	.LBB95_95
.LBB95_94:
	movl	$13, %eax
	jmp	.LBB95_114
.LBB95_95:
	movq	$-1, %rdi
	movl	$65537, %esi
	movl	$91, %edx
	callq	vx_udiv64
	movabsq	$281470681808986, %rdx
	cmpq	%rdx, %rax
	je	.LBB95_97
.LBB95_96:
	movl	$14, %eax
	jmp	.LBB95_114
.LBB95_97:
	movl	$-249346713, %edi
	movl	$7, %esi
	movl	$19, %edx
	callq	vx_udiv32
	cmpl	$577945820, %eax
	je	.LBB95_99
.LBB95_98:
	movl	$15, %eax
	jmp	.LBB95_114
.LBB95_99:
	xorps	%xmm14, %xmm14
	movups	%xmm14, 4512(%rsp)
	movups	%xmm14, 4528(%rsp)
	movups	%xmm14, 4544(%rsp)
	movups	%xmm14, 4560(%rsp)
	movups	%xmm14, 4576(%rsp)
	movups	%xmm14, 4592(%rsp)
	movups	%xmm14, 4608(%rsp)
	movups	%xmm14, 4624(%rsp)
	movups	%xmm14, 4640(%rsp)
	movups	%xmm14, 4656(%rsp)
	movl	$11, 4592(%rsp)
	movl	$3, 4596(%rsp)
	leaq	4512(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$1, %edx
	movl	$20, %ecx
	callq	vx_index_reuse
	cmpl	$11, %eax
	je	.LBB95_101
.LBB95_100:
	movl	$16, %eax
	jmp	.LBB95_114
.LBB95_101:
	movl	$5, 4600(%rsp)
	leaq	4512(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$1, %edx
	movl	$20, %ecx
	callq	vx_index_reuse
	cmpl	$15, %eax
	je	.LBB95_103
.LBB95_102:
	movl	$17, %eax
	jmp	.LBB95_114
.LBB95_103:
	movl	$9, 4600(%rsp)
	leaq	4512(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$1, %edx
	movl	$20, %ecx
	callq	vx_index_reuse
	cmpl	$23, %eax
	je	.LBB95_105
.LBB95_104:
	movl	$18, %eax
	jmp	.LBB95_114
.LBB95_105:
	leaq	4512(%rsp), %rdi
	movl	$1, %esi
	xorl	%edx, %edx
	callq	vx_index_siblings
	cmpl	$26, %eax
	je	.LBB95_107
.LBB95_106:
	movl	$19, %eax
	jmp	.LBB95_114
.LBB95_107:
	leaq	4512(%rsp), %rdi
	movl	$1, %esi
	movq	%rsi, %rdx
	callq	vx_index_siblings
	cmpl	$28, %eax
	je	.LBB95_109
.LBB95_108:
	movl	$20, %eax
	jmp	.LBB95_114
.LBB95_109:
	leaq	4512(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$2, %edx
	callq	vx_index_loop
	cmpl	$55, %eax
	je	.LBB95_111
.LBB95_110:
	movl	$21, %eax
	jmp	.LBB95_114
.LBB95_111:
	movl	$0, %eax
	jmp	.LBB95_114
.LBB95_112:
	movl	$3, %eax
.LBB95_113:
.LBB95_114:
	movq	24(%rsp), %rbx
	.cfi_same_value %rbx
	movq	16(%rsp), %rbp
	.cfi_same_value %rbp
	movq	8(%rsp), %r12
	.cfi_same_value %r12
	movq	(%rsp), %r13
	.cfi_same_value %r13
	addq	$4680, %rsp
	.cfi_def_cfa_offset 8
	retq
	.cfi_endproc
.Lfunc_end95:
	.size	main, .Lfunc_end95-main
	.pushsection	.rodata.cst8,"aM",@progbits,8
	.p2align	3
.LCPI95_0:
	.quad	0x3f000000
.LCPI95_1:
	.quad	0x3fd0000000000000
.LCPI95_2:
	.quad	0x3ff0000000000000
.LCPI95_3:
	.quad	0x4000000000000000
.LCPI95_4:
	.quad	0x4008000000000000
.LCPI95_5:
	.quad	0x4010000000000000
.LCPI95_6:
	.quad	0x4014000000000000
.LCPI95_7:
	.quad	0x4018000000000000
.LCPI95_8:
	.quad	0x401c000000000000
.LCPI95_9:
	.quad	0x4020000000000000
.LCPI95_10:
	.quad	0x4022000000000000
.LCPI95_11:
	.quad	0x4024000000000000
.LCPI95_12:
	.quad	0xc037000000000000
.LCPI95_13:
	.quad	0xc4424000
.LCPI95_14:
	.quad	0xc088480000000000
.LCPI95_15:
	.quad	0x3fc00000
	.popsection
	.section	".note.GNU-stack","",@progbits
