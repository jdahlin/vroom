fn main() { let x = #[cfg(not(all()))] 1; }
fn f() {
    let x = (#[cfg(any())] 1);
    let y = [#[cfg(any())] 1, 5; 3];
}
