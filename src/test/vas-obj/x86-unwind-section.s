# the type of x86-64's .eh_frame ([psABI] 4.2.4), which LibreOffice's call.s names
	.text
f:
	ret
	.section .eh_frame,"a",@unwind
	.long 0
	.section .other,"a",@unwind
	.quad f
