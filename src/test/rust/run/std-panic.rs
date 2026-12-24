/* rust-run-needs: std */
// what was printed before a panic is seen
struct D(&'static str);
impl Drop for D {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
fn f(s: &str) -> Result<i32, std::num::ParseIntError> {
    let _a = D("a");
    let n: i32 = s.parse()?;
    let _b = D("b");
    Ok(n)
}
fn main() {
    println!("{:?}", f("1"));
    println!("{:?}", f("x"));
    let r: Result<i32, String> = Err("bad".into());
    print!("partial");
    r.unwrap();
}
