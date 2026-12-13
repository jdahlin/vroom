	.att_syntax
	.file	"callee-64-struct.c"
	.text
	.globl	consume                         # -- Begin function consume
	.prefalign	4, .Lfunc_end0, nop
	.type	consume,@function
consume:                                # @consume
	.cfi_startproc
# %bb.0:
	pushq	%rbp
	.cfi_def_cfa_offset 16
	.cfi_offset %rbp, -16
	movq	%rsp, %rbp
	.cfi_def_cfa_register %rbp
	andq	$-64, %rsp
	subq	$320, %rsp                      # imm = 0x140
	testb	%al, %al
	je	.LBB0_9
# %bb.8:
	movaps	%xmm0, 48(%rsp)
	movaps	%xmm1, 64(%rsp)
	movaps	%xmm2, 80(%rsp)
	movaps	%xmm3, 96(%rsp)
	movaps	%xmm4, 112(%rsp)
	movaps	%xmm5, 128(%rsp)
	movaps	%xmm6, 144(%rsp)
	movaps	%xmm7, 160(%rsp)
.LBB0_9:
	movq	%r9, 40(%rsp)
	movq	%r8, 32(%rsp)
	movq	%rcx, 24(%rsp)
	movq	%rdx, 16(%rsp)
	movq	%rsi, 8(%rsp)
	movl	%edi, 296(%rsp)
	leaq	272(%rsp), %rax
	movq	%rsp, %rcx
	movq	%rcx, 16(%rax)
	leaq	16(%rbp), %rcx
	movq	%rcx, 8(%rax)
	movl	$48, 4(%rax)
	movl	$8, (%rax)
	movq	280(%rsp), %rsi
	addq	$63, %rsi
	andq	$-64, %rsi
	movq	%rsi, %rax
	addq	$64, %rax
	movq	%rax, 280(%rsp)
	leaq	192(%rsp), %rdi
	movl	$64, %edx
	callq	memcpy@PLT
	leaq	272(%rsp), %rax
	movl	$0, 188(%rsp)
.LBB0_1:                                # =>This Inner Loop Header: Depth=1
	cmpl	$16, 188(%rsp)
	jge	.LBB0_6
# %bb.2:                                #   in Loop: Header=BB0_1 Depth=1
	movl	188(%rsp), %eax
	andl	$15, %eax
                                        # kill: def $rax killed $eax
	movss	192(%rsp,%rax,4), %xmm0         # xmm0 = mem[0],zero,zero,zero
	movl	188(%rsp), %eax
	addl	$1, %eax
	cvtsi2ss	%eax, %xmm1
	ucomiss	%xmm1, %xmm0
	jne	.LBB0_3
	jp	.LBB0_3
	jmp	.LBB0_4
.LBB0_3:
	movl	$1, 300(%rsp)
	jmp	.LBB0_7
.LBB0_4:                                #   in Loop: Header=BB0_1 Depth=1
	jmp	.LBB0_5
.LBB0_5:                                #   in Loop: Header=BB0_1 Depth=1
	movl	188(%rsp), %eax
	addl	$1, %eax
	movl	%eax, 188(%rsp)
	jmp	.LBB0_1
.LBB0_6:
	movl	$0, 300(%rsp)
.LBB0_7:
	movl	300(%rsp), %eax
	movq	%rbp, %rsp
	popq	%rbp
	.cfi_def_cfa %rsp, 8
	retq
.Lfunc_end0:
	.size	consume, .Lfunc_end0-consume
	.cfi_endproc
                                        # -- End function
	.ident	"Ubuntu clang version 23.1.6 (++20261116013916+5b10d2d74929-1~exp1~20261116133927.96)"
	.section	".note.GNU-stack","",@progbits
	.addrsig
