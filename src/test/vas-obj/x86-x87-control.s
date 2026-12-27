# the x87 control instructions with and without their wait, as in
# Chromium's code that rounds; encodings as llvm-mc's
	.text
	fstcw 8(%rsp)
	fstcww (%rax)
	fnstcww (%rax)
	fldcww (%rax)
	fstsw %ax
	fnstsw %ax
	fstsw (%rsp)
	fnstsww (%rsp)
	fsave (%rsp)
	fnsave (%rsp)
	fstenv (%rsp)
	fnstenv (%rsp)
	finit
	fclex
