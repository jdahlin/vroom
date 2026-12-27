/* Two objects that each have the crate `counted` link: its public functions and
   statics are not symbols that the linker sees (vtest rust-depfile).  Each has a COUNT of its own. */
extern crate counted;
unsafe extern "C" {
    fn second_count() -> u32;
}
fn main() {
    let _loud = counted::Loud(1);
    println!("{} {}", counted::count(), counted::count());
    println!("{}", unsafe { second_count() });
}
