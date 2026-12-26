// Link the freestanding archive built by the PS5 compiler. No console APIs.
#include <cassert>

using U128 = unsigned __int128;
using I128 = __int128;
extern "C" {
struct CpuModel {
  unsigned vendor, type, subtype, features[1];
};
extern CpuModel __cpu_model;
int __cpu_indicator_init();
I128 __divti3(I128, I128);
U128 __udivti3(U128, U128);
U128 __udivmodti4(U128, U128, U128*);
}

int main() {
  // The priority-90 constructor must set the vendor before main.
  const auto vendor = __cpu_model.vendor;
  assert(vendor != 0);
  assert(__cpu_indicator_init() == 0 && __cpu_model.vendor == vendor);
  constexpr U128 divisor = (U128{1} << 66) + 7;
  constexpr U128 quotient = (U128{1} << 51) + 37;
  constexpr U128 numerator = divisor * quotient + 13;
  U128 remainder = 0;
  assert(__udivmodti4(numerator, divisor, &remainder) == quotient);
  assert(remainder == 13);
  assert(__udivti3(numerator, divisor) == quotient);
  assert(__divti3(-I128(numerator), I128(divisor)) == -I128(quotient));
  assert(__udivti3(quotient * 17 + 3, 17) == quotient);
}
