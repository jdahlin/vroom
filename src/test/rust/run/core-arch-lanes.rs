/* rust-run-target: x86_64 */
// The functions of core::arch::x86_64 that core-arch-x86.rs has not: lanes one
// by one, halves, aligned memory; and vectors in packed types.
use std::arch::x86_64::*;
use std::mem::transmute;

fn narrow(name: &str, v: __m128i) {
    let v: [u8; 16] = unsafe { transmute(v) };
    print!("{} ", name);
    for b in v { print!("{:02x}", b); }
    println!();
}
fn wide(name: &str, v: __m256i) {
    let v: [u8; 32] = unsafe { transmute(v) };
    print!("{} ", name);
    for b in v { print!("{:02x}", b); }
    println!();
}
#[repr(C, align(32))]
struct Aligned([u8; 32]);

#[derive(Clone, Copy)]
#[repr(C, packed)]
struct Narrow { a: u8, v: __m128i, b: [__m128i; 2] }
#[derive(Clone, Copy)]
#[repr(C, packed)]
struct Wide { a: u8, v: __m256i, h: Narrow }

struct One(__m128i);
impl Drop for One {
    fn drop(&mut self) {
        print!("{} ", &raw const self.0 as usize % 16);
        narrow("drop", unsafe { _mm_add_epi8(self.0, self.0) });
    }
}
#[repr(C, packed)]
struct Held { a: u8, one: One }
#[inline(never)]
fn assign(p: &mut Held, v: __m128i) {
    p.one = One(v);
}

#[inline(never)]
unsafe fn sums(p: &[Narrow; 2]) -> __m128i {
    _mm_add_epi8(_mm_add_epi8(p[0].v, p[1].v), _mm_xor_si128(p[0].b[1], p[1].b[0]))
}
#[inline(never)]
#[target_feature(enable = "avx2")]
unsafe fn wide_sums(p: &mut [Wide; 2]) -> __m256i {
    let was = p[1].v;
    p[1].v = _mm256_add_epi8(p[0].v, was);
    p[0].h.b[1] = _mm_add_epi8(p[1].h.v, p[0].h.b[1]);
    let copy = p[1];
    _mm256_xor_si256(copy.v, was)
}

#[target_feature(enable = "avx2")]
unsafe fn all_wide(low: __m128i, high: __m128i) {
    let v = _mm256_set_m128i(high, low);
    wide("set_m128i", v);
    wide("set_epi8", _mm256_set_epi8(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, -1));
    wide("setr_epi8", _mm256_setr_epi8(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, -1));
    wide("set_epi16", _mm256_set_epi16(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -2));
    wide("setr_epi16", _mm256_setr_epi16(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -2));
    wide("set_epi32", _mm256_set_epi32(1, 2, 3, 4, 5, 6, 7, -3));
    wide("setr_epi32", _mm256_setr_epi32(1, 2, 3, 4, 5, 6, 7, -3));
    wide("set_epi64x", _mm256_set_epi64x(1, 2, 3, -4));
    wide("setr_epi64x", _mm256_setr_epi64x(1, 2, 3, -4));
    println!("{} {}", _mm256_extract_epi8::<0>(v), _mm256_extract_epi8::<31>(v));
    println!("{} {}", _mm256_extract_epi16::<1>(v), _mm256_extract_epi16::<15>(v));
    println!("{} {}", _mm256_extract_epi32::<2>(v), _mm256_extract_epi32::<7>(v));
    println!("{} {}", _mm256_extract_epi64::<1>(v), _mm256_extract_epi64::<3>(v));
    wide("insert_epi8", _mm256_insert_epi8::<30>(v, -1));
    wide("insert_epi16", _mm256_insert_epi16::<14>(v, -1));
    wide("insert_epi32", _mm256_insert_epi32::<6>(v, -1));
    wide("insert_epi64", _mm256_insert_epi64::<2>(v, -1));
    narrow("extractf128", _mm256_extractf128_si256::<1>(v));
    narrow("extracti128", _mm256_extracti128_si256::<1>(v));
    wide("insertf128", _mm256_insertf128_si256::<1>(v, low));
    wide("inserti128", _mm256_inserti128_si256::<0>(v, high));
    let mut memory = Aligned([7; 32]);
    let at = &mut memory as *mut Aligned as *mut __m256i;
    wide("load", _mm256_load_si256(at));
    _mm256_store_si256(at, v);
    wide("lddqu", _mm256_lddqu_si256((at as *const u8).add(0) as *const __m256i));
    narrow("cast", _mm256_castsi256_si128(_mm256_castsi128_si256(high)));
    wide("zext", _mm256_zextsi128_si256(high));
    let any = _mm256_undefined_si256();
    wide("undefined", _mm256_xor_si256(any, any));

    let n = Narrow { a: 1, v: low, b: [high, low] };
    let mut p = [Wide { a: 1, v, h: n }, Wide { a: 2, v: _mm256_set1_epi8(3), h: n }];
    wide("packed", wide_sums(&mut p));
    wide("packed", p[1].v);
    narrow("packed", p[0].h.b[1]);
}
// (these need avx only)
#[target_feature(enable = "avx")]
unsafe fn with_avx(low: __m128i) {
    let v = _mm256_set_m128i(low, low);
    wide("avx", _mm256_insert_epi16::<3>(_mm256_insert_epi8::<17>(v, 5), 6));
}

fn main() {
    unsafe {
        let low = _mm_set_epi16(1, 2, 3, 4, 5, 6, 7, -8);
        let high = _mm_setr_epi32(0x01020304, 0x11121314, 0x21222324, -5);
        narrow("set_epi16", low);
        narrow("setr_epi32", high);
        narrow("set_epi32", _mm_set_epi32(1, 2, 3, -4));
        narrow("setr_epi16", _mm_setr_epi16(1, 2, 3, 4, 5, 6, 7, -8));
        let any = _mm_undefined_si128();
        narrow("undefined", _mm_xor_si128(any, any));
        _mm_pause();
        let bytes = [1i8; 64];
        _mm_prefetch::<_MM_HINT_T0>(bytes.as_ptr());
        let p = [Narrow { a: 1, v: low, b: [low, high] }, Narrow { a: 2, v: high, b: [high, low] }];
        narrow("packed", sums(&p));
        assign(&mut Held { a: 1, one: One(low) }, high);
        if is_x86_feature_detected!("avx2",) {
            all_wide(low, high);
            with_avx(low);
            // (every CPU with avx2 has these; sha is only asked for)
            println!("{} {}", is_x86_feature_detected!("lzcnt",), is_x86_feature_detected!("f16c"));
            let _ = is_x86_feature_detected!("sha");
        }
    }
}
