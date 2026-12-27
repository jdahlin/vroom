	.text
# WebKit's interpreter: the compares with the predicate in the name, by
# register and memory operand, movddup and Intel's name of cqto
	cqo
	vcmpeqps	%xmm9, %xmm2, %xmm3
	vcmpeqps	(%rax), %ymm2, %ymm13
	vcmpltpd	%xmm9, %xmm2, %xmm3
	vcmpltps	(%rax), %ymm2, %ymm13
	vcmpless	%xmm9, %xmm2, %xmm3
	vcmpleps	(%rax), %ymm2, %ymm13
	vcmpunordsd	%xmm9, %xmm2, %xmm3
	vcmpunordps	(%rax), %ymm2, %ymm13
	vcmpneqps	%xmm9, %xmm2, %xmm3
	vcmpneqps	(%rax), %ymm2, %ymm13
	vcmpnltpd	%xmm9, %xmm2, %xmm3
	vcmpnltps	(%rax), %ymm2, %ymm13
	vcmpnless	%xmm9, %xmm2, %xmm3
	vcmpnleps	(%rax), %ymm2, %ymm13
	vcmpordsd	%xmm9, %xmm2, %xmm3
	vcmpordps	(%rax), %ymm2, %ymm13
	vcmpeq_uqps	%xmm9, %xmm2, %xmm3
	vcmpeq_uqps	(%rax), %ymm2, %ymm13
	vcmpngepd	%xmm9, %xmm2, %xmm3
	vcmpngeps	(%rax), %ymm2, %ymm13
	vcmpngtss	%xmm9, %xmm2, %xmm3
	vcmpngtps	(%rax), %ymm2, %ymm13
	vcmpfalsesd	%xmm9, %xmm2, %xmm3
	vcmpfalseps	(%rax), %ymm2, %ymm13
	vcmpneq_oqps	%xmm9, %xmm2, %xmm3
	vcmpneq_oqps	(%rax), %ymm2, %ymm13
	vcmpgepd	%xmm9, %xmm2, %xmm3
	vcmpgeps	(%rax), %ymm2, %ymm13
	vcmpgtss	%xmm9, %xmm2, %xmm3
	vcmpgtps	(%rax), %ymm2, %ymm13
	vcmptruesd	%xmm9, %xmm2, %xmm3
	vcmptrueps	(%rax), %ymm2, %ymm13
	vcmpeq_osps	%xmm9, %xmm2, %xmm3
	vcmpeq_osps	(%rax), %ymm2, %ymm13
	vcmplt_oqpd	%xmm9, %xmm2, %xmm3
	vcmplt_oqps	(%rax), %ymm2, %ymm13
	vcmple_oqss	%xmm9, %xmm2, %xmm3
	vcmple_oqps	(%rax), %ymm2, %ymm13
	vcmpunord_ssd	%xmm9, %xmm2, %xmm3
	vcmpunord_sps	(%rax), %ymm2, %ymm13
	vcmpneq_usps	%xmm9, %xmm2, %xmm3
	vcmpneq_usps	(%rax), %ymm2, %ymm13
	vcmpnlt_uqpd	%xmm9, %xmm2, %xmm3
	vcmpnlt_uqps	(%rax), %ymm2, %ymm13
	vcmpnle_uqss	%xmm9, %xmm2, %xmm3
	vcmpnle_uqps	(%rax), %ymm2, %ymm13
	vcmpord_ssd	%xmm9, %xmm2, %xmm3
	vcmpord_sps	(%rax), %ymm2, %ymm13
	vcmpeq_usps	%xmm9, %xmm2, %xmm3
	vcmpeq_usps	(%rax), %ymm2, %ymm13
	vcmpnge_uqpd	%xmm9, %xmm2, %xmm3
	vcmpnge_uqps	(%rax), %ymm2, %ymm13
	vcmpngt_uqss	%xmm9, %xmm2, %xmm3
	vcmpngt_uqps	(%rax), %ymm2, %ymm13
	vcmpfalse_ossd	%xmm9, %xmm2, %xmm3
	vcmpfalse_osps	(%rax), %ymm2, %ymm13
	vcmpneq_osps	%xmm9, %xmm2, %xmm3
	vcmpneq_osps	(%rax), %ymm2, %ymm13
	vcmpge_oqpd	%xmm9, %xmm2, %xmm3
	vcmpge_oqps	(%rax), %ymm2, %ymm13
	vcmpgt_oqss	%xmm9, %xmm2, %xmm3
	vcmpgt_oqps	(%rax), %ymm2, %ymm13
	vcmptrue_ussd	%xmm9, %xmm2, %xmm3
	vcmptrue_usps	(%rax), %ymm2, %ymm13
	vcmpltps	%zmm1, %zmm2, %k1
	vcmpgt_oqpd	(%rdi), %zmm2, %k3
	vcmpss	$1, %xmm1, %xmm2, %xmm3
	vcmpsd	$4, 8(%rax), %xmm2, %xmm3
	vmovddup	%xmm0, %xmm0
	vmovddup	(%rax), %xmm12
	vmovddup	%ymm9, %ymm1
