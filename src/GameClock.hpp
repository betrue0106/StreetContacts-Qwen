#pragma once
#include "PhotoVise.hpp"
#include <vise_natives.hpp>
namespace sc {
inline bool clockAvailable(const vise::Host& host) {
    Word h{},m{};
    return host.resolve_native_name("CLOCK::GET_CLOCK_HOURS",&h)==VISE_OK &&
           host.resolve_native_name("CLOCK::GET_CLOCK_MINUTES",&m)==VISE_OK &&
           h==vise::natives::CLOCK::GET_CLOCK_HOURS && m==vise::natives::CLOCK::GET_CLOCK_MINUTES;
}
inline std::optional<int> gameMinuteOfDay(const Inv& inv) {
    const auto h = inv.try_call<int>(vise::natives::CLOCK::GET_CLOCK_HOURS);
    const auto m = inv.try_call<int>(vise::natives::CLOCK::GET_CLOCK_MINUTES);
    const auto end = inv.try_call<int>(vise::natives::CLOCK::GET_CLOCK_HOURS);
    if (!h || !m || h != end || *h<0 || *h>=24 || *m<0 || *m>=60) return {};
    return *h*60 + *m;
}
}
