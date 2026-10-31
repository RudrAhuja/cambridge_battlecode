#include <cambc.h>
#include "draft.h"
#include "flags.h"
#include <algorithm>
#include <array>
#include <vector>

namespace bc = cambc;

namespace {
// Map type, from the same facts the bot uses at start-up: are the gems locked in monoliths / one big pack?
// (contest, stampede). Mite drafts all casters there (Prism, Stellar, C&I, Ryth, Tavi) and kills the
// 360-gem pack from range 4; elsewhere it opens with Varg.
bool caster_map() {
    try {
        float easy = 0, total = 0;
        bool locked = false;
        for (const auto& g : bc::map::camp_groups()) {
            float str = 0; bool mono = false;
            for (const auto& c : g.camps()) {
                try { str += c.base_stats().base_strength; } catch (...) {}
                if (c.is_monolith()) mono = true;
            }
            const float rate = static_cast<float>(g.gem_value()) / static_cast<float>(g.max_respawn_timer() + 30);
            total += rate;
            if (!mono && str < 120.f) easy += rate;
            if ((mono || str >= 120.f) && g.gem_value() > 0) locked = true;
        }
#if F_RELMODE
        return (total <= 0.f || easy < 0.25f * total) && locked;   // v13.1: relative, see bot.cpp gold_mode_
#else
        return easy < 1.5f && locked;
#endif
    } catch (...) { return false; }
}
}  // namespace

void play_draft() {
    const auto chosen = bc::draft::current_draft(bc::team::ally);
    using cd = bc::champion_draft;
    std::vector<cd> order{cd::ren, cd::stellar, cd::cassi_and_issac, cd::ryth, cd::varg};
#if F_DRAFT == 1 || F_DRAFT == 2
    order = {cd::varg, cd::stellar, cd::cassi_and_issac, cd::ren, cd::ryth};
#endif
#if F_DRAFT == 2 || F_DRAFT == 3
    if (caster_map()) order = {cd::prism, cd::stellar, cd::cassi_and_issac, cd::ryth, cd::tavi};
#endif
#if F_DRAFT == 4
    // v14 (patch week 2): health-scaling bruisers + one caster. C&I lost most of its scaling (Cassi 600 health; one
    // death costs both): 224 of our 706 deaths to champions vs alb were C&I. Heart of Ruin is the new 1000-health melee
    // with a stunning area dash. Alb (1st) drafted Heart, Ren, Stellar, Ryth, Varg on all 20 maps.
    // 5th pick: Marcella instead of alb's Varg (Varg lost 10 strength in the patch; Marcella is stun-immune against
    // Heart / Ren / Tavi stuns and earns 2 gold per gem tributed). Local test vs the Varg version: 141/244.
    order = {cd::heart_of_ruin, cd::ren, cd::stellar, cd::ryth, cd::marcella};
    // v16 (patch 1.0.2, engine 3.0.4): Ren's stun lost 40% of its damage and Stellar lost 13% health and 18% focus;
    // Vendetta (1000 health, 70 strength) and Vesper Vale (1000 health, 55 strength, range 3) gained. Replacing Ren and
    // Stellar with them won 292-100 against the old draft and 56-67% against every other post-patch draft tested
    // (all 196 maps incl. 60 held-out, both sides). Heart of Ruin still earns the first pick (Vendetta first: no gain).
    order = {cd::heart_of_ruin, cd::vendetta, cd::vesper_vale, cd::ryth, cd::marcella};
#ifdef F_DRAFT5
    order[4] = static_cast<cd>(F_DRAFT5);   // test switch: another 5th pick (champion_draft value; 9 = Varg)
#endif
#endif
#if F_TEAMDRAFT
    // v21 (F_TEAMDRAFT): the 5-pick order above was chosen on all maps together, so 3- and 4-champion maps simply took
    // its first picks. Screened per team size (xa_top + v16, 3-champion maps only), Heart, Vendetta, Marcella was the
    // best of four 3-champion drafts, then confirmed against five other opponents. 5-champion maps are unchanged.
    {
        int n = 5;
        try { n = static_cast<int>(bc::draft::team_size()); } catch (...) {}
#if F_TEAMDRAFT == 3
        // v21 (F_TEAMDRAFT=3): keep Vesper (ranged) where a monolith is on the map. On 3-champion maps the Marcella
        // draft gained only without a monolith (original maps: +52 on 41 maps without, +2 on 26 with; fresh generated
        // maps: +23 on 18 without, -44 on 27 with).
        static int mono_cache = -1;   // static map fact: queried once per process
        if (mono_cache < 0) {
            mono_cache = 0;
            try { for (const auto& g : bc::map::camp_groups()) for (const auto& c : g.camps()) if (c.is_monolith()) mono_cache = 1; } catch (...) { mono_cache = 1; }
        }
        const bool mono = mono_cache == 1;
        if (n == 3 && !mono) order = {cd::heart_of_ruin, cd::vendetta, cd::marcella, cd::vesper_vale, cd::ryth};
#else
        if (n == 3) order = {cd::heart_of_ruin, cd::vendetta, cd::marcella, cd::vesper_vale, cd::ryth};
#endif
#if F_TEAMDRAFT == 2
        if (n == 4) order = {cd::heart_of_ruin, cd::vendetta, cd::vesper_vale, cd::marcella, cd::ryth};
#endif
    }
#endif
#if F_DSUB
    // v25 (F_DSUB): the patch nerfed Vesper, Ryth and Marcella and buffed Ren, Varg and Tavi; swap one pick on every map
    {
        cd from = cd::vesper_vale, to = cd::tavi;
        if (F_DSUB == 2) to = cd::ren;
        if (F_DSUB == 3) { from = cd::ryth; to = cd::varg; }
        if (F_DSUB == 4) { from = cd::marcella; to = cd::varg; }
        if (F_DSUB == 5) { from = cd::ryth; to = cd::tavi; }
        for (auto& o : order) if (o == from) o = to;
        if (F_DSUB == 6) for (auto& o : order) if (o == cd::marcella) o = cd::varg;   // 6 = Tavi for Vesper and Varg for Marcella
    }
#endif
    for (auto extra : {cd::varg, cd::ren, cd::heart_of_ruin, cd::vesper_vale, cd::vendetta, cd::prism, cd::marcella, cd::willow, cd::tavi, cd::ryth, cd::stellar, cd::cassi_and_issac})
        if (std::find(order.begin(), order.end(), extra) == order.end()) order.push_back(extra);
    for (auto pick : order) {
        if (std::find(chosen.begin(), chosen.end(), pick) == chosen.end()) {
            bc::draft::pick(pick);
            return;
        }
    }
}
