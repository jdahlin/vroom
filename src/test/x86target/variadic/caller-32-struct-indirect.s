	.att_syntax
	.file	"caller-32-struct-indirect.c"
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
	subq	$128, %rsp
	movl	$0, 108(%rsp)
	movl	$0, 60(%rsp)
.LBB0_1:                                # =>This Inner Loop Header: Depth=1
	cmpl	$8, 60(%rsp)
	jge	.LBB0_4
# %bb.2:                                #   in Loop: Header=BB0_1 Depth=1
	movl	60(%rsp), %eax
	movl	%eax, %ecx
	incl	%ecx
	cvtsi2ss	%ecx, %xmm0
	andl	$7, %eax
                                        # kill: def $rax killed $eax
	movss	%xmm0, 64(%rsp,%rax,4)
# %bb.3:                                #   in Loop: Header=BB0_1 Depth=1
	movl	60(%rsp), %eax
	addl	$1, %eax
	movl	%eax, 60(%rsp)
	jmp	.LBB0_1
.LBB0_4:
	movq	consume@GOTPCREL(%rip), %rax
	movq	%rax, 48(%rsp)
	movl	$1, %edi
	leaq	64(%rsp), %rax
	movq	(%rax), %rcx
	movq	%rcx, (%rsp)
	movq	8(%rax), %rcx
	movq	%rcx, 8(%rsp)
	movq	16(%rax), %rcx
	movq	%rcx, 16(%rsp)
	movq	24(%rax), %rax
	movq	%rax, 24(%rsp)
	movb	$0, %al
	callq	*48(%rsp)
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
