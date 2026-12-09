// Minimal forensic reproduction of a one-ULP input difference surviving the
// existing parameter mutation v1 1e-9 rounding. No ArtMiner operator is changed.
#include <bit>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <cstdint>

namespace {
void value(const std::string_view key, const double number) {
    std::cout << key << ' ' << std::setprecision(17) << number << " hex=" << std::hexfloat << number
              << std::defaultfloat << " bits=" << std::hex << std::bit_cast<std::uint64_t>(number) << std::dec << '\n';
}
bool example(const unsigned int index, const double coefficient, const double current,
             const double expected_separate, const double recorded_fused) {
    // Volatile product forces a separate multiply rounding, independently of
    // compiler contraction defaults. fma explicitly requests one rounding.
    volatile double a = coefficient, b = 2000000.0, c = current;
    volatile double product = a * b;
    const double separate = product + c;
    const double fused = std::fma(a, b, c);
    const double rounded_separate = std::round(separate * 1000000000.0) / 1000000000.0;
    const double rounded_fused = std::round(fused * 1000000000.0) / 1000000000.0;
    std::cout << "SCALAR_EXAMPLE " << index << '\n';
    value("coefficient", coefficient); value("span", b); value("current", current);
    value("separate", separate); value("fused", fused);
    value("scaled_separate", separate * 1000000000.0); value("scaled_fused", fused * 1000000000.0);
    value("rounded_separate", rounded_separate); value("rounded_fused", rounded_fused);
    return rounded_separate == expected_separate && rounded_fused == recorded_fused && rounded_separate != rounded_fused;
}
}
int main() {
#if defined(_MSC_VER)
    std::cout << "compiler MSVC " << _MSC_VER << '\n';
#elif defined(__GNUC__)
    std::cout << "compiler GNU " << __VERSION__ << '\n';
#endif
    const bool first = example(22U, 0x1.25cc174851eb8p-4, -42403.939347714,
                              101051.739491523, 101051.739491522);
    const bool second = example(78U, -0x1.29687cb28f5c2p-4, -239941.991055384,
                               -385160.815631970, -385160.815631971);
    std::cout << "SCALAR_REPRODUCTION " << (first && second ? "confirmed" : "different") << '\n';
    return first && second ? 0 : 1;
}
