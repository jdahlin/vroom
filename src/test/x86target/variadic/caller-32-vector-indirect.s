	.att_syntax
	.file	"caller-32-vector-indirect.c"
	.text
	.globl	main                            # -- Begin function main
	.prefalign	4, .Lfunc_end0, nop
	.type	main,@function
main:                                   # @main
	.cfi_startproc
# %bb.0:
	pushq	%rbp
	.cfi_def_cfa_offset 16
	.cfi_offset %rbp, -16
	movq	%rsp, %rbp
	.cfi_def_cfa_register %rbp
	andq	$-32, %rsp
	subq	$160, %rsp
	movl	$0, 140(%rsp)
	movl	$0, 92(%rsp)
.LBB0_1:                                # =>This Inner Loop Header: Depth=1
	cmpl	$8, 92(%rsp)
	jge	.LBB0_4
# %bb.2:                                #   in Loop: Header=BB0_1 Depth=1
	movl	92(%rsp), %eax
	movl	%eax, %ecx
	incl	%ecx
	cvtsi2ss	%ecx, %xmm0
	andl	$7, %eax
                                        # kill: def $rax killed $eax
	movss	%xmm0, 96(%rsp,%rax,4)
# %bb.3:                                #   in Loop: Header=BB0_1 Depth=1
	movl	92(%rsp), %eax
	addl	$1, %eax
	movl	%eax, 92(%rsp)
	jmp	.LBB0_1
.LBB0_4:
	movq	consume@GOTPCREL(%rip), %rax
	movq	%rax, 80(%rsp)
	movq	80(%rsp), %rcx
	movaps	96(%rsp), %xmm0
	movaps	112(%rsp), %xmm1
	movaps	%xmm1, 48(%rsp)
	movaps	%xmm0, 32(%rsp)
	movl	$1, %edi
	leaq	32(%rsp), %rax
	movq	(%rax), %rdx
	movq	%rdx, (%rsp)
	movq	8(%rax), %rdx
	movq	%rdx, 8(%rsp)
	movq	16(%rax), %rdx
	movq	%rdx, 16(%rsp)
	movq	24(%rax), %rax
	movq	%rax, 24(%rsp)
	movb	$0, %al
	callq	*%rcx
	movq	%rbp, %rsp
	popq	%rbp
	.cfi_def_cfa %rsp, 8
	retq
.Lfunc_end0:
	.size	main, .Lfunc_end0-main
	.cfi_endproc
                                        # -- End function
	.ident	"Ubuntu clang version 23.1.6 (++20261116013916+5b10d2d74929-1~exp1~20261116133927.96)"
	.section	".note.GNU-stack","",@progbits
	.addrsig
	.addrsig_sym consume
