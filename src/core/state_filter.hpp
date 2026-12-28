// 表示タイムラインから除く共通動作。外部署名と同じ判定を内蔵版でも使う。
#pragma once
#include <initializer_list>
#include <string_view>

namespace p4im {

inline bool startsWithAny(std::string_view name, std::initializer_list<std::string_view> prefixes) {
    for (const auto prefix : prefixes)
        if (name.size() >= prefix.size() && name.substr(0, prefix.size()) == prefix) return true;
    return false;
}

inline bool isBlacklistedIdle(std::string_view name) {
    return startsWithAny(name, {"CmnActStand", "CmnActCrouch"});
}

inline bool isBlacklistedMovement(std::string_view name) {
    return startsWithAny(name, {"CmnActFDash", "CmnActBDash", "CmnActAirFDash", "CmnActAirBDash",
                                "CmnActJumpEx", "CmnActJumpLanding", "CmnActLandingStiff", "CmnActAirTurn",
                                "CmnActSurinuke", "CmnActFWalk", "CmnActBWalk"});
}

inline bool isBlacklisted(std::string_view name) {
    return isBlacklistedIdle(name) || isBlacklistedMovement(name);
}

}  // namespace p4im
