# operands that no form of the instruction has
# vas-obj-flags: -march=armv8.7-a+fp16+rdma+dotprod+aes+sha2+sha3+sm4+fp16fml+i8mm+bf16+crc
	fmul v0.4s, v1.4s, v2.s[4]
	fmul v0.4s, v1.4s, v2.d[0]
	sdot v0.4s, v1.8b, v2.8b
	sdot v0.4s, v1.16b, v2.4b[4]
	fcadd v0.4s, v1.4s, v2.4s, #180
	fcmla v0.4s, v1.4s, v2.4s, #45
	xar v0.2d, v1.2d, v2.2d, #64
	fmaxv s0, v1.2s
	addv s0, v1.2s
	addp d0, v1.2s
	shll v0.4s, v1.4h, #8
	sshll v0.4s, v1.4h, #16
	fcvtn v0.2s, v1.4s
	fcmgt v0.4s, v1.4s, #1.0
	fmlal v0.4s, v1.4h, v16.h[0]
