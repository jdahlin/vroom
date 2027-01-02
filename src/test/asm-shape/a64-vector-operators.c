/* Every operator of vectors that arm64 has an instruction for is that instruction and a return (!= and a
 * shift right by another vector are two): #2212.  a64-vector-operators.cpp is the same in C++.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1 -O2
 * MATCH: add_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_i8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_i8x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_i8x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_i8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_i8x16: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_i8x16: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_u8x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_u8x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_u8x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_u8x16: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_u8x16: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_u8x16: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_i16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_i16x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_i16x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_i16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_i16x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_i16x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_u16x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_u16x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_u16x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_u16x8: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_u16x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_u16x8: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_i32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_i32x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_i32x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_i32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_i32x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_i32x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_u32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_u32x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_u32x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_u32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_u32x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_u32x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_i64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_i64x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_i64x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: and_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: or_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: xor_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shl_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: by_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: not_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_u64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: shr_u64x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_u64x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: div_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_f32x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_f32x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: div_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_f32x4: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_f32x4: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: add_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: sub_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: mul_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: div_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: neg_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: eq_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: lt_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: le_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: gt_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ge_f64x2: :\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 * MATCH: ne_f64x2: :\n\t\.inst\t\w+\n\t\.inst\t\w+\n(\.LBB\w+:\n)?\tret
 */
typedef signed char i8x8 __attribute__((vector_size(8)));
i8x8 add_i8x8(i8x8 a, i8x8 b) { return a + b; }
i8x8 sub_i8x8(i8x8 a, i8x8 b) { return a - b; }
i8x8 mul_i8x8(i8x8 a, i8x8 b) { return a * b; }
i8x8 and_i8x8(i8x8 a, i8x8 b) { return a & b; }
i8x8 or_i8x8(i8x8 a, i8x8 b) { return a | b; }
i8x8 xor_i8x8(i8x8 a, i8x8 b) { return a ^ b; }
i8x8 shl_i8x8(i8x8 a, i8x8 b) { return a << b; }
i8x8 shr_i8x8(i8x8 a, i8x8 b) { return a >> b; }
i8x8 by_i8x8(i8x8 a) { return a >> 3; }
i8x8 not_i8x8(i8x8 a) { return ~a; }
i8x8 neg_i8x8(i8x8 a) { return -a; }
i8x8 eq_i8x8(i8x8 a, i8x8 b) { return (i8x8)(a == b); }
i8x8 ne_i8x8(i8x8 a, i8x8 b) { return (i8x8)(a != b); }
i8x8 lt_i8x8(i8x8 a, i8x8 b) { return (i8x8)(a < b); }
i8x8 le_i8x8(i8x8 a, i8x8 b) { return (i8x8)(a <= b); }
i8x8 gt_i8x8(i8x8 a, i8x8 b) { return (i8x8)(a > b); }
i8x8 ge_i8x8(i8x8 a, i8x8 b) { return (i8x8)(a >= b); }
typedef signed char i8x16 __attribute__((vector_size(16)));
i8x16 add_i8x16(i8x16 a, i8x16 b) { return a + b; }
i8x16 sub_i8x16(i8x16 a, i8x16 b) { return a - b; }
i8x16 mul_i8x16(i8x16 a, i8x16 b) { return a * b; }
i8x16 and_i8x16(i8x16 a, i8x16 b) { return a & b; }
i8x16 or_i8x16(i8x16 a, i8x16 b) { return a | b; }
i8x16 xor_i8x16(i8x16 a, i8x16 b) { return a ^ b; }
i8x16 shl_i8x16(i8x16 a, i8x16 b) { return a << b; }
i8x16 shr_i8x16(i8x16 a, i8x16 b) { return a >> b; }
i8x16 by_i8x16(i8x16 a) { return a >> 3; }
i8x16 not_i8x16(i8x16 a) { return ~a; }
i8x16 neg_i8x16(i8x16 a) { return -a; }
i8x16 eq_i8x16(i8x16 a, i8x16 b) { return (i8x16)(a == b); }
i8x16 ne_i8x16(i8x16 a, i8x16 b) { return (i8x16)(a != b); }
i8x16 lt_i8x16(i8x16 a, i8x16 b) { return (i8x16)(a < b); }
i8x16 le_i8x16(i8x16 a, i8x16 b) { return (i8x16)(a <= b); }
i8x16 gt_i8x16(i8x16 a, i8x16 b) { return (i8x16)(a > b); }
i8x16 ge_i8x16(i8x16 a, i8x16 b) { return (i8x16)(a >= b); }
typedef unsigned char u8x8 __attribute__((vector_size(8)));
u8x8 add_u8x8(u8x8 a, u8x8 b) { return a + b; }
u8x8 sub_u8x8(u8x8 a, u8x8 b) { return a - b; }
u8x8 mul_u8x8(u8x8 a, u8x8 b) { return a * b; }
u8x8 and_u8x8(u8x8 a, u8x8 b) { return a & b; }
u8x8 or_u8x8(u8x8 a, u8x8 b) { return a | b; }
u8x8 xor_u8x8(u8x8 a, u8x8 b) { return a ^ b; }
u8x8 shl_u8x8(u8x8 a, u8x8 b) { return a << b; }
u8x8 shr_u8x8(u8x8 a, u8x8 b) { return a >> b; }
u8x8 by_u8x8(u8x8 a) { return a >> 3; }
u8x8 not_u8x8(u8x8 a) { return ~a; }
u8x8 neg_u8x8(u8x8 a) { return -a; }
u8x8 eq_u8x8(u8x8 a, u8x8 b) { return (u8x8)(a == b); }
u8x8 ne_u8x8(u8x8 a, u8x8 b) { return (u8x8)(a != b); }
u8x8 lt_u8x8(u8x8 a, u8x8 b) { return (u8x8)(a < b); }
u8x8 le_u8x8(u8x8 a, u8x8 b) { return (u8x8)(a <= b); }
u8x8 gt_u8x8(u8x8 a, u8x8 b) { return (u8x8)(a > b); }
u8x8 ge_u8x8(u8x8 a, u8x8 b) { return (u8x8)(a >= b); }
typedef unsigned char u8x16 __attribute__((vector_size(16)));
u8x16 add_u8x16(u8x16 a, u8x16 b) { return a + b; }
u8x16 sub_u8x16(u8x16 a, u8x16 b) { return a - b; }
u8x16 mul_u8x16(u8x16 a, u8x16 b) { return a * b; }
u8x16 and_u8x16(u8x16 a, u8x16 b) { return a & b; }
u8x16 or_u8x16(u8x16 a, u8x16 b) { return a | b; }
u8x16 xor_u8x16(u8x16 a, u8x16 b) { return a ^ b; }
u8x16 shl_u8x16(u8x16 a, u8x16 b) { return a << b; }
u8x16 shr_u8x16(u8x16 a, u8x16 b) { return a >> b; }
u8x16 by_u8x16(u8x16 a) { return a >> 3; }
u8x16 not_u8x16(u8x16 a) { return ~a; }
u8x16 neg_u8x16(u8x16 a) { return -a; }
u8x16 eq_u8x16(u8x16 a, u8x16 b) { return (u8x16)(a == b); }
u8x16 ne_u8x16(u8x16 a, u8x16 b) { return (u8x16)(a != b); }
u8x16 lt_u8x16(u8x16 a, u8x16 b) { return (u8x16)(a < b); }
u8x16 le_u8x16(u8x16 a, u8x16 b) { return (u8x16)(a <= b); }
u8x16 gt_u8x16(u8x16 a, u8x16 b) { return (u8x16)(a > b); }
u8x16 ge_u8x16(u8x16 a, u8x16 b) { return (u8x16)(a >= b); }
typedef short i16x4 __attribute__((vector_size(8)));
i16x4 add_i16x4(i16x4 a, i16x4 b) { return a + b; }
i16x4 sub_i16x4(i16x4 a, i16x4 b) { return a - b; }
i16x4 mul_i16x4(i16x4 a, i16x4 b) { return a * b; }
i16x4 and_i16x4(i16x4 a, i16x4 b) { return a & b; }
i16x4 or_i16x4(i16x4 a, i16x4 b) { return a | b; }
i16x4 xor_i16x4(i16x4 a, i16x4 b) { return a ^ b; }
i16x4 shl_i16x4(i16x4 a, i16x4 b) { return a << b; }
i16x4 shr_i16x4(i16x4 a, i16x4 b) { return a >> b; }
i16x4 by_i16x4(i16x4 a) { return a >> 3; }
i16x4 not_i16x4(i16x4 a) { return ~a; }
i16x4 neg_i16x4(i16x4 a) { return -a; }
i16x4 eq_i16x4(i16x4 a, i16x4 b) { return (i16x4)(a == b); }
i16x4 ne_i16x4(i16x4 a, i16x4 b) { return (i16x4)(a != b); }
i16x4 lt_i16x4(i16x4 a, i16x4 b) { return (i16x4)(a < b); }
i16x4 le_i16x4(i16x4 a, i16x4 b) { return (i16x4)(a <= b); }
i16x4 gt_i16x4(i16x4 a, i16x4 b) { return (i16x4)(a > b); }
i16x4 ge_i16x4(i16x4 a, i16x4 b) { return (i16x4)(a >= b); }
typedef short i16x8 __attribute__((vector_size(16)));
i16x8 add_i16x8(i16x8 a, i16x8 b) { return a + b; }
i16x8 sub_i16x8(i16x8 a, i16x8 b) { return a - b; }
i16x8 mul_i16x8(i16x8 a, i16x8 b) { return a * b; }
i16x8 and_i16x8(i16x8 a, i16x8 b) { return a & b; }
i16x8 or_i16x8(i16x8 a, i16x8 b) { return a | b; }
i16x8 xor_i16x8(i16x8 a, i16x8 b) { return a ^ b; }
i16x8 shl_i16x8(i16x8 a, i16x8 b) { return a << b; }
i16x8 shr_i16x8(i16x8 a, i16x8 b) { return a >> b; }
i16x8 by_i16x8(i16x8 a) { return a >> 3; }
i16x8 not_i16x8(i16x8 a) { return ~a; }
i16x8 neg_i16x8(i16x8 a) { return -a; }
i16x8 eq_i16x8(i16x8 a, i16x8 b) { return (i16x8)(a == b); }
i16x8 ne_i16x8(i16x8 a, i16x8 b) { return (i16x8)(a != b); }
i16x8 lt_i16x8(i16x8 a, i16x8 b) { return (i16x8)(a < b); }
i16x8 le_i16x8(i16x8 a, i16x8 b) { return (i16x8)(a <= b); }
i16x8 gt_i16x8(i16x8 a, i16x8 b) { return (i16x8)(a > b); }
i16x8 ge_i16x8(i16x8 a, i16x8 b) { return (i16x8)(a >= b); }
typedef unsigned short u16x4 __attribute__((vector_size(8)));
u16x4 add_u16x4(u16x4 a, u16x4 b) { return a + b; }
u16x4 sub_u16x4(u16x4 a, u16x4 b) { return a - b; }
u16x4 mul_u16x4(u16x4 a, u16x4 b) { return a * b; }
u16x4 and_u16x4(u16x4 a, u16x4 b) { return a & b; }
u16x4 or_u16x4(u16x4 a, u16x4 b) { return a | b; }
u16x4 xor_u16x4(u16x4 a, u16x4 b) { return a ^ b; }
u16x4 shl_u16x4(u16x4 a, u16x4 b) { return a << b; }
u16x4 shr_u16x4(u16x4 a, u16x4 b) { return a >> b; }
u16x4 by_u16x4(u16x4 a) { return a >> 3; }
u16x4 not_u16x4(u16x4 a) { return ~a; }
u16x4 neg_u16x4(u16x4 a) { return -a; }
u16x4 eq_u16x4(u16x4 a, u16x4 b) { return (u16x4)(a == b); }
u16x4 ne_u16x4(u16x4 a, u16x4 b) { return (u16x4)(a != b); }
u16x4 lt_u16x4(u16x4 a, u16x4 b) { return (u16x4)(a < b); }
u16x4 le_u16x4(u16x4 a, u16x4 b) { return (u16x4)(a <= b); }
u16x4 gt_u16x4(u16x4 a, u16x4 b) { return (u16x4)(a > b); }
u16x4 ge_u16x4(u16x4 a, u16x4 b) { return (u16x4)(a >= b); }
typedef unsigned short u16x8 __attribute__((vector_size(16)));
u16x8 add_u16x8(u16x8 a, u16x8 b) { return a + b; }
u16x8 sub_u16x8(u16x8 a, u16x8 b) { return a - b; }
u16x8 mul_u16x8(u16x8 a, u16x8 b) { return a * b; }
u16x8 and_u16x8(u16x8 a, u16x8 b) { return a & b; }
u16x8 or_u16x8(u16x8 a, u16x8 b) { return a | b; }
u16x8 xor_u16x8(u16x8 a, u16x8 b) { return a ^ b; }
u16x8 shl_u16x8(u16x8 a, u16x8 b) { return a << b; }
u16x8 shr_u16x8(u16x8 a, u16x8 b) { return a >> b; }
u16x8 by_u16x8(u16x8 a) { return a >> 3; }
u16x8 not_u16x8(u16x8 a) { return ~a; }
u16x8 neg_u16x8(u16x8 a) { return -a; }
u16x8 eq_u16x8(u16x8 a, u16x8 b) { return (u16x8)(a == b); }
u16x8 ne_u16x8(u16x8 a, u16x8 b) { return (u16x8)(a != b); }
u16x8 lt_u16x8(u16x8 a, u16x8 b) { return (u16x8)(a < b); }
u16x8 le_u16x8(u16x8 a, u16x8 b) { return (u16x8)(a <= b); }
u16x8 gt_u16x8(u16x8 a, u16x8 b) { return (u16x8)(a > b); }
u16x8 ge_u16x8(u16x8 a, u16x8 b) { return (u16x8)(a >= b); }
typedef int i32x2 __attribute__((vector_size(8)));
i32x2 add_i32x2(i32x2 a, i32x2 b) { return a + b; }
i32x2 sub_i32x2(i32x2 a, i32x2 b) { return a - b; }
i32x2 mul_i32x2(i32x2 a, i32x2 b) { return a * b; }
i32x2 and_i32x2(i32x2 a, i32x2 b) { return a & b; }
i32x2 or_i32x2(i32x2 a, i32x2 b) { return a | b; }
i32x2 xor_i32x2(i32x2 a, i32x2 b) { return a ^ b; }
i32x2 shl_i32x2(i32x2 a, i32x2 b) { return a << b; }
i32x2 shr_i32x2(i32x2 a, i32x2 b) { return a >> b; }
i32x2 by_i32x2(i32x2 a) { return a >> 3; }
i32x2 not_i32x2(i32x2 a) { return ~a; }
i32x2 neg_i32x2(i32x2 a) { return -a; }
i32x2 eq_i32x2(i32x2 a, i32x2 b) { return (i32x2)(a == b); }
i32x2 ne_i32x2(i32x2 a, i32x2 b) { return (i32x2)(a != b); }
i32x2 lt_i32x2(i32x2 a, i32x2 b) { return (i32x2)(a < b); }
i32x2 le_i32x2(i32x2 a, i32x2 b) { return (i32x2)(a <= b); }
i32x2 gt_i32x2(i32x2 a, i32x2 b) { return (i32x2)(a > b); }
i32x2 ge_i32x2(i32x2 a, i32x2 b) { return (i32x2)(a >= b); }
typedef int i32x4 __attribute__((vector_size(16)));
i32x4 add_i32x4(i32x4 a, i32x4 b) { return a + b; }
i32x4 sub_i32x4(i32x4 a, i32x4 b) { return a - b; }
i32x4 mul_i32x4(i32x4 a, i32x4 b) { return a * b; }
i32x4 and_i32x4(i32x4 a, i32x4 b) { return a & b; }
i32x4 or_i32x4(i32x4 a, i32x4 b) { return a | b; }
i32x4 xor_i32x4(i32x4 a, i32x4 b) { return a ^ b; }
i32x4 shl_i32x4(i32x4 a, i32x4 b) { return a << b; }
i32x4 shr_i32x4(i32x4 a, i32x4 b) { return a >> b; }
i32x4 by_i32x4(i32x4 a) { return a >> 3; }
i32x4 not_i32x4(i32x4 a) { return ~a; }
i32x4 neg_i32x4(i32x4 a) { return -a; }
i32x4 eq_i32x4(i32x4 a, i32x4 b) { return (i32x4)(a == b); }
i32x4 ne_i32x4(i32x4 a, i32x4 b) { return (i32x4)(a != b); }
i32x4 lt_i32x4(i32x4 a, i32x4 b) { return (i32x4)(a < b); }
i32x4 le_i32x4(i32x4 a, i32x4 b) { return (i32x4)(a <= b); }
i32x4 gt_i32x4(i32x4 a, i32x4 b) { return (i32x4)(a > b); }
i32x4 ge_i32x4(i32x4 a, i32x4 b) { return (i32x4)(a >= b); }
typedef unsigned u32x2 __attribute__((vector_size(8)));
u32x2 add_u32x2(u32x2 a, u32x2 b) { return a + b; }
u32x2 sub_u32x2(u32x2 a, u32x2 b) { return a - b; }
u32x2 mul_u32x2(u32x2 a, u32x2 b) { return a * b; }
u32x2 and_u32x2(u32x2 a, u32x2 b) { return a & b; }
u32x2 or_u32x2(u32x2 a, u32x2 b) { return a | b; }
u32x2 xor_u32x2(u32x2 a, u32x2 b) { return a ^ b; }
u32x2 shl_u32x2(u32x2 a, u32x2 b) { return a << b; }
u32x2 shr_u32x2(u32x2 a, u32x2 b) { return a >> b; }
u32x2 by_u32x2(u32x2 a) { return a >> 3; }
u32x2 not_u32x2(u32x2 a) { return ~a; }
u32x2 neg_u32x2(u32x2 a) { return -a; }
u32x2 eq_u32x2(u32x2 a, u32x2 b) { return (u32x2)(a == b); }
u32x2 ne_u32x2(u32x2 a, u32x2 b) { return (u32x2)(a != b); }
u32x2 lt_u32x2(u32x2 a, u32x2 b) { return (u32x2)(a < b); }
u32x2 le_u32x2(u32x2 a, u32x2 b) { return (u32x2)(a <= b); }
u32x2 gt_u32x2(u32x2 a, u32x2 b) { return (u32x2)(a > b); }
u32x2 ge_u32x2(u32x2 a, u32x2 b) { return (u32x2)(a >= b); }
typedef unsigned u32x4 __attribute__((vector_size(16)));
u32x4 add_u32x4(u32x4 a, u32x4 b) { return a + b; }
u32x4 sub_u32x4(u32x4 a, u32x4 b) { return a - b; }
u32x4 mul_u32x4(u32x4 a, u32x4 b) { return a * b; }
u32x4 and_u32x4(u32x4 a, u32x4 b) { return a & b; }
u32x4 or_u32x4(u32x4 a, u32x4 b) { return a | b; }
u32x4 xor_u32x4(u32x4 a, u32x4 b) { return a ^ b; }
u32x4 shl_u32x4(u32x4 a, u32x4 b) { return a << b; }
u32x4 shr_u32x4(u32x4 a, u32x4 b) { return a >> b; }
u32x4 by_u32x4(u32x4 a) { return a >> 3; }
u32x4 not_u32x4(u32x4 a) { return ~a; }
u32x4 neg_u32x4(u32x4 a) { return -a; }
u32x4 eq_u32x4(u32x4 a, u32x4 b) { return (u32x4)(a == b); }
u32x4 ne_u32x4(u32x4 a, u32x4 b) { return (u32x4)(a != b); }
u32x4 lt_u32x4(u32x4 a, u32x4 b) { return (u32x4)(a < b); }
u32x4 le_u32x4(u32x4 a, u32x4 b) { return (u32x4)(a <= b); }
u32x4 gt_u32x4(u32x4 a, u32x4 b) { return (u32x4)(a > b); }
u32x4 ge_u32x4(u32x4 a, u32x4 b) { return (u32x4)(a >= b); }
typedef long long i64x2 __attribute__((vector_size(16)));
i64x2 add_i64x2(i64x2 a, i64x2 b) { return a + b; }
i64x2 sub_i64x2(i64x2 a, i64x2 b) { return a - b; }
i64x2 and_i64x2(i64x2 a, i64x2 b) { return a & b; }
i64x2 or_i64x2(i64x2 a, i64x2 b) { return a | b; }
i64x2 xor_i64x2(i64x2 a, i64x2 b) { return a ^ b; }
i64x2 shl_i64x2(i64x2 a, i64x2 b) { return a << b; }
i64x2 shr_i64x2(i64x2 a, i64x2 b) { return a >> b; }
i64x2 by_i64x2(i64x2 a) { return a >> 3; }
i64x2 not_i64x2(i64x2 a) { return ~a; }
i64x2 neg_i64x2(i64x2 a) { return -a; }
i64x2 eq_i64x2(i64x2 a, i64x2 b) { return (i64x2)(a == b); }
i64x2 ne_i64x2(i64x2 a, i64x2 b) { return (i64x2)(a != b); }
i64x2 lt_i64x2(i64x2 a, i64x2 b) { return (i64x2)(a < b); }
i64x2 le_i64x2(i64x2 a, i64x2 b) { return (i64x2)(a <= b); }
i64x2 gt_i64x2(i64x2 a, i64x2 b) { return (i64x2)(a > b); }
i64x2 ge_i64x2(i64x2 a, i64x2 b) { return (i64x2)(a >= b); }
typedef unsigned long long u64x2 __attribute__((vector_size(16)));
u64x2 add_u64x2(u64x2 a, u64x2 b) { return a + b; }
u64x2 sub_u64x2(u64x2 a, u64x2 b) { return a - b; }
u64x2 and_u64x2(u64x2 a, u64x2 b) { return a & b; }
u64x2 or_u64x2(u64x2 a, u64x2 b) { return a | b; }
u64x2 xor_u64x2(u64x2 a, u64x2 b) { return a ^ b; }
u64x2 shl_u64x2(u64x2 a, u64x2 b) { return a << b; }
u64x2 shr_u64x2(u64x2 a, u64x2 b) { return a >> b; }
u64x2 by_u64x2(u64x2 a) { return a >> 3; }
u64x2 not_u64x2(u64x2 a) { return ~a; }
u64x2 neg_u64x2(u64x2 a) { return -a; }
u64x2 eq_u64x2(u64x2 a, u64x2 b) { return (u64x2)(a == b); }
u64x2 ne_u64x2(u64x2 a, u64x2 b) { return (u64x2)(a != b); }
u64x2 lt_u64x2(u64x2 a, u64x2 b) { return (u64x2)(a < b); }
u64x2 le_u64x2(u64x2 a, u64x2 b) { return (u64x2)(a <= b); }
u64x2 gt_u64x2(u64x2 a, u64x2 b) { return (u64x2)(a > b); }
u64x2 ge_u64x2(u64x2 a, u64x2 b) { return (u64x2)(a >= b); }
typedef float f32x2 __attribute__((vector_size(8)));
typedef int mf32x2 __attribute__((vector_size(8)));
f32x2 add_f32x2(f32x2 a, f32x2 b) { return a + b; }
f32x2 sub_f32x2(f32x2 a, f32x2 b) { return a - b; }
f32x2 mul_f32x2(f32x2 a, f32x2 b) { return a * b; }
f32x2 div_f32x2(f32x2 a, f32x2 b) { return a / b; }
f32x2 neg_f32x2(f32x2 a) { return -a; }
mf32x2 eq_f32x2(f32x2 a, f32x2 b) { return (mf32x2)(a == b); }
mf32x2 ne_f32x2(f32x2 a, f32x2 b) { return (mf32x2)(a != b); }
mf32x2 lt_f32x2(f32x2 a, f32x2 b) { return (mf32x2)(a < b); }
mf32x2 le_f32x2(f32x2 a, f32x2 b) { return (mf32x2)(a <= b); }
mf32x2 gt_f32x2(f32x2 a, f32x2 b) { return (mf32x2)(a > b); }
mf32x2 ge_f32x2(f32x2 a, f32x2 b) { return (mf32x2)(a >= b); }
typedef float f32x4 __attribute__((vector_size(16)));
typedef int mf32x4 __attribute__((vector_size(16)));
f32x4 add_f32x4(f32x4 a, f32x4 b) { return a + b; }
f32x4 sub_f32x4(f32x4 a, f32x4 b) { return a - b; }
f32x4 mul_f32x4(f32x4 a, f32x4 b) { return a * b; }
f32x4 div_f32x4(f32x4 a, f32x4 b) { return a / b; }
f32x4 neg_f32x4(f32x4 a) { return -a; }
mf32x4 eq_f32x4(f32x4 a, f32x4 b) { return (mf32x4)(a == b); }
mf32x4 ne_f32x4(f32x4 a, f32x4 b) { return (mf32x4)(a != b); }
mf32x4 lt_f32x4(f32x4 a, f32x4 b) { return (mf32x4)(a < b); }
mf32x4 le_f32x4(f32x4 a, f32x4 b) { return (mf32x4)(a <= b); }
mf32x4 gt_f32x4(f32x4 a, f32x4 b) { return (mf32x4)(a > b); }
mf32x4 ge_f32x4(f32x4 a, f32x4 b) { return (mf32x4)(a >= b); }
typedef double f64x2 __attribute__((vector_size(16)));
typedef long long mf64x2 __attribute__((vector_size(16)));
f64x2 add_f64x2(f64x2 a, f64x2 b) { return a + b; }
f64x2 sub_f64x2(f64x2 a, f64x2 b) { return a - b; }
f64x2 mul_f64x2(f64x2 a, f64x2 b) { return a * b; }
f64x2 div_f64x2(f64x2 a, f64x2 b) { return a / b; }
f64x2 neg_f64x2(f64x2 a) { return -a; }
mf64x2 eq_f64x2(f64x2 a, f64x2 b) { return (mf64x2)(a == b); }
mf64x2 ne_f64x2(f64x2 a, f64x2 b) { return (mf64x2)(a != b); }
mf64x2 lt_f64x2(f64x2 a, f64x2 b) { return (mf64x2)(a < b); }
mf64x2 le_f64x2(f64x2 a, f64x2 b) { return (mf64x2)(a <= b); }
mf64x2 gt_f64x2(f64x2 a, f64x2 b) { return (mf64x2)(a > b); }
mf64x2 ge_f64x2(f64x2 a, f64x2 b) { return (mf64x2)(a >= b); }
