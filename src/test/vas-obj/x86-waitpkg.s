	.text
	umonitor %rcx
	umonitor %r9
	umwait %ecx
	umwait %r10d
	tpause %ecx
	tpause %r8d
