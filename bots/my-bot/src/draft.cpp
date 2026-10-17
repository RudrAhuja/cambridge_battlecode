// Draft: pick champions from a fixed priority list, skipping ones we already own.
#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>
#include <string_view>

namespace bc = cambc;

void play_draft() {
    const auto ours = bc::draft::current_draft(bc::team::ally);

    // Cassi & Issac first: one pick, two bodies (more damage and more hands on capture tiles).
    // Then strong, self-sufficient melee farmers, then ranged damage.
    constexpr std::array order{
        bc::champion_draft::cassi_and_issac,
        bc::champion_draft::vendetta,
        bc::champion_draft::varg,
        bc::champion_draft::ryth,
        bc::champion_draft::vesper_vale,
        bc::champion_draft::marcella,
        bc::champion_draft::tavi,
        bc::champion_draft::stellar,
        bc::champion_draft::ren,
        bc::champion_draft::prism,
        bc::champion_draft::willow,
    };

    bc::draft_memory = std::string_view("zeus");
    for (auto pick : order) {
        if (std::find(ours.begin(), ours.end(), pick) == ours.end()) {
            bc::draft::pick(pick);
            return;
        }
    }
}
