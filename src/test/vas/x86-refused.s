# what llvm-mc refuses, a line each: broadcasts of bytes and words, writemasks where there are no lanes, widths and
# operands without a form, registers of another class or size (tests.cmake counts an error for every instruction)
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
movl %xmm0,%eax
movl %eax,%xmm0
addl %xmm1,%eax
addl $1,%xmm1
addq %mm0,%rax
movl %k1,%eax
movl %st(1),%eax
addl %ds,%eax
imull %xmm1,%eax
imull $3,%xmm1,%eax
leal (%rax),%xmm1
xorl %ymm1,%eax
testl %xmm1,%eax
xchgl %xmm1,%eax
incl %xmm1
pushq %xmm1
popq %xmm1
shll $1,%xmm1
shll %cl,%xmm1
shldl $1,%xmm1,%eax
bsfl %xmm1,%eax
bswapl %xmm1
cmovel %xmm1,%eax
sete %xmm1
movzbl %xmm1,%eax
movsbl %xmm1,%eax
movslq %xmm1,%rax
cmpxchgl %xmm1,%eax
xaddl %xmm1,%eax
btl %xmm1,%eax
popcntl %xmm1,%eax
tzcntl %xmm1,%eax
andnl %xmm1,%eax,%ecx
bextrl %eax,%xmm1,%ecx
jmp *%xmm1
call *%xmm1
notl %xmm1
mull %xmm1
movb %xmm1,%al
addb %xmm1,%al
movl %cr0,%eax
movl %eax,(%xmm1)
addps %eax,%xmm1
addps %mm1,%xmm1
paddd %eax,%xmm1
paddd %rax,%mm1
movaps %eax,%xmm1
vaddps %xmm1,%eax,%xmm2
movd %xmm1,%xmm2
cvtsi2sdl %xmm1,%xmm2
cvttsd2si %xmm1,%xmm2
pextrw $1,%eax,%ecx
movmskps %eax,%ecx
kmovw %eax,%xmm1
kandw %eax,%k1,%k2
fadd %eax,%st
fld %eax
fstsw %eax
rdrand %xmm1
crc32l %xmm1,%eax
sarxl %xmm1,%eax,%ecx
rorxl $1,%xmm1,%eax
addl %ax,%eax
addl %rax,%eax
movl %ax,%eax
movw %eax,%ax
xorb %eax,%al
add %xmm1,%eax
mov %xmm0,%eax
mov %st,%eax
addb %sil,%ax
addl (%rax),(%rbx)
movl (%rax),(%rbx)
leaq %rax,%rbx
leab (%rax),%bl
bsfb %al,%bl
btb %al,%bl
cmoveb %al,%bl
imulq $3,%eax,%rax
shrdl %eax,%ecx,%edx
shll %cx,%eax
xchgl %rax,%eax
cmpxchgl $1,%eax
bswapw %ax
pushl (%rax)
sete %ax
jne %rax
jmp *%eax
call *%ax
movw %ax,(%dx)
addl (%dx),%eax
stosb %al,(%rbx)
movsb (%esi),(%rdi)
movb %al,%ds
movw $1,%ds
lldt %eax
invpcid %xmm1,%rax
movnti %ax,(%rax)
wrssd %rax,(%rax)
rdsspd %rax
incsspq %eax
rdpid %eax
rdrandb %al
in $1,%rax
crc32w %ax,%rax
addps %ymm1,%xmm1
paddd %ymm1,%ymm1
movups %xmm1,%ymm1
lddqu %xmm1,%xmm2
movlps %xmm1,%xmm2
movhlps (%rax),%xmm1
pinsrd $1,%rax,%xmm1
pextrq $1,%xmm1,%eax
pmovmskb %xmm1,%ax
cvtsi2sdq %eax,%xmm1
cvtsd2si %xmm1,%ax
cmppd $1,$1,%xmm1
faddl $1
fadd %st(1),%st(2)
fcomi %st(1),%st(2)
fcmovb %st(1),%eax
kmovq %eax,%k1
vaddss %ymm1,%ymm2,%ymm3
vaddps %xmm1,%ymm2,%ymm3
vmovss %xmm1,%xmm2
vmovss (%rax),%xmm1,%xmm2
vmovdqa %xmm1,%ymm1
vmovdqa %eax,%xmm1
vmovd %ymm1,%eax
vmovd %eax,(%rax)
vmovq %xmm1,$1
vpabsb %xmm1,%ymm1
vcvtps2pd %ymm1,%ymm2
vpermq $1,%ymm1,%xmm1
vbroadcasti128 %xmm1,%ymm1
vextracti128 $1,%xmm1,%xmm2
vextracti128 $1,%ymm1,%rax
vpinsrd $1,%rax,%xmm1,%xmm2
vpextrd $1,%ymm1,%eax
vpblendvb %xmm1,%ymm2,%ymm3,%ymm4
vblendvps %eax,%xmm2,%xmm3,%xmm4
vaesimc (%rax),%ymm1
vptest %xmm1,%xmm2,%xmm3
vpabsd %xmm1,%xmm2,%xmm3
vmovaps %xmm1,%xmm2,%xmm3
vcvtps2pd (%rbx),%xmm4,%xmm1
vaesimc %xmm1,%xmm2,%xmm3,%xmm4
vcvtpd2ps (%rbx),%xmm1
vcvtpd2psx %ymm1,%xmm2
vcvttpd2dqy (%rbx),%ymm2
vmovlps (%rbx),%xmm1
vmovhpd %xmm1,%xmm2,(%rbx)
fld %st(9)
faddp %st(1),%st(2)
nopl %rax
