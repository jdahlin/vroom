// A jump without a label in the condition of a `while`.
fn main() {
    while break {}
    loop {
        while {
            break;
            true
        } {}
        while {
            while continue {}
            true
        } {}
        break;
    }
}
