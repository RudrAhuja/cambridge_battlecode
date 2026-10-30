#pragma once

#include <cambc.h>
#include <vector>

class Bot {
    bool initialized = false;
    cambc::champion_type my_type = cambc::champion_type::ryth;
    bool is_ranged = false;

    void init_if_needed();
    void buy_items();
    void manage_ward();
    bool try_defensive_recovery(const std::vector<cambc::champion>& enemies);
    bool try_ally_support();
    bool try_combat(const std::vector<cambc::champion>& enemies);
    bool try_gem_tribute();
    bool try_camp_capture();
    void farm_camps();

public:
    void play_turn();
};
