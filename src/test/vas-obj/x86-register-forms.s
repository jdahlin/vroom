# the operands an instruction has beside registers of its own size, in the bytes clang gives them
	.text
# a string instruction with its operands: the segment and the address size are prefixes
	movsb	(%rsi), %es:(%rdi)
	movsb	%fs:(%rsi), (%rdi)
	movsl	%ds:(%rsi), (%rdi)
	movsw	(%esi), (%edi)
	cmpsb	%es:(%rdi), %gs:(%rsi)
	cmpsq	(%rdi), (%rsi)
	lodsq	%gs:(%rsi), %rax
	lodsb	%gs:(%rsi)
	stosb	(%edi)
	stosl	%eax, %es:(%rdi)
	stosw	%ax, (%rdi)
	scasw	(%rdi), %ax
	scasb	(%rdi)
# the names of string instructions with a register: a sign extension
	movsb	%al, %ax
	movsb	%al, %rax
	movsb	(%rbx), %eax
	movsw	%ax, %eax
	movsw	(%rbx), %rax
	movsl	%eax, %rax
# mm registers have no 66 prefix
	pmovmskb	%mm1, %eax
	pextrw	$1, %mm1, %eax
	pinsrw	$1, %eax, %mm1
	pinsrw	$1, (%rbx), %mm1
# 90 is a nop, which does not clear the upper half of %rax
	xchgl	%eax, %eax
	xchgq	%rax, %rax
	xchgw	%ax, %ax
	xchgl	%eax, %ecx
	xchgl	%r8d, %eax
# system registers to a general one of any size
	sldt	%ax
	sldt	%eax
	sldt	%rax
	sldt	(%rbx)
	str	%ax
	str	%rax
	smsw	%ax
	smsw	%rax
	lldt	%ax
	verw	(%rbx)
	movw	%ax, %ds
	movl	%eax, %ds
	movw	(%rbx), %ds
	movw	%ds, %ax
	movw	%ds, (%rbx)
	movq	%fs, %rax
	umonitor	%eax
	umonitor	%rax
	umwait	%rax
	wrssq	%rax, (%rbx)
	incsspd	%eax
	lsl	%rax, %eax
	lar	(%rbx), %rax
# a checksum in a 64-bit register
	crc32b	%al, %rax
	crc32b	(%rbx), %rax
	crc32b	%sil, %eax
	crc32q	(%rbx), %rax
# a shift's size from the register it takes bits from
	shld	$1, %ax, (%rbx)
	shrd	%cl, %rax, (%rbx)
# %sil and its like need a REX prefix wherever they stand
	imulb	%sil
	cmpxchgb	%al, %sil
	xaddb	%dil, %cl
	xaddb	%al, %dil
	testb	(%rbx), %sil
	testl	(%rbx), %eax
# widths that differ in a VEX form
	vpmovzxbw	%xmm1, %ymm2
	vcvtps2pd	%xmm1, %ymm2
	vcvtdq2pd	(%rbx), %ymm2
	vcvtpd2ps	%ymm1, %xmm2
	vpabsd	(%rbx), %ymm1
	vpmaxsd	%ymm1, %ymm2, %ymm3
	vpsllw	%xmm1, %ymm2, %ymm3
	vpinsrb	$1, %rax, %xmm1, %xmm2
	vpextrb	$1, %xmm1, %rax
	vmovss	%xmm1, %xmm2, %xmm3
	vmovss	(%rbx), %xmm3
	vmovmskpd	%ymm1, %eax
	kmovq	%rax, %k1
	kmovd	%k1, %eax
	fadd	%st(1), %st
	fadd	%st, %st(1)
	fcmovb	%st(1), %st
	in	$1, %al
	in	(%dx), %eax
