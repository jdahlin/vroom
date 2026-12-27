# {vex} takes no operand that only EVEX encodes, nor a mnemonic without a VEX form
	.text
	{vex} vpdpbusd %xmm17, %xmm2, %xmm3
	{vex} vpdpbusd %xmm1, %xmm2, %xmm3{%k1}
	{vex} vpdpbusd (%rax){1to4}, %xmm2, %xmm3
	{vex} vpdpbusd %zmm1, %zmm2, %zmm3
	{vex} vpmadd52luq %xmm17, %xmm2, %xmm3
	{vex} vpmadd52luq %xmm1, %xmm2, %xmm3{%k1}
	{vex} vaddps %xmm17, %xmm2, %xmm3
	{vex} vmovdqu32 %xmm1, %xmm2
# these it takes
	{vex} vpdpbusd %xmm1, %xmm2, %xmm3
	{vex} vpmadd52luq (%rax), %ymm2, %ymm3
	{vex} kmovw %eax, %k1
