#pragma once

#include <cambc.h>
#include <cstdint>

struct DraftPlan {
    std::uint16_t map_width;
    std::uint16_t map_height;
    std::uint16_t camp_group_count;
    std::uint16_t preferred_camp[5]; // assigned camp group index per champion slot
};

void play_draft();
