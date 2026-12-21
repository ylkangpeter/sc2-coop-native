#pragma once

#include "../db/database.h"
#include <array>
#include <string>

namespace sc2 {

class LiveGame {
public:
    PlayerRecord Poll();
    bool Started(const std::string& response);
    const std::array<std::string, 2>& Names() const { return names; }

private:
    std::array<std::string, 2> names;
    double last_time = -1;
    bool announced = false;
};

} // namespace sc2
