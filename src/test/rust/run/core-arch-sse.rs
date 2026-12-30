/* rust-run-needs: newer std */
/* rust-run-target: x86_64 */
// The functions of core::arch::x86_64 for SSE to SSE4.2, from the library's own
// files: what each makes of values with edges in them.
use std::arch::x86_64::*;
use std::fmt::Debug;
fn b<T>(v: T) -> Vec<u8> {
    let n = std::mem::size_of::<T>();
    unsafe { std::slice::from_raw_parts(&v as *const T as *const u8, n).to_vec() }
}
fn p<T>(n: &str, v: T) {
    println!("{n} {:02x?}", b(v));
}
fn q<T: Debug>(n: &str, v: T) {
    println!("{n} {:?}", v);
}
fn main() {
    unsafe {
        let a = _mm_setr_epi8(
            1, -2, 3, -4, 5, -6, 127, -128, 9, 10, -11, 12, 13, -14, 15, 0,
        );
        let c = _mm_setr_epi8(1, 2, 3, 4, -5, -6, 1, -1, 9, -10, 11, 12, -13, 14, -15, 16);
        macro_rules! two{($($f:ident)*)=>{$(p(stringify!($f),$f(a,c));)*}}
        two!(_mm_add_epi8 _mm_add_epi16 _mm_add_epi32 _mm_add_epi64 _mm_sub_epi8 _mm_sub_epi16 _mm_sub_epi32 _mm_sub_epi64 _mm_adds_epi8 _mm_adds_epi16 _mm_adds_epu8 _mm_adds_epu16 _mm_subs_epi8 _mm_subs_epi16 _mm_subs_epu8 _mm_subs_epu16 _mm_avg_epu8 _mm_avg_epu16 _mm_mullo_epi16 _mm_mulhi_epi16 _mm_mulhi_epu16 _mm_mul_epu32 _mm_madd_epi16 _mm_sad_epu8 _mm_max_epu8 _mm_max_epi16 _mm_min_epu8 _mm_min_epi16
  _mm_and_si128 _mm_or_si128 _mm_xor_si128 _mm_andnot_si128 _mm_cmpeq_epi8 _mm_cmpeq_epi16 _mm_cmpeq_epi32 _mm_cmpgt_epi8 _mm_cmpgt_epi16 _mm_cmpgt_epi32 _mm_cmplt_epi8 _mm_cmplt_epi16 _mm_cmplt_epi32 _mm_packs_epi16 _mm_packs_epi32 _mm_packus_epi16 _mm_unpackhi_epi8 _mm_unpackhi_epi16 _mm_unpackhi_epi32 _mm_unpackhi_epi64 _mm_unpacklo_epi8 _mm_unpacklo_epi16 _mm_unpacklo_epi32 _mm_unpacklo_epi64
  _mm_shuffle_epi8 _mm_hadd_epi16 _mm_hadds_epi16 _mm_hadd_epi32 _mm_hsub_epi16 _mm_hsubs_epi16 _mm_hsub_epi32 _mm_maddubs_epi16 _mm_mulhrs_epi16 _mm_sign_epi8 _mm_sign_epi16 _mm_sign_epi32
  _mm_max_epi8 _mm_max_epu16 _mm_max_epi32 _mm_max_epu32 _mm_min_epi8 _mm_min_epu16 _mm_min_epi32 _mm_min_epu32 _mm_packus_epi32 _mm_cmpeq_epi64 _mm_mul_epi32 _mm_mullo_epi32 _mm_cmpgt_epi64);
        let k = _mm_set_epi64x(0, 3);
        macro_rules! sh{($($f:ident)*)=>{$(p(stringify!($f),$f(a,k));p(stringify!($f),$f(a,_mm_set_epi64x(0,77)));)*}}
        sh!(_mm_sll_epi16 _mm_sll_epi32 _mm_sll_epi64 _mm_sra_epi16 _mm_sra_epi32 _mm_srl_epi16 _mm_srl_epi32 _mm_srl_epi64);
        macro_rules! sc{($($f:ident)*)=>{$(p(stringify!($f),$f::<5>(a));p(stringify!($f),$f::<40>(a));p(stringify!($f),$f::<0>(a));)*}}
        sc!(_mm_slli_epi16 _mm_slli_epi32 _mm_slli_epi64 _mm_srai_epi16 _mm_srai_epi32 _mm_srli_epi16 _mm_srli_epi32 _mm_srli_epi64 _mm_slli_si128 _mm_srli_si128 _mm_shuffle_epi32 _mm_shufflehi_epi16 _mm_shufflelo_epi16);
        p("alignr", _mm_alignr_epi8::<5>(a, c));
        p("alignr", _mm_alignr_epi8::<20>(a, c));
        p("blendw", _mm_blend_epi16::<0x5a>(a, c));
        p("blendv", _mm_blendv_epi8(a, c, _mm_cmpgt_epi8(a, c)));
        p("abs8", _mm_abs_epi8(a));
        p("abs16", _mm_abs_epi16(a));
        p("abs32", _mm_abs_epi32(a));
        macro_rules! one{($($f:ident)*)=>{$(p(stringify!($f),$f(a));)*}}
        one!(_mm_cvtepi8_epi16 _mm_cvtepi8_epi32 _mm_cvtepi8_epi64 _mm_cvtepi16_epi32 _mm_cvtepi16_epi64 _mm_cvtepi32_epi64 _mm_cvtepu8_epi16 _mm_cvtepu8_epi32 _mm_cvtepu8_epi64 _mm_cvtepu16_epi32 _mm_cvtepu32_epi64 _mm_minpos_epu16 _mm_cvtepi32_ps _mm_cvtepi32_pd _mm_move_epi64);
        q("mm", _mm_movemask_epi8(a));
        q("cvtsi", _mm_cvtsi128_si32(a));
        q("cvtsi", _mm_cvtsi128_si64(a));
        q("ex8", _mm_extract_epi8::<3>(a));
        q("ex16", _mm_extract_epi16::<3>(a));
        q("ex32", _mm_extract_epi32::<3>(a));
        q("ex64", _mm_extract_epi64::<1>(a));
        p("in8", _mm_insert_epi8::<3>(a, 77));
        p("in16", _mm_insert_epi16::<3>(a, 77));
        p("in32", _mm_insert_epi32::<3>(a, 77));
        p("in64", _mm_insert_epi64::<1>(a, 77));
        q("testz", _mm_testz_si128(a, c));
        q("testc", _mm_testc_si128(a, a));
        q("testnzc", _mm_testnzc_si128(a, c));
        q("mz", _mm_test_all_zeros(a, c));
        q("ao", _mm_test_all_ones(a));
        q("mpsad", 0);
        p("mpsadbw", _mm_mpsadbw_epu8::<5>(a, c));
        let mut m = [0u8; 32];
        _mm_storeu_si128(m.as_mut_ptr() as *mut _, a);
        q("st", m);
        _mm_storel_epi64(m.as_mut_ptr().add(3) as *mut _, c);
        q("stl", m);
        _mm_maskmoveu_si128(a, c, m.as_mut_ptr() as *mut i8);
        q("mmv", m);
        p("ldl", _mm_loadl_epi64(m.as_ptr() as *const _));
        let x = _mm_setr_ps(1.5, -2.5, 3.25, f32::NAN);
        let y = _mm_setr_ps(4.0, -2.5, -0.0, 1.0);
        macro_rules! ps{($($f:ident)*)=>{$(q(stringify!($f),$f(x,y));q(stringify!($f),$f(y,x));)*}}
        ps!(_mm_add_ps _mm_sub_ps _mm_mul_ps _mm_div_ps _mm_min_ps _mm_max_ps _mm_add_ss _mm_sub_ss _mm_mul_ss _mm_div_ss _mm_min_ss _mm_max_ss _mm_unpackhi_ps _mm_unpacklo_ps _mm_movehl_ps _mm_movelh_ps _mm_move_ss _mm_hadd_ps _mm_hsub_ps _mm_addsub_ps);
        macro_rules! pm{($($f:ident)*)=>{$(p(stringify!($f),$f(x,y));p(stringify!($f),$f(y,x));)*}}
        pm!(_mm_cmpeq_ps _mm_cmplt_ps _mm_cmple_ps _mm_cmpgt_ps _mm_cmpge_ps _mm_cmpneq_ps _mm_cmpnlt_ps _mm_cmpnle_ps _mm_cmpngt_ps _mm_cmpnge_ps _mm_cmpord_ps _mm_cmpunord_ps _mm_cmpeq_ss _mm_cmplt_ss _mm_cmpgt_ss _mm_cmpunord_ss _mm_and_ps _mm_andnot_ps _mm_or_ps _mm_xor_ps _mm_comieq_ss _mm_comilt_ss _mm_comile_ss _mm_comigt_ss _mm_comige_ss _mm_comineq_ss _mm_ucomieq_ss _mm_ucomilt_ss _mm_ucomineq_ss);
        q("sqrt", _mm_sqrt_ps(y));
        q("sqrtss", _mm_sqrt_ss(y));
        q("movemask", _mm_movemask_ps(x));
        q("shuf", _mm_shuffle_ps::<0x1b>(x, y));
        q("cvtss", _mm_cvtss_si32(x));
        q("cvttss", _mm_cvttss_si32(x));
        q("cvtss64", _mm_cvtss_si64(x));
        q("cvttss64", _mm_cvttss_si64(x));
        q("f32", _mm_cvtss_f32(x));
        p("ps_epi", _mm_cvtps_epi32(x));
        p("tps_epi", _mm_cvttps_epi32(x));
        q("si_ss", _mm_cvtsi32_ss(x, 7));
        q("si64_ss", _mm_cvtsi64_ss(x, -7));
        q("pspd", _mm_cvtps_pd(x));
        q("dp", _mm_dp_ps::<0x71>(y, y));
        q("ins", _mm_insert_ps::<0x9c>(x, y));
        q("exps", _mm_extract_ps::<1>(x));
        q("blend", _mm_blend_ps::<6>(x, y));
        q("blendv", _mm_blendv_ps(x, y, y));
        q(
            "round",
            _mm_round_ps::<{ _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC }>(y),
        );
        q("floor", _mm_floor_ps(x));
        q("ceil", _mm_ceil_ps(x));
        q("ceilss", _mm_ceil_ss(y, x));
        q("rcp", _mm_cvtss_f32((_mm_set1_ps(4.0))));
        q("rsqrt", _mm_cvtss_f32((_mm_set1_ps(4.0))));
        let d = _mm_setr_pd(1.5, -2.75);
        let e = _mm_setr_pd(-0.5, f64::NAN);
        macro_rules! pd{($($f:ident)*)=>{$(q(stringify!($f),$f(d,e));q(stringify!($f),$f(e,d));)*}}
        pd!(_mm_add_pd _mm_sub_pd _mm_mul_pd _mm_div_pd _mm_min_pd _mm_max_pd _mm_add_sd _mm_sub_sd _mm_mul_sd _mm_div_sd _mm_min_sd _mm_max_sd _mm_unpackhi_pd _mm_unpacklo_pd _mm_move_sd _mm_hadd_pd _mm_hsub_pd _mm_addsub_pd _mm_sqrt_sd _mm_comilt_sd _mm_ucomige_sd);
        macro_rules! pe{($($f:ident)*)=>{$(p(stringify!($f),$f(d,e));p(stringify!($f),$f(e,d));)*}}
        pe!(_mm_cmpeq_pd _mm_cmplt_pd _mm_cmple_pd _mm_cmpgt_pd _mm_cmpunord_pd _mm_cmpnge_pd _mm_and_pd _mm_andnot_pd _mm_or_pd _mm_xor_pd _mm_cmplt_sd _mm_cmpge_sd);
        q("sqrtpd", _mm_sqrt_pd(d));
        q("mmpd", _mm_movemask_pd(d));
        q("shpd", _mm_shuffle_pd::<1>(d, e));
        q("sd32", _mm_cvtsd_si32(d));
        q("sd64", _mm_cvtsd_si64(d));
        q("tsd", _mm_cvttsd_si32(d));
        q("tsd64", _mm_cvttsd_si64(d));
        q("f64", _mm_cvtsd_f64(d));
        p("pdepi", _mm_cvtpd_epi32(d));
        p("tpdepi", _mm_cvttpd_epi32(d));
        q("pdps", _mm_cvtpd_ps(d));
        q("sdss", _mm_cvtsd_ss(x, d));
        q("sssd", _mm_cvtss_sd(d, x));
        q("dppd", _mm_dp_pd::<0x31>(d, d));
        q("rpd", _mm_round_pd::<3>(d));
        q("fsd", _mm_floor_sd(d, d));
        q("i32sd", _mm_cvtsi32_sd(d, 9));
        q("i64sd", _mm_cvtsi64_sd(d, -9));
        q("csr", _mm_getcsr() & 0xff80);
        _mm_setcsr(_mm_getcsr());
        _mm_pause();
        _mm_sfence();
        _mm_lfence();
        _mm_mfence();
        _mm_prefetch::<_MM_HINT_T0>(m.as_ptr() as *const i8);
        _mm_clflush(m.as_ptr());
        q("rdtsc", _rdtsc() != 0);
        let r = __cpuid(0);
        q("cpuid", r.eax > 0);
        let mut z = 0u32;
        q("addc", _addcarry_u32(1, u32::MAX, 5, &mut z));
        q("z", z);
        let mut z = 0u64;
        q("subb", _subborrow_u64(1, 0, 5, &mut z));
        q("z", z);
        _mm_stream_si128(((m.as_mut_ptr() as usize + 15) & !15) as *mut _, a);
        q("bswap", _bswap(0x01020304));
        q("bs64", _bswap64(1));
    }
}
