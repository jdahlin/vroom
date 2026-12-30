# operands that no form of the instruction has
# vas-obj-flags: -march=armv8.7-a+fp16+rdma+dotprod+aes+sha2+sha3+sm4+fp16fml+i8mm+bf16+crc
	sqadd v0.1d, v1.1d, v2.1d
	sqadd v0.8b, v1.8b, v2.16b
	shadd v0.2d, v1.2d, v2.2d
	shadd s0, s1, s2
	sshr v0.8b, v1.8b, #0
	sshr v0.8b, v1.8b, #9
	shl v0.4h, v1.4h, #16
	sqshrn v0.8b, v1.8h, #9
	sqshrn2 v0.8b, v1.8h, #1
	sqshrn v0.16b, v1.8h, #1
	addhn v0.8b, v1.8b, v2.8b
	smull v0.8h, v1.16b, v2.16b
	smull2 v0.8h, v1.8b, v2.8b
	sqdmull v0.8h, v1.8b, v2.8b
	sqdmulh v0.4h, v1.4h, v16.h[0]
	sqdmulh v0.4h, v1.4h, v2.h[8]
