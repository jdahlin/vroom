# -g: the source's own .file, after an instruction, drops the implicit main file too
	.text
f:
	nop
	.file 1 "x.c"
	nop
	ret
