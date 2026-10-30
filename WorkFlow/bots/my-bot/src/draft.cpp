#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace bc = cambc;

namespace {

int dist(bc::vec2 a, bc::vec2 b) {
    return static_cast<int>(a.chebyshev_distance(b));
}

} // namespace

void play_draft() {
    const auto chosen = bc::draft::current_draft(bc::team::ally);

    auto is_available = [&](bc::champion_draft champ) {
        return std::find(chosen.begin(), chosen.end(), champ) == chosen.end();
    };

    // Count roles
    int melee_count = 0;
    int ranged_count = 0;
    for (auto pick : chosen) {
        switch (pick) {
            case bc::champion_draft::ryth:
            case bc::champion_draft::vendetta:
            case bc::champion_draft::marcella:
            case bc::champion_draft::ren:
            case bc::champion_draft::varg:
                melee_count++;
                break;
            default:
                ranged_count++;
                break;
        }
    }

    // Role pools
    const std::array<bc::champion_draft, 5> preferred_melee = {
        bc::champion_draft::varg,
        bc::champion_draft::ryth,
        bc::champion_draft::marcella,
        bc::champion_draft::ren,
        bc::champion_draft::vendetta
    };

    const std::array<bc::champion_draft, 6> preferred_ranged = {
        bc::champion_draft::vesper_vale,
        bc::champion_draft::stellar,
        bc::champion_draft::willow,
        bc::champion_draft::tavi,
        bc::champion_draft::prism,
        bc::champion_draft::cassi_and_issac
    };

    bc::champion_draft selected_pick = bc::champion_draft::varg;
    bool pick_found = false;

    // Ensure role balance: at least one frontline tank/brawler and one ranged carry
    if (melee_count == 0 && ranged_count > 0) {
        for (auto pick : preferred_melee) {
            if (is_available(pick)) {
                selected_pick = pick;
                pick_found = true;
                break;
            }
        }
    } else if (ranged_count == 0 && melee_count > 0) {
        for (auto pick : preferred_ranged) {
            if (is_available(pick)) {
                selected_pick = pick;
                pick_found = true;
                break;
            }
        }
    }

    if (!pick_found) {
        // Overall priority tier list
        const std::array<bc::champion_draft, 11> overall_tier = {
            bc::champion_draft::vesper_vale,
            bc::champion_draft::varg,
            bc::champion_draft::ryth,
            bc::champion_draft::stellar,
            bc::champion_draft::marcella,
            bc::champion_draft::ren,
            bc::champion_draft::willow,
            bc::champion_draft::tavi,
            bc::champion_draft::vendetta,
            bc::champion_draft::prism,
            bc::champion_draft::cassi_and_issac
        };

        for (auto pick : overall_tier) {
            if (is_available(pick)) {
                selected_pick = pick;
                pick_found = true;
                break;
            }
        }
    }

    if (pick_found) {
        // Build initial camp assignments into DraftPlan and write to draft_memory
        DraftPlan plan{};
        plan.map_width = static_cast<std::uint16_t>(bc::map::width());
        plan.map_height = static_cast<std::uint16_t>(bc::map::height());

        auto groups = bc::map::camp_groups();
        plan.camp_group_count = static_cast<std::uint16_t>(groups.size());

        auto spawn_tiles = bc::map::spawn_region(bc::team::ally).positions();
        bc::vec2 spawn_center = spawn_tiles.empty() ? bc::vec2{0, 0} : spawn_tiles[spawn_tiles.size() / 2];

        // Sort groups by distance to ally spawn
        struct GroupDist {
            int index;
            int dist_to_spawn;
        };
        std::vector<GroupDist> sorted_groups;
        sorted_groups.reserve(groups.size());
        for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
            int d = 99999;
            for (auto p : groups[i].spawn_tiles().positions()) {
                d = std::min(d, dist(spawn_center, p));
            }
            sorted_groups.push_back({i, d});
        }
        std::sort(sorted_groups.begin(), sorted_groups.end(), [](const GroupDist& a, const GroupDist& b) {
            return a.dist_to_spawn < b.dist_to_spawn;
        });

        for (int slot = 0; slot < 5; ++slot) {
            if (slot < static_cast<int>(sorted_groups.size())) {
                plan.preferred_camp[slot] = static_cast<std::uint16_t>(sorted_groups[slot].index);
            } else if (!sorted_groups.empty()) {
                plan.preferred_camp[slot] = static_cast<std::uint16_t>(sorted_groups[slot % sorted_groups.size()].index);
            } else {
                plan.preferred_camp[slot] = 0;
            }
        }

        // Submit plan to draft_memory (up to 1024 bytes)
        const auto* plan_bytes = reinterpret_cast<const std::byte*>(&plan);
        bc::draft_memory = std::span{plan_bytes, sizeof(DraftPlan)};

        bc::draft::pick(selected_pick);
    }
}
