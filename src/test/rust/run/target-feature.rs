/* rust-run-needs: core */
/* rust-run-target: x86_64 */
/* #[target_feature]: calls between functions with other sets, methods, closures
   and pointers; a function's address as *mut (); is_x86_feature_detected!. */
use std::arch::x86_64::*;
use std::mem::transmute;
use std::sync::atomic::{AtomicPtr, Ordering};

#[target_feature(enable = "avx2")]
fn doubled(v: __m256i) -> __m256i {
    _mm256_add_epi8(v, v)
}
#[target_feature(enable = "avx2,bmi2", enable = "popcnt")]
fn twice(v: __m256i) -> __m256i {
    // (has all that `doubled` asks for)
    let again = |v| doubled(v);
    again(doubled(v))
}

struct Sixteen(__m128i);
impl Sixteen {
    #[target_feature(enable = "sse2")]
    unsafe fn new(b: u8) -> Self {
        Sixteen(_mm_set1_epi8(b as i8))
    }
    #[target_feature(enable = "ssse3")]
    unsafe fn picked(&self, from: __m128i) -> [u8; 16] {
        transmute(_mm_shuffle_epi8(from, self.0))
    }
}

trait Vector: Copy {
    const SIZE: usize;
    unsafe fn splat(b: u8) -> Self;
    unsafe fn load(p: *const u8) -> Self;
    unsafe fn equal(self, other: Self) -> u32;
}
impl Vector for __m128i {
    const SIZE: usize = 16;
    #[inline(always)]
    unsafe fn splat(b: u8) -> Self {
        _mm_set1_epi8(b as i8)
    }
    #[inline(always)]
    unsafe fn load(p: *const u8) -> Self {
        _mm_loadu_si128(p as *const __m128i)
    }
    #[inline(always)]
    unsafe fn equal(self, other: Self) -> u32 {
        _mm_movemask_epi8(_mm_cmpeq_epi8(self, other)) as u32
    }
}
impl Vector for __m256i {
    const SIZE: usize = 32;
    #[inline(always)]
    unsafe fn splat(b: u8) -> Self {
        _mm256_set1_epi8(b as i8)
    }
    #[inline(always)]
    unsafe fn load(p: *const u8) -> Self {
        _mm256_loadu_si256(p as *const __m256i)
    }
    #[inline(always)]
    unsafe fn equal(self, other: Self) -> u32 {
        _mm256_movemask_epi8(_mm256_cmpeq_epi8(self, other)) as u32
    }
}
#[inline(always)]
unsafe fn count<V: Vector>(text: &[u8], b: u8) -> u32 {
    let wanted = V::splat(b);
    let mut found = 0;
    let mut at = 0;
    while at + V::SIZE <= text.len() {
        found += V::load(text.as_ptr().add(at)).equal(wanted).count_ones();
        at += V::SIZE;
    }
    while at < text.len() {
        found += (text[at] == b) as u32;
        at += 1;
    }
    found
}
#[target_feature(enable = "avx2")]
unsafe fn count_avx2(text: &[u8], b: u8) -> u32 {
    count::<__m256i>(text, b)
}
#[target_feature(enable = "sse2")]
unsafe fn count_sse2(text: &[u8], b: u8) -> u32 {
    count::<__m128i>(text, b)
}

type Count = unsafe fn(&[u8], u8) -> u32;
static CHOSEN: AtomicPtr<()> = AtomicPtr::new(choose as *mut ());
unsafe fn choose(text: &[u8], b: u8) -> u32 {
    let mut chosen: Count = count_sse2;
    if is_x86_feature_detected!("avx2") {
        chosen = count_avx2;
    }
    CHOSEN.store(chosen as *mut (), Ordering::Relaxed);
    chosen(text, b)
}
fn counted(text: &[u8], b: u8) -> u32 {
    unsafe { transmute::<*mut (), Count>(CHOSEN.load(Ordering::Relaxed))(text, b) }
}

fn main() {
    println!("{} {}", is_x86_feature_detected!("sse2"), std::arch::is_x86_feature_detected!("sse"));
    let mut text = [b'x'; 77];
    text[3] = b'y';
    text[40] = b'y';
    text[76] = b'y';
    println!("{} {}", counted(&text, b'y'), counted(&text, b'x'));
    unsafe {
        println!("{}", count_sse2(&text, b'y'));
        let from = _mm_setr_epi8(9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 6);
        println!("{:?}", Sixteen::new(3).picked(from));
        if is_x86_feature_detected!("avx2") && is_x86_feature_detected!("bmi2") {
            let four: [u8; 32] = transmute(twice(_mm256_set1_epi8(5)));
            println!("{:?}", &four[..4]);
        }
    }
}
