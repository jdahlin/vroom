# what llvm-mc refuses in Intel syntax (.intel_syntax noprefix), a line each: a "size ptr" that is not the
# instruction's, one that is missing where nothing else tells the width, addresses that are none
add eax, qword ptr [rax]
add al, dword ptr [rax]
mov dword ptr [rax], cx
bt byte ptr [rbx], eax
bts [rax], 1
movss xmm0, qword ptr [rax]
movsd xmm0, dword ptr [rax]
addps xmm0, qword ptr [rax]
comisd xmm0, xmmword ptr [rax]
movd xmm0, qword ptr [rax]
pinsrw xmm0, dword ptr [rax], 1
pmovzxbw xmm0, xmmword ptr [rax]
cvtss2si rax, qword ptr [rax]
cvttsd2si eax, dword ptr [rax]
cvtsi2sd xmm0, [rax]
cvtsi2sd xmm0, word ptr [rax]
vaddps ymm0, ymm1, xmmword ptr [rax]
vaddss xmm0, xmm1, qword ptr [rax]
vpaddd zmm0, zmm1, ymmword ptr [rax]
vpmovdw xmmword ptr [rax], ymm1{k1}{z}
vbroadcastss ymm0, qword ptr [rax]
vinserti128 ymm0, ymm1, ymmword ptr [rax], 1
vcvtps2pd ymm0, ymmword ptr [rax]
vcvtpd2ps xmm0, [rax]
vcvtpd2ps xmm0, qword ptr [rax]
fld [rax]
fld word ptr [rax]
fst tbyte ptr [rax]
fild byte ptr [rax]
fist qword ptr [rax]
fadd tbyte ptr [rax]
fldcw dword ptr [rax]
clflush dword ptr [rax]
cmpxchg16b qword ptr [rax]
sete word ptr [rax]
push dword ptr [rax]
movzx eax, dword ptr [rax]
movsxd rax, word ptr [rax]
lsl eax, dword ptr [rax]
crc32 eax, qword ptr [rax]
movsb dword ptr [rdi], byte ptr [rsi]
stosd qword ptr [rdi]
movsd rax, [rbx]
mov eax, [rax][rbx][rcx]
mov eax, []
mov eax, 4[]
# words before a bracket that are no expression
add eax, fword ptr [rbx]
movups xmm0, oword ptr [rax]
mov eax, offset foo[rax]
mov ecx, foo bar[rax]
mov ecx, near ptr [rax]
mov ecx, foo 4
# registers that are no term of the sum
mov ecx, [rax 8]
mov ecx, [rax rbx]
mov ecx, [fs:0x28]
# a broadcast of another element
vpmaxsd zmm1, zmm2, qword ptr [rbx]{1to16}
vpackssdw zmm1, zmm2, word ptr [rbx]{1to16}
vpcmpltq k1, zmm2, dword ptr [rbx]{1to8}
vaddpd zmm1, zmm2, dword ptr [rbx]{1to8}
# branch targets that are no symbol
jne qword ptr [rax]
jne qword ptr 16
jrcxz qword ptr foo
loop qword ptr foo
# what llvm-mc takes and vasm does not: an error, never another address
call fword ptr [rax]
mov ecx, [8 - (rax)]
mov ecx, [(rax + 1)*2]
mov ecx, dword ptr (rax)
mov ecx, (rax)
mov eax, [rax
