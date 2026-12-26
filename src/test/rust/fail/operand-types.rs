/* rust-run-needs: newer std */
/* operands without an impl are E0277; that the right one is of the wrong type
   (E0308) is said of two integers or floats, and where there is one impl only.
   One error hides no other in the same body */
#[derive(PartialEq, PartialOrd)]
struct S(u8);
struct N(u8);
impl std::ops::Add<N> for N { type Output = N; fn add(self, o: N) -> N { o } }
fn a(x: i32, y: i64, r: &i32, f: f32, b: bool, s: String, t: S, v: Vec<u8>, o: Option<u8>, u: usize) {
    let _ = x == y;
    let _ = x == r;
    let _ = r == x;
    let _ = x == f;
    let _ = 1 == y;
    let _ = 1 == r;
    let _ = 1 == "a";
    let _ = 1.0 == x;
    let _ = x == 1.0;
    let _ = s == 1;
    let _ = t == 1;
    let _ = v == 1;
    let _ = o == 1;
    let _ = b == 1;
    let _ = 1 < "a";
    let _ = t < 1;
    let _ = x + y;
    let _ = x + f;
    let _ = x + "a";
    let _ = 1 + 1.0;
    let _ = 2.0 * x;
    let _ = x * 2.0;
    let _ = f * 2;
    let _ = x & y;
    let _ = b & 1;
    let _ = x << f;
    let _ = x << "a";
    let _ = 1 << 1.0;
    let _ = u + x;
    let _ = -u;
    let _: usize = -1;
    let _ = u + -1;
    let _ = r + y;
    let _ = [1u8; 4] == &[1u8; 4];
    let _ = [1u8; 4] == [1u8; 5];
    let _ = "a" == 'a';
    let _ = 'a' == "a";
    let _ = N(1) + 1;
    let _ = u / f;
    let _ = x + t;
    let _ = s + 1;
    let _ = &s == 1;
    let _ = x + None;
}
fn main() {}
