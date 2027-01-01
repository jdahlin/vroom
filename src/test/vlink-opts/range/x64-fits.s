	.globl _start
	.text
_start:	ret
	.data
	.word 0xffff+zero
	.word -0x8000+zero
	.byte 0xff+zero
	.byte -0x80+zero
