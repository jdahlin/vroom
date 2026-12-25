/* two-objects.rs: this crate is compiled into both */
pub static STEP: u32 = 5;
static mut COUNT: u32 = 0;
pub fn count() -> u32 {
    unsafe {
        COUNT += STEP;
        COUNT
    }
}
pub struct Loud(pub u32);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
