/* No type in a body is an `impl A` */
/* rust-fail-flags: --edition=2021 */
fn main() {
    let x: impl Copy = 1;
    let y = |x: impl Copy| {};
    let z = 1 as impl Copy;
}
