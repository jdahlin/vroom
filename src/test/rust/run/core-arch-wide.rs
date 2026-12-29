/* rust-run-needs: newer std */
/* rust-run-target: x86_64 */
// core::arch::x86_64 past SSE4.2: AVX2 with its gathers, FMA, F16C, AES, moves
// past the cache, cmpxchg16b, and asm! with 32-byte operands.
use std::arch::asm;
use std::arch::x86_64::*;
use std::sync::atomic::Ordering;

#[target_feature(enable = "avx2")]
fn in_assembly(a: __m256i, b: __m256i) -> (__m256i, __m256i, u64) {
    let sum: __m256i;
    let mut less = a;
    let number: u64;
    unsafe {
        asm!("vpaddd {0}, {1}, {2}", "vpsubd {1}, {1}, {2}", "mov {3}, 7",
             out(ymm_reg) sum, inout(ymm_reg) less, in(ymm_reg) b, out(reg) number);
    }
    (sum, less, number)
}

#[target_feature(enable = "avx2,fma,f16c")]
fn wide() {
    let a = _mm256_setr_epi32(1, 2, 3, 4, 5, 6, 7, 8);
    let ten = _mm256_set1_epi32(10);
    println!("{:?}", in_assembly(a, ten));
    let table = [10, 11, 12, 13, 14, 15, 16, 17, 18];
    unsafe {
        println!("{:?}", _mm256_i32gather_epi32::<4>(table.as_ptr(), a));
        let mask = _mm256_cmpgt_epi32(a, _mm256_set1_epi32(4));
        println!(
            "{:?}",
            _mm256_mask_i32gather_epi32::<4>(ten, table.as_ptr(), a, mask)
        );
    }
    println!(
        "{:?}",
        _mm256_permutevar8x32_epi32(a, _mm256_setr_epi32(7, 6, 5, 4, 3, 2, 1, 0))
    );
    println!("{:?}", _mm256_shuffle_epi8(a, _mm256_set1_epi8(3)));
    println!(
        "{:?}",
        _mm256_inserti128_si256::<1>(a, _mm256_castsi256_si128(ten))
    );
    println!(
        "{}",
        _mm256_movemask_epi8(_mm256_cmpeq_epi32(a, _mm256_set1_epi32(3)))
    );
    let x = _mm256_cvtepi32_ps(a);
    println!("{:?}", _mm256_fmadd_ps(x, x, _mm256_set1_ps(0.5)));
    println!("{:?}", _mm256_cmp_ps::<_CMP_GT_OQ>(x, _mm256_set1_ps(4.0)));
    println!(
        "{:?}",
        _mm256_round_ps::<{ _MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC }>(_mm256_mul_ps(
            x,
            _mm256_set1_ps(0.3)
        ))
    );
    let half = _mm256_cvtps_ph::<_MM_FROUND_TO_NEAREST_INT>(x);
    println!(
        "{half:?} {:?} {:?}",
        _mm256_cvtph_ps(half),
        _mm_cvtph_ps(half)
    );
}

#[target_feature(enable = "aes,pclmulqdq")]
fn keys(a: __m128i, b: __m128i) {
    println!(
        "{:?} {:?}",
        _mm_aesenc_si128(a, b),
        _mm_aesdeclast_si128(a, b)
    );
    println!(
        "{:?} {:?}",
        _mm_aesimc_si128(a),
        _mm_aeskeygenassist_si128::<7>(b)
    );
    println!("{:?}", _mm_clmulepi64_si128::<0x10>(a, b));
}

#[repr(align(32))]
struct Aligned<T>(T);

fn past_the_cache(a: __m128i) {
    let mut to = Aligned([0u8; 32]);
    unsafe {
        _mm_stream_si128(to.0.as_mut_ptr().cast(), a);
        _mm_stream_ps(to.0.as_mut_ptr().add(16).cast(), _mm_set1_ps(1.0));
        _mm_sfence();
    }
    println!("{:?}", to.0);
}

#[target_feature(enable = "cmpxchg16b")]
fn exchange() {
    let mut at = Aligned(5u128 << 64 | 7);
    for expected in [1, 5 << 64 | 7] {
        let was = unsafe {
            cmpxchg16b(
                &mut at.0,
                expected,
                9 << 64 | 8,
                Ordering::SeqCst,
                Ordering::Acquire,
            )
        };
        println!("{was:x} {:x}", at.0);
    }
}

fn main() {
    let a = unsafe { _mm_setr_epi32(1, -2, 0x12345678, 4) };
    past_the_cache(a);
    unsafe {
        exchange();
        keys(a, _mm_set1_epi8(0x5a));
        wide();
    }
}
