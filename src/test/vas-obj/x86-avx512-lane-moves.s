# vpinsr and vpextr with xmm16 to xmm31, and vptestmw (libyuv)
	vpinsrb $3, %eax, %xmm17, %xmm18
	vpinsrb $3, 5(%rax), %xmm17, %xmm1
	vpinsrw $1, %eax, %xmm17, %xmm18
	vpinsrw $7, 6(%rax,%r9,2), %xmm2, %xmm31
	vpinsrd $1, %r10d, %xmm17, %xmm18
	vpinsrd $2, 8(%rax), %xmm17, %xmm18
	vpinsrq $1, %r10, %xmm17, %xmm18
	vpinsrq $1, 8(%rdi,%rcx,4), %xmm16, %xmm16
	vpinsrq $1, 9(%rdi), %xmm16, %xmm16
	vpextrb $3, %xmm17, %eax
	vpextrb $3, %xmm17, 5(%rax)
	vpextrw $1, %xmm17, %eax
	vpextrw $1, %xmm17, %r9d
	vpextrw $1, %xmm17, 4(%rax)
	vpextrd $1, %xmm30, %r9d
	vpextrd $1, %xmm30, 4(%rax)
	vpextrq $1, %xmm30, %r9
	vpextrq $1, %xmm30, 8(%rax)
	vptestmw %zmm26, %zmm3, %k2
	vptestmw %ymm2, %ymm3, %k3
	vptestmw 64(%rax), %zmm3, %k3{%k1}
	vptestmw 16(%rax), %xmm17, %k3
