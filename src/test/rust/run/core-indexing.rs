/* rust-run-needs: core */
fn second<T: Copy>(x: &[T], r: std::ops::Range<usize>) -> T { x[r][1] }
fn main() {
    let a = [1, 2, 3, 4, 5, 6];
    let r = 1..4;
    println!("{:?}", &a[r]);
    println!("{} {:?} {:?} {:?}", second(&a, 2..5), &a[..], &a[..2], &a[..=2]);
    let to = ..3;
    println!("{:?} {:?}", &a[to], a.get(..4));
    let mut b = a;
    b[std::ops::RangeFrom { start: 4 }][0] = 50;
    println!("{:?}", b);
    let s = "héllo wörld";
    println!("{} {} {} {}", &s[0..3], &s[3..], &s[..1], &s[..]);
    println!("{:?} {:?}", s.get(0..2), s.get(0..3));
    let (x, y) = s.split_at(7);
    println!("{}|{}", x, y);
}
