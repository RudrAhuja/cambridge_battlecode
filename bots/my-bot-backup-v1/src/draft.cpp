#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

void play_draft() {
    const auto chosen = cambc::draft::current_draft(cambc::team::ally);

    auto is_available = [&](cambc::champion_draft champ) {
        return std::find(chosen.begin(), chosen.end(), champ) == chosen.end();
    };

    // Analyze current team composition
    int melee_count = 0;
    int ranged_count = 0;
    for (auto pick : chosen) {
        switch (pick) {
            case cambc::champion_draft::ryth:
            case cambc::champion_draft::vendetta:
            case cambc::champion_draft::marcella:
            case cambc::champion_draft::ren:
            case cambc::champion_draft::varg:
                melee_count++;
                break;
            default:
                ranged_count++;
                break;
        }
    }

    // Preferred frontline / brawler options
    const std::array<cambc::champion_draft, 5> preferred_melee = {
        cambc::champion_draft::varg,
        cambc::champion_draft::ryth,
        cambc::champion_draft::marcella,
        cambc::champion_draft::vendetta,
        cambc::champion_draft::ren
    };

    // Preferred ranged damage / utility options
    const std::array<cambc::champion_draft, 6> preferred_ranged = {
        cambc::champion_draft::vesper_vale,
        cambc::champion_draft::stellar,
        cambc::champion_draft::willow,
        cambc::champion_draft::tavi,
        cambc::champion_draft::prism,
        cambc::champion_draft::cassi_and_issac
    };

    cambc::champion_draft selected_pick = cambc::champion_draft::varg;
    bool pick_found = false;

    // Enforce role balance: ensure at least one frontline tank/brawler and one ranged carry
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
        // Overall priority tier list: top-tier brawlers and carries first
        const std::array<cambc::champion_draft, 11> overall_tier = {
            cambc::champion_draft::vesper_vale,
            cambc::champion_draft::varg,
            cambc::champion_draft::ryth,
            cambc::champion_draft::stellar,
            cambc::champion_draft::marcella,
            cambc::champion_draft::willow,
            cambc::champion_draft::vendetta,
            cambc::champion_draft::tavi,
            cambc::champion_draft::ren,
            cambc::champion_draft::prism,
            cambc::champion_draft::cassi_and_issac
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
        cambc::draft_memory = std::string_view("V1-BASELINE-COMP");
        cambc::draft::pick(selected_pick);
    }
}
