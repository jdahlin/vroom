// arm64 COFF relocations ("ARM64 Processors", PE Format)
	.text
	.globl	f
	.p2align	2
f:
	bl	g
	b	g
	cbz	x0, g
	tbz	x0, #3, g
	b.eq	g
	adrp	x0, v
	add	x0, x0, :lo12:v
	adrp	x1, v+16
	ldr	x1, [x1, :lo12:v+16]
	ldrb	w1, [x1, :lo12:v+3]
	ldr	w1, [x1, :lo12:v]
	ldr	q0, [x1, :lo12:v+32]
	adr	x2, v
	adrp	x3, .Llocal
	add	x3, x3, :lo12:.Llocal
	adrp	x8, __imp_g
	ldr	x8, [x8, :lo12:__imp_g]
	add	x9, x9, :secrel_hi12:t
	add	x9, x9, :secrel_lo12:t
	bl	"?mangled@@YAXXZ"
	b	.Lend
.Lend:
	ret

	.data
	.p2align	3
	.xword	v
	.xword	.Llocal+4
	.word	v
	.word	v@IMGREL
	.word	v-.
	.word	.Lend-f
	.secrel32	t
	.secidx	t

	.section	.rdata,"dr"
	.p2align	3
	.word	0
	.word	0
.Llocal:
	.word	7

	.section	.tls$,"dw"
	.globl	t
	.p2align	2
t:	.word	1
