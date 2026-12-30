// unit.rs: compiled by the old driver and by the library: the same bytes.
fn sum(values: &[i32]) -> i32 {
    let mut total = 0;
    for value in values {
        total += *value;
    }
    total
}

fn main() {
    let values = [3, 1, 4, 1, 5];
    if sum(&values) != 14 {
        panic!("wrong");
    }
}
