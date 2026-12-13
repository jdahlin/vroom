	.att_syntax
	.file	"caller-64-vector-indirect.c"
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
	andq	$-64, %rsp
	subq	$320, %rsp                      # imm = 0x140
	movl	$0, 300(%rsp)
	movl	$0, 188(%rsp)
.LBB0_1:                                # =>This Inner Loop Header: Depth=1
	cmpl	$16, 188(%rsp)
	jge	.LBB0_4
# %bb.2:                                #   in Loop: Header=BB0_1 Depth=1
	movl	188(%rsp), %eax
	movl	%eax, %ecx
	incl	%ecx
	cvtsi2ss	%ecx, %xmm0
	andl	$15, %eax
                                        # kill: def $rax killed $eax
	movss	%xmm0, 192(%rsp,%rax,4)
# %bb.3:                                #   in Loop: Header=BB0_1 Depth=1
	movl	188(%rsp), %eax
	addl	$1, %eax
	movl	%eax, 188(%rsp)
	jmp	.LBB0_1
.LBB0_4:
	movq	consume@GOTPCREL(%rip), %rax
	movq	%rax, 176(%rsp)
	movq	176(%rsp), %rcx
	movaps	192(%rsp), %xmm0
	movaps	208(%rsp), %xmm1
	movaps	224(%rsp), %xmm2
	movaps	240(%rsp), %xmm3
	movaps	%xmm3, 112(%rsp)
	movaps	%xmm2, 96(%rsp)
	movaps	%xmm1, 80(%rsp)
	movaps	%xmm0, 64(%rsp)
	movaps	64(%rsp), %xmm0
	movaps	80(%rsp), %xmm1
	movaps	96(%rsp), %xmm2
	movaps	112(%rsp), %xmm3
	movq	%rsp, %rax
	movaps	%xmm3, 48(%rax)
	movaps	%xmm2, 32(%rax)
	movaps	%xmm1, 16(%rax)
	movaps	%xmm0, (%rax)
	xorl	%eax, %eax
                                        # kill: def $al killed $al killed $eax
	movl	$1, %edi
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
