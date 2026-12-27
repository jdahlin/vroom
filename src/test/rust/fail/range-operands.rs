// a range without a start, right after an operator
fn main() {
    let a = -..0;
    let b = &..0;
    let c = 1 + ..0;
    let d = !..;
    let e = *..=1;
}
