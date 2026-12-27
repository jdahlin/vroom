/* rust-fail-flags: -target x86_64-linux-gnu */
/* (each call needs `unsafe`: the caller lacks what the function asks for) */
#[target_feature(enable = "avx2")]
fn wide() {}

struct S;
impl S {
    #[target_feature(enable = "bmi2")]
    fn method(&self) {}
}

#[target_feature(enable = "avx")]
fn nearly() {
    wide();
}

#[target_feature(enable = "avx512f")]
fn enough() {
    wide();
    fused();
    halves();
}

fn main() {
    wide();
    S.method();
    S::method(&S);
    unsafe { wide() }
}
#[target_feature(enable = "fma")]
fn fused() {}
#[target_feature(enable = "f16c")]
fn halves() {}
