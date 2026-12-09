	adrp	x0, all
	add	x0, x0, :lo12:all
	adrp	x1, lsl
	adr	x2, sy
	ldr	x3, all
	ldrsw	x4, all
	cbz	x5, all
	tbz	x5, #3, sy
	b	all
	bl	lsl
	b.eq	sy
