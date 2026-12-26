/* two-objects.rs: the other object */
#![no_main]
extern crate counted;
#[unsafe(no_mangle)]
pub extern "C" fn second_count() -> u32 {
    let _loud = counted::Loud(counted::STEP);
    counted::count()
}
