# .intel_syntax noprefix: operands, addresses, "size ptr", CFI register names
	.intel_syntax noprefix
	.text
f:
	.cfi_startproc
	endbr64
	push rbp
	.cfi_adjust_cfa_offset 8
	.cfi_offset rbp, -16
	mov rbp, rsp
	mov rax, rdx
	mov rdx, [ rsi + 0x18 ]
	mov rdx, [ rax + 0x0 ]
	mov [ rsp - 0x58 ], r15
	.cfi_offset r15, -16-0x58
	mulx r11, r10, [ rax + 0x8 ]
	mulx r9, rcx, rdx
	mulx eax, ebx, dword ptr [rcx]
	adox rcx, rdi
	adcx r8, [rsp-0x78]
	andn rax, rbx, rcx
	bzhi rax, [rbx], rcx
	rorx eax, ebx, 5
	shlx rax, rbx, rcx
	movbe rax, [rbx]
	movbe [rbx], eax
	test al, al
	mov rdx, -0x2
	mov r13, 0x0
	inc rdx
	xor rdx, rdx
	setc r15b
	seto dl
	clc
	movzx rdx, r15b
	movzx eax, word ptr [rbx]
	movsx rax, cl
	movsxd rax, ecx
	lea rdx, [ rdx + rcx ]
	lea rax, [rbx+rcx*8+16]
	lea rax, [8*rcx + rbx - 8]
	lea rax, [rcx*4]
	lea eax, [ebx+ecx]
	lea rax, [rip + f]
	mov rax, [rip + f + 8]
	mov rax, qword ptr [rbx]
	mov qword ptr [rbx], 1
	mov dword ptr [rbx + 4], 0x12345
	mov word ptr [r12], 7
	mov byte ptr [r13], 7
	add qword ptr [rsp], 1
	inc dword ptr [rax]
	neg byte ptr [rax]
	shl qword ptr [rax], 3
	mov rax, fs:[0x28]
	mov rax, qword ptr gs:[rbx]
	adc rbx, 0x0
	adc r9, rbx
	imul rax, rbx
	imul rax, rbx, 100
	shl rax, 1
	shr rax, cl
	shld rax, rbx, 4
	xchg rax, rbx
	xchg rsi, rdi
	cmovo r14, rdx
	cmp rax, 5
	jne f
	jmp 1f
	call f
	call rax
	jmp qword ptr [rax]
	movdqu xmm0, [rsi]
	movdqu xmmword ptr [rsi], xmm1
	vpxor ymm0, ymm1, ymm2
	vpaddd xmm0, xmm1, [rax]
	pshufd xmm1, xmm2, 0x4e
1:
	mov rbx, [ rsp - 0x80 ]
	.cfi_restore rbx
	pop rbp
	.cfi_restore rbp
	.cfi_adjust_cfa_offset -8
	ret
	.cfi_endproc
	.att_syntax
	movq %rax, %rbx
