module;
#include "money.h"
export module store:types;
export struct Item { int id; int price; };
int tax(int price) { return money::worth(money::Coin{price}) / 4; }
