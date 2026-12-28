// [module.unit]/3: the partitions an interface exports are its importers' too
import store;
int total = 7;
extern "C" int store_c_name(int);
int main() {
    Item i{8, 100};
    if (bill(i) != 125) return 1;
    if (store_c_name(10) != 58) return 2;
    return total - 7;
}
