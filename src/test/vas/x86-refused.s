# what llvm-mc refuses, a line each: broadcasts of bytes and words, writemasks where there are no lanes, widths and
# operands without a form (tests.cmake counts an error for every instruction)
vaesdec (%rax){1to4}, %xmm17, %xmm18
vaesdec %xmm16, %xmm17, %xmm18 {%k1}
vaesdeclast (%rax){1to4}, %xmm17, %xmm18
vaesdeclast %xmm16, %xmm17, %xmm18 {%k1}
vaesenc (%rax){1to4}, %xmm17, %xmm18
vaesenc %xmm16, %xmm17, %xmm18 {%k1}
vaesenclast (%rax){1to4}, %xmm17, %xmm18
vaesenclast %xmm16, %xmm17, %xmm18 {%k1}
vbroadcastf32x4 (%rax), %xmm18 {%k1}
vbroadcastf64x2 (%rax), %xmm18 {%k1}
vbroadcasti32x4 (%rax), %xmm18 {%k1}
vbroadcasti32x8 (%rax), %xmm18 {%k1}
vbroadcasti64x2 (%rax), %xmm18 {%k1}
vbroadcasti64x4 (%rax), %xmm18 {%k1}
vbroadcastsd %xmm17, %xmm18 {%k1}
vpacksswb (%rax){1to4}, %xmm17, %xmm18
vpackuswb (%rax){1to4}, %xmm17, %xmm18
vpaddb (%rax){1to4}, %xmm17, %xmm18
vpaddsb (%rax){1to4}, %xmm17, %xmm18
vpaddsw (%rax){1to4}, %xmm17, %xmm18
vpaddusb (%rax){1to4}, %xmm17, %xmm18
vpaddusw (%rax){1to4}, %xmm17, %xmm18
vpaddw (%rax){1to4}, %xmm17, %xmm18
vpalignr $1, (%rax){1to4}, %xmm17, %xmm18
vpavgb (%rax){1to4}, %xmm17, %xmm18
vpavgw (%rax){1to4}, %xmm17, %xmm18
vpblendmb (%rax){1to4}, %xmm17, %xmm18
vpblendmw (%rax){1to2}, %xmm17, %xmm18
vpclmulqdq $1, (%rax){1to4}, %xmm17, %xmm18
vpclmulqdq $1, %xmm16, %xmm17, %xmm18 {%k1}
vpcmpb $1, (%rax){1to4}, %xmm17, %k1
vpcmpeqb (%rax){1to4}, %xmm17, %k1
vpcmpeqw (%rax){1to4}, %xmm17, %k1
vpcmpgtb (%rax){1to4}, %xmm17, %k1
vpcmpgtw (%rax){1to4}, %xmm17, %k1
vpcmpub $1, (%rax){1to4}, %xmm17, %k1
vpcmpuw $1, (%rax){1to2}, %xmm17, %k1
vpcmpw $1, (%rax){1to2}, %xmm17, %k1
vpermb (%rax){1to4}, %xmm17, %xmm18
vpermd (%rax){1to4}, %xmm17, %xmm18
vpermd %xmm16, %xmm17, %xmm18 {%k1}
vpermi2b (%rax){1to4}, %xmm17, %xmm18
vpermi2w (%rax){1to2}, %xmm17, %xmm18
vpermpd (%rax){1to2}, %xmm17, %xmm18
vpermpd %xmm16, %xmm17, %xmm18 {%k1}
vpermps (%rax){1to4}, %xmm17, %xmm18
vpermps %xmm16, %xmm17, %xmm18 {%k1}
vpermq (%rax){1to2}, %xmm17, %xmm18
vpermq %xmm16, %xmm17, %xmm18 {%k1}
vpermt2b (%rax){1to4}, %xmm17, %xmm18
vpermt2w (%rax){1to2}, %xmm17, %xmm18
vpermw (%rax){1to2}, %xmm17, %xmm18
vpmaddubsw (%rax){1to4}, %xmm17, %xmm18
vpmaddwd (%rax){1to4}, %xmm17, %xmm18
vpmaxsb (%rax){1to4}, %xmm17, %xmm18
vpmaxsw (%rax){1to4}, %xmm17, %xmm18
vpmaxub (%rax){1to4}, %xmm17, %xmm18
vpmaxuw (%rax){1to4}, %xmm17, %xmm18
vpminsb (%rax){1to4}, %xmm17, %xmm18
vpminsw (%rax){1to4}, %xmm17, %xmm18
vpminub (%rax){1to4}, %xmm17, %xmm18
vpminuw (%rax){1to4}, %xmm17, %xmm18
vpmulhrsw (%rax){1to4}, %xmm17, %xmm18
vpmulhuw (%rax){1to4}, %xmm17, %xmm18
vpmulhw (%rax){1to4}, %xmm17, %xmm18
vpmullw (%rax){1to4}, %xmm17, %xmm18
vpsadbw (%rax){1to4}, %xmm17, %xmm18
vpsadbw %xmm16, %xmm17, %xmm18 {%k1}
vpshufb (%rax){1to4}, %xmm17, %xmm18
vpshufhw $1, (%rax){1to4}, %xmm18
vpshuflw $1, (%rax){1to4}, %xmm18
vpslldq $1, (%rax){1to4}, %xmm18
vpslldq $1, %xmm17, %xmm18 {%k1}
vpsllvw (%rax){1to2}, %xmm17, %xmm18
vpsllw $1, (%rax){1to4}, %xmm18
vpsravw (%rax){1to2}, %xmm17, %xmm18
vpsraw $1, (%rax){1to4}, %xmm18
vpsrldq $1, (%rax){1to4}, %xmm18
vpsrldq $1, %xmm17, %xmm18 {%k1}
vpsrlvw (%rax){1to2}, %xmm17, %xmm18
vpsrlw $1, (%rax){1to4}, %xmm18
vpsubb (%rax){1to4}, %xmm17, %xmm18
vpsubsb (%rax){1to4}, %xmm17, %xmm18
vpsubsw (%rax){1to4}, %xmm17, %xmm18
vpsubusb (%rax){1to4}, %xmm17, %xmm18
vpsubusw (%rax){1to4}, %xmm17, %xmm18
vpsubw (%rax){1to4}, %xmm17, %xmm18
vptestmb (%rax){1to4}, %xmm17, %k1
vpunpckhbw (%rax){1to4}, %xmm17, %xmm18
vpunpckhwd (%rax){1to4}, %xmm17, %xmm18
vpunpcklbw (%rax){1to4}, %xmm17, %xmm18
vpunpcklwd (%rax){1to4}, %xmm17, %xmm18
vshuff32x4 $1, (%rax){1to4}, %xmm17, %xmm18
vshuff32x4 $1, %xmm16, %xmm17, %xmm18 {%k1}
vshuff64x2 $1, (%rax){1to2}, %xmm17, %xmm18
vshuff64x2 $1, %xmm16, %xmm17, %xmm18 {%k1}
vshufi32x4 $1, (%rax){1to4}, %xmm17, %xmm18
vshufi32x4 $1, %xmm16, %xmm17, %xmm18 {%k1}
vshufi64x2 $1, (%rax){1to2}, %xmm17, %xmm18
vshufi64x2 $1, %xmm16, %xmm17, %xmm18 {%k1}
vmovd %ax, %xmm1
vmovq %eax, %xmm1
vmovq %xmm1, %eax
movd %ax, %xmm1
movq %eax, %xmm1
movq %xmm1, %eax
movd %xmm1, %xmm2
fsave %ax
fnsave %ax
fnstenv %ax
frstor %ax
fldenv %ax
fnsave $1
vpaddd %ymm1, %xmm3, %xmm2
vpaddd %xmm1, %ymm3, %ymm2
vaddpd (%rax), %ymm3, %xmm2
vpsllw %ymm1, %ymm3, %ymm2
vpermd %xmm1, %xmm3, %xmm2
vpermps (%rax), %xmm3, %xmm2
vperm2i128 $1, %xmm1, %xmm3, %xmm2
vinserti128 $1, %ymm1, %ymm3, %ymm2
vinsertf128 $1, %xmm1, %xmm3, %xmm2
vcmpsd $1, %ymm1, %ymm3, %ymm2
