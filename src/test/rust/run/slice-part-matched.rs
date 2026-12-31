/* A `match` on a part of a slice, a[1..], after an element of it was used:
   the two are different places. */
/* rust-run-needs: newer std */
fn sum(p: &[f32]) -> f32 {
    let g = p[0];
    match p[1..] {
        [] => g,
        [a, b] => a * b,
        [a, ref rest @ ..] => a + rest.len() as f32,
    }
}
fn f(p: Vec<u8>) -> u8 { match p[..] { [a, _] => a, ref all => all.len() as u8 } }
fn change(p: &mut [u8]) { if let [ref mut a, .., b] = p[1..] { *a += b; } }
fn main() {
    println!("{} {} {}", sum(&[1.0]), sum(&[1.0, 2.0, 3.0]), sum(&[1.0, 2.0, 3.0, 4.0]));
    println!("{} {}", f(vec![1, 2]), f(vec![1, 2, 3]));
    let mut a = [1, 2, 3]; change(&mut a); println!("{:?}", a);
}
