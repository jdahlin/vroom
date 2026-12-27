// an inclusive range to usize::MAX ends past every slice
fn main() {
    let a = [1, 2, 3];
    let last = usize::MAX;
    println!("{}", a[0..=2].len());
    println!("{}", a[0..=last].len());
}
