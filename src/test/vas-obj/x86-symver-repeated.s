# .symver written twice for one symbol and version: once defined (LLVM's OpenMP runtime names a function's default
# version beside each of its older ones; the second was "already defined")
	.text
	.globl	api, alias1, alias3
	.type	api, @function
api:
	ret
	.set	alias1, api
	.set	alias3, api
	.symver alias1,f@V1.0
	.symver api,f@@VERSION
	.symver alias3,f@V3.0
	.symver api,f@@VERSION
	call	api
