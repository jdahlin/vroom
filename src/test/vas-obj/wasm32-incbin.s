	.section	.data.all,"",@
	.globl	all
all:
	.incbin	"wasm32-incbin.txt"
	.int8	0
.Lall_end:
	.size	all, .Lall_end-all
	.section	.data.part,"",@
	.globl	part
part:
	.incbin	"wasm32-incbin.txt", 4, 3
	.incbin	"wasm32-incbin.txt", 8
	.incbin	"wasm32-incbin.txt", 100
.Lpart_end:
	.size	part, .Lpart_end-part
	.type	all,@object
	.type	part,@object
