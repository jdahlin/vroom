# EVEX at 128, 256 and 512 bits, writemasks, xmm16-31 and mask registers
	.text
	vpandd %xmm1, %xmm9, %xmm20
	vpandd %xmm9, %xmm20, %xmm1{%k1}
	vpandd %xmm20, %xmm1, %xmm9{%k7}{z}
	vpandd (%rdi), %xmm1, %xmm9
	vpandd 64(%rsi), %xmm1, %xmm9
	vpandd -128(%r13,%rax,2), %xmm1, %xmm9
	vpandd 4096(%rsp), %xmm1, %xmm9
	vpandd 1(%rax), %xmm1, %xmm9
	vpandd table(%rip), %xmm1, %xmm9
	vpandq %xmm1, %xmm9, %xmm20
	vpandq %xmm9, %xmm20, %xmm1{%k1}
	vpandq %xmm20, %xmm1, %xmm9{%k7}{z}
	vpandq (%rdi), %xmm1, %xmm9
	vpandq 64(%rsi), %xmm1, %xmm9
	vpandq -128(%r13,%rax,2), %xmm1, %xmm9
	vpandq 4096(%rsp), %xmm1, %xmm9
	vpandq 1(%rax), %xmm1, %xmm9
	vpandq table(%rip), %xmm1, %xmm9
	vpandnd %xmm1, %xmm9, %xmm20
	vpandnd %xmm9, %xmm20, %xmm1{%k1}
	vpandnd %xmm20, %xmm1, %xmm9{%k7}{z}
	vpandnd (%rdi), %xmm1, %xmm9
	vpandnd 64(%rsi), %xmm1, %xmm9
	vpandnd -128(%r13,%rax,2), %xmm1, %xmm9
	vpandnd 4096(%rsp), %xmm1, %xmm9
	vpandnd 1(%rax), %xmm1, %xmm9
	vpandnd table(%rip), %xmm1, %xmm9
	vpandnq %xmm1, %xmm9, %xmm20
	vpandnq %xmm9, %xmm20, %xmm1{%k1}
	vpandnq %xmm20, %xmm1, %xmm9{%k7}{z}
	vpandnq (%rdi), %xmm1, %xmm9
	vpandnq 64(%rsi), %xmm1, %xmm9
	vpandnq -128(%r13,%rax,2), %xmm1, %xmm9
	vpandnq 4096(%rsp), %xmm1, %xmm9
	vpandnq 1(%rax), %xmm1, %xmm9
	vpandnq table(%rip), %xmm1, %xmm9
	vpord %xmm1, %xmm9, %xmm20
	vpord %xmm9, %xmm20, %xmm1{%k1}
	vpord %xmm20, %xmm1, %xmm9{%k7}{z}
	vpord (%rdi), %xmm1, %xmm9
	vpord 64(%rsi), %xmm1, %xmm9
	vpord -128(%r13,%rax,2), %xmm1, %xmm9
	vpord 4096(%rsp), %xmm1, %xmm9
	vpord 1(%rax), %xmm1, %xmm9
	vpord table(%rip), %xmm1, %xmm9
	vporq %xmm1, %xmm9, %xmm20
	vporq %xmm9, %xmm20, %xmm1{%k1}
	vporq %xmm20, %xmm1, %xmm9{%k7}{z}
	vporq (%rdi), %xmm1, %xmm9
	vporq 64(%rsi), %xmm1, %xmm9
	vporq -128(%r13,%rax,2), %xmm1, %xmm9
	vporq 4096(%rsp), %xmm1, %xmm9
	vporq 1(%rax), %xmm1, %xmm9
	vporq table(%rip), %xmm1, %xmm9
	vpxord %xmm1, %xmm9, %xmm20
	vpxord %xmm9, %xmm20, %xmm1{%k1}
	vpxord %xmm20, %xmm1, %xmm9{%k7}{z}
	vpxord (%rdi), %xmm1, %xmm9
	vpxord 64(%rsi), %xmm1, %xmm9
	vpxord -128(%r13,%rax,2), %xmm1, %xmm9
	vpxord 4096(%rsp), %xmm1, %xmm9
	vpxord 1(%rax), %xmm1, %xmm9
	vpxord table(%rip), %xmm1, %xmm9
	vpxorq %xmm1, %xmm9, %xmm20
	vpxorq %xmm9, %xmm20, %xmm1{%k1}
	vpxorq %xmm20, %xmm1, %xmm9{%k7}{z}
	vpxorq (%rdi), %xmm1, %xmm9
	vpxorq 64(%rsi), %xmm1, %xmm9
	vpxorq -128(%r13,%rax,2), %xmm1, %xmm9
	vpxorq 4096(%rsp), %xmm1, %xmm9
	vpxorq 1(%rax), %xmm1, %xmm9
	vpxorq table(%rip), %xmm1, %xmm9
	vpternlogd $0x96, %xmm1, %xmm9, %xmm20
	vpternlogd $3, %xmm20, %xmm1, %xmm9{%k2}
	vpternlogd $1, (%rdi), %xmm1, %xmm9
	vpternlogd $1, 64(%rsi), %xmm1, %xmm9
	vpternlogd $1, -128(%r13,%rax,2), %xmm1, %xmm9
	vpternlogd $1, 4096(%rsp), %xmm1, %xmm9
	vpternlogd $1, 1(%rax), %xmm1, %xmm9
	vpternlogd $1, table(%rip), %xmm1, %xmm9
	vpternlogq $0x96, %xmm1, %xmm9, %xmm20
	vpternlogq $3, %xmm20, %xmm1, %xmm9{%k2}
	vpternlogq $1, (%rdi), %xmm1, %xmm9
	vpternlogq $1, 64(%rsi), %xmm1, %xmm9
	vpternlogq $1, -128(%r13,%rax,2), %xmm1, %xmm9
	vpternlogq $1, 4096(%rsp), %xmm1, %xmm9
	vpternlogq $1, 1(%rax), %xmm1, %xmm9
	vpternlogq $1, table(%rip), %xmm1, %xmm9
	valignd $0x96, %xmm1, %xmm9, %xmm20
	valignd $3, %xmm20, %xmm1, %xmm9{%k2}
	valignd $1, (%rdi), %xmm1, %xmm9
	valignd $1, 64(%rsi), %xmm1, %xmm9
	valignd $1, -128(%r13,%rax,2), %xmm1, %xmm9
	valignd $1, 4096(%rsp), %xmm1, %xmm9
	valignd $1, 1(%rax), %xmm1, %xmm9
	valignd $1, table(%rip), %xmm1, %xmm9
	valignq $0x96, %xmm1, %xmm9, %xmm20
	valignq $3, %xmm20, %xmm1, %xmm9{%k2}
	valignq $1, (%rdi), %xmm1, %xmm9
	valignq $1, 64(%rsi), %xmm1, %xmm9
	valignq $1, -128(%r13,%rax,2), %xmm1, %xmm9
	valignq $1, 4096(%rsp), %xmm1, %xmm9
	valignq $1, 1(%rax), %xmm1, %xmm9
	valignq $1, table(%rip), %xmm1, %xmm9
	vmovdqu8 %xmm1, %xmm20
	vmovdqu8 %xmm20, %xmm1{%k3}{z}
	vmovdqu8 %xmm1, 64(%rdi){%k1}
	vmovdqu8 (%rdi), %xmm9
	vmovdqu8 %xmm20, (%rdi)
	vmovdqu8 (%rdi), %xmm1{%k1}{z}
	vmovdqu8 64(%rsi), %xmm9
	vmovdqu8 %xmm20, 64(%rsi)
	vmovdqu8 64(%rsi), %xmm1{%k1}{z}
	vmovdqu8 -128(%r13,%rax,2), %xmm9
	vmovdqu8 %xmm20, -128(%r13,%rax,2)
	vmovdqu8 -128(%r13,%rax,2), %xmm1{%k1}{z}
	vmovdqu8 4096(%rsp), %xmm9
	vmovdqu8 %xmm20, 4096(%rsp)
	vmovdqu8 4096(%rsp), %xmm1{%k1}{z}
	vmovdqu8 1(%rax), %xmm9
	vmovdqu8 %xmm20, 1(%rax)
	vmovdqu8 1(%rax), %xmm1{%k1}{z}
	vmovdqu8 table(%rip), %xmm9
	vmovdqu8 %xmm20, table(%rip)
	vmovdqu8 table(%rip), %xmm1{%k1}{z}
	vmovdqu16 %xmm1, %xmm20
	vmovdqu16 %xmm20, %xmm1{%k3}{z}
	vmovdqu16 %xmm1, 64(%rdi){%k1}
	vmovdqu16 (%rdi), %xmm9
	vmovdqu16 %xmm20, (%rdi)
	vmovdqu16 (%rdi), %xmm1{%k1}{z}
	vmovdqu16 64(%rsi), %xmm9
	vmovdqu16 %xmm20, 64(%rsi)
	vmovdqu16 64(%rsi), %xmm1{%k1}{z}
	vmovdqu16 -128(%r13,%rax,2), %xmm9
	vmovdqu16 %xmm20, -128(%r13,%rax,2)
	vmovdqu16 -128(%r13,%rax,2), %xmm1{%k1}{z}
	vmovdqu16 4096(%rsp), %xmm9
	vmovdqu16 %xmm20, 4096(%rsp)
	vmovdqu16 4096(%rsp), %xmm1{%k1}{z}
	vmovdqu16 1(%rax), %xmm9
	vmovdqu16 %xmm20, 1(%rax)
	vmovdqu16 1(%rax), %xmm1{%k1}{z}
	vmovdqu16 table(%rip), %xmm9
	vmovdqu16 %xmm20, table(%rip)
	vmovdqu16 table(%rip), %xmm1{%k1}{z}
	vmovdqu32 %xmm1, %xmm20
	vmovdqu32 %xmm20, %xmm1{%k3}{z}
	vmovdqu32 %xmm1, 64(%rdi){%k1}
	vmovdqu32 (%rdi), %xmm9
	vmovdqu32 %xmm20, (%rdi)
	vmovdqu32 (%rdi), %xmm1{%k1}{z}
	vmovdqu32 64(%rsi), %xmm9
	vmovdqu32 %xmm20, 64(%rsi)
	vmovdqu32 64(%rsi), %xmm1{%k1}{z}
	vmovdqu32 -128(%r13,%rax,2), %xmm9
	vmovdqu32 %xmm20, -128(%r13,%rax,2)
	vmovdqu32 -128(%r13,%rax,2), %xmm1{%k1}{z}
	vmovdqu32 4096(%rsp), %xmm9
	vmovdqu32 %xmm20, 4096(%rsp)
	vmovdqu32 4096(%rsp), %xmm1{%k1}{z}
	vmovdqu32 1(%rax), %xmm9
	vmovdqu32 %xmm20, 1(%rax)
	vmovdqu32 1(%rax), %xmm1{%k1}{z}
	vmovdqu32 table(%rip), %xmm9
	vmovdqu32 %xmm20, table(%rip)
	vmovdqu32 table(%rip), %xmm1{%k1}{z}
	vmovdqu64 %xmm1, %xmm20
	vmovdqu64 %xmm20, %xmm1{%k3}{z}
	vmovdqu64 %xmm1, 64(%rdi){%k1}
	vmovdqu64 (%rdi), %xmm9
	vmovdqu64 %xmm20, (%rdi)
	vmovdqu64 (%rdi), %xmm1{%k1}{z}
	vmovdqu64 64(%rsi), %xmm9
	vmovdqu64 %xmm20, 64(%rsi)
	vmovdqu64 64(%rsi), %xmm1{%k1}{z}
	vmovdqu64 -128(%r13,%rax,2), %xmm9
	vmovdqu64 %xmm20, -128(%r13,%rax,2)
	vmovdqu64 -128(%r13,%rax,2), %xmm1{%k1}{z}
	vmovdqu64 4096(%rsp), %xmm9
	vmovdqu64 %xmm20, 4096(%rsp)
	vmovdqu64 4096(%rsp), %xmm1{%k1}{z}
	vmovdqu64 1(%rax), %xmm9
	vmovdqu64 %xmm20, 1(%rax)
	vmovdqu64 1(%rax), %xmm1{%k1}{z}
	vmovdqu64 table(%rip), %xmm9
	vmovdqu64 %xmm20, table(%rip)
	vmovdqu64 table(%rip), %xmm1{%k1}{z}
	vmovdqa32 %xmm1, %xmm20
	vmovdqa32 %xmm20, %xmm1{%k3}{z}
	vmovdqa32 %xmm1, 64(%rdi){%k1}
	vmovdqa32 (%rdi), %xmm9
	vmovdqa32 %xmm20, (%rdi)
	vmovdqa32 (%rdi), %xmm1{%k1}{z}
	vmovdqa32 64(%rsi), %xmm9
	vmovdqa32 %xmm20, 64(%rsi)
	vmovdqa32 64(%rsi), %xmm1{%k1}{z}
	vmovdqa32 -128(%r13,%rax,2), %xmm9
	vmovdqa32 %xmm20, -128(%r13,%rax,2)
	vmovdqa32 -128(%r13,%rax,2), %xmm1{%k1}{z}
	vmovdqa32 4096(%rsp), %xmm9
	vmovdqa32 %xmm20, 4096(%rsp)
	vmovdqa32 4096(%rsp), %xmm1{%k1}{z}
	vmovdqa32 1(%rax), %xmm9
	vmovdqa32 %xmm20, 1(%rax)
	vmovdqa32 1(%rax), %xmm1{%k1}{z}
	vmovdqa32 table(%rip), %xmm9
	vmovdqa32 %xmm20, table(%rip)
	vmovdqa32 table(%rip), %xmm1{%k1}{z}
	vmovdqa64 %xmm1, %xmm20
	vmovdqa64 %xmm20, %xmm1{%k3}{z}
	vmovdqa64 %xmm1, 64(%rdi){%k1}
	vmovdqa64 (%rdi), %xmm9
	vmovdqa64 %xmm20, (%rdi)
	vmovdqa64 (%rdi), %xmm1{%k1}{z}
	vmovdqa64 64(%rsi), %xmm9
	vmovdqa64 %xmm20, 64(%rsi)
	vmovdqa64 64(%rsi), %xmm1{%k1}{z}
	vmovdqa64 -128(%r13,%rax,2), %xmm9
	vmovdqa64 %xmm20, -128(%r13,%rax,2)
	vmovdqa64 -128(%r13,%rax,2), %xmm1{%k1}{z}
	vmovdqa64 4096(%rsp), %xmm9
	vmovdqa64 %xmm20, 4096(%rsp)
	vmovdqa64 4096(%rsp), %xmm1{%k1}{z}
	vmovdqa64 1(%rax), %xmm9
	vmovdqa64 %xmm20, 1(%rax)
	vmovdqa64 1(%rax), %xmm1{%k1}{z}
	vmovdqa64 table(%rip), %xmm9
	vmovdqa64 %xmm20, table(%rip)
	vmovdqa64 table(%rip), %xmm1{%k1}{z}
	vprold $5, %xmm1, %xmm9
	vprold $5, 64(%rax), %xmm20
	vprolq $5, %xmm1, %xmm9
	vprolq $5, 64(%rax), %xmm20
	vprord $5, %xmm1, %xmm9
	vprord $5, 64(%rax), %xmm20
	vprorq $5, %xmm1, %xmm9
	vprorq $5, 64(%rax), %xmm20
	vpsraq $5, %xmm1, %xmm9
	vpsraq $5, 64(%rax), %xmm20
	vpsraq %xmm17, %xmm1, %xmm9
	vpsraq 32(%rax), %xmm1, %xmm20
	vpaddd %xmm20, %xmm20, %xmm20
	vpaddd 128(%rax), %xmm20, %xmm1
	vpaddq %xmm20, %xmm20, %xmm20
	vpaddq 128(%rax), %xmm20, %xmm1
	vpshufb %xmm20, %xmm20, %xmm20
	vpshufb 128(%rax), %xmm20, %xmm1
	vaesenc %xmm20, %xmm20, %xmm20
	vaesenc 128(%rax), %xmm20, %xmm1
	vaesenclast %xmm20, %xmm20, %xmm20
	vaesenclast 128(%rax), %xmm20, %xmm1
	vaesdec %xmm20, %xmm20, %xmm20
	vaesdec 128(%rax), %xmm20, %xmm1
	vaesdeclast %xmm20, %xmm20, %xmm20
	vaesdeclast 128(%rax), %xmm20, %xmm1
	vpshufd $0x4e, %xmm20, %xmm1
	vpshufd $0x4e, 64(%rax), %xmm20
	vpclmulqdq $0x11, %xmm20, %xmm1, %xmm9
	vpclmulqdq $1, 64(%rax), %xmm20, %xmm9
	vpandd %ymm2, %ymm12, %ymm31
	vpandd %ymm12, %ymm31, %ymm2{%k1}
	vpandd %ymm31, %ymm2, %ymm12{%k7}{z}
	vpandd (%rdi), %ymm2, %ymm12
	vpandd 64(%rsi), %ymm2, %ymm12
	vpandd -128(%r13,%rax,2), %ymm2, %ymm12
	vpandd 4096(%rsp), %ymm2, %ymm12
	vpandd 1(%rax), %ymm2, %ymm12
	vpandd table(%rip), %ymm2, %ymm12
	vpandq %ymm2, %ymm12, %ymm31
	vpandq %ymm12, %ymm31, %ymm2{%k1}
	vpandq %ymm31, %ymm2, %ymm12{%k7}{z}
	vpandq (%rdi), %ymm2, %ymm12
	vpandq 64(%rsi), %ymm2, %ymm12
	vpandq -128(%r13,%rax,2), %ymm2, %ymm12
	vpandq 4096(%rsp), %ymm2, %ymm12
	vpandq 1(%rax), %ymm2, %ymm12
	vpandq table(%rip), %ymm2, %ymm12
	vpandnd %ymm2, %ymm12, %ymm31
	vpandnd %ymm12, %ymm31, %ymm2{%k1}
	vpandnd %ymm31, %ymm2, %ymm12{%k7}{z}
	vpandnd (%rdi), %ymm2, %ymm12
	vpandnd 64(%rsi), %ymm2, %ymm12
	vpandnd -128(%r13,%rax,2), %ymm2, %ymm12
	vpandnd 4096(%rsp), %ymm2, %ymm12
	vpandnd 1(%rax), %ymm2, %ymm12
	vpandnd table(%rip), %ymm2, %ymm12
	vpandnq %ymm2, %ymm12, %ymm31
	vpandnq %ymm12, %ymm31, %ymm2{%k1}
	vpandnq %ymm31, %ymm2, %ymm12{%k7}{z}
	vpandnq (%rdi), %ymm2, %ymm12
	vpandnq 64(%rsi), %ymm2, %ymm12
	vpandnq -128(%r13,%rax,2), %ymm2, %ymm12
	vpandnq 4096(%rsp), %ymm2, %ymm12
	vpandnq 1(%rax), %ymm2, %ymm12
	vpandnq table(%rip), %ymm2, %ymm12
	vpord %ymm2, %ymm12, %ymm31
	vpord %ymm12, %ymm31, %ymm2{%k1}
	vpord %ymm31, %ymm2, %ymm12{%k7}{z}
	vpord (%rdi), %ymm2, %ymm12
	vpord 64(%rsi), %ymm2, %ymm12
	vpord -128(%r13,%rax,2), %ymm2, %ymm12
	vpord 4096(%rsp), %ymm2, %ymm12
	vpord 1(%rax), %ymm2, %ymm12
	vpord table(%rip), %ymm2, %ymm12
	vporq %ymm2, %ymm12, %ymm31
	vporq %ymm12, %ymm31, %ymm2{%k1}
	vporq %ymm31, %ymm2, %ymm12{%k7}{z}
	vporq (%rdi), %ymm2, %ymm12
	vporq 64(%rsi), %ymm2, %ymm12
	vporq -128(%r13,%rax,2), %ymm2, %ymm12
	vporq 4096(%rsp), %ymm2, %ymm12
	vporq 1(%rax), %ymm2, %ymm12
	vporq table(%rip), %ymm2, %ymm12
	vpxord %ymm2, %ymm12, %ymm31
	vpxord %ymm12, %ymm31, %ymm2{%k1}
	vpxord %ymm31, %ymm2, %ymm12{%k7}{z}
	vpxord (%rdi), %ymm2, %ymm12
	vpxord 64(%rsi), %ymm2, %ymm12
	vpxord -128(%r13,%rax,2), %ymm2, %ymm12
	vpxord 4096(%rsp), %ymm2, %ymm12
	vpxord 1(%rax), %ymm2, %ymm12
	vpxord table(%rip), %ymm2, %ymm12
	vpxorq %ymm2, %ymm12, %ymm31
	vpxorq %ymm12, %ymm31, %ymm2{%k1}
	vpxorq %ymm31, %ymm2, %ymm12{%k7}{z}
	vpxorq (%rdi), %ymm2, %ymm12
	vpxorq 64(%rsi), %ymm2, %ymm12
	vpxorq -128(%r13,%rax,2), %ymm2, %ymm12
	vpxorq 4096(%rsp), %ymm2, %ymm12
	vpxorq 1(%rax), %ymm2, %ymm12
	vpxorq table(%rip), %ymm2, %ymm12
	vpternlogd $0x96, %ymm2, %ymm12, %ymm31
	vpternlogd $3, %ymm31, %ymm2, %ymm12{%k2}
	vpternlogd $1, (%rdi), %ymm2, %ymm12
	vpternlogd $1, 64(%rsi), %ymm2, %ymm12
	vpternlogd $1, -128(%r13,%rax,2), %ymm2, %ymm12
	vpternlogd $1, 4096(%rsp), %ymm2, %ymm12
	vpternlogd $1, 1(%rax), %ymm2, %ymm12
	vpternlogd $1, table(%rip), %ymm2, %ymm12
	vpternlogq $0x96, %ymm2, %ymm12, %ymm31
	vpternlogq $3, %ymm31, %ymm2, %ymm12{%k2}
	vpternlogq $1, (%rdi), %ymm2, %ymm12
	vpternlogq $1, 64(%rsi), %ymm2, %ymm12
	vpternlogq $1, -128(%r13,%rax,2), %ymm2, %ymm12
	vpternlogq $1, 4096(%rsp), %ymm2, %ymm12
	vpternlogq $1, 1(%rax), %ymm2, %ymm12
	vpternlogq $1, table(%rip), %ymm2, %ymm12
	valignd $0x96, %ymm2, %ymm12, %ymm31
	valignd $3, %ymm31, %ymm2, %ymm12{%k2}
	valignd $1, (%rdi), %ymm2, %ymm12
	valignd $1, 64(%rsi), %ymm2, %ymm12
	valignd $1, -128(%r13,%rax,2), %ymm2, %ymm12
	valignd $1, 4096(%rsp), %ymm2, %ymm12
	valignd $1, 1(%rax), %ymm2, %ymm12
	valignd $1, table(%rip), %ymm2, %ymm12
	valignq $0x96, %ymm2, %ymm12, %ymm31
	valignq $3, %ymm31, %ymm2, %ymm12{%k2}
	valignq $1, (%rdi), %ymm2, %ymm12
	valignq $1, 64(%rsi), %ymm2, %ymm12
	valignq $1, -128(%r13,%rax,2), %ymm2, %ymm12
	valignq $1, 4096(%rsp), %ymm2, %ymm12
	valignq $1, 1(%rax), %ymm2, %ymm12
	valignq $1, table(%rip), %ymm2, %ymm12
	vmovdqu8 %ymm2, %ymm31
	vmovdqu8 %ymm31, %ymm2{%k3}{z}
	vmovdqu8 %ymm2, 64(%rdi){%k1}
	vmovdqu8 (%rdi), %ymm12
	vmovdqu8 %ymm31, (%rdi)
	vmovdqu8 (%rdi), %ymm2{%k1}{z}
	vmovdqu8 64(%rsi), %ymm12
	vmovdqu8 %ymm31, 64(%rsi)
	vmovdqu8 64(%rsi), %ymm2{%k1}{z}
	vmovdqu8 -128(%r13,%rax,2), %ymm12
	vmovdqu8 %ymm31, -128(%r13,%rax,2)
	vmovdqu8 -128(%r13,%rax,2), %ymm2{%k1}{z}
	vmovdqu8 4096(%rsp), %ymm12
	vmovdqu8 %ymm31, 4096(%rsp)
	vmovdqu8 4096(%rsp), %ymm2{%k1}{z}
	vmovdqu8 1(%rax), %ymm12
	vmovdqu8 %ymm31, 1(%rax)
	vmovdqu8 1(%rax), %ymm2{%k1}{z}
	vmovdqu8 table(%rip), %ymm12
	vmovdqu8 %ymm31, table(%rip)
	vmovdqu8 table(%rip), %ymm2{%k1}{z}
	vmovdqu16 %ymm2, %ymm31
	vmovdqu16 %ymm31, %ymm2{%k3}{z}
	vmovdqu16 %ymm2, 64(%rdi){%k1}
	vmovdqu16 (%rdi), %ymm12
	vmovdqu16 %ymm31, (%rdi)
	vmovdqu16 (%rdi), %ymm2{%k1}{z}
	vmovdqu16 64(%rsi), %ymm12
	vmovdqu16 %ymm31, 64(%rsi)
	vmovdqu16 64(%rsi), %ymm2{%k1}{z}
	vmovdqu16 -128(%r13,%rax,2), %ymm12
	vmovdqu16 %ymm31, -128(%r13,%rax,2)
	vmovdqu16 -128(%r13,%rax,2), %ymm2{%k1}{z}
	vmovdqu16 4096(%rsp), %ymm12
	vmovdqu16 %ymm31, 4096(%rsp)
	vmovdqu16 4096(%rsp), %ymm2{%k1}{z}
	vmovdqu16 1(%rax), %ymm12
	vmovdqu16 %ymm31, 1(%rax)
	vmovdqu16 1(%rax), %ymm2{%k1}{z}
	vmovdqu16 table(%rip), %ymm12
	vmovdqu16 %ymm31, table(%rip)
	vmovdqu16 table(%rip), %ymm2{%k1}{z}
	vmovdqu32 %ymm2, %ymm31
	vmovdqu32 %ymm31, %ymm2{%k3}{z}
	vmovdqu32 %ymm2, 64(%rdi){%k1}
	vmovdqu32 (%rdi), %ymm12
	vmovdqu32 %ymm31, (%rdi)
	vmovdqu32 (%rdi), %ymm2{%k1}{z}
	vmovdqu32 64(%rsi), %ymm12
	vmovdqu32 %ymm31, 64(%rsi)
	vmovdqu32 64(%rsi), %ymm2{%k1}{z}
	vmovdqu32 -128(%r13,%rax,2), %ymm12
	vmovdqu32 %ymm31, -128(%r13,%rax,2)
	vmovdqu32 -128(%r13,%rax,2), %ymm2{%k1}{z}
	vmovdqu32 4096(%rsp), %ymm12
	vmovdqu32 %ymm31, 4096(%rsp)
	vmovdqu32 4096(%rsp), %ymm2{%k1}{z}
	vmovdqu32 1(%rax), %ymm12
	vmovdqu32 %ymm31, 1(%rax)
	vmovdqu32 1(%rax), %ymm2{%k1}{z}
	vmovdqu32 table(%rip), %ymm12
	vmovdqu32 %ymm31, table(%rip)
	vmovdqu32 table(%rip), %ymm2{%k1}{z}
	vmovdqu64 %ymm2, %ymm31
	vmovdqu64 %ymm31, %ymm2{%k3}{z}
	vmovdqu64 %ymm2, 64(%rdi){%k1}
	vmovdqu64 (%rdi), %ymm12
	vmovdqu64 %ymm31, (%rdi)
	vmovdqu64 (%rdi), %ymm2{%k1}{z}
	vmovdqu64 64(%rsi), %ymm12
	vmovdqu64 %ymm31, 64(%rsi)
	vmovdqu64 64(%rsi), %ymm2{%k1}{z}
	vmovdqu64 -128(%r13,%rax,2), %ymm12
	vmovdqu64 %ymm31, -128(%r13,%rax,2)
	vmovdqu64 -128(%r13,%rax,2), %ymm2{%k1}{z}
	vmovdqu64 4096(%rsp), %ymm12
	vmovdqu64 %ymm31, 4096(%rsp)
	vmovdqu64 4096(%rsp), %ymm2{%k1}{z}
	vmovdqu64 1(%rax), %ymm12
	vmovdqu64 %ymm31, 1(%rax)
	vmovdqu64 1(%rax), %ymm2{%k1}{z}
	vmovdqu64 table(%rip), %ymm12
	vmovdqu64 %ymm31, table(%rip)
	vmovdqu64 table(%rip), %ymm2{%k1}{z}
	vmovdqa32 %ymm2, %ymm31
	vmovdqa32 %ymm31, %ymm2{%k3}{z}
	vmovdqa32 %ymm2, 64(%rdi){%k1}
	vmovdqa32 (%rdi), %ymm12
	vmovdqa32 %ymm31, (%rdi)
	vmovdqa32 (%rdi), %ymm2{%k1}{z}
	vmovdqa32 64(%rsi), %ymm12
	vmovdqa32 %ymm31, 64(%rsi)
	vmovdqa32 64(%rsi), %ymm2{%k1}{z}
	vmovdqa32 -128(%r13,%rax,2), %ymm12
	vmovdqa32 %ymm31, -128(%r13,%rax,2)
	vmovdqa32 -128(%r13,%rax,2), %ymm2{%k1}{z}
	vmovdqa32 4096(%rsp), %ymm12
	vmovdqa32 %ymm31, 4096(%rsp)
	vmovdqa32 4096(%rsp), %ymm2{%k1}{z}
	vmovdqa32 1(%rax), %ymm12
	vmovdqa32 %ymm31, 1(%rax)
	vmovdqa32 1(%rax), %ymm2{%k1}{z}
	vmovdqa32 table(%rip), %ymm12
	vmovdqa32 %ymm31, table(%rip)
	vmovdqa32 table(%rip), %ymm2{%k1}{z}
	vmovdqa64 %ymm2, %ymm31
	vmovdqa64 %ymm31, %ymm2{%k3}{z}
	vmovdqa64 %ymm2, 64(%rdi){%k1}
	vmovdqa64 (%rdi), %ymm12
	vmovdqa64 %ymm31, (%rdi)
	vmovdqa64 (%rdi), %ymm2{%k1}{z}
	vmovdqa64 64(%rsi), %ymm12
	vmovdqa64 %ymm31, 64(%rsi)
	vmovdqa64 64(%rsi), %ymm2{%k1}{z}
	vmovdqa64 -128(%r13,%rax,2), %ymm12
	vmovdqa64 %ymm31, -128(%r13,%rax,2)
	vmovdqa64 -128(%r13,%rax,2), %ymm2{%k1}{z}
	vmovdqa64 4096(%rsp), %ymm12
	vmovdqa64 %ymm31, 4096(%rsp)
	vmovdqa64 4096(%rsp), %ymm2{%k1}{z}
	vmovdqa64 1(%rax), %ymm12
	vmovdqa64 %ymm31, 1(%rax)
	vmovdqa64 1(%rax), %ymm2{%k1}{z}
	vmovdqa64 table(%rip), %ymm12
	vmovdqa64 %ymm31, table(%rip)
	vmovdqa64 table(%rip), %ymm2{%k1}{z}
	vprold $5, %ymm2, %ymm12
	vprold $5, 64(%rax), %ymm31
	vprolq $5, %ymm2, %ymm12
	vprolq $5, 64(%rax), %ymm31
	vprord $5, %ymm2, %ymm12
	vprord $5, 64(%rax), %ymm31
	vprorq $5, %ymm2, %ymm12
	vprorq $5, 64(%rax), %ymm31
	vpsraq $5, %ymm2, %ymm12
	vpsraq $5, 64(%rax), %ymm31
	vpsraq %xmm17, %ymm2, %ymm12
	vpsraq 32(%rax), %ymm2, %ymm31
	vpaddd %ymm31, %ymm31, %ymm31
	vpaddd 128(%rax), %ymm31, %ymm2
	vpaddq %ymm31, %ymm31, %ymm31
	vpaddq 128(%rax), %ymm31, %ymm2
	vpshufb %ymm31, %ymm31, %ymm31
	vpshufb 128(%rax), %ymm31, %ymm2
	vaesenc %ymm31, %ymm31, %ymm31
	vaesenc 128(%rax), %ymm31, %ymm2
	vaesenclast %ymm31, %ymm31, %ymm31
	vaesenclast 128(%rax), %ymm31, %ymm2
	vaesdec %ymm31, %ymm31, %ymm31
	vaesdec 128(%rax), %ymm31, %ymm2
	vaesdeclast %ymm31, %ymm31, %ymm31
	vaesdeclast 128(%rax), %ymm31, %ymm2
	vpshufd $0x4e, %ymm31, %ymm2
	vpshufd $0x4e, 64(%rax), %ymm31
	vpclmulqdq $0x11, %ymm31, %ymm2, %ymm12
	vpclmulqdq $1, 64(%rax), %ymm31, %ymm12
	vpandd %zmm3, %zmm14, %zmm25
	vpandd %zmm14, %zmm25, %zmm3{%k1}
	vpandd %zmm25, %zmm3, %zmm14{%k7}{z}
	vpandd (%rdi), %zmm3, %zmm14
	vpandd 64(%rsi), %zmm3, %zmm14
	vpandd -128(%r13,%rax,2), %zmm3, %zmm14
	vpandd 4096(%rsp), %zmm3, %zmm14
	vpandd 1(%rax), %zmm3, %zmm14
	vpandd table(%rip), %zmm3, %zmm14
	vpandq %zmm3, %zmm14, %zmm25
	vpandq %zmm14, %zmm25, %zmm3{%k1}
	vpandq %zmm25, %zmm3, %zmm14{%k7}{z}
	vpandq (%rdi), %zmm3, %zmm14
	vpandq 64(%rsi), %zmm3, %zmm14
	vpandq -128(%r13,%rax,2), %zmm3, %zmm14
	vpandq 4096(%rsp), %zmm3, %zmm14
	vpandq 1(%rax), %zmm3, %zmm14
	vpandq table(%rip), %zmm3, %zmm14
	vpandnd %zmm3, %zmm14, %zmm25
	vpandnd %zmm14, %zmm25, %zmm3{%k1}
	vpandnd %zmm25, %zmm3, %zmm14{%k7}{z}
	vpandnd (%rdi), %zmm3, %zmm14
	vpandnd 64(%rsi), %zmm3, %zmm14
	vpandnd -128(%r13,%rax,2), %zmm3, %zmm14
	vpandnd 4096(%rsp), %zmm3, %zmm14
	vpandnd 1(%rax), %zmm3, %zmm14
	vpandnd table(%rip), %zmm3, %zmm14
	vpandnq %zmm3, %zmm14, %zmm25
	vpandnq %zmm14, %zmm25, %zmm3{%k1}
	vpandnq %zmm25, %zmm3, %zmm14{%k7}{z}
	vpandnq (%rdi), %zmm3, %zmm14
	vpandnq 64(%rsi), %zmm3, %zmm14
	vpandnq -128(%r13,%rax,2), %zmm3, %zmm14
	vpandnq 4096(%rsp), %zmm3, %zmm14
	vpandnq 1(%rax), %zmm3, %zmm14
	vpandnq table(%rip), %zmm3, %zmm14
	vpord %zmm3, %zmm14, %zmm25
	vpord %zmm14, %zmm25, %zmm3{%k1}
	vpord %zmm25, %zmm3, %zmm14{%k7}{z}
	vpord (%rdi), %zmm3, %zmm14
	vpord 64(%rsi), %zmm3, %zmm14
	vpord -128(%r13,%rax,2), %zmm3, %zmm14
	vpord 4096(%rsp), %zmm3, %zmm14
	vpord 1(%rax), %zmm3, %zmm14
	vpord table(%rip), %zmm3, %zmm14
	vporq %zmm3, %zmm14, %zmm25
	vporq %zmm14, %zmm25, %zmm3{%k1}
	vporq %zmm25, %zmm3, %zmm14{%k7}{z}
	vporq (%rdi), %zmm3, %zmm14
	vporq 64(%rsi), %zmm3, %zmm14
	vporq -128(%r13,%rax,2), %zmm3, %zmm14
	vporq 4096(%rsp), %zmm3, %zmm14
	vporq 1(%rax), %zmm3, %zmm14
	vporq table(%rip), %zmm3, %zmm14
	vpxord %zmm3, %zmm14, %zmm25
	vpxord %zmm14, %zmm25, %zmm3{%k1}
	vpxord %zmm25, %zmm3, %zmm14{%k7}{z}
	vpxord (%rdi), %zmm3, %zmm14
	vpxord 64(%rsi), %zmm3, %zmm14
	vpxord -128(%r13,%rax,2), %zmm3, %zmm14
	vpxord 4096(%rsp), %zmm3, %zmm14
	vpxord 1(%rax), %zmm3, %zmm14
	vpxord table(%rip), %zmm3, %zmm14
	vpxorq %zmm3, %zmm14, %zmm25
	vpxorq %zmm14, %zmm25, %zmm3{%k1}
	vpxorq %zmm25, %zmm3, %zmm14{%k7}{z}
	vpxorq (%rdi), %zmm3, %zmm14
	vpxorq 64(%rsi), %zmm3, %zmm14
	vpxorq -128(%r13,%rax,2), %zmm3, %zmm14
	vpxorq 4096(%rsp), %zmm3, %zmm14
	vpxorq 1(%rax), %zmm3, %zmm14
	vpxorq table(%rip), %zmm3, %zmm14
	vpternlogd $0x96, %zmm3, %zmm14, %zmm25
	vpternlogd $3, %zmm25, %zmm3, %zmm14{%k2}
	vpternlogd $1, (%rdi), %zmm3, %zmm14
	vpternlogd $1, 64(%rsi), %zmm3, %zmm14
	vpternlogd $1, -128(%r13,%rax,2), %zmm3, %zmm14
	vpternlogd $1, 4096(%rsp), %zmm3, %zmm14
	vpternlogd $1, 1(%rax), %zmm3, %zmm14
	vpternlogd $1, table(%rip), %zmm3, %zmm14
	vpternlogq $0x96, %zmm3, %zmm14, %zmm25
	vpternlogq $3, %zmm25, %zmm3, %zmm14{%k2}
	vpternlogq $1, (%rdi), %zmm3, %zmm14
	vpternlogq $1, 64(%rsi), %zmm3, %zmm14
	vpternlogq $1, -128(%r13,%rax,2), %zmm3, %zmm14
	vpternlogq $1, 4096(%rsp), %zmm3, %zmm14
	vpternlogq $1, 1(%rax), %zmm3, %zmm14
	vpternlogq $1, table(%rip), %zmm3, %zmm14
	valignd $0x96, %zmm3, %zmm14, %zmm25
	valignd $3, %zmm25, %zmm3, %zmm14{%k2}
	valignd $1, (%rdi), %zmm3, %zmm14
	valignd $1, 64(%rsi), %zmm3, %zmm14
	valignd $1, -128(%r13,%rax,2), %zmm3, %zmm14
	valignd $1, 4096(%rsp), %zmm3, %zmm14
	valignd $1, 1(%rax), %zmm3, %zmm14
	valignd $1, table(%rip), %zmm3, %zmm14
	valignq $0x96, %zmm3, %zmm14, %zmm25
	valignq $3, %zmm25, %zmm3, %zmm14{%k2}
	valignq $1, (%rdi), %zmm3, %zmm14
	valignq $1, 64(%rsi), %zmm3, %zmm14
	valignq $1, -128(%r13,%rax,2), %zmm3, %zmm14
	valignq $1, 4096(%rsp), %zmm3, %zmm14
	valignq $1, 1(%rax), %zmm3, %zmm14
	valignq $1, table(%rip), %zmm3, %zmm14
	vmovdqu8 %zmm3, %zmm25
	vmovdqu8 %zmm25, %zmm3{%k3}{z}
	vmovdqu8 %zmm3, 64(%rdi){%k1}
	vmovdqu8 (%rdi), %zmm14
	vmovdqu8 %zmm25, (%rdi)
	vmovdqu8 (%rdi), %zmm3{%k1}{z}
	vmovdqu8 64(%rsi), %zmm14
	vmovdqu8 %zmm25, 64(%rsi)
	vmovdqu8 64(%rsi), %zmm3{%k1}{z}
	vmovdqu8 -128(%r13,%rax,2), %zmm14
	vmovdqu8 %zmm25, -128(%r13,%rax,2)
	vmovdqu8 -128(%r13,%rax,2), %zmm3{%k1}{z}
	vmovdqu8 4096(%rsp), %zmm14
	vmovdqu8 %zmm25, 4096(%rsp)
	vmovdqu8 4096(%rsp), %zmm3{%k1}{z}
	vmovdqu8 1(%rax), %zmm14
	vmovdqu8 %zmm25, 1(%rax)
	vmovdqu8 1(%rax), %zmm3{%k1}{z}
	vmovdqu8 table(%rip), %zmm14
	vmovdqu8 %zmm25, table(%rip)
	vmovdqu8 table(%rip), %zmm3{%k1}{z}
	vmovdqu16 %zmm3, %zmm25
	vmovdqu16 %zmm25, %zmm3{%k3}{z}
	vmovdqu16 %zmm3, 64(%rdi){%k1}
	vmovdqu16 (%rdi), %zmm14
	vmovdqu16 %zmm25, (%rdi)
	vmovdqu16 (%rdi), %zmm3{%k1}{z}
	vmovdqu16 64(%rsi), %zmm14
	vmovdqu16 %zmm25, 64(%rsi)
	vmovdqu16 64(%rsi), %zmm3{%k1}{z}
	vmovdqu16 -128(%r13,%rax,2), %zmm14
	vmovdqu16 %zmm25, -128(%r13,%rax,2)
	vmovdqu16 -128(%r13,%rax,2), %zmm3{%k1}{z}
	vmovdqu16 4096(%rsp), %zmm14
	vmovdqu16 %zmm25, 4096(%rsp)
	vmovdqu16 4096(%rsp), %zmm3{%k1}{z}
	vmovdqu16 1(%rax), %zmm14
	vmovdqu16 %zmm25, 1(%rax)
	vmovdqu16 1(%rax), %zmm3{%k1}{z}
	vmovdqu16 table(%rip), %zmm14
	vmovdqu16 %zmm25, table(%rip)
	vmovdqu16 table(%rip), %zmm3{%k1}{z}
	vmovdqu32 %zmm3, %zmm25
	vmovdqu32 %zmm25, %zmm3{%k3}{z}
	vmovdqu32 %zmm3, 64(%rdi){%k1}
	vmovdqu32 (%rdi), %zmm14
	vmovdqu32 %zmm25, (%rdi)
	vmovdqu32 (%rdi), %zmm3{%k1}{z}
	vmovdqu32 64(%rsi), %zmm14
	vmovdqu32 %zmm25, 64(%rsi)
	vmovdqu32 64(%rsi), %zmm3{%k1}{z}
	vmovdqu32 -128(%r13,%rax,2), %zmm14
	vmovdqu32 %zmm25, -128(%r13,%rax,2)
	vmovdqu32 -128(%r13,%rax,2), %zmm3{%k1}{z}
	vmovdqu32 4096(%rsp), %zmm14
	vmovdqu32 %zmm25, 4096(%rsp)
	vmovdqu32 4096(%rsp), %zmm3{%k1}{z}
	vmovdqu32 1(%rax), %zmm14
	vmovdqu32 %zmm25, 1(%rax)
	vmovdqu32 1(%rax), %zmm3{%k1}{z}
	vmovdqu32 table(%rip), %zmm14
	vmovdqu32 %zmm25, table(%rip)
	vmovdqu32 table(%rip), %zmm3{%k1}{z}
	vmovdqu64 %zmm3, %zmm25
	vmovdqu64 %zmm25, %zmm3{%k3}{z}
	vmovdqu64 %zmm3, 64(%rdi){%k1}
	vmovdqu64 (%rdi), %zmm14
	vmovdqu64 %zmm25, (%rdi)
	vmovdqu64 (%rdi), %zmm3{%k1}{z}
	vmovdqu64 64(%rsi), %zmm14
	vmovdqu64 %zmm25, 64(%rsi)
	vmovdqu64 64(%rsi), %zmm3{%k1}{z}
	vmovdqu64 -128(%r13,%rax,2), %zmm14
	vmovdqu64 %zmm25, -128(%r13,%rax,2)
	vmovdqu64 -128(%r13,%rax,2), %zmm3{%k1}{z}
	vmovdqu64 4096(%rsp), %zmm14
	vmovdqu64 %zmm25, 4096(%rsp)
	vmovdqu64 4096(%rsp), %zmm3{%k1}{z}
	vmovdqu64 1(%rax), %zmm14
	vmovdqu64 %zmm25, 1(%rax)
	vmovdqu64 1(%rax), %zmm3{%k1}{z}
	vmovdqu64 table(%rip), %zmm14
	vmovdqu64 %zmm25, table(%rip)
	vmovdqu64 table(%rip), %zmm3{%k1}{z}
	vmovdqa32 %zmm3, %zmm25
	vmovdqa32 %zmm25, %zmm3{%k3}{z}
	vmovdqa32 %zmm3, 64(%rdi){%k1}
	vmovdqa32 (%rdi), %zmm14
	vmovdqa32 %zmm25, (%rdi)
	vmovdqa32 (%rdi), %zmm3{%k1}{z}
	vmovdqa32 64(%rsi), %zmm14
	vmovdqa32 %zmm25, 64(%rsi)
	vmovdqa32 64(%rsi), %zmm3{%k1}{z}
	vmovdqa32 -128(%r13,%rax,2), %zmm14
	vmovdqa32 %zmm25, -128(%r13,%rax,2)
	vmovdqa32 -128(%r13,%rax,2), %zmm3{%k1}{z}
	vmovdqa32 4096(%rsp), %zmm14
	vmovdqa32 %zmm25, 4096(%rsp)
	vmovdqa32 4096(%rsp), %zmm3{%k1}{z}
	vmovdqa32 1(%rax), %zmm14
	vmovdqa32 %zmm25, 1(%rax)
	vmovdqa32 1(%rax), %zmm3{%k1}{z}
	vmovdqa32 table(%rip), %zmm14
	vmovdqa32 %zmm25, table(%rip)
	vmovdqa32 table(%rip), %zmm3{%k1}{z}
	vmovdqa64 %zmm3, %zmm25
	vmovdqa64 %zmm25, %zmm3{%k3}{z}
	vmovdqa64 %zmm3, 64(%rdi){%k1}
	vmovdqa64 (%rdi), %zmm14
	vmovdqa64 %zmm25, (%rdi)
	vmovdqa64 (%rdi), %zmm3{%k1}{z}
	vmovdqa64 64(%rsi), %zmm14
	vmovdqa64 %zmm25, 64(%rsi)
	vmovdqa64 64(%rsi), %zmm3{%k1}{z}
	vmovdqa64 -128(%r13,%rax,2), %zmm14
	vmovdqa64 %zmm25, -128(%r13,%rax,2)
	vmovdqa64 -128(%r13,%rax,2), %zmm3{%k1}{z}
	vmovdqa64 4096(%rsp), %zmm14
	vmovdqa64 %zmm25, 4096(%rsp)
	vmovdqa64 4096(%rsp), %zmm3{%k1}{z}
	vmovdqa64 1(%rax), %zmm14
	vmovdqa64 %zmm25, 1(%rax)
	vmovdqa64 1(%rax), %zmm3{%k1}{z}
	vmovdqa64 table(%rip), %zmm14
	vmovdqa64 %zmm25, table(%rip)
	vmovdqa64 table(%rip), %zmm3{%k1}{z}
	vprold $5, %zmm3, %zmm14
	vprold $5, 64(%rax), %zmm25
	vprolq $5, %zmm3, %zmm14
	vprolq $5, 64(%rax), %zmm25
	vprord $5, %zmm3, %zmm14
	vprord $5, 64(%rax), %zmm25
	vprorq $5, %zmm3, %zmm14
	vprorq $5, 64(%rax), %zmm25
	vpsraq $5, %zmm3, %zmm14
	vpsraq $5, 64(%rax), %zmm25
	vpsraq %xmm17, %zmm3, %zmm14
	vpsraq 32(%rax), %zmm3, %zmm25
	vpaddd %zmm25, %zmm25, %zmm25
	vpaddd 128(%rax), %zmm25, %zmm3
	vpaddq %zmm25, %zmm25, %zmm25
	vpaddq 128(%rax), %zmm25, %zmm3
	vpshufb %zmm25, %zmm25, %zmm25
	vpshufb 128(%rax), %zmm25, %zmm3
	vaesenc %zmm25, %zmm25, %zmm25
	vaesenc 128(%rax), %zmm25, %zmm3
	vaesenclast %zmm25, %zmm25, %zmm25
	vaesenclast 128(%rax), %zmm25, %zmm3
	vaesdec %zmm25, %zmm25, %zmm25
	vaesdec 128(%rax), %zmm25, %zmm3
	vaesdeclast %zmm25, %zmm25, %zmm25
	vaesdeclast 128(%rax), %zmm25, %zmm3
	vpshufd $0x4e, %zmm25, %zmm3
	vpshufd $0x4e, 64(%rax), %zmm25
	vpclmulqdq $0x11, %zmm25, %zmm3, %zmm14
	vpclmulqdq $1, 64(%rax), %zmm25, %zmm14
	vinsertf32x4 $1, %xmm5, %ymm1, %ymm11
	vinsertf32x4 $1, 32(%rax), %ymm22, %ymm11{%k1}
	vextractf32x4 $1, %ymm1, %xmm5
	vextractf32x4 $1, %ymm22, 32(%rax)
	vinsertf64x2 $1, %xmm5, %ymm1, %ymm11
	vinsertf64x2 $1, 32(%rax), %ymm22, %ymm11{%k1}
	vextractf64x2 $1, %ymm1, %xmm5
	vextractf64x2 $1, %ymm22, 32(%rax)
	vinserti32x4 $1, %xmm5, %ymm1, %ymm11
	vinserti32x4 $1, 32(%rax), %ymm22, %ymm11{%k1}
	vextracti32x4 $1, %ymm1, %xmm5
	vextracti32x4 $1, %ymm22, 32(%rax)
	vinserti64x2 $1, %xmm5, %ymm1, %ymm11
	vinserti64x2 $1, 32(%rax), %ymm22, %ymm11{%k1}
	vextracti64x2 $1, %ymm1, %xmm5
	vextracti64x2 $1, %ymm22, 32(%rax)
	vbroadcasti32x4 (%rax), %ymm1
	vbroadcasti32x4 32(%rax), %ymm22{%k1}
	vbroadcasti64x2 (%rax), %ymm1
	vbroadcasti64x2 32(%rax), %ymm22{%k1}
	vinsertf32x4 $1, %xmm5, %zmm1, %zmm11
	vinsertf32x4 $1, 32(%rax), %zmm22, %zmm11{%k1}
	vextractf32x4 $1, %zmm1, %xmm5
	vextractf32x4 $1, %zmm22, 32(%rax)
	vinsertf64x2 $1, %xmm5, %zmm1, %zmm11
	vinsertf64x2 $1, 32(%rax), %zmm22, %zmm11{%k1}
	vextractf64x2 $1, %zmm1, %xmm5
	vextractf64x2 $1, %zmm22, 32(%rax)
	vinserti32x4 $1, %xmm5, %zmm1, %zmm11
	vinserti32x4 $1, 32(%rax), %zmm22, %zmm11{%k1}
	vextracti32x4 $1, %zmm1, %xmm5
	vextracti32x4 $1, %zmm22, 32(%rax)
	vinserti64x2 $1, %xmm5, %zmm1, %zmm11
	vinserti64x2 $1, 32(%rax), %zmm22, %zmm11{%k1}
	vextracti64x2 $1, %zmm1, %xmm5
	vextracti64x2 $1, %zmm22, 32(%rax)
	vbroadcasti32x4 (%rax), %zmm1
	vbroadcasti32x4 32(%rax), %zmm22{%k1}
	vbroadcasti64x2 (%rax), %zmm1
	vbroadcasti64x2 32(%rax), %zmm22{%k1}
	vinsertf32x8 $1, %ymm5, %zmm1, %zmm2
	vinsertf32x8 $1, 64(%rax), %zmm21, %zmm2
	vextractf32x8 $1, %zmm20, %ymm5
	vextractf32x8 $1, %zmm1, 64(%rax)
	vinsertf64x4 $1, %ymm5, %zmm1, %zmm2
	vinsertf64x4 $1, 64(%rax), %zmm21, %zmm2
	vextractf64x4 $1, %zmm20, %ymm5
	vextractf64x4 $1, %zmm1, 64(%rax)
	vinserti32x8 $1, %ymm5, %zmm1, %zmm2
	vinserti32x8 $1, 64(%rax), %zmm21, %zmm2
	vextracti32x8 $1, %zmm20, %ymm5
	vextracti32x8 $1, %zmm1, 64(%rax)
	vinserti64x4 $1, %ymm5, %zmm1, %zmm2
	vinserti64x4 $1, 64(%rax), %zmm21, %zmm2
	vextracti64x4 $1, %zmm20, %ymm5
	vextracti64x4 $1, %zmm1, 64(%rax)
	vshuff32x4 $2, %ymm1, %ymm2, %ymm3
	vshuff32x4 $2, 128(%rax), %ymm20, %ymm3
	vshuff32x4 $2, %zmm1, %zmm2, %zmm3
	vshuff32x4 $2, 128(%rax), %zmm20, %zmm3
	vshuff64x2 $2, %ymm1, %ymm2, %ymm3
	vshuff64x2 $2, 128(%rax), %ymm20, %ymm3
	vshuff64x2 $2, %zmm1, %zmm2, %zmm3
	vshuff64x2 $2, 128(%rax), %zmm20, %zmm3
	vshufi32x4 $2, %ymm1, %ymm2, %ymm3
	vshufi32x4 $2, 128(%rax), %ymm20, %ymm3
	vshufi32x4 $2, %zmm1, %zmm2, %zmm3
	vshufi32x4 $2, 128(%rax), %zmm20, %zmm3
	vshufi64x2 $2, %ymm1, %ymm2, %ymm3
	vshufi64x2 $2, 128(%rax), %ymm20, %ymm3
	vshufi64x2 $2, %zmm1, %zmm2, %zmm3
	vshufi64x2 $2, 128(%rax), %zmm20, %zmm3
	vbroadcasti64x4 64(%rax), %zmm4
	vbroadcasti32x8 64(%rax), %zmm4
	kmovb %k1, %k2
	kmovb (%rax), %k3
	kmovb %k4, 8(%r13)
	kmovb %eax, %k5
	kmovb %k6, %eax
	kmovb %r9d, %k5
	kmovb %k6, %r9d
	kandb %k1, %k2, %k3
	kandnb %k1, %k2, %k3
	korb %k1, %k2, %k3
	kxnorb %k1, %k2, %k3
	kxorb %k1, %k2, %k3
	kaddb %k1, %k2, %k3
	knotb %k4, %k5
	kortestb %k4, %k5
	ktestb %k4, %k5
	kmovw %k1, %k2
	kmovw (%rax), %k3
	kmovw %k4, 8(%r13)
	kmovw %ecx, %k5
	kmovw %k6, %ecx
	kmovw %r10d, %k5
	kmovw %k6, %r10d
	kandw %k1, %k2, %k3
	kandnw %k1, %k2, %k3
	korw %k1, %k2, %k3
	kxnorw %k1, %k2, %k3
	kxorw %k1, %k2, %k3
	kaddw %k1, %k2, %k3
	knotw %k4, %k5
	kortestw %k4, %k5
	ktestw %k4, %k5
	kmovd %k1, %k2
	kmovd (%rax), %k3
	kmovd %k4, 8(%r13)
	kmovd %edx, %k5
	kmovd %k6, %edx
	kmovd %r11d, %k5
	kmovd %k6, %r11d
	kandd %k1, %k2, %k3
	kandnd %k1, %k2, %k3
	kord %k1, %k2, %k3
	kxnord %k1, %k2, %k3
	kxord %k1, %k2, %k3
	kaddd %k1, %k2, %k3
	knotd %k4, %k5
	kortestd %k4, %k5
	ktestd %k4, %k5
	kmovq %k1, %k2
	kmovq (%rax), %k3
	kmovq %k4, 8(%r13)
	kmovq %rbx, %k5
	kmovq %k6, %rbx
	kmovq %r15, %k5
	kmovq %k6, %r15
	kandq %k1, %k2, %k3
	kandnq %k1, %k2, %k3
	korq %k1, %k2, %k3
	kxnorq %k1, %k2, %k3
	kxorq %k1, %k2, %k3
	kaddq %k1, %k2, %k3
	knotq %k4, %k5
	kortestq %k4, %k5
	ktestq %k4, %k5
	kunpckbw %k1, %k2, %k3
	kunpckwd %k1, %k2, %k3
	kunpckdq %k1, %k2, %k3
	vpbroadcastb %eax, %xmm1{%k1}
	vpbroadcastb %r9d, %xmm20
	vpbroadcastw %eax, %xmm1{%k1}
	vpbroadcastw %r9d, %xmm20
	vpbroadcastd %eax, %xmm1{%k1}
	vpbroadcastd %r9d, %xmm20
	vpbroadcastq %rax, %xmm21
	vpbroadcastq %r9, %xmm1{%k2}{z}
	vpbroadcastb %eax, %ymm1{%k1}
	vpbroadcastb %r9d, %ymm20
	vpbroadcastw %eax, %ymm1{%k1}
	vpbroadcastw %r9d, %ymm20
	vpbroadcastd %eax, %ymm1{%k1}
	vpbroadcastd %r9d, %ymm20
	vpbroadcastq %rax, %ymm21
	vpbroadcastq %r9, %ymm1{%k2}{z}
	vpbroadcastb %eax, %zmm1{%k1}
	vpbroadcastb %r9d, %zmm20
	vpbroadcastw %eax, %zmm1{%k1}
	vpbroadcastw %r9d, %zmm20
	vpbroadcastd %eax, %zmm1{%k1}
	vpbroadcastd %r9d, %zmm20
	vpbroadcastq %rax, %zmm21
	vpbroadcastq %r9, %zmm1{%k2}{z}
	vpbroadcastd %eax, %zmm1
	vpbroadcastw %ecx, %zmm2
