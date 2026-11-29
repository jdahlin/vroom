# BMI1, BMI2, ADX and MOVBE, as llvm-mc
	.text
	andn %eax, %ecx, %r13d
	mulx %eax, %ecx, %r13d
	pdep %eax, %ecx, %r13d
	pext %eax, %ecx, %r13d
	bzhi %ecx, %eax, %r13d
	bextr %ecx, %eax, %r13d
	shlx %ecx, %eax, %r13d
	shrx %ecx, %eax, %r13d
	sarx %ecx, %eax, %r13d
	blsr %eax, %r13d
	blsi %eax, %r13d
	blsmsk %eax, %r13d
	rorx $7, %eax, %r13d
	adcx %eax, %r13d
	adox %eax, %r13d
	andn %r8d, %ecx, %r13d
	mulx %r8d, %ecx, %r13d
	pdep %r8d, %ecx, %r13d
	pext %r8d, %ecx, %r13d
	bzhi %ecx, %r8d, %r13d
	bextr %ecx, %r8d, %r13d
	shlx %ecx, %r8d, %r13d
	shrx %ecx, %r8d, %r13d
	sarx %ecx, %r8d, %r13d
	blsr %r8d, %r13d
	blsi %r8d, %r13d
	blsmsk %r8d, %r13d
	rorx $7, %r8d, %r13d
	adcx %r8d, %r13d
	adox %r8d, %r13d
	andn (%rdi), %ecx, %r13d
	mulx (%rdi), %ecx, %r13d
	pdep (%rdi), %ecx, %r13d
	pext (%rdi), %ecx, %r13d
	bzhi %ecx, (%rdi), %r13d
	bextr %ecx, (%rdi), %r13d
	shlx %ecx, (%rdi), %r13d
	shrx %ecx, (%rdi), %r13d
	sarx %ecx, (%rdi), %r13d
	blsr (%rdi), %r13d
	blsi (%rdi), %r13d
	blsmsk (%rdi), %r13d
	rorx $7, (%rdi), %r13d
	adcx (%rdi), %r13d
	adox (%rdi), %r13d
	andn 8(%r12,%r9,4), %ecx, %r13d
	mulx 8(%r12,%r9,4), %ecx, %r13d
	pdep 8(%r12,%r9,4), %ecx, %r13d
	pext 8(%r12,%r9,4), %ecx, %r13d
	bzhi %ecx, 8(%r12,%r9,4), %r13d
	bextr %ecx, 8(%r12,%r9,4), %r13d
	shlx %ecx, 8(%r12,%r9,4), %r13d
	shrx %ecx, 8(%r12,%r9,4), %r13d
	sarx %ecx, 8(%r12,%r9,4), %r13d
	blsr 8(%r12,%r9,4), %r13d
	blsi 8(%r12,%r9,4), %r13d
	blsmsk 8(%r12,%r9,4), %r13d
	rorx $7, 8(%r12,%r9,4), %r13d
	adcx 8(%r12,%r9,4), %r13d
	adox 8(%r12,%r9,4), %r13d
	andn sym(%rip), %ecx, %r13d
	mulx sym(%rip), %ecx, %r13d
	pdep sym(%rip), %ecx, %r13d
	pext sym(%rip), %ecx, %r13d
	bzhi %ecx, sym(%rip), %r13d
	bextr %ecx, sym(%rip), %r13d
	shlx %ecx, sym(%rip), %r13d
	shrx %ecx, sym(%rip), %r13d
	sarx %ecx, sym(%rip), %r13d
	blsr sym(%rip), %r13d
	blsi sym(%rip), %r13d
	blsmsk sym(%rip), %r13d
	rorx $7, sym(%rip), %r13d
	adcx sym(%rip), %r13d
	adox sym(%rip), %r13d
	andn -200(%rbp), %ecx, %r13d
	mulx -200(%rbp), %ecx, %r13d
	pdep -200(%rbp), %ecx, %r13d
	pext -200(%rbp), %ecx, %r13d
	bzhi %ecx, -200(%rbp), %r13d
	bextr %ecx, -200(%rbp), %r13d
	shlx %ecx, -200(%rbp), %r13d
	shrx %ecx, -200(%rbp), %r13d
	sarx %ecx, -200(%rbp), %r13d
	blsr -200(%rbp), %r13d
	blsi -200(%rbp), %r13d
	blsmsk -200(%rbp), %r13d
	rorx $7, -200(%rbp), %r13d
	adcx -200(%rbp), %r13d
	adox -200(%rbp), %r13d
	andnl %eax, %ecx, %r13d
	mulxl %eax, %ecx, %r13d
	pdepl %eax, %ecx, %r13d
	pextl %eax, %ecx, %r13d
	bzhil %ecx, %eax, %r13d
	bextrl %ecx, %eax, %r13d
	shlxl %ecx, %eax, %r13d
	shrxl %ecx, %eax, %r13d
	sarxl %ecx, %eax, %r13d
	blsrl %eax, %r13d
	blsil %eax, %r13d
	blsmskl %eax, %r13d
	rorxl $7, %eax, %r13d
	adcxl %eax, %r13d
	adoxl %eax, %r13d
	andnl %r8d, %ecx, %r13d
	mulxl %r8d, %ecx, %r13d
	pdepl %r8d, %ecx, %r13d
	pextl %r8d, %ecx, %r13d
	bzhil %ecx, %r8d, %r13d
	bextrl %ecx, %r8d, %r13d
	shlxl %ecx, %r8d, %r13d
	shrxl %ecx, %r8d, %r13d
	sarxl %ecx, %r8d, %r13d
	blsrl %r8d, %r13d
	blsil %r8d, %r13d
	blsmskl %r8d, %r13d
	rorxl $7, %r8d, %r13d
	adcxl %r8d, %r13d
	adoxl %r8d, %r13d
	andnl (%rdi), %ecx, %r13d
	mulxl (%rdi), %ecx, %r13d
	pdepl (%rdi), %ecx, %r13d
	pextl (%rdi), %ecx, %r13d
	bzhil %ecx, (%rdi), %r13d
	bextrl %ecx, (%rdi), %r13d
	shlxl %ecx, (%rdi), %r13d
	shrxl %ecx, (%rdi), %r13d
	sarxl %ecx, (%rdi), %r13d
	blsrl (%rdi), %r13d
	blsil (%rdi), %r13d
	blsmskl (%rdi), %r13d
	rorxl $7, (%rdi), %r13d
	adcxl (%rdi), %r13d
	adoxl (%rdi), %r13d
	andnl 8(%r12,%r9,4), %ecx, %r13d
	mulxl 8(%r12,%r9,4), %ecx, %r13d
	pdepl 8(%r12,%r9,4), %ecx, %r13d
	pextl 8(%r12,%r9,4), %ecx, %r13d
	bzhil %ecx, 8(%r12,%r9,4), %r13d
	bextrl %ecx, 8(%r12,%r9,4), %r13d
	shlxl %ecx, 8(%r12,%r9,4), %r13d
	shrxl %ecx, 8(%r12,%r9,4), %r13d
	sarxl %ecx, 8(%r12,%r9,4), %r13d
	blsrl 8(%r12,%r9,4), %r13d
	blsil 8(%r12,%r9,4), %r13d
	blsmskl 8(%r12,%r9,4), %r13d
	rorxl $7, 8(%r12,%r9,4), %r13d
	adcxl 8(%r12,%r9,4), %r13d
	adoxl 8(%r12,%r9,4), %r13d
	andnl sym(%rip), %ecx, %r13d
	mulxl sym(%rip), %ecx, %r13d
	pdepl sym(%rip), %ecx, %r13d
	pextl sym(%rip), %ecx, %r13d
	bzhil %ecx, sym(%rip), %r13d
	bextrl %ecx, sym(%rip), %r13d
	shlxl %ecx, sym(%rip), %r13d
	shrxl %ecx, sym(%rip), %r13d
	sarxl %ecx, sym(%rip), %r13d
	blsrl sym(%rip), %r13d
	blsil sym(%rip), %r13d
	blsmskl sym(%rip), %r13d
	rorxl $7, sym(%rip), %r13d
	adcxl sym(%rip), %r13d
	adoxl sym(%rip), %r13d
	andnl -200(%rbp), %ecx, %r13d
	mulxl -200(%rbp), %ecx, %r13d
	pdepl -200(%rbp), %ecx, %r13d
	pextl -200(%rbp), %ecx, %r13d
	bzhil %ecx, -200(%rbp), %r13d
	bextrl %ecx, -200(%rbp), %r13d
	shlxl %ecx, -200(%rbp), %r13d
	shrxl %ecx, -200(%rbp), %r13d
	sarxl %ecx, -200(%rbp), %r13d
	blsrl -200(%rbp), %r13d
	blsil -200(%rbp), %r13d
	blsmskl -200(%rbp), %r13d
	rorxl $7, -200(%rbp), %r13d
	adcxl -200(%rbp), %r13d
	adoxl -200(%rbp), %r13d
	andn %rax, %rcx, %r13
	mulx %rax, %rcx, %r13
	pdep %rax, %rcx, %r13
	pext %rax, %rcx, %r13
	bzhi %rcx, %rax, %r13
	bextr %rcx, %rax, %r13
	shlx %rcx, %rax, %r13
	shrx %rcx, %rax, %r13
	sarx %rcx, %rax, %r13
	blsr %rax, %r13
	blsi %rax, %r13
	blsmsk %rax, %r13
	rorx $7, %rax, %r13
	adcx %rax, %r13
	adox %rax, %r13
	andn %r8, %rcx, %r13
	mulx %r8, %rcx, %r13
	pdep %r8, %rcx, %r13
	pext %r8, %rcx, %r13
	bzhi %rcx, %r8, %r13
	bextr %rcx, %r8, %r13
	shlx %rcx, %r8, %r13
	shrx %rcx, %r8, %r13
	sarx %rcx, %r8, %r13
	blsr %r8, %r13
	blsi %r8, %r13
	blsmsk %r8, %r13
	rorx $7, %r8, %r13
	adcx %r8, %r13
	adox %r8, %r13
	andn (%rdi), %rcx, %r13
	mulx (%rdi), %rcx, %r13
	pdep (%rdi), %rcx, %r13
	pext (%rdi), %rcx, %r13
	bzhi %rcx, (%rdi), %r13
	bextr %rcx, (%rdi), %r13
	shlx %rcx, (%rdi), %r13
	shrx %rcx, (%rdi), %r13
	sarx %rcx, (%rdi), %r13
	blsr (%rdi), %r13
	blsi (%rdi), %r13
	blsmsk (%rdi), %r13
	rorx $7, (%rdi), %r13
	adcx (%rdi), %r13
	adox (%rdi), %r13
	andn 8(%r12,%r9,4), %rcx, %r13
	mulx 8(%r12,%r9,4), %rcx, %r13
	pdep 8(%r12,%r9,4), %rcx, %r13
	pext 8(%r12,%r9,4), %rcx, %r13
	bzhi %rcx, 8(%r12,%r9,4), %r13
	bextr %rcx, 8(%r12,%r9,4), %r13
	shlx %rcx, 8(%r12,%r9,4), %r13
	shrx %rcx, 8(%r12,%r9,4), %r13
	sarx %rcx, 8(%r12,%r9,4), %r13
	blsr 8(%r12,%r9,4), %r13
	blsi 8(%r12,%r9,4), %r13
	blsmsk 8(%r12,%r9,4), %r13
	rorx $7, 8(%r12,%r9,4), %r13
	adcx 8(%r12,%r9,4), %r13
	adox 8(%r12,%r9,4), %r13
	andn sym(%rip), %rcx, %r13
	mulx sym(%rip), %rcx, %r13
	pdep sym(%rip), %rcx, %r13
	pext sym(%rip), %rcx, %r13
	bzhi %rcx, sym(%rip), %r13
	bextr %rcx, sym(%rip), %r13
	shlx %rcx, sym(%rip), %r13
	shrx %rcx, sym(%rip), %r13
	sarx %rcx, sym(%rip), %r13
	blsr sym(%rip), %r13
	blsi sym(%rip), %r13
	blsmsk sym(%rip), %r13
	rorx $7, sym(%rip), %r13
	adcx sym(%rip), %r13
	adox sym(%rip), %r13
	andn -200(%rbp), %rcx, %r13
	mulx -200(%rbp), %rcx, %r13
	pdep -200(%rbp), %rcx, %r13
	pext -200(%rbp), %rcx, %r13
	bzhi %rcx, -200(%rbp), %r13
	bextr %rcx, -200(%rbp), %r13
	shlx %rcx, -200(%rbp), %r13
	shrx %rcx, -200(%rbp), %r13
	sarx %rcx, -200(%rbp), %r13
	blsr -200(%rbp), %r13
	blsi -200(%rbp), %r13
	blsmsk -200(%rbp), %r13
	rorx $7, -200(%rbp), %r13
	adcx -200(%rbp), %r13
	adox -200(%rbp), %r13
	andnq %rax, %rcx, %r13
	mulxq %rax, %rcx, %r13
	pdepq %rax, %rcx, %r13
	pextq %rax, %rcx, %r13
	bzhiq %rcx, %rax, %r13
	bextrq %rcx, %rax, %r13
	shlxq %rcx, %rax, %r13
	shrxq %rcx, %rax, %r13
	sarxq %rcx, %rax, %r13
	blsrq %rax, %r13
	blsiq %rax, %r13
	blsmskq %rax, %r13
	rorxq $7, %rax, %r13
	adcxq %rax, %r13
	adoxq %rax, %r13
	andnq %r8, %rcx, %r13
	mulxq %r8, %rcx, %r13
	pdepq %r8, %rcx, %r13
	pextq %r8, %rcx, %r13
	bzhiq %rcx, %r8, %r13
	bextrq %rcx, %r8, %r13
	shlxq %rcx, %r8, %r13
	shrxq %rcx, %r8, %r13
	sarxq %rcx, %r8, %r13
	blsrq %r8, %r13
	blsiq %r8, %r13
	blsmskq %r8, %r13
	rorxq $7, %r8, %r13
	adcxq %r8, %r13
	adoxq %r8, %r13
	andnq (%rdi), %rcx, %r13
	mulxq (%rdi), %rcx, %r13
	pdepq (%rdi), %rcx, %r13
	pextq (%rdi), %rcx, %r13
	bzhiq %rcx, (%rdi), %r13
	bextrq %rcx, (%rdi), %r13
	shlxq %rcx, (%rdi), %r13
	shrxq %rcx, (%rdi), %r13
	sarxq %rcx, (%rdi), %r13
	blsrq (%rdi), %r13
	blsiq (%rdi), %r13
	blsmskq (%rdi), %r13
	rorxq $7, (%rdi), %r13
	adcxq (%rdi), %r13
	adoxq (%rdi), %r13
	andnq 8(%r12,%r9,4), %rcx, %r13
	mulxq 8(%r12,%r9,4), %rcx, %r13
	pdepq 8(%r12,%r9,4), %rcx, %r13
	pextq 8(%r12,%r9,4), %rcx, %r13
	bzhiq %rcx, 8(%r12,%r9,4), %r13
	bextrq %rcx, 8(%r12,%r9,4), %r13
	shlxq %rcx, 8(%r12,%r9,4), %r13
	shrxq %rcx, 8(%r12,%r9,4), %r13
	sarxq %rcx, 8(%r12,%r9,4), %r13
	blsrq 8(%r12,%r9,4), %r13
	blsiq 8(%r12,%r9,4), %r13
	blsmskq 8(%r12,%r9,4), %r13
	rorxq $7, 8(%r12,%r9,4), %r13
	adcxq 8(%r12,%r9,4), %r13
	adoxq 8(%r12,%r9,4), %r13
	andnq sym(%rip), %rcx, %r13
	mulxq sym(%rip), %rcx, %r13
	pdepq sym(%rip), %rcx, %r13
	pextq sym(%rip), %rcx, %r13
	bzhiq %rcx, sym(%rip), %r13
	bextrq %rcx, sym(%rip), %r13
	shlxq %rcx, sym(%rip), %r13
	shrxq %rcx, sym(%rip), %r13
	sarxq %rcx, sym(%rip), %r13
	blsrq sym(%rip), %r13
	blsiq sym(%rip), %r13
	blsmskq sym(%rip), %r13
	rorxq $7, sym(%rip), %r13
	adcxq sym(%rip), %r13
	adoxq sym(%rip), %r13
	andnq -200(%rbp), %rcx, %r13
	mulxq -200(%rbp), %rcx, %r13
	pdepq -200(%rbp), %rcx, %r13
	pextq -200(%rbp), %rcx, %r13
	bzhiq %rcx, -200(%rbp), %r13
	bextrq %rcx, -200(%rbp), %r13
	shlxq %rcx, -200(%rbp), %r13
	shrxq %rcx, -200(%rbp), %r13
	sarxq %rcx, -200(%rbp), %r13
	blsrq -200(%rbp), %r13
	blsiq -200(%rbp), %r13
	blsmskq -200(%rbp), %r13
	rorxq $7, -200(%rbp), %r13
	adcxq -200(%rbp), %r13
	adoxq -200(%rbp), %r13
	movbe (%rdi), %ax
	movbe %ax, (%rdi)
	movbe 8(%r12,%r9,4), %ax
	movbe %ax, 8(%r12,%r9,4)
	movbe sym(%rip), %ax
	movbe %ax, sym(%rip)
	movbe -200(%rbp), %ax
	movbe %ax, -200(%rbp)
	movbe (%rdi), %r9w
	movbe %r9w, (%rdi)
	movbe 8(%r12,%r9,4), %r9w
	movbe %r9w, 8(%r12,%r9,4)
	movbe sym(%rip), %r9w
	movbe %r9w, sym(%rip)
	movbe -200(%rbp), %r9w
	movbe %r9w, -200(%rbp)
	movbew (%rdi), %ax
	movbew %ax, (%rdi)
	movbew 8(%r12,%r9,4), %ax
	movbew %ax, 8(%r12,%r9,4)
	movbew sym(%rip), %ax
	movbew %ax, sym(%rip)
	movbew -200(%rbp), %ax
	movbew %ax, -200(%rbp)
	movbew (%rdi), %r9w
	movbew %r9w, (%rdi)
	movbew 8(%r12,%r9,4), %r9w
	movbew %r9w, 8(%r12,%r9,4)
	movbew sym(%rip), %r9w
	movbew %r9w, sym(%rip)
	movbew -200(%rbp), %r9w
	movbew %r9w, -200(%rbp)
	movbe (%rdi), %ecx
	movbe %ecx, (%rdi)
	movbe 8(%r12,%r9,4), %ecx
	movbe %ecx, 8(%r12,%r9,4)
	movbe sym(%rip), %ecx
	movbe %ecx, sym(%rip)
	movbe -200(%rbp), %ecx
	movbe %ecx, -200(%rbp)
	movbe (%rdi), %r10d
	movbe %r10d, (%rdi)
	movbe 8(%r12,%r9,4), %r10d
	movbe %r10d, 8(%r12,%r9,4)
	movbe sym(%rip), %r10d
	movbe %r10d, sym(%rip)
	movbe -200(%rbp), %r10d
	movbe %r10d, -200(%rbp)
	movbel (%rdi), %ecx
	movbel %ecx, (%rdi)
	movbel 8(%r12,%r9,4), %ecx
	movbel %ecx, 8(%r12,%r9,4)
	movbel sym(%rip), %ecx
	movbel %ecx, sym(%rip)
	movbel -200(%rbp), %ecx
	movbel %ecx, -200(%rbp)
	movbel (%rdi), %r10d
	movbel %r10d, (%rdi)
	movbel 8(%r12,%r9,4), %r10d
	movbel %r10d, 8(%r12,%r9,4)
	movbel sym(%rip), %r10d
	movbel %r10d, sym(%rip)
	movbel -200(%rbp), %r10d
	movbel %r10d, -200(%rbp)
	movbe (%rdi), %rdx
	movbe %rdx, (%rdi)
	movbe 8(%r12,%r9,4), %rdx
	movbe %rdx, 8(%r12,%r9,4)
	movbe sym(%rip), %rdx
	movbe %rdx, sym(%rip)
	movbe -200(%rbp), %rdx
	movbe %rdx, -200(%rbp)
	movbe (%rdi), %r15
	movbe %r15, (%rdi)
	movbe 8(%r12,%r9,4), %r15
	movbe %r15, 8(%r12,%r9,4)
	movbe sym(%rip), %r15
	movbe %r15, sym(%rip)
	movbe -200(%rbp), %r15
	movbe %r15, -200(%rbp)
	movbeq (%rdi), %rdx
	movbeq %rdx, (%rdi)
	movbeq 8(%r12,%r9,4), %rdx
	movbeq %rdx, 8(%r12,%r9,4)
	movbeq sym(%rip), %rdx
	movbeq %rdx, sym(%rip)
	movbeq -200(%rbp), %rdx
	movbeq %rdx, -200(%rbp)
	movbeq (%rdi), %r15
	movbeq %r15, (%rdi)
	movbeq 8(%r12,%r9,4), %r15
	movbeq %r15, 8(%r12,%r9,4)
	movbeq sym(%rip), %r15
	movbeq %r15, sym(%rip)
	movbeq -200(%rbp), %r15
	movbeq %r15, -200(%rbp)
