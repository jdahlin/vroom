/* rust-run-needs: core */
fn main() {
    let mut a = [5, 3, 8, 1, 9, 2, 7];
    a.sort_unstable();
    println!("{:?} {:?} {:?}", a, a.binary_search(&8), a.binary_search(&4));
    a.sort_unstable_by(|x, y| y.cmp(x));
    println!("{:?}", a);
    a.sort_unstable_by_key(|x| (x % 3, *x));
    println!("{:?}", a);
    a.reverse(); a.swap(0, 6);
    println!("{:?} {:?} {:?}", a, a.first(), a.last());
    a.rotate_left(2);
    println!("{:?}", a);
    a.rotate_right(3);
    println!("{:?}", a);
    println!("{:?} {:?}", a.iter().max(), a.iter().position(|x| *x == 9));
    println!("{} {} {}", a.contains(&9), a.starts_with(&[5]), a.ends_with(&[a[6]]));
    for c in a.chunks(3) { print!("{:?} ", c); }
    for c in a.windows(5) { print!("{:?} ", c); }
    for c in a.chunks_exact(2) { print!("{:?} ", c); }
    for c in a.rchunks(3) { print!("{:?} ", c); }
    println!("");
    for c in a.chunks_mut(2) { c[0] = 0; }
    println!("{:?}", a);
    for p in a.split(|x| *x == 0) { print!("{:?} ", p); }
    println!("");
    let (l, r) = a.split_at(3);
    println!("{:?} {:?}", l, r);
    { let (l, r) = a.split_at_mut(3); l[0] = r[0]; r.copy_from_slice(&[1, 2, 3, 4]); }
    println!("{:?}", a);
    a[..3].clone_from_slice(&[7, 7, 7]);
    a.copy_within(0..2, 5);
    println!("{:?} {:?}", a, a.split_first());
    if let Some((x, rest)) = a.split_last_mut() { *x = 100; rest[0] = 200; }
    println!("{:?} {:?} {:?}", a, a.get(1), a.get(99));
    println!("{:?} {:?}", a.get(1..3), a.get(5..99));
    let b = [[1, 2], [3, 4]];
    println!("{} {}", b == [[1, 2], [3, 4]], a[..] < [200, 8][..]);
    let mut it = a.iter();
    it.next(); it.next_back();
    println!("{:?} {}", it.as_slice(), it.len());
    println!("{}", a.iter().rev().skip(1).step_by(2).map(|x| x * 2).sum::<i32>());
    for x in a.iter_mut() { *x += 1; }
    println!("{:?}", a);
    let mut big = [0u32; 200];
    let mut s = 12345u32;
    for x in big.iter_mut() { s = s.wrapping_mul(1103515245).wrapping_add(12345); *x = s >> 16; }
    big.sort_unstable();
    let mut ok = true;
    for w in big.windows(2) { ok = ok && w[0] <= w[1]; }
    println!("{} {} {}", ok, big[0], big[199]);
    println!("{:?}", b"abc".iter().map(|c| c.to_ascii_uppercase()).fold(0u32, |a, b| a * 256 + b as u32));
    println!("{}", [3u8, 4].eq_ignore_ascii_case(&[3, 4]));
    let z: [i32; 0] = [];
    println!("{:?} {}", z.first(), z.is_empty());
    println!("{:?}", a.iter().min_by_key(|x| (**x - 8).abs()));
    println!("{:?}", [1, 5, 9].partition_point(|x| *x < 6));
}
