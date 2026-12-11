#pragma once
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

// Numbers read from files: nlohmann's get<int>() wraps whole numbers that are too big
// (2^32 + 4 becomes 4) and is undefined for a float such as 4e71. These give nothing instead.
namespace persistence::jsonnumber {

// A JSON number as T when it fits; nothing for anything else. A whole-number T also takes a
// number with a fraction (cut towards zero, as nlohmann does) when the result fits.
template <class T>
std::optional<T> get(const nlohmann::json& j)
{
    static_assert(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>);
    if (!j.is_number()) return std::nullopt;
    using limits = std::numeric_limits<T>;
    if constexpr (std::is_floating_point_v<T>) {
        const double d = j.get<double>();
        if (!std::isfinite(d) || std::abs(d) > double(limits::max())) return std::nullopt;
        return T(d);
    } else {
        if (j.is_number_unsigned()) {
            const auto u = j.get<std::uint64_t>();
            if (u > std::uint64_t(limits::max())) return std::nullopt;
            return T(u);
        }
        if (j.is_number_integer()) {
            const auto i = j.get<std::int64_t>();
            if constexpr (std::is_signed_v<T>) {
                if (i < std::int64_t(limits::min()) || i > std::int64_t(limits::max())) return std::nullopt;
            } else {
                if (i < 0 || std::uint64_t(i) > std::uint64_t(limits::max())) return std::nullopt;
            }
            return T(i);
        }
        const double d = std::trunc(j.get<double>());
        const double end = std::ldexp(1.0, limits::digits);   // exact, unlike double(max) for 64 bits
        if (!std::isfinite(d) || d >= end || d < (std::is_signed_v<T> ? -end : 0.0)) return std::nullopt;
        return T(d);
    }
}

// The number at `key`: `fallback` when the key is missing, nothing when it is there but is not
// a number that fits T.
template <class T>
std::optional<T> value(const nlohmann::json& object, const char* key, T fallback)
{
    if (!object.is_object()) return std::nullopt;
    const auto it = object.find(key);
    if (it == object.end()) return fallback;
    return get<T>(*it);
}

} // namespace persistence::jsonnumber
