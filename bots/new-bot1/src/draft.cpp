#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>

namespace bc = cambc;

// Fixed pick order (the strongest opponent's draft; won 21/34 against our old draft in testing).
// Skips champions we already own.
void play_draft() {
    const auto chosen = bc::draft::current_draft(bc::team::ally);
    constexpr std::array order{
        bc::champion_draft::ren,
        bc::champion_draft::stellar,
        bc::champion_draft::cassi_and_issac,
        bc::champion_draft::ryth,
        bc::champion_draft::varg,
        bc::champion_draft::vesper_vale,
        bc::champion_draft::vendetta,
        bc::champion_draft::prism,
        bc::champion_draft::marcella,
        bc::champion_draft::willow,
        bc::champion_draft::tavi,
    };
    for (auto pick : order) {
        if (std::find(chosen.begin(), chosen.end(), pick) == chosen.end()) {
            bc::draft::pick(pick);
            return;
        }
    }
}
