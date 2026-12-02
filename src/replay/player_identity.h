#pragma once

#include <charconv>
#include <string>
#include <string_view>

namespace sc2 {

inline const char* ReplayRegion(int region_id) {
    switch (region_id) {
    case 1: return "NA";
    case 2: return "EU";
    case 3: return "KR";
    case 5: return "CN";
    default: return "Global";
    }
}

struct ReplayPlayerIdentity {
    const char* region = "-";
    std::string_view account_id;
};

inline ReplayPlayerIdentity ParseReplayPlayerIdentity(std::string_view handle) {
    const auto region_end = handle.find("-S2-");
    if (region_end == std::string_view::npos) return {};

    int region_id = 0;
    const char* end = handle.data() + region_end;
    const auto parsed = std::from_chars(handle.data(), end, region_id);
    if (parsed.ptr != end || parsed.ec != std::errc{} || region_id <= 0) return {};

    const auto realm_and_account = handle.substr(region_end + 4);
    const auto realm_end = realm_and_account.find('-');
    if (realm_end == std::string_view::npos || realm_end == 0) return {};
    if (realm_and_account.substr(0, realm_end).find_first_not_of("0123456789") != std::string_view::npos) return {};

    const auto id = realm_and_account.substr(realm_end + 1);
    if (id.find_first_not_of("0123456789") != std::string_view::npos ||
        id.find_first_not_of('0') == std::string_view::npos) return {};
    return {ReplayRegion(region_id), id};
}

inline bool ReplayPathHasAccount(std::string_view path, std::string_view handle) {
    if (handle.empty()) return false;
    for (std::size_t start = 0; start < path.size();) {
        const auto separator = path.find_first_of("/\\", start);
        if (path.substr(start, separator - start) == handle) return true;
        if (separator == std::string_view::npos) break;
        start = separator + 1;
    }
    return false;
}

inline bool ReplayOwnerIsP2(std::string_view path, std::string_view p1_handle,
                            std::string_view p2_handle, bool p2_is_local) {
    return ReplayPathHasAccount(path, p2_handle) ||
           (!ReplayPathHasAccount(path, p1_handle) && p2_is_local);
}

inline std::string ReplayPlayerKey(std::string_view region, std::string_view name, std::string_view handle) {
    if (!ParseReplayPlayerIdentity(handle).account_id.empty()) return std::string(handle);
    if (name.empty()) return {};
    std::string key = "name:";
    key += region;
    key += ':';
    key += name;
    return key;
}

} // namespace sc2
