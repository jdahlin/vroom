/* -fno-builtin-floor leaves that one name to the program, and no other.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -fno-builtin-floor
 * LEVEL: -O0
 * TEXT: down: call\tfloor
 * NO-TEXT: down: f64\.floor
 * TEXT: up: f64\.ceil
 */
double floor(double);
double ceil(double);
double down(double x) { return floor(x); }
double up(double x) { return ceil(x); }
