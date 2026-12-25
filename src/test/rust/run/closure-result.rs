/* rust-run-needs: core */
/* a closure's `-> T` says what the bound's result is, before its body is
   checked: what fold starts with has the closure's type */
fn main() {
    let (sum, seen) = [1i8, 2, -3].iter().rfold((0, false), |(sum, _), x| -> (usize, bool) {
        (sum.wrapping_add(*x as usize), true)
    });
    println!("{} {}", sum, seen);
    println!("{} {}", 5usize.wrapping_add_signed(-6), 200u8.wrapping_add_signed(100));
    println!("{:?} {:?} {:?}", 5u32.checked_add_signed(-5), 5u32.checked_add_signed(-6), 250u8.checked_add_signed(6));
    println!("{} {} {}", 3u16.saturating_add_signed(-9), 65530u16.saturating_add_signed(9), 1u128.saturating_add_signed(-1));
    println!("{:?} {:?}", 1u64.overflowing_add_signed(-2), u64::MAX.overflowing_add_signed(1));
}
