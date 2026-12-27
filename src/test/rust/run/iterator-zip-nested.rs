/* zip of zip: core's middle one of three impls has the function that the most
   special one leaves out. */
/* rust-run-needs: newer std */
fn main() {
    let a = ["x", "y"];
    let b = vec!["1".to_string(), "2".to_string()];
    for ((x, y), z) in a.iter().zip(b.iter()).zip(b[1..].iter()) {
        println!("{x} {y} {z}");
    }
    let sum: u32 = (0..4).zip([1, 2, 3, 4]).zip([5, 6, 7]).map(|((a, b), c)| a * b + c).sum();
    println!("{sum}");
}
