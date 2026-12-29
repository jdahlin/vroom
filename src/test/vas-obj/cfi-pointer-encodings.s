/* .cfi_personality and .cfi_lsda in every encoding: size, relocation, a CIE each */
	.text
f0:
	.cfi_startproc
	.cfi_personality 0x0, handler
	.cfi_lsda 0x8, table
	nop
	.cfi_endproc
f1:
	.cfi_startproc
	.cfi_personality 0x3, handler
	.cfi_lsda 0x1a, table
	nop
	.cfi_endproc
f2:
	.cfi_startproc
	.cfi_personality 0xb, handler
	.cfi_lsda 0x2, table
	nop
	.cfi_endproc
f3:
	.cfi_startproc
	.cfi_personality 0x4, handler
	.cfi_lsda 0x13, table
	nop
	.cfi_endproc
f4:
	.cfi_startproc
	.cfi_personality 0xc, handler
	.cfi_lsda 0x9c, table
	nop
	.cfi_endproc
f5:
	.cfi_startproc
	.cfi_personality 0x10, handler
	.cfi_lsda 0x80, table
	nop
	.cfi_endproc
f6:
	.cfi_startproc
	.cfi_personality 0x1b, handler
	.cfi_lsda 0x9b, table
	nop
	.cfi_endproc
f7:
	.cfi_startproc
	.cfi_personality 0x9b, handler
	.cfi_lsda 0x1b, table
	nop
	.cfi_endproc
f8:
	.cfi_startproc
	.cfi_personality 0x80, handler
	.cfi_lsda 0x10, table
	nop
	.cfi_endproc
f9:
	.cfi_startproc
	.cfi_personality 0x9c, handler
	.cfi_lsda 0xc, table
	nop
	.cfi_endproc
f10:
	.cfi_startproc
	.cfi_personality 0x13, handler
	.cfi_lsda 0x4, table
	nop
	.cfi_endproc
f11:
	.cfi_startproc
	.cfi_personality 0x2, handler
	.cfi_lsda 0xb, table
	nop
	.cfi_endproc
f12:
	.cfi_startproc
	.cfi_personality 0x1a, handler
	.cfi_lsda 0x3, table
	nop
	.cfi_endproc
f13:
	.cfi_startproc
	.cfi_personality 0x8, handler
	.cfi_lsda 0x0, table
	nop
	.cfi_endproc
omitted:
	.cfi_startproc
	.cfi_personality 0xff
	.cfi_lsda 0xff
	nop
	.cfi_endproc
	.section .gcc_except_table,"a",@progbits
table:
	.long 0
