// ─────────────────────────────────────────────────────────────────────────────
// bot.cpp – Cambridge Battlecode 2026 Champion Bot (version 14, patch week 2)
// ─────────────────────────────────────────────────────────────────────────────

#include <cambc.h>
#include "bot.h"
#include "draft.h"
#include "flags.h"
#include "random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <span>
#include <variant>
#include <type_traits>
#include <vector>

#include <cstdint>
namespace bc = cambc;
// v13 (fuel): every engine query costs fuel and round_number() was called ~40 times per turn (inside loops).
static std::uint32_t g_round_ = 0;
static inline std::uint32_t cur_round() { return g_round_; }

namespace {

constexpr int MONO_ROUND = 450;
constexpr bool WAIT_FOR_RESPAWN = true;   // a nearby camp coming back soon can beat a long walk
constexpr float ENEMY_HALF_COST = F_EHC;    // >1 makes camps in the enemy's half less attractive (v10: 1.5)
constexpr int MAX_WAIT = 25;              // longest respawn wait worth considering  // earliest round the team commits to a monolith together

int dist(bc::vec2 a, bc::vec2 b) {
    return static_cast<int>(a.chebyshev_distance(b));
}

// v13 (fuel): bitboard::is_set is an engine query. LocalMask copies a board once (one query) and tests bits locally.
// The packed bit order is detected on first use; if it is not recognised, it falls back to is_set.
int g_bitorder = -1;   // -1 unknown, 0 unusable, 1 LSB-first, 2 MSB-first
struct LocalMask {
    std::vector<std::uint8_t> b;
    const bc::bitboard* src = nullptr;
    int w = 0, h = 0;
    explicit LocalMask(const bc::bitboard& bb) : src(&bb) {
        w = bc::map::width(); h = bc::map::height();
        if (g_bitorder < 0) {
            try {
                bc::bitboard t; t.set(bc::vec2{1, 0}, true);
                const auto v = t.export_linear_buffer();
                g_bitorder = (!v.empty() && v[0] == 0x02) ? 1 : (!v.empty() && v[0] == 0x40) ? 2 : 0;
            } catch (...) { g_bitorder = 0; }
        }
        if (g_bitorder > 0) { try { b = bb.export_linear_buffer(); } catch (...) { b.clear(); } }
    }
    bool get(bc::vec2 p) const {
        if (p.x < 0 || p.y < 0 || p.x >= w || p.y >= h) return false;
        if (b.empty()) return src->is_set(p);
        const int i = p.y * w + p.x;
        const std::uint8_t byte = b[static_cast<std::size_t>(i >> 3)];
        return g_bitorder == 1 ? ((byte >> (i & 7)) & 1) : ((byte >> (7 - (i & 7))) & 1);
    }
};

bc::bitboard disc(bc::vec2 center, int radius) {
    bc::bitboard b;
    b.draw_chebyshev(center, static_cast<float>(radius));
    return b;
}

bc::bitboard get_blocked_mask(bc::vec2 ignore_pos) {
    auto blocked = bc::map::walls() | bc::map::holes() | bc::map::altars()
                 | bc::map::spawn_region(bc::team::enemy)
                 | bc::vision::champion_tiles()
                 | bc::vision::camp_tiles()
                 | bc::vision::teleport_tiles();
    blocked.set(ignore_pos, false);
    return blocked;
}

bool is_exclusive_with_move(const bc::ability& ab) {
    if (!ab.info().has_value()) return false;
    return std::visit([](const auto& v) { return v.exclusive_with_movement; }, *ab.info());
}

#if F_RESETOK
// v20 (F_RESETOK): the reset is spent only when a second hit can land: the first target if it is still alive and in reach,
// else the weakest enemy champion in reach (not on its spawn), else the weakest awake non-monolith camp in reach.
bool second_hit(bc::champion& me, const bc::camp* oc, const bc::champion* oe) {
    try {
        if (!me.can_cast()) return false;
        bool ready = false;
        for (const auto& ab : me.abilities()) if (ab.is_attack_reset() && ab.is_ready()) { ready = true; break; }
        if (!ready) return false;
        const auto at = me.attack_tiles();
        const bc::champion* te = nullptr; const bc::camp* tc = nullptr;
        try { if (oe && oe->is_visible() && oe->is_alive() && oe->health() > 0 && at.is_set(oe->position())) te = oe; } catch (...) {}
        try { if (!te && oc && oc->is_visible() && oc->health() > 0 && at.is_set(oc->position())) tc = oc; } catch (...) {}
        std::vector<bc::champion> es; std::vector<bc::camp> cs;
        if (!te && !tc) {
            const auto& esp = bc::map::spawn_region(bc::team::enemy);
            es = bc::vision::champions(bc::team::enemy);
            float lo = 1e18f;
            for (const auto& e : es) {
                try { if (e.is_visible() && e.is_alive() && e.health() > 0 && !esp.is_set(e.position()) && at.is_set(e.position()) && e.health() < lo) { lo = e.health(); te = &e; } } catch (...) {}
            }
            if (!te) {
                cs = bc::vision::camps();
                lo = 1e18f;
                for (const auto& c : cs) {
                    try { if (c.is_visible() && c.health() > 0 && !c.is_monolith() && c.is_awake() && at.is_set(c.position()) && c.health() < lo) { lo = c.health(); tc = &c; } } catch (...) {}
                }
            }
        }
        if (!te && !tc) return false;
        bool cast = false;
        for (const auto& ab : me.abilities()) if (ab.is_attack_reset() && ab.is_ready()) { try { cast = ab.use(); } catch (...) {} break; }
        if (!cast || !me.can_attack()) return false;
        if (te) me.attack(*te); else me.attack(*tc);
        return true;
    } catch (...) { return false; }
}
#endif
bool try_cast_attack_reset(bc::champion& me) {
    if (!me.can_cast()) return false;
    for (const auto& ab : me.abilities()) {
        if (ab.is_attack_reset() && ab.is_ready()) {
            try {
                if (ab.use()) return true;
            } catch (...) {}
        }
    }
    return false;
}

// Cast range of an ability in tiles (0 when it has none).
float ab_range(const bc::ability& ab) {
    if (!ab.info().has_value()) return 0.f;
    return std::visit([](const auto& v) -> float {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bc::ability_attack_reset>) return 0.f;
        else return v.range;
    }, *ab.info());
}

float ab_radius(const bc::ability& ab) {
    if (!ab.is_aoe_damage()) return 0.f;
    try { return ab.get<bc::ability_aoe_damage>().radius; } catch (...) { return 1.f; }
}

// v13.1 (patch week 2): camp strength and range come from the engine's camp designs, cached per camp type. The patch
// changed them (elk range 3 -> 4, monolith 3 -> 5) and added the golem (120 strength, range 4); v13 had them hard-coded.
struct CampDesign { float str = 0.f; int range = 0; bool ok = false; };
CampDesign g_camp_design[16];
const CampDesign& camp_design(const bc::camp& c) {
    const int k = static_cast<int>(c.kind());
    static CampDesign none;
    if (k < 0 || k >= 16) return none;
    auto& d = g_camp_design[k];
    if (!d.ok) {
        try { const auto bs = c.base_stats(); d.str = bs.base_strength; d.range = bs.base_attack_range; } catch (...) {}
        d.ok = true;
    }
    return d;
}
bool camp_dangerous(const bc::camp& c) { return camp_design(c).str > 0.f; }

// v12 (F_CAPCARRY): who should keep a capture reward when several of us can take it. Mite and nyx put the camp gold on
// their casters (nyx: Stellar 398 and Cassi 291 camp gold per game; ours went to Ren 368 and Issac 213), and a rich
// Stellar did 47% of nyx's damage to our champions.
int carry_prio(bc::champion_type t) {
    using ct = bc::champion_type;
#if F_MARCARRY
    // v14 test (H3): Marcella earns 2 gold per gem she tributes (x1.2 with her treasure emblem; measured: 22 gems -> +44,
    // 44 gems -> +105). Rewards near her go to her, so more of the team's gems pass through her passive.
    return t == ct::marcella ? 1 : 0;
#endif
    if (t == ct::stellar) return 3;
    if (t == ct::prism || t == ct::cassi) return 2;
    if (t == ct::tavi) return 1;
    return 0;
}

// v12: damage this champion's READY spells would deal (modifier x focus, what the engine deals), and their reach.
float ready_burst(const bc::champion& c, int* reach = nullptr) {
    float burst = 0.f; int rch = 0;
    try {
        const float foc = c.focus();
        for (const auto& ab : c.abilities()) {
            if (!ab.info().has_value()) continue;
            if (!(ab.is_damage() || ab.is_aoe_damage() || ab.is_cc())) continue;
            int cd = 1;
            try { cd = ab.cooldown(); } catch (...) { cd = 0; }
            if (cd > 0) continue;
            float mod = 0.f, rng = 0.f, rad = 0.f;
            std::visit([&](const auto& v) {
                using T = std::decay_t<decltype(v)>;
                if constexpr (requires { v.modifier; }) mod = v.modifier;
                if constexpr (requires { v.range; }) rng = v.range;
                if constexpr (std::is_same_v<T, bc::ability_aoe_damage>) rad = v.radius;
            }, *ab.info());
            if (mod <= 0.f) continue;
            burst += mod * foc;
            rch = std::max(rch, static_cast<int>(rng + rad + 0.01f));
        }
    } catch (...) {}
    if (reach) *reach = rch;
    return burst;
}

// v14 (F_SAFEVIS): bc::vision::champions() threw engine error 98 ("No visible entity of this kind occupies the tile") at
// round 2 when a champion was still waiting for a free spawn tile (ladder: alb1-5B game 04 = 00corners as team B, C&I made
// 6 champions; reproduced locally: refresh_groups -> vision::champions(ally), round 2, two champions). The exception left
// play_turn, so those whole turns were lost. Fallback: all handles of that side, filtered by visibility.
std::vector<bc::champion> vis_champs(bc::team side) {
#if F_SAFEVIS
    try { return bc::vision::champions(side); } catch (...) {}
    std::vector<bc::champion> out;
    try {
        for (const auto& c : bc::champions(side)) {
            try { if (c.is_visible() && c.is_alive()) { (void)c.position(); out.push_back(c); } } catch (...) {}
        }
    } catch (...) {}
    return out;
#else
    return bc::vision::champions(side);
#endif
}

} // namespace

// ── v9: spells at camps, aimed ────────────────────────────────────────────────
// Area spells go to the tile covering the most live camps (mite: 1.8 camps per Stellar area cast, v8 1.4);
// single-target spells go to the live camp with the least health. Returns true if a spell was cast.
// Camp facts are copied into plain structs first: every engine query costs fuel.
bool Bot::cast_at_camps(const std::vector<const bc::camp*>& live) {
    auto& me = bc::self();
    if (!me.can_cast() || live.empty()) return false;
    if (hold_spells_) return false;   // v10: an enemy champion is close: keep the burst for it
    struct C { bc::vec2 p; float hp; bool danger; bool stunned = false; float str = 0.f; };
    std::vector<C> cs;
    cs.reserve(live.size());
    for (const auto* c : live) {
        C x{c->position(), c->health(), camp_dangerous(*c)};
#if F_STUNROT
        // v14 test: a stun on a camp skips exactly its next attack (measured: 18 of 18 elks hit by our Heart's dash did not
        // attack the next round). Several stunners on one target overlap and waste stuns; only stun camps not stunned yet.
        if (x.danger) { x.str = camp_design(*c).str; try { x.stunned = c->is_awake() && c->buffs().has_stun(); } catch (...) {} }
#endif
        cs.push_back(x);
    }
    const bool can_move = me.can_move();
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& ab : me.abilities()) {
            const bool aoe = ab.is_aoe_damage();
            if (pass == 0 && !aoe) continue;
            if (!(aoe || ab.is_damage() || ab.is_cc())) continue;
            if (!ab.is_ready()) continue;
            if (is_exclusive_with_move(ab) && !can_move) continue;
            bool stuns = ab.is_cc();
            if (aoe) { try { stuns = ab.get<bc::ability_aoe_damage>().duration > 0; } catch (...) {} }
            (void)stuns;
            bc::bitboard vt;
            try { vt = ab.valid_tiles(); } catch (...) { continue; }
            bool ok = false;
            if (aoe && ab.can_target_ground()) {
                const int r = std::max(0, static_cast<int>(ab_radius(ab) + 0.01f));
                bc::vec2 best{-1, -1};
                float best_s = 0.f;
                for (const auto& c0 : cs) {
                    for (int dx = -r; dx <= r; ++dx) for (int dy = -r; dy <= r; ++dy) {
                        const bc::vec2 t{c0.p.x + dx, c0.p.y + dy};
                        if (t.x < 0 || t.y < 0 || t.x >= bc::map::width() || t.y >= bc::map::height() || !vt.is_set(t)) continue;
                        float sc = 0.f;
                        for (const auto& c1 : cs)
                            if (std::max(std::abs(t.x - c1.p.x), std::abs(t.y - c1.p.y)) <= r) sc += c1.danger ? (F_STUNROT && stuns && !c1.stunned ? 1.2f + c1.str / 100.f : 1.2f) : 1.0f;
                        if (dx == 0 && dy == 0) sc += 0.05f;
                        if (sc > best_s) { best_s = sc; best = t; }
                    }
                }
                if (best.x < 0) continue;
                if (pass == 0 && best_s < 2.0f) continue;   // one target: a single-target spell may do better
                try { ok = ab.use(best); } catch (...) {}
            } else {
                int tgt = -1;
                float best_h = 1e18f;
                for (std::size_t q = 0; q < cs.size(); ++q) {
                    if (!vt.is_set(cs[q].p)) continue;
                    float h = cs[q].hp + (cs[q].danger ? 0.f : 100000.f);
#if F_STUNROT
                    // a stun goes to the strongest awake monster that is not stunned yet
                    if (stuns && cs[q].danger) h = cs[q].stunned ? 1e9f : 1e6f - cs[q].str * 1000.f + cs[q].hp * 0.001f;
#endif
                    if (h < best_h) { best_h = h; tgt = static_cast<int>(q); }
                }
                if (tgt < 0) continue;
                if (ab.can_target_camps()) { try { ok = ab.use(*live[tgt]); } catch (...) {} }
                else if (ab.can_target_ground()) { try { ok = ab.use(cs[tgt].p); } catch (...) {} }
            }
            if (ok) return true;
        }
    }
    return false;
}

// ── v10: spells at enemy champions first ──────────────────────────────────────
// v9 vs mite: mite opened 101 of 131 fights and dealt 3.3x our damage in the first 3 rounds, mostly spells from
// range 4-5. Our casters had their spells ready as often as mite's but decided to flee before casting.
// Now any ready damage/cc spell that can reach an enemy champion is fired before the flee decision:
// area spells at the tile covering the most enemies, single-target spells at the lowest health enemy.
bool Bot::cast_at_champions(const std::vector<bc::champion>& enemies) {
    auto& me = bc::self();
    if (!me.can_cast() || enemies.empty()) return false;
    struct E { bc::vec2 p; float hp; };
    std::vector<E> es;
    for (const auto& e : enemies) es.push_back({e.position(), e.health()});
    const bool can_move = me.can_move();
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& ab : me.abilities()) {
            const bool aoe = ab.is_aoe_damage();
            if (pass == 0 && !aoe) continue;
            if (!(aoe || ab.is_damage() || ab.is_cc())) continue;
            if (!ab.is_ready()) continue;
            if (is_exclusive_with_move(ab) && !can_move) continue;
            bc::bitboard vt;
            try { vt = ab.valid_tiles(); } catch (...) { continue; }
            bool ok = false;
            if (aoe && ab.can_target_ground()) {
                const int r = std::max(0, static_cast<int>(ab_radius(ab) + 0.01f));
                bc::vec2 best{-1, -1};
                float best_s = 0.f;
                for (const auto& e0 : es)
                    for (int dx = -r; dx <= r; ++dx) for (int dy = -r; dy <= r; ++dy) {
                        const bc::vec2 t{e0.p.x + dx, e0.p.y + dy};
                        if (t.x < 0 || t.y < 0 || t.x >= bc::map::width() || t.y >= bc::map::height() || !vt.is_set(t)) continue;
                        float sc = 0.f;
                        for (const auto& e1 : es)
                            if (std::max(std::abs(t.x - e1.p.x), std::abs(t.y - e1.p.y)) <= r) sc += 1.0f + 300.f / std::max(100.f, e1.hp);
                        if (dx == 0 && dy == 0) sc += 0.05f;
                        if (sc > best_s) { best_s = sc; best = t; }
                    }
                if (best.x < 0) continue;
                try { ok = ab.use(best); } catch (...) {}
            } else {
                const bc::champion* tgt = nullptr;
                float lo = 1e18f;
                for (std::size_t q = 0; q < es.size(); ++q)
                    if (vt.is_set(es[q].p) && es[q].hp < lo) { lo = es[q].hp; tgt = &enemies[q]; }
                if (!tgt) continue;
                if (ab.can_target_enemies()) { try { ok = ab.use(*tgt); } catch (...) {} }
                else if (ab.can_target_ground()) { try { ok = ab.use(tgt->position()); } catch (...) {} }
            }
            if (ok) return true;
        }
    }
    return false;
}

#if F_HORDASH
// v14: Heart of Ruin's dash lands for 1.75 x focus (more at low health) and stuns everything within 1 of the landing tile.
// Alb's Heart opened most of its kills with it (collision r267: one dash hit three of ours for ~450 each). Our generic code
// only dashed to stand next to the closest enemy. Aim it: the landing tile within reach that hits the most weight, and
// (when given) stays next to `adj` so the basic attack still lands.
bool Bot::try_strike_dash(const std::vector<std::pair<bc::vec2, float>>& tgts, float min_score, bc::vec2 adj) {
    auto& me = bc::self();
    if (!me.can_cast() || tgts.empty()) return false;
    for (const auto& ab : me.abilities()) {
        if (!ab.is_dash() || !ab.is_ready()) continue;
        float mod = 0.f, rad = 1.f, rng = 2.f;
        try { const auto d = ab.get<bc::ability_dash>(); mod = d.modifier; rad = d.radius; rng = d.range; } catch (...) { return false; }
        if (mod <= 0.f) return false;
        const auto p = me.position();
        const auto blocked = get_blocked_mask(p);
        const LocalMask lb(blocked);
        const int R = static_cast<int>(rng + 0.01f), r = std::max(0, static_cast<int>(rad + 0.01f));
        std::vector<std::pair<float, bc::vec2>> cand;
        for (int dx = -R; dx <= R; ++dx) for (int dy = -R; dy <= R; ++dy) {
            const bc::vec2 t{p.x + dx, p.y + dy};
            if ((dx == 0 && dy == 0) || lb.get(t) || t.x < 0 || t.y < 0 || t.x >= bc::map::width() || t.y >= bc::map::height()) continue;
            if (adj.x >= 0 && dist(t, adj) > 1) continue;
            float sc = 0.f;
            for (const auto& [q, w] : tgts) if (dist(t, q) <= r) sc += w;
            if (sc >= min_score) cand.push_back({sc - 0.01f * static_cast<float>(dist(t, p)), t});
        }
        std::sort(cand.begin(), cand.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        int tries = 0;
        for (const auto& [sc, t] : cand) {
            if (++tries > 3) break;
            try { if (ab.use(t)) return true; } catch (...) {}
        }
        return false;
    }
    return false;
}
#endif

// ── v9: fight back instead of fleeing when fleeing cannot work ─────────────────
// Melee champions move and attack in the same turn and spells reach 4: in the mite games half of the damage
// our champions took from champions landed while they were walking away, and they hit back in only 16% of
// the rounds they were under fire (mite 33%). If a target is in our attack range and we cannot get away
// (a melee enemy within 2, or (mode 2) we were hit this round or last), stand and trade.
bool Bot::pinned(const std::vector<bc::champion>& enemies) const {
#if F_FIGHTBACK
    auto& me = bc::self();
    bool target = false, melee_close = false;
    for (const auto& e : enemies) {
        if (me.attack_tiles().is_set(e.position())) target = true;
        if (e.attack_range() <= 1.5f && dist(me.position(), e.position()) <= 2) melee_close = true;
    }
    if (!target) return false;
    for (const auto& ab : me.abilities())
        if (ab.is_dash() && ab.is_ready()) return false;   // a dash can still get us out
    const bool hit_recent = static_cast<int>(cur_round()) - last_hit_round_ <= 1;
    return melee_close || (F_FIGHTBACK >= 2 && hit_recent);
#else
    (void)enemies;
    return false;
#endif
}

// ── v19 (F_RETHIT): hit while retreating ─────────────────────────────────────
// v17g ladder (40 games vs the top team): under champion fire our champions walked without a basic attack 50% of the
// time (them 20%), and in 53 turns a game an enemy champion was in our reach while we did (them 10). Both retreat
// branches (low-health recovery and the losing-fight flee) only move. A basic attack does not use the move, so take it:
// lowest effective health in reach first (a kill, a carrier, a channel); melee hits before the step (the chaser leaves
// reach once we step away), ranged after it.
bool Bot::free_hit(const std::vector<bc::champion>& enemies, bool before_move) {
#if F_RETHIT
    auto& me = bc::self();
    try {
        if (!me.is_alive() || !me.can_attack() || me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()) return false;
        // A ranged basic attack ends the champion's movement for the turn (replays: Vesper / Tavi move-then-attack, never
        // attack-then-move; v19h froze our retreating Vesper in place). Ranged champions hit only after the step.
        if (before_move && me.attack_range() > 1.5f) return false;
        const auto at = me.attack_tiles();
        const bc::champion* tgt = nullptr;
        float best = -1e18f;
        for (const auto& e : enemies) {
            try {
                if (!e.is_visible() || !e.is_alive() || e.health() <= 0 || !at.is_set(e.position())) continue;
                float sc = -e.health();
                if (e.health() <= me.strength()) sc += 10000.f;
                if (e.is_submitting_gems() || e.is_recalling()) sc += 2000.f;
                try { sc += 15.f * static_cast<float>(e.gem_count()); } catch (...) {}
                if (sc > best) { best = sc; tgt = &e; }
            } catch (...) {}
        }
        if (tgt) { me.attack(*tgt); return true; }
    } catch (...) {}
#else
    (void)enemies;
#endif
    return false;
}

// ── v20: end-of-turn extras ─────────────────────────────────────────────────
// Audit of v19r2 (400 games, engine state at the end of every turn): Heart's shield sat ready through ~30 under-fire
// episodes a game outside the two branches that cast it; ranged champions (a move uses up their attack) moved with the
// reset ready and an enemy champion in reach 11.6 times a game (the ladder opponent: move -> reset -> attack); awake camps
// in reach were left unhit 33 times a game (the end-of-turn hit only looked at champions; no re-pick after a kill).
bool Bot::end_extras(const std::vector<bc::champion>& enemies) {
    auto& me = bc::self();
    if (!me.is_alive() || me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()) return false;
    bool did = false;
#if F_SHIELDUF
    if (me.can_cast()) {
        const bool hit = static_cast<int>(cur_round()) - last_hit_round_ <= 1;
        bool near = false;
        for (const auto& e : enemies) { try { if (dist(me.position(), e.position()) <= 4) { near = true; break; } } catch (...) {} }
        if (F_SHIELDUF == 1 ? hit : near) {
            for (const auto& ab : me.abilities())
                if (ab.is_shield() && ab.is_ready()) { try { did = ab.use() || did; } catch (...) {} break; }
        }
    }
#endif
#if F_RRESET
    if (me.attack_range() > 1.5f && !me.can_attack() && me.can_cast() && !(me.position() == turn_start_pos_)) {
        const auto at = me.attack_tiles();
        const bc::champion* tgt = nullptr; float best = -1e18f;
        for (const auto& e : enemies) {
            try {
                if (!e.is_visible() || !e.is_alive() || e.health() <= 0 || !at.is_set(e.position())) continue;
                float sc = -e.health();
                if (e.health() <= me.strength()) sc += 10000.f;
                if (e.is_submitting_gems() || e.is_recalling()) sc += 2000.f;
                if (sc > best) { best = sc; tgt = &e; }
            } catch (...) {}
        }
        if (tgt) {
            for (const auto& ab : me.abilities()) {
                if (!ab.is_attack_reset() || !ab.is_ready()) continue;
                try { if (ab.use() && me.can_attack()) { me.attack(*tgt); did = true; } } catch (...) {}
                break;
            }
        }
    }
#endif
#if F_CAMPHIT
    if (me.can_attack()) {
        try {
            const auto at = me.attack_tiles();
            const bc::camp* tc = nullptr; float lo = 1e18f;
            for (const auto& q : cs_) {
                if (q.hp <= 0 || q.mono || !q.awake || !at.is_set(q.pos)) continue;
                const auto& c = *q.c;
                if (!c.is_visible() || c.health() <= 0) continue;
                if (mono_blocked(c)) continue;
#if F_PACKV >= 2
                // keep the last monsters of a big pack alive while their team waits (same rule as the farm step)
                if (q.g >= 0 && !group_monolith_[q.g] && group_str_[q.g] >= 120.f && group_left_[q.g] < 0.2f * group_hp_[q.g]) continue;
#endif
                if (c.health() < lo) { lo = c.health(); tc = &c; }
            }
            if (tc) { me.attack(*tc); did = true; }
        } catch (...) {}
    }
#endif
    (void)enemies;
    return did;
}

#if F_SPELLSTEP
// v20 (F_SPELLSTEP): Ryth's area spell and Marcella's damage spell cannot be cast on a turn we move. Walking to a camp group
// they already reach left them ready for 68 episodes a game (audit). Cast first (no enemy champion within 6), walk next turn.
bool Bot::spell_step(int group, const bc::camp* dest) {
    auto& me = bc::self();
    if (!me.can_cast() || hold_spells_) return false;
    bool have = false;
    for (const auto& ab : me.abilities())
        if (ab.is_ready() && is_exclusive_with_move(ab) && (ab.is_damage() || ab.is_aoe_damage()) && ab.can_target_camps()) { have = true; break; }
    if (!have) return false;
    for (const auto& e : vis_champs(bc::team::enemy)) { try { if (e.is_visible() && e.is_alive() && dist(me.position(), e.position()) <= 6) return false; } catch (...) {} }
    std::vector<const bc::camp*> tg;
    for (const auto& q : cs_) {
        if (q.hp <= 0 || q.mono) continue;
        if ((group >= 0 && q.g == group) || (dest && q.pos == dest->spawn_position())) tg.push_back(q.c);
    }
    if (tg.empty()) return false;
    const auto p0 = me.position();
    const bool ok = cast_at_camps(tg);
    return ok && me.position() == p0;
}
#endif

// ── v9: caster standoff ───────────────────────────────────────────────────────
// Monsters reach 3 tiles, our damage spells reach 4. Mite's Stellar stands at distance 4, casts both spells and
// waits out the cooldown (39% of her camp damage from 4+ tiles, 3.8 damage taken per 100 dealt; v8: 3%, 12.9).
// A basic attack from closer is only taken when a teammate is nearer to every monster that could hit us.
bool Bot::try_standoff() {
    auto& me = bc::self();
    if (!is_ranged) return false;
#if F_SO_START
    // v11: before round F_SO_START our casters' spells are too weak to solo elks from range (nyx, same draft as us, has
    // its casters farm wolves from round 1: +27% gems by round 60 with no fights; our Stellar and Cassi stood 30+ rounds
    // next to one elk on collision).
    if (static_cast<int>(cur_round()) < F_SO_START) return false;
#endif
#if !F_CASSI_SO
    // v11: Cassi's spells are too weak early to solo elk packs from range; she stood 375 rounds next to one
    // elk pack on expanse (idle 62% of the game). She farms normally, like mite's Cassi (idle 6% before r400).
    if (my_type == bc::champion_type::cassi) return false;
#endif
    const auto pos = me.position();
    std::vector<const bc::camp*> live;
    struct M { bc::vec2 p; float str; int range; bool big; bool danger; };
    std::vector<M> ms;
    std::vector<M> extra;   // F_SOWHO: dangerous monsters we do not stand off, but must not stand next to
    bool danger_near = false, big_near = false;
    int wolves = 0;
    for (const auto& q : cs_) {
        const auto& c = *q.c;
        const float hp = q.hp;
        if (hp <= 0) continue;
        const auto cp = q.pos;
        const int d = dist(pos, cp);
        if (d > 7) continue;
        const int g = q.g;
        const bool mono = q.mono, elk = q.elk, wolf = q.wolf;
        if (mono && g != current_target_camp) {
#if F_MONOGRP
            extra.push_back({cp, q.str, q.range, true, true});   // never stand in its reach
#endif
            continue;
        }
        if (mono_blocked(c)) continue;
#if F_SOWHO
        // v12: stand off only at our own target or at a group a teammate is already fighting. In local games 60-90%
        // of our casters' standoff rounds were at an elk that was neither (corners: Cassi 194 of the first 400 rounds),
        // while the claim on her real target kept the rest of the team away from it.
        if (elk && g != current_target_camp && !group_engaged(g)) {
            extra.push_back({cp, c.strength(), static_cast<int>(c.attack_range()), true, true});
            continue;
        }
#endif
#if F_CIPAIR
        if (my_type == bc::champion_type::cassi && current_target_camp >= 0 && g != current_target_camp) continue;
#endif
#if F_SOSTALL
        if (g >= 0 && g != current_target_camp && static_cast<int>(cur_round()) < skip_until_[g]) continue;
#endif
        if (g >= 0 && gemv_[g] == 0 && !gold_mode_ && g != current_target_camp) continue;
        live.push_back(&c);
        const bool danger = q.str > 0.f;
        ms.push_back({cp, danger ? q.str : 0.f, danger ? q.range : -1, mono || elk || q.str >= 60.f, danger});
#if F_SOHYST
        // v13: hysteresis. The standoff tile chosen last turn is often 7 from the elk; at 7 v12 stopped standing off,
        // the target walk stepped back in, and the next turn moved out again (n16: 15 rounds back and forth).
        const int so_r = static_cast<int>(cur_round()) - so_last_round_ <= 2 ? 7 : 6;
#else
        const int so_r = 6;
#endif
        if (d <= so_r) {
            // F_STANDOFF 1: any wolf/elk/monolith. 2: elk/monolith, or a group of 2+ wolves. 3: elk/monolith only.
            // (v9 tests: on wolf-only maps waiting out cooldowns cost more damage than the wolves' 20 per hit.)
            if (danger) danger_near = true;
            if (mono || elk) big_near = true;
            if (wolf) ++wolves;
        }
    }
    int elks_near = 0; bool mono_near = false;
    for (const auto& m : ms) if (m.big && dist(pos, m.p) <= 6) { if (m.str >= 150.f) mono_near = true; else ++elks_near; }
    (void)elks_near;
    if (F_STANDOFF >= 2) danger_near = big_near || (F_STANDOFF == 2 && wolves >= 2);
    if (F_STANDOFF == 4) danger_near = mono_near || elks_near >= 2;   // packs only: single elks are farmed as in v8
    if (!danger_near) return false;
#if F_SOSTALL
    // v11: standing off is not tied to our target (try_standoff runs before target selection), so the stall rule
    // must count here too: alone next to the same elk pack for F_SOSTALL rounds -> skip that group for 40 rounds.
    {
        int g_near = -1, dn = 1 << 30;
        for (const auto& c : vis_camps_) {
            if (!c.is_visible() || c.health() <= 0 || !(c.is_elk() || c.is_monolith())) continue;
            const int d = dist(pos, c.position());
            if (d < dn) { dn = d; g_near = tile_group_[tidx(c.spawn_position())]; }
        }
        if (g_near >= 0 && !group_monolith_[g_near]) {
            if (g_near != so_group_) { so_group_ = g_near; so_rounds_ = 0; }
            int helpers = 0;
            for (const auto& a : vis_allies_)
                if (!(a == me) && a.health() > 0 && !tile_list_[g_near].empty() &&
                    dist(a.position(), tile_list_[g_near][tile_list_[g_near].size() / 2]) <= 6) ++helpers;
            if (helpers > 0) so_rounds_ = 0;
            else if (++so_rounds_ > F_SOSTALL) {
                skip_until_[g_near] = static_cast<int>(cur_round()) + 40;
                if (current_target_camp == g_near) { current_target_camp = -1; release_claim(); }
                so_group_ = -1; so_rounds_ = 0;
                return false;
            }
        }
    }
#endif

    float srange = 0.f;
    bool ready = false;
    for (const auto& ab : me.abilities()) {
        if (!(ab.is_damage() || ab.is_aoe_damage())) continue;
        if (!ab.can_target_camps() && !ab.can_target_ground()) continue;
        srange = std::max(srange, ab_range(ab));
        if (ab.is_ready()) ready = true;
    }
    if (srange < 4.f) return false;
    const int R = static_cast<int>(srange + 0.01f);

    std::vector<bc::vec2> others;
    for (const auto& a : as_)
        if (!a.me && a.hp > 0) others.push_back(a.pos);
    auto threatened = [&](bc::vec2 t) {
        float str = 0.f; bool big = false;
        for (int pass = 0; pass < 2; ++pass)
        for (const auto& m : (pass == 0 ? ms : extra)) {
            if (!m.danger) continue;
            const int d = dist(t, m.p);
            if (d > m.range) continue;
            bool other = false;
            for (const auto& o : others) if (dist(o, m.p) < d) { other = true; break; }
            if (other) continue;
            str += m.str;
            if (m.big) big = true;
        }
        if (F_STANDOFF == 3 || F_STANDOFF == 4) return big;
        if (F_STANDOFF == 2) return big || str >= 40.f;
        return str > 0.f;
    };
    auto basic_attack = [&]() {
        if (!me.can_attack()) return;
        const auto at = me.attack_tiles();
        int tgt = -1;
        float lo = 1e18f;
        for (std::size_t q = 0; q < live.size(); ++q)
            if (at.is_set(ms[q].p)) { const float h = live[q]->health(); if (h < lo) { lo = h; tgt = static_cast<int>(q); } }
        if (tgt < 0) return;
        try {
            me.attack(*live[tgt]);
#if F_RESETOK
            second_hit(me, live[tgt], nullptr);
#else
            if (try_cast_attack_reset(me) && me.can_attack() && live[tgt]->is_visible() && live[tgt]->health() > 0) me.attack(*live[tgt]);
#endif
        } catch (...) {}
    };

    const bool safe_here = !threatened(pos);
    bool here_reach = false;
    for (const auto& m : ms) if (dist(pos, m.p) <= R) { here_reach = true; break; }
#ifdef F_DBGSO
    {
        // debug: which group are we standing off, is it our target, is an ally engaged there
        int gn = -1, dn = 1 << 30;
        for (const auto* c : live) {
            if (!(c->is_elk() || c->is_monolith())) continue;
            const int d = dist(pos, c->position());
            if (d < dn) { dn = d; gn = tile_group_[tidx(c->spawn_position())]; }
        }
        bool eng = false;
        for (const auto& a : vis_allies_) {
            if (a == me || a.health() <= 0) continue;
            for (const auto* c : live)
                if (tile_group_[tidx(c->spawn_position())] == gn && dist(a.position(), c->position()) <= 2) eng = true;
        }
        std::cout << "SO " << cur_round() << " " << bc::to_string(my_type) << " tgt=" << current_target_camp
                  << " near=" << gn << " eng=" << eng << " here=" << (safe_here && here_reach) << " ready=" << ready << "\n";
    }
#endif
    if (safe_here && here_reach) {
        if (ready) cast_at_camps(live);
        basic_attack();   // only possible when an ally is closer to the monsters in our attack range
        so_last_round_ = static_cast<int>(cur_round());
        return true;      // otherwise wait here for the cooldown
    }
    bc::bitboard goal;
    const auto blocked = get_blocked_mask(pos);
    const LocalMask lblocked(blocked);
    const int mw = bc::map::width(), mh = bc::map::height();
    for (int dx = -5; dx <= 5; ++dx) for (int dy = -5; dy <= 5; ++dy) {
        const bc::vec2 t{pos.x + dx, pos.y + dy};
        if (t.x < 0 || t.y < 0 || t.x >= mw || t.y >= mh) continue;
        if (lblocked.get(t)) continue;
        bool reach = false;
        for (const auto& m : ms) if (dist(t, m.p) <= R) { reach = true; break; }
        if (!reach || threatened(t)) continue;
        goal.set(t, true);
    }
    if (goal.is_empty()) return false;
    if (move_towards_goals(goal, 8)) { so_last_round_ = static_cast<int>(cur_round()); return true; }
    return false;
}

// v12 (F_PATHD): the camp score used straight-line (Chebyshev) distance. On maps with corridors that is far from
// the walk (pilgrimage: our champions walked 40+ rounds to targets they thought were 15 away, then dropped them;
// in 6 local games 1,048 of 1,705 approach turns went to targets never reached). Distance fields from each group,
// over walls, holes, altars and the enemy spawn, are built a couple per turn and used once ready.
void Bot::build_group_fields(int budget) {
#if F_PATHD
    if (gfield_.empty()) { gfield_.resize(groups_.size()); gfield_ok_.assign(groups_.size(), 0); }
    const auto blocked = bc::map::walls() | bc::map::holes() | bc::map::altars() | bc::map::spawn_region(bc::team::enemy);
    while (budget-- > 0 && gfield_next_ < static_cast<int>(groups_.size())) {
        const int g = gfield_next_++;
        try {
            bc::bitboard visited;
            gfield_[g].compute(blocked & ~tiles_[g], tiles_[g], visited);
            gfield_ok_[g] = 1;
        } catch (...) { gfield_ok_[g] = 0; }
    }
#else
    (void)budget;
#endif
}

int Bot::walk_to_group(int g, bc::vec2 from) const {
#if F_PATHD
    if (g < 0 || g >= static_cast<int>(gfield_ok_.size()) || !gfield_ok_[g]) return -1;
    try {
        const int d = static_cast<int>(gfield_[g].get(from));
        return d >= 60000 ? -1 : d;
    } catch (...) { return -1; }
#else
    (void)g; (void)from;
    return -1;
#endif
}

// v12 (F_SOWHO): a teammate is within 2 tiles of a live monster of group g (the group is being fought).
bool Bot::group_engaged(int g) const {
    if (g < 0) return false;
    auto& me = bc::self();
    for (const auto& c : vis_camps_) {
        if (!c.is_visible() || c.health() <= 0 || tile_group_[tidx(c.spawn_position())] != g) continue;
        for (const auto& a : vis_allies_)
            if (!(a == me) && a.health() > 0 && dist(a.position(), c.position()) <= 2) return true;
    }
    return false;
}

// v12 (F_SOWHO): casters leave elks and monoliths alone unless they are our target or a teammate is fighting them.
bool Bot::so_skip(const cambc::camp& c) const {
#if F_SOWHO
    if (!is_ranged || !(c.is_elk() || c.is_monolith())) return false;
    const int g = tile_group_[tidx(c.spawn_position())];
    return g != current_target_camp && !group_engaged(g);
#else
    (void)c;
    return false;
#endif
}

// v13 (F_UNSTUCK): we were caught walking back and forth between two tiles: for a few rounds farm only the target.
// v13 (F_MONOGRP): a camp of a group whose monolith is alive (and not our team's target). Its gem clusters cannot be
// captured before the monolith dies, and attacking them stands us next to it: n12, 5 deaths at one tile (9 alone).
bool Bot::mono_blocked(const bc::camp& c) const {
#if F_MONOGRP
    const int g = tile_group_[tidx(c.spawn_position())];
    return g >= 0 && group_monolith_[g] && g != current_target_camp && gstate_[g] <= 1;
#else
    (void)c;
    return false;
#endif
}

bool Bot::unstuck_mode() const {
#if F_UNSTUCK
    return static_cast<int>(cur_round()) < osc_until_;
#else
    return false;
#endif
}

// ── Shared memory read/write ──────────────────────────────────────────────────
SharedState Bot::read_shared() const {
    SharedState s{};
    try {
        bc::shared_memory.read(0, std::span{&s, 1});
    } catch (...) {}
    return s;
}

void Bot::write_shared(const SharedState& s) const {
    try {
        bc::shared_memory.write(0, std::span{&s, 1});
    } catch (...) {}
}

void Bot::update_enemy_ping(bc::vec2 pos) const {
#if F_SHM
    (void)pos;
    try {
        bc::shared_memory[6] = static_cast<std::uint8_t>(cur_round() % 256);
        bc::shared_memory[7] = static_cast<std::uint8_t>(1);
    } catch (...) {}
#else
    SharedState s = read_shared();
    s.ping_round_lo = static_cast<std::uint8_t>(cur_round() % 256);
    s.ping_x = static_cast<std::uint8_t>(pos.x);
    s.ping_y = static_cast<std::uint8_t>(pos.y);
    write_shared(s);
#endif
}

// v13 (F_SHM): write only our own claim byte, so a teammate's claim written earlier this round is never overwritten.
void Bot::write_claim(int group_plus1) const {
    if (my_slot < 0 || my_slot >= N_CLAIM) return;
#if F_SHM
    try { bc::shared_memory[static_cast<std::size_t>(my_slot)] = static_cast<std::uint8_t>(group_plus1); } catch (...) {}
#else
    SharedState s = read_shared();
    s.claims[my_slot] = static_cast<std::uint8_t>(group_plus1);
    write_shared(s);
#endif
}

void Bot::release_claim() {
#if F_MONO2
    // v14: a champion on a team call keeps the call in its claim byte while it banks / recalls / heals, so the others
    // keep seeing it (v13: the leader's tribute or recall dropped the call; 10 re-calls in one game, never a kill).
    if (team_call_ >= 0) { write_claim(team_call_ + 1); return; }
#endif
    if (my_slot >= 0 && my_slot < N_CLAIM) {
        SharedState s = read_shared();
        if (s.claims[my_slot] != 0) write_claim(0);
    }
}

#if F_MONO2
bool Bot::team_target_ok(int g) const {
    const int now = static_cast<int>(cur_round());
    if (g < 0 || g >= static_cast<int>(groups_.size()) || gstate_[g] == 3 || now < respawn_until_round[g] || !camp_group_reachable[g]) return false;
    if (group_monolith_[g]) return true;
    return gold_mode_ && group_str_[g] >= 120.f && gemv_[g] > 0;  // big packs: whole-team job
}
#endif

// ── Initialization ────────────────────────────────────────────────────────────
void Bot::init_if_needed() {
    if (initialized) return;
    auto& me = bc::self();
    my_type   = me.champion_name();
    is_ranged = (me.attack_range() > 1);

    // Cache static locations
    ally_spawn_tiles    = bc::map::spawn_region(bc::team::ally).positions();
    altar_tiles         = bc::map::altars().positions();
    groups_ = bc::map::camp_groups();
    respawn_until_round.assign(groups_.size(), 0);
    tile_group_.assign(bc::map::width() * bc::map::height(), -1);
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        tiles_.push_back(groups_[i].spawn_tiles());
        tile_list_.push_back(tiles_.back().positions());
        float hp = 0; bool mono = false, harmless = true;
        for (const auto& c : groups_[i].camps()) {
            tile_group_[tidx(c.spawn_position())] = static_cast<int>(i);
            hp += c.base_stats().base_health;
            if (c.is_monolith()) mono = true;
            if (camp_dangerous(c)) harmless = false;
        }
        group_hp_.push_back(hp);
        group_monolith_.push_back(mono);
        group_harmless_.push_back(harmless);
    }
    gstate_.assign(groups_.size(), 0);
    capst_.assign(groups_.size(), 0); captm_.assign(groups_.size(), 5);
    max_adj_.assign(groups_.size(), 1);
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        int best = 1;
        for (auto a : tile_list_[i]) {
            int n = 0;
            for (auto b : tile_list_[i]) if (dist(a, b) <= 1) ++n;
            best = std::max(best, n);
        }
        max_adj_[i] = best;
    }
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        float str = 0;
        for (const auto& c : groups_[i].camps())
            str += camp_design(c).str;
        group_str_.push_back(str);
    }
    group_left_ = group_hp_;
#if F_MONOPATH
    // v13.1: the patch raised the monolith's range from 3 to 5 (200 strength). Walks are planned around the reach of
    // every live monolith that is not our target (rows under the new rules: 13 deaths to the central monolith with no
    // opponent at all).
    mono_zone_.assign(groups_.size(), bc::bitboard{});
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        if (!group_monolith_[i]) continue;
        for (const auto& c : groups_[i].camps())
            if (c.is_monolith()) mono_zone_[i] |= disc(c.spawn_position(), camp_design(c).range + 1);
    }
#endif
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        gemv_.push_back(static_cast<int>(groups_[i].gem_value()));
        goldv_.push_back(static_cast<int>(groups_[i].gold_value()));
        ncamps_.push_back(static_cast<int>(groups_[i].camps().size()));
        maxresp_.push_back(static_cast<int>(groups_[i].max_respawn_timer()));
    }
    enemy_spawn_tiles_ = bc::map::spawn_region(bc::team::enemy).positions();
#if F_FUEL2
    // v14 (fuel): pick_best_camp_group measured each group's distance to both spawns every call (4 loops over the
    // spawn tiles per group: ~65k fuel on 46-group maps, so every re-pick ran out of fuel). These are static.
    g_dours_.assign(groups_.size(), 1 << 30); g_dtheirs_.assign(groups_.size(), 1 << 30); g_dtheirs0_.assign(groups_.size(), 1 << 30);
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        if (tile_list_[i].empty()) continue;
        const auto t0 = tile_list_[i][0];
        for (auto a : ally_spawn_tiles) g_dours_[i] = std::min(g_dours_[i], dist(t0, a));
        for (auto a : enemy_spawn_tiles_) g_dtheirs_[i] = std::min(g_dtheirs_[i], dist(t0, a));
        if (!enemy_spawn_tiles_.empty()) g_dtheirs0_[i] = dist(t0, enemy_spawn_tiles_[0]);
    }
#endif
    // How many gems per round do the "easy" camps on this map supply (no monolith, not a big pack)?
    // Near zero (contest, stampede) means gems are locked in monoliths/big packs: then gold matters
    // most (it makes us strong enough, and lifetime gold is the first tiebreaker at round 2000).
    {
        float easy = 0, total = 0;
        for (std::size_t i = 0; i < groups_.size(); ++i) {
            const float rate = static_cast<float>(gemv_[i]) / static_cast<float>(maxresp_[i] + 30);
            total += rate;
            if (!group_monolith_[i] && group_str_[i] < 120.f) easy += rate;
        }
#if F_RELMODE
        // v13.1: the patch cut camp gems 3-6x, so the absolute rule (easy gems < 1.5 a round) put nearly every map in
        // gold mode (rows: caster draft, 714 gems in 2000 rounds unopposed). Gold mode now means: most of the map's gems
        // are locked in monoliths / big packs, whatever the absolute values are.
        gold_mode_ = total <= 0.f || easy < 0.25f * total;
#else
        gold_mode_ = easy < 1.5f;
#endif
        for (std::size_t i = 0; i < groups_.size(); ++i)
            if (!group_monolith_[i] && group_str_[i] >= 120.f && gemv_[i] > 0) has_big_packs_ = true;
    }
    try { n_allies_ = static_cast<int>(bc::champions(bc::team::ally).size()); allies_ = bc::champions(bc::team::ally); } catch (...) {}
    for (const auto& a : allies_) { bool m = false; try { m = a.attack_range() <= 1.5f; } catch (...) {} ally_melee_.push_back(m ? 1 : 0); }
    {
        bool mono = false;
        for (std::size_t i = 0; i < groups_.size(); ++i) if (group_monolith_[i]) mono = true;
        contest_map_ = gold_mode_ && !has_big_packs_ && mono;
    }

    // Determine canonical champion slot index (0..4) among all team champions
    my_slot = 0;
    try {
        auto all_allies = bc::champions(bc::team::ally);
        for (int i = 0; i < static_cast<int>(all_allies.size()); ++i) {
            if (all_allies[i] == me) {
                my_slot = i;
                break;
            }
        }
    } catch (...) {}

    // Initialize reachability tracking for all camp groups (dynamically updated if unreachable)
    camp_group_reachable.assign(groups_.size(), true);
    contest_until_.assign(groups_.size(), 0);
    unreach_until_.assign(groups_.size(), 0);
    skip_until_.assign(groups_.size(), 0);
    altar_fail_until_.assign(altar_tiles.size(), 0);

    init_altar_field();
#if F_MONO2
    // v14: an altar whose every neighbouring tile is wall / hole / altar / camp can only be used after that camp dies
    // (boss-battle: the only altar sits behind a monolith pair; alb killed it at ~r780 and won, we scored 0).
    // If no altar has a free neighbour, the camp groups touching the altars are the team's first monolith job.
    boss_group_.assign(groups_.size(), 0);
    {
        const auto hard = bc::map::walls() | bc::map::holes() | bc::map::altars();
        bool any_free = false;
        for (auto a : altar_tiles) {
            for (int dx = -1; dx <= 1 && !any_free; ++dx) for (int dy = -1; dy <= 1; ++dy) {
                const bc::vec2 t{a.x + dx, a.y + dy};
                if ((dx == 0 && dy == 0) || t.x < 0 || t.y < 0 || t.x >= bc::map::width() || t.y >= bc::map::height()) continue;
                if (hard.is_set(t) || tile_group_[tidx(t)] >= 0) continue;
                any_free = true; break;
            }
            if (any_free) break;
        }
        altar_blocked_ = !any_free && !altar_tiles.empty();
        if (altar_blocked_)
            for (std::size_t i = 0; i < groups_.size(); ++i)
                for (auto t : tile_list_[i]) for (auto a : altar_tiles) if (dist(t, a) <= 1) boss_group_[i] = 1;
    }
#endif
#ifdef F_PROBE
    if (my_slot == 0) {
        for (const auto& d : bc::champion_designs) {
            const auto bs = d.base_stats();
            std::cout << "DESIGN " << bc::to_string(d.champion_name()) << " vis=" << bs.vision_radius << " spd=" << bs.base_move_speed
                      << " rng=" << bs.base_attack_range << " hp=" << bs.base_health << "+" << bs.health_growth << " str=" << bs.base_strength
                      << "+" << bs.strength_growth << " foc=" << bs.base_focus << "+" << bs.focus_growth << " campmul=" << bs.camp_damage_multiplier;
            for (const auto& ab : d.abilities()) {
                if (!ab.info().has_value()) { std::cout << " | none"; continue; }
                std::visit([&](const auto& v) {
                    using T = std::decay_t<decltype(v)>;
                    std::cout << " | kind=" << static_cast<int>(T::kind) << " cd=" << v.max_cooldown << " excl=" << v.exclusive_with_movement;
                    if constexpr (requires { v.range; }) std::cout << " range=" << v.range;
                    if constexpr (requires { v.modifier; }) std::cout << " mod=" << v.modifier;
                    if constexpr (requires { v.radius; }) std::cout << " radius=" << v.radius;
                    if constexpr (requires { v.duration; }) std::cout << " dur=" << v.duration;
                }, *ab.info());
            }
            std::cout << "\n";
        }
    }
#endif
    initialized = true;
}

void Bot::init_altar_field() {
    try {
        auto blocked = bc::map::walls() | bc::map::holes() | bc::map::altars() | bc::map::spawn_region(bc::team::enemy);
#if F_FUEL
        // v13: camp tiles too. The carrier walks this field (F_FUEL); through a live camp it was blocked every other
        // turn and the fresh search went around: gen22, Ryth stepped back and forth next to an elk pack.
        for (const auto& t : tiles_) blocked |= t;
#endif
        const auto enemy_sp = bc::map::spawn_region(bc::team::enemy).positions();
        bc::bitboard roots, roots_all;
        for (auto a : altar_tiles) {
            int d_o = 1 << 30, d_t = 1 << 30;
            for (auto t : ally_spawn_tiles) d_o = std::min(d_o, dist(a, t));
            for (auto t : enemy_sp) d_t = std::min(d_t, dist(a, t));
            const auto adj = disc(a, bc::constants::submit_gems_range) & ~blocked;
            roots_all |= adj;
            if (d_o <= d_t + 2) roots |= adj;
        }
        if (roots.is_empty()) roots = roots_all;
        if (roots.is_empty()) return;
        bc::bitboard visited;
        altar_field_.compute(blocked, roots, visited);
        for (auto t : ally_spawn_tiles)
            if (visited.is_set(t)) spawn_altar_d_ = std::min(spawn_altar_d_, static_cast<int>(altar_field_.get(t)));
        altar_field_ok_ = spawn_altar_d_ < (1 << 20);
    } catch (...) { altar_field_ok_ = false; }
}

bool Bot::recall_safe() const {
    auto& me = bc::self();
    if (my_type == bc::champion_type::tavi) return false;
    if (bc::map::spawn_region(bc::team::ally).is_set(me.position())) return false;
    if (static_cast<int>(cur_round()) - last_hit_round_ <= 2) return false;  // damage cancels the channel
    for (const auto& e : vis_champs(bc::team::enemy))
        if (e.is_visible() && e.is_alive() && dist(me.position(), e.position()) <= 8) return false;
    const auto mp = me.position();
    for (const auto& q : cs_)
        if (q.awake && q.hp > 0 && dist(mp, q.pos) <= q.range + 1) return false;
    return true;
}

bool Bot::recall_bank_better() const {
    if (!altar_field_ok_) return false;
    try {
        const int d = static_cast<int>(altar_field_.get(bc::self().position()));
        if (d >= 60000) return false;
        return d > 5 + spawn_altar_d_ + 3;
    } catch (...) { return false; }
}

// v11: most enemy champions seen at once within `radius` of p during the last `window` rounds.
int Bot::danger_at(bc::vec2 p, int radius, int window) const {
    const int now = static_cast<int>(cur_round());
    int best = 0;
    for (const auto& [r, ps] : seen_enemies_) {
        if (now - r > window) continue;
        int n = 0;
        for (auto q : ps) if (dist(p, q) <= radius) ++n;
        best = std::max(best, n);
    }
    return best;
}

// Once per turn: which groups are visible and in what state (one engine query per visible group).
void Bot::refresh_groups() {
    const auto vis_bb = bc::vision::visible_tiles();
    const LocalMask vis(vis_bb);
    const int now = static_cast<int>(cur_round());
    // A path blocked once (a champion standing in a corridor) used to write a camp off for the whole game
    // (eight: Ryth lost 5 of 8 camps; rushbait: two champions idle for 150+ rounds). Retry after 15 rounds.
    for (std::size_t i = 0; i < camp_group_reachable.size(); ++i)
        if (!camp_group_reachable[i] && now >= unreach_until_[i]) camp_group_reachable[i] = true;
    const bc::vec2 rp = bc::self().position();
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        bool seen = false;
        for (auto t : tile_list_[i]) if (vis.get(t)) { seen = true; break; }
        if (!seen) { gstate_[i] = 0; continue; }
#if F_FUEL && F_STAGGER
        // v13: the state query of every visible group each turn was the biggest single fuel cost (~9k a turn). Groups
        // within 10 tiles (or our target) are queried every turn, the others every 4th round (staggered).
        if (gstate_[i] != 0 && static_cast<int>(i) != current_target_camp && (now + static_cast<int>(i)) % 4 != 0) {
            int dmin = 1 << 30;
            for (auto t : tile_list_[i]) dmin = std::min(dmin, dist(rp, t));
            if (dmin > 10) continue;
        }
#endif
        gstate_[i] = 0;
        const auto h = static_cast<std::uint32_t>(static_cast<bc::handle_camp_group_t>(groups_[i]));
        std::uint32_t st = 0;
        if (bc::detail::sdk_camp_group_state(h, &st) != 0) continue;
        gstate_[i] = static_cast<int>(st);
#if F_CAPST
        capst_[i] = 0; captm_[i] = 5;
        if (st == 2) {
            bc::detail::camp_group_capture_state cv{};
            if (bc::detail::sdk_camp_group_capture_state(h, &cv) == 0) { capst_[i] = cv.state; captm_[i] = cv.timer; }
        }
#endif
        if (st == 3) {
            std::int32_t timer = 0;
            bc::detail::sdk_camp_group_cooldown(h, &timer);
            respawn_until_round[i] = now + timer;
            group_left_[i] = group_hp_[i];
        }
    }
    vis_camps_ = bc::vision::camps();
    vis_allies_ = vis_champs(bc::team::ally);
    // v13 (fuel): one snapshot per turn. Every camp/champion accessor (health, position, is_awake, is_visible) is an
    // engine query, and v12 asked the same camps the same questions in 10+ loops per turn (37% of our fuel went to
    // refresh_groups alone; 0.6% of our ladder turns ran out of fuel, inter's none). Camps never move: their tile is
    // the (free) spawn position.
    cs_.clear();
    cs_.reserve(vis_camps_.size());
    for (const auto& c : vis_camps_) {
        CampSnap q;
        q.c = &c;
        q.pos = c.spawn_position();
        try { q.hp = c.health(); q.awake = c.is_awake(); } catch (...) { continue; }
        q.g = tile_group_[tidx(q.pos)];
        q.mono = c.is_monolith(); q.elk = c.is_elk(); q.wolf = c.is_wolf();
        {
            const auto& d = camp_design(c);
            q.str = d.str;
            q.range = d.str > 0.f ? d.range : 0;
        }
        cs_.push_back(q);
    }
    as_.clear();
    for (const auto& a : vis_allies_) {
        AllySnap q; q.c = &a;
        try { q.pos = a.position(); q.hp = a.health(); q.me = (a == bc::self()); } catch (...) { continue; }
        as_.push_back(q);
    }
    // Monsters never regenerate: remember how much health each fully visible group has left.
    // v13 (fuel): only read when it is used (F_LEFT camp choice, F_PACKV big packs): two engine queries per camp.
    if (!(F_LEFT || has_big_packs_)) return;
    std::vector<float> seen(groups_.size(), -1.f);
    for (const auto& q : cs_) {
        const int g = q.g;
        if (g < 0 || gstate_[g] != 1) continue;
        if (seen[g] < 0) seen[g] = 0;
        seen[g] += q.hp;
    }
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        if (gstate_[i] != 1 || seen[i] < 0) continue;
        bool all_visible = true;
        for (auto t : tile_list_[i]) if (!vis.get(t)) { all_visible = false; break; }
        if (all_visible) group_left_[i] = seen[i];
    }
}

// ── Lightweight Logging ───────────────────────────────────────────────────────
void Bot::log_turn() const {
#if BOT_LOGGING
    debug_block({
        try {
            auto& me = bc::self();
            std::cout << "[R" << cur_round() << " " << bc::to_string(my_type) << " #" << my_slot << "]"
                      << " HP=" << static_cast<int>(me.health()) << "/" << static_cast<int>(me.max_health())
                      << " Gems=" << me.gem_count()
                      << " Gold=" << me.gold_count()
                      << " Fuel=" << bc::fuel_remaining()
                      << " Pos=(" << me.position().x << "," << me.position().y << ")"
                      << std::endl;
        } catch (...) {}
    });
#endif
}

// ── Universal fuel-efficient pathfinding ──────────────────────────────────────
bool Bot::move_towards_goals(bc::bitboard goals, int max_path) {
    auto& me = bc::self();
    if (!me.can_move()) return false;
    const auto my_pos = me.position();
    if (goals.is_set(my_pos)) return false;

    auto blocked = get_blocked_mask(my_pos);
    auto walkable_goals = goals & ~blocked;
    if (walkable_goals.is_empty()) {
        // Goal tiles are occupied (camps, altars): aim for the free tiles around them.
        for (auto g : goals.positions()) walkable_goals |= disc(g, 1) & ~blocked;
    }
    if (walkable_goals.is_empty()) return false;

    // FIX 4 (fuel): ONE breadth-first search from the goals back to us, instead of calling
    // me.move_towards() (a full search each) up to six times.
    bc::distance_field field;
    bc::bitboard visited, here;
    here.set(my_pos, true);
#if F_MONOPATH
    {
        bc::bitboard zone;
        bool any = false;
        for (std::size_t i = 0; i < mono_zone_.size(); ++i) {
            if (!group_monolith_[i] || static_cast<int>(i) == current_target_camp || gstate_[i] >= 2) continue;
            zone |= mono_zone_[i]; any = true;
        }
        if (any && !zone.is_set(my_pos)) {
            const auto b2 = blocked | zone;
            const auto g2 = walkable_goals & ~zone;
            if (!g2.is_empty()) {
                bc::bitboard v2;
                field.compute_to(b2, g2, here, v2, static_cast<std::uint16_t>(std::max(1, std::min(max_path, 60000))));
                if (v2.is_set(my_pos) && field.get(my_pos) <= max_path) {
                    blocked = b2;           // a safe route exists: take it (the step choice below uses this field)
                    walkable_goals = g2;
                }
            }
        }
    }
#endif
#if F_FUEL
    // v13: bounded search. A short detour / standoff / capture walk to a goal that is far on foot (or walled off)
    // used to flood the whole map before giving up; the standoff and the camp choice caused most over-budget turns.
    field.compute_to(blocked, walkable_goals, here, visited,
                     static_cast<std::uint16_t>(std::max(1, std::min(max_path, 60000))));
#else
    field.compute_to(blocked, walkable_goals, here, visited);
#endif
    bool through_allies = false;
#if F_UNSTUCK && F_ALLYPATH
    // v13: a teammate standing in a corridor (contest guards on n03) blocked the only way to the altar, the walk
    // failed every other turn and the carrier stepped back and forth for 30 rounds. Plan through teammates; if the
    // only way on is a teammate's tile, wait a few turns for it to move instead of turning back.
    if (!visited.is_set(my_pos)) {
        bc::bitboard mates;
        for (const auto& a : as_) if (!a.me && a.hp > 0) mates.set(a.pos, true);
        if (!mates.is_empty()) {
            const auto blocked2 = blocked & ~mates;
            visited = bc::bitboard{};
            field.compute_to(blocked2, walkable_goals, here, visited,
                             static_cast<std::uint16_t>(std::max(1, std::min(max_path, 60000))));
            through_allies = visited.is_set(my_pos);
        }
    }
#endif
    if (!visited.is_set(my_pos)) return false;
    if (field.get(my_pos) > max_path) return false;  // close as the crow flies, far on foot

    for (int attempt = 0; attempt < 3; ++attempt) {
        bc::vec2 best = my_pos;
        int best_d = field.get(my_pos);
        for (bc::vec2 t : blocked.reachable_tiles(my_pos, 1).positions()) {
            if (t == my_pos) continue;
            const int d = field.get(t);
            if (d < best_d) { best_d = d; best = t; }
        }
        if (best == my_pos) {
            if (through_allies && ++ally_wait_ <= 4) return true;   // v13: wait for the teammate to step aside
            return false;
        }
        ally_wait_ = 0;
#if F_KEEPOUT || F_BURST
        // v11: a farming / capture / banking step that would enter a visible enemy's reach is not taken: hold here
        // (returning true so the caller does not search for another target, which cost fuel).
        bool closer_in_reach = false;
#if F_BURST
        // inside a burst zone already: no farming / capture / banking step that brings us closer to that caster
        for (const auto& [sp, rch] : burst_src_)
            if (dist(best, sp) <= rch && dist(best, sp) < dist(my_pos, sp)) { closer_in_reach = true; break; }
#endif
        if (keepout_on_ && ((keepout_.is_set(best) && !keepout_.is_set(my_pos)) || closer_in_reach)) {
#ifdef F_DBGKO
            std::cout << "KO " << cur_round() << " " << bc::to_string(my_type) << "\n";
#endif
            return true;
        }
#endif
        try {
            if (me.move_absolute(best)) {
                // Dashes are "walking compatible": walk + dash = 3 tiles this turn (fish dashes ~30x a game).
                if (best_d >= 3 && me.can_cast() && me.health() >= 0.4f * me.max_health()) {
                    for (const auto& ab : me.abilities()) {
                        if (!ab.is_dash() || !ab.is_ready()) continue;
#if F_DASHSAVE
                        // v15 (F_DASHSAVE): a dash that damages on landing (Heart of Ruin: 1.75 x focus + 1-round stun) is not
                        // spent on travel. Ladder vs O1/O2 (40 games): 67% of our Heart's 3,677 dashes hit nothing, 82% of
                        // those healthy with no enemy within 6; ALB's Heart wasted 12%. Strike dashes (F_HORDASH) and the
                        // escape dash in try_defensive_recovery are unchanged.
                        {
                            float landing = 0.f;
                            try { landing = ab.get<bc::ability_dash>().modifier; } catch (...) {}
                            if (landing > 0.f) continue;
                        }
#endif
                        auto blk2 = get_blocked_mask(best);
                        bc::vec2 tgt = best; int td = best_d;
                        for (bc::vec2 t : disc(best, 2).positions()) {
                            if (t == best || blk2.is_set(t) || !visited.is_set(t)) continue;
                            const int fd = field.get(t);
                            if (fd < td) { td = fd; tgt = t; }
                        }
                        if (tgt != best && td <= best_d - 2) { try { ab.use(tgt); } catch (...) {} }
                        break;
                    }
                }
                return true;
            }
            blocked.set(best, true);  // hidden unit in a bush: try the next best tile
        } catch (...) { return false; }
    }
    return false;
}

// v13 (F_FUEL): one step down a precomputed distance field (static obstacles). 1 = moved (or held by the burst
// zone), 0 = no usable step (blocked by a unit, off the field): the caller falls back to a fresh search.
int Bot::step_by_field(const bc::distance_field& f) {
    auto& me = bc::self();
    if (!me.can_move()) return 0;
    const auto p = me.position();
    int d0 = 0;
    try { d0 = static_cast<int>(f.get(p)); } catch (...) { return 0; }
    if (d0 <= 0 || d0 >= 60000) return 0;
    const auto blocked = get_blocked_mask(p);
    bc::vec2 best = p; int bd = d0;
    for (bc::vec2 t : blocked.reachable_tiles(p, 1).positions()) {
        if (t == p) continue;
        int d = 1 << 30;
        try { d = static_cast<int>(f.get(t)); } catch (...) { continue; }
        if (d < bd) { bd = d; best = t; }
    }
    if (best == p) return 0;
#if F_KEEPOUT || F_BURST
    bool closer_in_reach = false;
#if F_BURST
    for (const auto& [sp, rch] : burst_src_)
        if (dist(best, sp) <= rch && dist(best, sp) < dist(p, sp)) { closer_in_reach = true; break; }
#endif
    if (keepout_on_ && ((keepout_.is_set(best) && !keepout_.is_set(p)) || closer_in_reach)) return 1;
#endif
    try { if (me.move_absolute(best)) return 1; } catch (...) {}
    return 0;
}

bool Bot::move_to_tile(bc::vec2 destination) {
    bc::bitboard goals;
    goals.set(destination, true);
    return move_towards_goals(goals);
}

// ── Shopping ──────────────────────────────────────────────────────────────────
void Bot::buy_items() {
    auto& me = bc::self();
    using it = bc::item_type;
    using ct = bc::champion_type;
    // Build copied from fish (2000 Elo): power emblem on the main stat (power counts as SIX shards),
    // one durability-health emblem (-10% damage from everything, +5 health shards), no jungle.
    // Ryth/Ren/Cassi open with a bruiser-health emblem (Ryth turns bonus health into strength).
#if F_BUYFUEL
    {
        static const bc::bitboard home = bc::map::spawn_region(bc::team::ally);
        bool shop = my_type == ct::tavi;
        try { shop = shop || !me.is_alive() || home.is_set(me.position()); } catch (...) { shop = true; }
        if (!shop) {
            try { if (me.can_buy(bc::consumable_type::altar_lock)) me.buy(bc::consumable_type::altar_lock); } catch (...) {}
            return;
        }
    }
#endif
    std::vector<std::pair<it, it>> plan;
    it forever = it::power_shard_of_strength;
#if F_ITEMS == 4
    // v14 (patch week 2): alb's builds (identical in all 40 games). Every champion opens with a TREASURE emblem (+20% gold;
    // health for bruisers: +500 health at ~round 130), then jungle on the damage stat, then health emblems. At round 400
    // alb's team had +2500 max health over ours (we bought jungle/durability on strength/focus: no health at all) and
    // our champions died 1v1 and 2v1 (706 deaths to champions vs 108).
    //   melee strength (Ryth, Varg, Issac, Vendetta, Marcella): treasure hp > jungle str > bruiser hp > durability hp > power str
    //   Heart of Ruin: treasure hp > jungle focus > bruiser hp > durability hp > power focus
    //   Ren:           treasure hp > bruiser hp > jungle focus > durability hp > power focus
    //   casters (Stellar, Prism, Cassi, Tavi, Willow, Vesper): treasure focus/str > power > durability hp > power forever
    {
        const bool caster = my_type == ct::stellar || my_type == ct::prism || my_type == ct::cassi ||
                            my_type == ct::tavi || my_type == ct::willow;
        if (my_type == ct::heart_of_ruin) {
#if F_HFOC
            plan = {{it::treasure_shard_of_focus, it::treasure_emblem_of_focus}, {it::power_shard_of_focus, it::power_emblem_of_focus},
                    {it::jungle_shard_of_focus, it::jungle_emblem_of_focus}, {it::durability_shard_of_health, it::durability_emblem_of_health}};
#else
            plan = {{it::treasure_shard_of_health, it::treasure_emblem_of_health}, {it::jungle_shard_of_focus, it::jungle_emblem_of_focus},
                    {it::bruiser_shard_of_health, it::bruiser_emblem_of_health}, {it::durability_shard_of_health, it::durability_emblem_of_health}};
#endif
            forever = it::power_shard_of_focus;
        } else if (my_type == ct::ren) {
            plan = {{it::treasure_shard_of_health, it::treasure_emblem_of_health}, {it::bruiser_shard_of_health, it::bruiser_emblem_of_health},
                    {it::jungle_shard_of_focus, it::jungle_emblem_of_focus}, {it::durability_shard_of_health, it::durability_emblem_of_health}};
            forever = it::power_shard_of_focus;
        } else if (caster) {
            plan = {{it::treasure_shard_of_focus, it::treasure_emblem_of_focus}, {it::power_shard_of_focus, it::power_emblem_of_focus},
                    {it::durability_shard_of_health, it::durability_emblem_of_health}};
            forever = it::power_shard_of_focus;
        } else if (my_type == ct::vesper_vale) {
            plan = {{it::treasure_shard_of_strength, it::treasure_emblem_of_strength}, {it::power_shard_of_strength, it::power_emblem_of_strength},
                    {it::durability_shard_of_health, it::durability_emblem_of_health}};
        } else {
            plan = {{it::treasure_shard_of_health, it::treasure_emblem_of_health}, {it::jungle_shard_of_strength, it::jungle_emblem_of_strength},
                    {it::bruiser_shard_of_health, it::bruiser_emblem_of_health}, {it::durability_shard_of_health, it::durability_emblem_of_health}};
        }
    }
#if F_SWAPJ || F_NOTREAS
    // v14 tests (H5): swap the jungle emblem (-30% camp damage) for monster (+10% camp damage, 1) or home (recall 3 turns, 2),
    // or drop the opening treasure emblem (F_NOTREAS).
    {
        std::vector<std::pair<it, it>> p2;
        for (const auto& [sh, em] : plan) {
            const bool tre = em == it::treasure_emblem_of_health || em == it::treasure_emblem_of_focus || em == it::treasure_emblem_of_strength;
            if (F_NOTREAS && tre) continue;
            std::pair<it, it> q{sh, em};
#if F_SWAPJ == 1
            if (em == it::jungle_emblem_of_strength) q = {it::monster_shard_of_strength, it::monster_emblem_of_strength};
            if (em == it::jungle_emblem_of_focus) q = {it::monster_shard_of_focus, it::monster_emblem_of_focus};
            if (em == it::jungle_emblem_of_health) q = {it::monster_shard_of_health, it::monster_emblem_of_health};
#elif F_SWAPJ == 2
            if (em == it::jungle_emblem_of_strength) q = {it::home_shard_of_strength, it::home_emblem_of_strength};
            if (em == it::jungle_emblem_of_focus) q = {it::home_shard_of_focus, it::home_emblem_of_focus};
            if (em == it::jungle_emblem_of_health) q = {it::home_shard_of_health, it::home_emblem_of_health};
#endif
            p2.push_back(q);
        }
        plan = p2;
    }
#endif
#elif F_ITEMS
    // v9 (mite, 2nd on the ladder): every emblem grows the main stat and the first two also bring the
    // jungle (-30% from camps) and durability (-10% from everything) passives:
    //   jungle(main) -> durability(main) -> bruiser health -> power(main) forever.
    // On monolith-only gold maps (contest) a treasure emblem (+20% gold) comes first.
    // Measured vs v8 in 17 games: their late basic attacks hit 1.5-3.4x harder and they took a third of
    // our camp damage per gem.
    bool focus_main = my_type == ct::stellar || my_type == ct::prism || my_type == ct::cassi ||
                      my_type == ct::tavi || my_type == ct::willow;
    if (my_type == ct::ren) focus_main = !F_REN_STR;
    if (focus_main) {
        plan = {{it::jungle_shard_of_focus, it::jungle_emblem_of_focus},
                {it::durability_shard_of_focus, it::durability_emblem_of_focus},
                {it::bruiser_shard_of_health, it::bruiser_emblem_of_health}};
        forever = it::power_shard_of_focus;
        if (F_ITEMS == 2) plan.insert(plan.begin(), {it::power_shard_of_focus, it::power_emblem_of_focus});
        if (F_ITEMS == 3) plan.insert(plan.begin() + 1, {it::power_shard_of_focus, it::power_emblem_of_focus});
        if ((gold_mode_ && !has_big_packs_) || F_TREASURE) plan.insert(plan.begin(), {it::treasure_shard_of_focus, it::treasure_emblem_of_focus});
    } else {
        plan = {{it::jungle_shard_of_strength, it::jungle_emblem_of_strength},
                {it::durability_shard_of_strength, it::durability_emblem_of_strength},
                {it::bruiser_shard_of_health, it::bruiser_emblem_of_health}};
        forever = it::power_shard_of_strength;
        if (F_ITEMS == 2) plan.insert(plan.begin(), {it::power_shard_of_strength, it::power_emblem_of_strength});
        if (F_ITEMS == 3) plan.insert(plan.begin() + 1, {it::power_shard_of_strength, it::power_emblem_of_strength});
        if ((gold_mode_ && !has_big_packs_) || F_TREASURE) plan.insert(plan.begin(), {it::treasure_shard_of_strength, it::treasure_emblem_of_strength});
    }
#else
    if (my_type == ct::ryth) {
        plan = {{it::bruiser_shard_of_health, it::bruiser_emblem_of_health}, {it::jungle_shard_of_health, it::jungle_emblem_of_health}};
    } else if (my_type == ct::ren) {
        plan = {{it::power_shard_of_focus, it::power_emblem_of_focus}, {it::jungle_shard_of_health, it::jungle_emblem_of_health}};
        forever = it::power_shard_of_focus;
    } else if (my_type == ct::cassi) {
        plan = {{it::bruiser_shard_of_health, it::bruiser_emblem_of_health}, {it::durability_shard_of_focus, it::durability_emblem_of_focus}};
        forever = it::power_shard_of_focus;
    } else if (my_type == ct::stellar || my_type == ct::prism || my_type == ct::willow) {
        plan = {{it::power_shard_of_focus, it::power_emblem_of_focus}, {it::jungle_shard_of_health, it::jungle_emblem_of_health}};
        forever = it::power_shard_of_focus;
    } else {  // varg, issac, vendetta, vesper, marcella, tavi
        plan = {{it::power_shard_of_strength, it::power_emblem_of_strength}, {it::jungle_shard_of_health, it::jungle_emblem_of_health}};
    }
#endif
#if F_COLL
    {
        const bool foc = forever == it::power_shard_of_focus;
        const std::pair<it, it> col = foc ? std::pair<it, it>{it::collectors_shard_of_focus, it::collectors_emblem_of_focus}
                                          : std::pair<it, it>{it::collectors_shard_of_strength, it::collectors_emblem_of_strength};
#if F_COLL == 1
        plan.push_back(col);
#else
        for (auto& pe : plan)
            if (pe.second == it::treasure_emblem_of_health || pe.second == it::treasure_emblem_of_focus || pe.second == it::treasure_emblem_of_strength) pe = col;
#endif
    }
#endif
#if F_OPENEM
    // v25 (F_OPENEM): the treasure emblem lost half its passive (20% -> 10% gold). Same stats, other passive.
    {
        static int prosp_ok = -1;   // static map fact: do gem clusters hold >= 25% of the camp gems?
        if (prosp_ok < 0) {
            prosp_ok = 0;
            try {
                float cl = 0.f, tot = 0.f;
                for (const auto& g : bc::map::camp_groups()) {
                    bool mono = false; int ngc = 0;
                    for (const auto& c : g.camps()) { if (c.is_monolith()) mono = true; if (c.is_gem_cluster()) ++ngc; }
                    if (mono) continue;
                    const float r = 1.0f / static_cast<float>(std::max(1, g.max_respawn_timer() + 5));
                    tot += static_cast<float>(g.gem_value()) * r;
                    cl += std::min(static_cast<float>(g.gem_value()), 7.0f * static_cast<float>(ngc)) * r;   // 7 gems per gem cluster
                }
                prosp_ok = tot > 0.f && cl >= 0.25f * tot ? 1 : 0;
            } catch (...) {}
        }
        auto swap_em = [](it em, int kind) -> std::pair<it, it> {
            bc::item_stat st = bc::item_stat::health;
            if (em == it::treasure_emblem_of_strength) st = bc::item_stat::strength;
            if (em == it::treasure_emblem_of_focus) st = bc::item_stat::focus;
            const auto fam = kind == 1 ? bc::item_family::capture : bc::item_family::prospector;
            return {bc::get_item_enum(fam, st, true), bc::get_item_enum(fam, st, false)};
        };
        std::vector<std::pair<it, it>> p2;
        for (const auto& [sh, em] : plan) {
            const bool tre = em == it::treasure_emblem_of_health || em == it::treasure_emblem_of_focus || em == it::treasure_emblem_of_strength;
            if (!tre) { p2.push_back({sh, em}); continue; }
#if F_OPENEM == 1
            p2.push_back(swap_em(em, 1));
#elif F_OPENEM == 2
            p2.push_back(swap_em(em, 2));
#elif F_OPENEM == 4
            p2.push_back(swap_em(em, prosp_ok ? 2 : 1));
#elif F_OPENEM == 5
            p2.push_back({sh, em});
            p2.push_back(swap_em(em, 1));
#elif F_OPENEM == 6
            p2.push_back(swap_em(em, 1));
            if (prosp_ok) p2.push_back(swap_em(em, 2));
#endif
        }
        plan = p2;
    }
#endif
    for (int guard = 0; guard < 30; ++guard) {
        it shard = forever;
#if F_BRUISERFOREVER
        if (shard == it::power_shard_of_strength) shard = it::bruiser_shard_of_strength;
        if (shard == it::power_shard_of_focus) shard = it::bruiser_shard_of_focus;
#endif
#if F_GREED
        if (shard == it::power_shard_of_strength || shard == it::bruiser_shard_of_strength) shard = it::greed_shard_of_strength;
        if (shard == it::power_shard_of_focus || shard == it::bruiser_shard_of_focus) shard = it::greed_shard_of_focus;
#endif
        try {
            const auto counts = me.item_count();
            for (const auto& [sh, em] : plan)
                if (counts[em] == 0) { shard = sh; break; }
            if (!me.can_buy(shard, 1)) break;
            me.buy(shard, 1);
        } catch (...) { break; }
    }
    try {
        if (me.can_buy(bc::consumable_type::altar_lock)) me.buy(bc::consumable_type::altar_lock);
    } catch (...) {}
}

// ── Warding ───────────────────────────────────────────────────────────────────
void Bot::manage_ward() {
    auto& me = bc::self();
    if (me.ward_cooldown() != 0) return;

    auto existing = me.ward_positions();
    if (!existing.empty() && dist(me.position(), existing[0]) <= 5) return;

    auto placement = me.ward_placement_tiles();

    // Prefer bushes near altars
    for (const auto& altar : altar_tiles) {
        auto altar_bushes = placement & disc(altar, 3) & bc::map::bushes() & ~bc::map::walls();
        if (!altar_bushes.is_empty()) {
            try {
                if (me.place_ward(altar_bushes.positions()[0])) return;
            } catch (...) {}
        }
    }

    // Prefer any bushes
    auto bushes = placement & bc::map::bushes() & ~bc::map::walls();
    if (!bushes.is_empty()) {
        try {
            if (me.place_ward(bushes.positions()[0])) return;
        } catch (...) {}
    }

    // Otherwise toward enemy spawn
    auto enemy_spawns = bc::map::spawn_region(bc::team::enemy).positions();
    if (!enemy_spawns.empty()) {
        bc::vec2 enemy_spawn = enemy_spawns[0];
        bc::vec2 best_tile = me.position();
        int best_dist = dist(me.position(), enemy_spawn);
        for (const auto& t : placement.positions()) {
            if (bc::map::walls().is_set(t) || bc::map::holes().is_set(t)) continue;
            int d = dist(t, enemy_spawn);
            if (d < best_dist) {
                best_dist = d;
                best_tile = t;
            }
        }
        if (best_tile != me.position()) {
            try { me.place_ward(best_tile); } catch (...) {}
        }
    }
}

// ── Defensive Recovery ────────────────────────────────────────────────────────
bool Bot::try_defensive_recovery(const std::vector<bc::champion>& enemies) {
    auto& me = bc::self();
    const auto my_pos = me.position();
    if (bc::map::spawn_region(bc::team::ally).is_set(my_pos)) return false;

    const float hp_ratio = me.health() / std::max(1.0f, me.max_health());
    bool low_hp = (hp_ratio < 0.40f);
#if F_HORLOW
    // v14 test (H3): Heart of Ruin deals up to +50% damage at low health; leave fights later (only while enemies are close)
    if (my_type == bc::champion_type::heart_of_ruin && !enemies.empty()) low_hp = hp_ratio < static_cast<float>(F_HORLOW) / 100.f;
#endif
#if F_CI
    if ((my_type == bc::champion_type::cassi || my_type == bc::champion_type::issac) && hp_ratio < 0.50f) low_hp = true;
#endif
    if (!low_hp) {
        // Camp damage aimed at us: awake monsters in range with nobody closer (they hit the nearest champion).
        float incoming = 0.f;
        int exit_steps = 1;   // v13 (F_CAMPRET): rounds of walking before we are out of the farthest hitter's reach
        try {
            std::vector<bc::vec2> epos;
            for (const auto& e : enemies) epos.push_back(e.position());
            for (const auto& q : cs_) {
                if (!q.awake || q.hp <= 0 || q.range <= 0) continue;
                const int dme = dist(my_pos, q.pos);
                if (dme > q.range) continue;
                bool other = false;
                for (const auto& a : as_)
                    if (!a.me && a.hp > 0 && dist(a.pos, q.pos) < dme) { other = true; break; }
                if (!other)
                    for (const auto& ep : epos)
                        if (dist(ep, q.pos) < dme) { other = true; break; }
                if (!other) {
#if F_CAMPRET2
                    // v14: monsters hit the NEAREST champion. Stepping back hands the monster to a teammate as soon as one
                    // is nearer, so the walk out costs only that many hits, not the full walk out of reach (monolith
                    // range 5: every champion left at 2400+ health, nobody ever tanked; alb rotates tanks and kills it).
                    int steps = q.range + 1 - dme;
                    for (const auto& a : as_)
                        if (!a.me && a.hp > 300.f) steps = std::min(steps, std::max(1, dist(a.pos, q.pos) - dme + 1));
                    incoming += q.str * camp_mult_;
                    exit_steps = std::max(exit_steps, steps);
#else
                    incoming += q.str;
                    exit_steps = std::max(exit_steps, q.range + 1 - dme);
#endif
                }
            }
        } catch (...) {}
#if F_CAMPRET
        // v13: v12 left at 2.5x the damage per round, but from next to a monster it takes 3 rounds to get out of
        // range 3: 49 of our 57 deaths to camps vs inter came while walking away (n14: Ren at 360 next to two elks).
        // A camp kill also destroys the bag. Leave while the walk out still fits in our health; C&I count double.
        {
            float margin = 40.f;
            if (my_type == bc::champion_type::cassi || my_type == bc::champion_type::issac) margin = 120.f;
            const int now_c = static_cast<int>(cur_round());
            if (incoming > 0.f && me.health() < incoming * static_cast<float>(exit_steps + 1) + margin) {
                low_hp = true;
                camp_flee_until_ = now_c + 10;
            }
            // sticky: one step out the threshold drops (fewer monsters in reach) and the farm step walked straight back
            // in (gen22: Ryth stepped in and out of a 4-elk pack for 40 rounds). Keep leaving, then recall.
            if (now_c < camp_flee_until_) low_hp = true;
        }
#else
        if (incoming > 0.f && me.health() < 2.5f * incoming + 40.f) low_hp = true;
#endif
    }
    if (!low_hp) return false;
    if (pinned(enemies)) return false;
#if F_RETHIT
    retreating_ = true;
#endif

    // Check immediate enemy champion threat
    bool enemy_near = false;
    for (const auto& e : enemies) {
        if (dist(my_pos, e.position()) <= 5) {
            enemy_near = true;
            break;
        }
    }

    // Check if an awake monster is adjacent or attacking us
    bool awake_monster_near = false;
    try {
        for (const auto& q : cs_) {
            if (q.awake && q.hp > 0 && q.range > 0 && dist(my_pos, q.pos) <= q.range + 1) {
                awake_monster_near = true;
                break;
            }
        }
    } catch (...) {}

    // Safe to channel recall ONLY if no enemy champion and no awake camp adjacent
    if (!enemy_near && !awake_monster_near) {
        try {
            if (static_cast<int>(cur_round()) - last_hit_round_ <= 2) throw 0; me.recall();
            release_claim();
            current_target_camp = -1;
            return true;
        } catch (...) {}
    }

#if F_RETHIT
    if (enemy_near) free_hit(enemies, true);
#endif
#if F_CAMPRET
    // v13: only monsters threaten us: walk to the nearest tile outside every awake monster's reach (+1, so the recall
    // can start next turn) instead of towards spawn, which can keep us in range for several rounds.
    if (awake_monster_near && !enemy_near) {
        try {
            struct Mo { bc::vec2 p; int r; };
            std::vector<Mo> mons;
            for (const auto& q : cs_)
                if (q.awake && q.hp > 0 && q.range > 0 && dist(my_pos, q.pos) <= 8) mons.push_back({q.pos, q.range});
            const auto blocked = get_blocked_mask(my_pos);
            const LocalMask lblocked(blocked);
            bc::bitboard goal;
            const int mw = bc::map::width(), mh = bc::map::height();
            for (int dx = -6; dx <= 6; ++dx) for (int dy = -6; dy <= 6; ++dy) {
                const bc::vec2 t{my_pos.x + dx, my_pos.y + dy};
                if (t.x < 0 || t.y < 0 || t.x >= mw || t.y >= mh || lblocked.get(t)) continue;
                bool ok = true;
                for (const auto& m : mons) if (dist(t, m.p) <= m.r + 1) { ok = false; break; }
                if (ok) goal.set(t, true);
            }
            if (!goal.is_empty() && move_towards_goals(goal, 10)) return true;
        } catch (...) {}
    }
#endif
    // Threatened: use dash away towards ally spawn
    if (me.can_cast() && !ally_spawn_tiles.empty()) {
        for (const auto& ab : me.abilities()) {
            if (ab.is_dash() && ab.is_ready()) {
                bc::vec2 spawn_target = ally_spawn_tiles[0];
                auto blocked = get_blocked_mask(my_pos);
                bc::vec2 best_dash = my_pos;
                int best_d = dist(my_pos, spawn_target);
                for (bc::vec2 t : disc(my_pos, 3).positions()) {
                    if (t == my_pos || blocked.is_set(t)) continue;
                    int d = dist(t, spawn_target);
                    if (d < best_d) {
                        best_d = d;
                        best_dash = t;
                    }
                }
                if (best_dash != my_pos) {
                    try {
                        if (ab.use(best_dash)) return true;
                    } catch (...) {}
                }
                break;
            }
        }
    }

    // Move towards ally spawn
    if (!ally_spawn_tiles.empty()) {
        return move_towards_goals(bc::map::spawn_region(bc::team::ally));
    }
    return false;
}

// ── Ally Support (Heal) ───────────────────────────────────────────────────────
bool Bot::try_ally_support() {
    auto& me = bc::self();
    if (!me.can_cast()) return false;

    for (const auto& ab : me.abilities()) {
        if (ab.is_heal() && ab.is_ready()) {
            const bc::champion* best_heal = nullptr;
            float max_missing = 0.0f;
            for (const auto& ally : vis_champs(bc::team::ally)) {
                if (ally == me) continue;
                if (dist(me.position(), ally.position()) > 4) continue;
                float missing = ally.max_health() - ally.health();
                if (missing > 80.0f && missing > max_missing) {
                    max_missing = missing;
                    best_heal = &ally;
                }
            }
            if (best_heal != nullptr) {
                try {
                    if (ab.use(*best_heal)) return true;
                } catch (...) {}
            }
        }
    }
    return false;
}

// ── Combat & Tribute Interruption ─────────────────────────────────────────────
bool Bot::try_interrupt_or_combat(const std::vector<bc::champion>& enemies) {
    auto& me = bc::self();
    if (enemies.empty()) return false;
    const auto my_at = me.attack_tiles();   // v13 (F_FUEL): one engine query instead of one per enemy and loop

#if F_CONTEST
    if (contest_map_) {
        for (const auto& e : enemies) {
            int eg = 0;
            try { eg = static_cast<int>(e.gem_count()); } catch (...) {}
            if (eg >= 60) { update_enemy_ping(e.position()); break; }
        }
    }
#else
    update_enemy_ping(enemies[0].position());
#endif

    // Count who is close. Lone champions were dying to 2-3 enemies.
    int allies_near = 1, enemies_near = 0;
    for (const auto& a : vis_allies_)
        if (!(a == me) && a.health() > 0 && dist(me.position(), a.position()) <= 5) ++allies_near;
    for (const auto& e : enemies)
        if (dist(me.position(), e.position()) <= 5) ++enemies_near;
    bool killable_now = false;
    for (const auto& e : enemies)
        if (my_at.is_set(e.position()) && e.health() <= me.strength() * 1.5f) killable_now = true;
    // Fight evaluation (Lanchester square law): side strength = total health x total damage per turn, where
    // spells add about Focus/4 per turn (2 x Focus every 8 turns). Head count alone sent half-dead champions
    // into fights with full-health enemies (vs fish: dead 24% of the game, mostly from 80%+ health in 10 rounds).
    auto dpt = [](const bc::champion& c) { float f = 0.f; try { f = c.focus(); } catch (...) {} return std::max(1.0f, c.strength()) + 0.25f * f; };
    float a_hp = me.health(), a_dp = dpt(me), e_hp = 0.f, e_dp = 0.f;
    for (const auto& a : vis_allies_) {
        if (a == me || a.health() <= 0 || dist(me.position(), a.position()) > 5) continue;
        a_hp += a.health(); a_dp += dpt(a);
    }
    for (const auto& e : enemies) {
        if (dist(me.position(), e.position()) > 7) continue;
        e_hp += e.health(); e_dp += dpt(e);
    }
#if F_BURSTADV
    // v12: the fight estimate used the AVERAGE spell damage (focus/4 a turn). Fights are decided by who has spells
    // READY: nyx's Cassi hit our Stellar for 440 from range 4 while our Stellar's spells were on cooldown, and the
    // estimate said 0.82 (not losing) as she walked on (swirl r191-197). Ready bursts count over a 4-round fight.
    {
        float ab = ready_burst(me), eb = 0.f;
        for (const auto& a : vis_allies_)
            if (!(a == me) && a.health() > 0 && dist(me.position(), a.position()) <= 5) ab += ready_burst(a);
        for (const auto& e : enemies)
            if (dist(me.position(), e.position()) <= 7) eb += ready_burst(e);
        a_dp += ab / 4.0f; e_dp += eb / 4.0f;
    }
#endif
    const float adv = (a_hp * a_dp) / std::max(1.0f, e_hp * e_dp);
    float need = me.gem_count() >= 30 ? 1.3f : 0.8f;
#if F_CI
    // Cassi & Issac die together: one lost fight costs two champions for 60 rounds (v8 vs mite: 36 pair deaths,
    // 72 of our 117 champion deaths). Fight them more carefully.
    if (my_type == bc::champion_type::cassi || my_type == bc::champion_type::issac) need *= 1.35f;
#endif
    const bool losing = e_hp > 0.f && adv < need;
    fight_adv_ = adv;
    if (losing) flee_until_ = static_cast<int>(cur_round()) + 6;
#if F_SPELLFIRST
    {
        bool fire = true;
#if F_SPELLGATE
        // v11: spells-first started 53 (team A) and 55 (team B) fights against mite, of which we lost 21 and 30 and
        // won 5 and 8: lone pokes at full-health enemies next to their team. Fire first only when backed, when
        // already under fire, or at a weak / channelling target.
        int al5 = 1, en5 = 0;
        for (const auto& a : vis_allies_)
            if (!(a == me) && a.health() > 0 && dist(me.position(), a.position()) <= 5) ++al5;
        bool weak = false;
        for (const auto& e : enemies) {
            if (dist(me.position(), e.position()) <= 5) ++en5;
            if (dist(me.position(), e.position()) <= 6 &&
                (e.is_submitting_gems() || e.is_recalling() || e.health() < 0.35f * e.max_health())) weak = true;
        }
        const bool under_fire = static_cast<int>(cur_round()) - last_hit_round_ <= 1;
        fire = weak || killable_now || under_fire || (F_SPELLGATE == 1 && al5 >= en5 && adv >= 1.0f);
        // F_SPELLGATE 3: only skip the opening poke when we are about to run (losing). When we are going to fight anyway,
        // cast_at_champions keeps its better aim (area spells at the best cluster, single-target at the weakest enemy);
        // with mode 2 those turns fell through to the closest-enemy casts further down.
        if (F_SPELLGATE == 3) fire = fire || !(losing || (enemies_near > allies_near && adv < 1.5f));
        // F_SPELLGATE 2: never open a fight with a poke. Outside contest, 56 of the 59 fights we opened against mite
        // had at least as many of ours as theirs within 5, and we still lost 22 and won 8.
        (void)al5; (void)en5;
#endif
        if (fire) cast_at_champions(enemies);
    }
#endif
    bool chased_fight = false;
#if F_NOFREEHIT
    // v12: 31% of our deaths to mite came after 2+ rounds of walking away from a melee champion that hit us every round
    // (same speed: it keeps hitting), and 62% of our victims never hit back (mite's: 15%). In chase episodes we ran from,
    // 20 of 29 ended in our death within 10 rounds; when we hit back, 3 of 8. Elkring r99-107: our Ren at 900 health ran
    // from a lone Varg at 784 and took 80 a round to his death. Once running has failed for two rounds and the chaser is
    // in our reach, hit back instead.
    if (chase_cnt_ >= 2) {
        for (const auto& e : enemies)
            if (my_at.is_set(e.position()) && dist(me.position(), e.position()) <= 2) { chased_fight = true; break; }
    }
#endif
    if ((losing || (enemies_near > allies_near && adv < 1.5f)) && !killable_now && !pinned(enemies) && !chased_fight) {
        // Outnumbered: fall back towards the nearest ally that is not in trouble, else home.
#if F_RETHIT
        retreating_ = true;
        free_hit(enemies, true);
#endif
        const bc::champion* best = nullptr;
        int best_d = 999;
        for (const auto& a : vis_allies_) {
            if (a == me) continue;
            int enemy_d = 999;
            for (const auto& e : enemies) enemy_d = std::min(enemy_d, dist(a.position(), e.position()));
            if (enemy_d <= 2) continue;
            int d = dist(me.position(), a.position());
            if (d < best_d) { best_d = d; best = &a; }
        }
        if (best && best_d > 2 && move_towards_goals(disc(best->position(), 1))) return true;
        if ((!best || losing) && move_towards_goals(bc::map::spawn_region(bc::team::ally))) return true;
    }

    // 1. Check for channeling enemy to interrupt (stun/CC or kill)
    const bc::champion* channeling_enemy = nullptr;
    for (const auto& e : enemies) {
        if (e.is_submitting_gems() || e.is_recalling()) {
            channeling_enemy = &e;
            break;
        }
    }

#if F_LOCKDENY
    // v14 test (H4): an altar lock placed within 2 of an altar cancels every enemy tribute channel there and blocks the
    // restart until it takes 5 hits. In the 40 alb games one of our champions was within 5 of the altar during 63 alb
    // channels of 40+ gems (9,332 gems), and we only ever placed locks on our own altar.
    if (channeling_enemy != nullptr) {
        bool submitting = false;
        try { submitting = channeling_enemy->is_submitting_gems() && channeling_enemy->gem_count() >= F_LOCKDENY; } catch (...) {}
        int have = 0;
        try { have = static_cast<int>(me.consumables()[bc::consumable_type::altar_lock].count()); } catch (...) {}
        if (submitting && have > 0) {
            const auto ep = channeling_enemy->position();
            for (std::size_t k = 0; k < altar_tiles.size(); ++k) {
                const auto a = altar_tiles[k];
                if (dist(a, ep) > 1) continue;
                bool locked = true;
                try { locked = bc::vision::has_altar_lock(a); } catch (...) {}
                if (locked) break;
                if (dist(me.position(), a) > 2 && dist(me.position(), a) <= 6 && !losing) {
                    bc::bitboard ring = disc(a, 2);
                    move_towards_goals(ring, 8);
                }
                if (dist(me.position(), a) <= 2) {
                    try { if (me.consumables()[bc::consumable_type::altar_lock].use(a)) { update_enemy_ping(a); } } catch (...) {}
                }
                break;
            }
        }
    }
#endif
    if (channeling_enemy != nullptr && me.can_cast()) {
        for (const auto& ab : me.abilities()) {
            if ((ab.is_cc() || ab.is_damage()) && ab.is_ready()) {
                if (ab.can_target_enemies()) {
                    try { if (ab.use(*channeling_enemy)) return true; } catch (...) {}
                } else if (ab.can_target_ground()) {
                    try { if (ab.use(channeling_enemy->position())) return true; } catch (...) {}
                }
            }
        }
    }

    // 2. Target selection for enemies in attack range
    const bc::champion* target_in_range = nullptr;
    float best_score = -1e9f;

    for (const auto& e : enemies) {
        if (!my_at.is_set(e.position())) continue;
        float score = 0.0f;
        if (e.health() <= me.strength()) score += 10000.0f;
#if F_TGT
        // v13: v12 scored the % of health missing, so a hurt tank outranked a full-health caster with half its health
        // (30% of our champion damage went into inter's Ren, who also reflects 0.2 x focus per hit). Inter hit the
        // lowest-health enemy in reach 54% of the time (us 39%) and got 10.4 kills per 10k damage (us 5.2).
        {
            using ct = bc::champion_type;
            ct et = ct::ryth;
            try { et = e.champion_name(); } catch (...) {}
            score += 3000.0f * std::max(0.0f, 1.0f - e.health() / 2500.0f);
            if (et == ct::cassi || et == ct::issac) score += 400.0f;     // one kill takes both halves
            if (et == ct::stellar || et == ct::prism || et == ct::cassi || et == ct::tavi) score += 250.0f;
            if (et == ct::ren) score -= 300.0f;                           // retaliation on every hit
        }
#else
        score += (1.0f - e.health() / std::max(1.0f, e.max_health())) * 500.0f;
#endif
        if (e.is_submitting_gems()) score += 2000.0f;
        try { score += static_cast<float>(e.gem_count()) * 15.0f; } catch (...) {}  // a kill steals their bag
        score -= dist(me.position(), e.position()) * 10.0f;
        if (score > best_score) {
            best_score = score;
            target_in_range = &e;
        }
    }

    if (target_in_range != nullptr) {
#if F_HORDASH
        if (my_type == bc::champion_type::heart_of_ruin && me.can_cast()) {
            std::vector<std::pair<bc::vec2, float>> tg;
            for (const auto& e : enemies) {
                float w = 1.f;
                try { if (e.health() < 0.4f * e.max_health() || e.is_submitting_gems() || e.is_recalling()) w += 1.f; } catch (...) {}
                tg.push_back({e.position(), w});
            }
            try_strike_dash(tg, 1.f, target_in_range->position());
        }
#endif
        // Defensive self-shield
        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (ab.is_shield() && ab.is_ready()) {
                    try { ab.use(); } catch (...) {}
                    break;
                }
            }
        }

        bool has_ready_reset = false;
        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (ab.is_attack_reset() && ab.is_ready()) {
                    has_ready_reset = true;
                    break;
                }
            }
        }

        // Offensive spells before basic attack (only if no attack reset ready)
        if (me.can_cast() && !has_ready_reset) {
            for (const auto& ab : me.abilities()) {
                if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash() || ab.is_shield()) continue;
                if (is_exclusive_with_move(ab) && !me.can_move()) continue;
                bool ok = false;
                if (ab.can_target_enemies()) {
                    try { ok = ab.use(*target_in_range); } catch (...) {}
                } else if (ab.can_target_ground()) {
                    try { ok = ab.use(target_in_range->position()); } catch (...) {}
                }
                if (ok) break;
            }
        }

        // Basic attack
        if (me.can_attack()) {
            try {
                me.attack(*target_in_range);
#if F_RESETOK
                second_hit(me, nullptr, target_in_range);
#else
                if (try_cast_attack_reset(me) && me.can_attack()) {
                    if (target_in_range->is_visible() && target_in_range->health() > 0) {
                        me.attack(*target_in_range);
                    }
                }
#endif
            } catch (...) {}
        }

        // Ranged kiting with dash if enemies are too close
        if (is_ranged && me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (ab.is_dash() && ab.is_ready()) {
                    int min_d = 999;
                    for (const auto& e : enemies) min_d = std::min(min_d, dist(me.position(), e.position()));
                    if (min_d <= 2) {
                        auto blocked = get_blocked_mask(me.position());
                        bc::vec2 best_kite = me.position();
                        int max_d = min_d;
                        for (bc::vec2 t : disc(me.position(), 3).positions()) {
                            if (t == me.position() || blocked.is_set(t)) continue;
                            int d = 999;
                            for (const auto& e : enemies) d = std::min(d, dist(t, e.position()));
                            if (d > max_d) { max_d = d; best_kite = t; }
                        }
                        if (best_kite != me.position()) {
                            try { ab.use(best_kite); } catch (...) {}
                        }
                    }
                    break;
                }
            }
        }
        return true;
    }

    // 3. No target in range: approach or engage from distance
    const bc::champion* closest_enemy = nullptr;
    int min_enemy_dist = 999;
    for (const auto& e : enemies) {
        int d = dist(me.position(), e.position());
        if (d < min_enemy_dist) {
            min_enemy_dist = d;
            closest_enemy = &e;
        }
    }
    if (closest_enemy == nullptr) return false;

#if F_HORDASH
    if (my_type == bc::champion_type::heart_of_ruin && me.can_cast() && min_enemy_dist <= 3) {
        std::vector<std::pair<bc::vec2, float>> tg;
        for (const auto& e : enemies) tg.push_back({e.position(), 1.f});
        if (try_strike_dash(tg, 1.f, closest_enemy->position())) {
            try { if (me.can_attack() && dist(me.position(), closest_enemy->position()) <= 1) me.attack(*closest_enemy); } catch (...) {}
            return true;
        }
    }
#endif
    // Melee dash into range
    if (!is_ranged && me.can_cast() && min_enemy_dist <= 3) {
        for (const auto& ab : me.abilities()) {
            if (ab.is_dash() && ab.is_ready()) {
                auto blocked = get_blocked_mask(me.position());
                for (bc::vec2 t : disc(me.position(), 3).positions()) {
                    if (t == me.position() || blocked.is_set(t)) continue;
                    if (dist(t, closest_enemy->position()) <= 1) {
                        try {
                            if (ab.use(t)) {
                                if (me.can_attack() && dist(me.position(), closest_enemy->position()) <= 1) {
                                    me.attack(*closest_enemy);
                                }
                                return true;
                            }
                        } catch (...) {}
                    }
                }
                break;
            }
        }
    }

    // Ranged spells at range <= 5
    if (me.can_cast() && min_enemy_dist <= 5) {
        for (const auto& ab : me.abilities()) {
            if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash() || ab.is_shield()) continue;
            if (is_exclusive_with_move(ab) && !me.can_move()) continue;
            bool ok = false;
            if (ab.can_target_enemies()) {
                try { ok = ab.use(*closest_enemy); } catch (...) {}
            } else if (ab.can_target_ground()) {
                try { ok = ab.use(closest_enemy->position()); } catch (...) {}
            }
            if (ok) return true;
        }
    }

#if F_ASSIST
    // v9: help a teammate in contact. In the mite games our team kept farming 6-7 tiles away while mite's
    // champions converged on whoever was in contact (corners r207-214: Issac died to Stellar + Cassi + Varg
    // next to our Stellar, Cassi and Ryth). Join when the fight around that teammate is at least even.
    if (me.gem_count() < 40 && me.health() >= 0.45f * me.max_health()) {
        const bc::champion* tgt = nullptr;
        int best = 1 << 30;
        for (const auto& e : enemies) {
            if (dist(me.position(), e.position()) > 8) continue;
            bool contact = false;
            for (const auto& a : vis_allies_)
                if (!(a == me) && a.health() > 0 && dist(a.position(), e.position()) <= 3) { contact = true; break; }
            if (!contact) continue;
            float ah = 0.f, ad = 0.f, eh = 0.f, ed = 0.f;
            for (const auto& a : vis_allies_)
                if (a.health() > 0 && dist(a.position(), e.position()) <= 7) { ah += a.health(); ad += dpt(a); }
            if (dist(me.position(), e.position()) > 7) { ah += me.health(); ad += dpt(me); }
            for (const auto& o : enemies)
                if (dist(o.position(), e.position()) <= 7) { eh += o.health(); ed += dpt(o); }
            if ((ah * ad) < F_ASSIST_ADV * std::max(1.0f, eh * ed)) continue;
            const int score = static_cast<int>(e.health()) + 40 * dist(me.position(), e.position());
            if (score < best) { best = score; tgt = &e; }
        }
        if (tgt) {
            const int reach = is_ranged ? 3 : 1;
            if (move_towards_goals(disc(tgt->position(), reach), 10)) {
                if (!is_ranged && me.can_attack() && dist(me.position(), tgt->position()) <= 1) {
                    try { me.attack(*tgt); } catch (...) {}
                }
                return true;
            }
        }
    }
#endif
    // 3. Out of range decisions:
    // If carrying gems (>= 10) AND enemy is far away (min_enemy_dist > 3), disengage to tribute!
    if (me.gem_count() >= 10 && min_enemy_dist > 3) {
        return false;
    }

    // Only chase good fights: not outnumbered, and the target is hurt, carrying gems, or right here.
    {
        bool carrying = false;
        try { carrying = closest_enemy->gem_count() > 0; } catch (...) {}
        bool go = allies_near >= enemies_near && fight_adv_ >= 1.2f &&
                  (closest_enemy->health() < closest_enemy->max_health() * 0.6f || carrying || min_enemy_dist <= 3);
#if F_BAGHUNT
        // v14 test: alb lost 68 carried gems per game to our champions (more than we lost to it: 47) and its only defeat came
        // from two dead carriers (alb11-15A game 02, d185df02: rounds 1245 and 1410, bags 228 and 269). A rich carrier is
        // worth an even fight.
        {
            int bag = 0;
            try { bag = static_cast<int>(closest_enemy->gem_count()); } catch (...) {}
            if (!go && bag >= F_BAGHUNT && allies_near >= enemies_near && fight_adv_ >= 0.9f && min_enemy_dist <= 6 &&
                me.health() >= 0.5f * me.max_health()) go = true;
        }
#endif
#if F_HUNT
        // v14: alb hunts: 601 of our 702 deaths to its champions were in OUR half, mostly 1v1 / 2v1, and every kill is 100
        // gold. A clearly winning local fight (adv >= F_HUNT/10) is taken against any visible enemy within 6.
        if (!go && allies_near >= enemies_near && fight_adv_ >= static_cast<float>(F_HUNT) / 10.0f && min_enemy_dist <= 6 &&
            me.gem_count() < 30 && me.health() >= 0.6f * me.max_health()) go = true;
#endif
#if F_CHASECAP
        if (go && min_enemy_dist > 1) {
            int ds = 1 << 30;
            for (const auto& t : enemy_spawn_tiles_) ds = std::min(ds, dist(closest_enemy->position(), t));
#ifdef F_CHASEHALF
            // v24 (F_CHASEHALF): radius relative to the map: no chase in the enemy's half (target nearer its spawn than ours)
            int dso = 1 << 30;
            for (const auto& t : ally_spawn_tiles) dso = std::min(dso, dist(closest_enemy->position(), t));
            if (ds < dso && closest_enemy->health() > 2.0f * me.strength()) go = false;
#else
            if (ds <= F_CHASECAP && closest_enemy->health() > 2.0f * me.strength()) go = false;
#endif
        }
#endif
        if (!go) return false;
    }

    // Approach enemy to attack reach
    int reach = is_ranged ? 3 : 1;
    if (move_towards_goals(disc(closest_enemy->position(), reach))) {
        if (!is_ranged && me.can_attack() && dist(me.position(), closest_enemy->position()) <= 1) {
            try {
#if F_RESETOK
                me.attack(*closest_enemy);
                second_hit(me, nullptr, closest_enemy);
#else
                me.attack(*closest_enemy);
                if (try_cast_attack_reset(me) && me.can_attack()) {
                    me.attack(*closest_enemy);
                }
#endif
            } catch (...) {}
        }
        return true;
    }

    return false;
}

// ── Camp Group Capture (standing on spawn tile for 5 turns) ───────────────────
bool Bot::try_camp_capture() {
    auto& me = bc::self();
    for (int i = 0; i < static_cast<int>(groups_.size()); ++i) {
        if (gstate_[i] != 2) continue;  // only groups whose reward is waiting
        const int now_k = static_cast<int>(cur_round());
        if (now_k < contest_until_[i]) continue;
        // If we are already on a spawn tile, stay put to capture!
        if (tiles_[i].is_set(me.position())) {
            // One capturer per reward: the teammate with more gems (tie: lower slot) keeps it, the other goes on
            // to the next camp. Split rewards meant several small bags, each walked to the altar separately.
            {
                bool enemy_close = false;
                for (const auto& e : vis_champs(bc::team::enemy))
                    if (e.is_visible() && e.is_alive() && dist(me.position(), e.position()) <= 7) { enemy_close = true; break; }
                bool yield_it = false;
                if (!enemy_close) {
                    const int mine = static_cast<int>(me.gem_count());
                    for (int k = 0; k < static_cast<int>(allies_.size()) && !yield_it; ++k) {
                        if (k == my_slot) continue;
                        for (const auto& a : vis_allies_) {
                            if (a == me || !(a == allies_[k]) || a.health() <= 0 || !tiles_[i].is_set(a.position())) continue;
                            int ag = 0;
                            try { ag = static_cast<int>(a.gem_count()); } catch (...) {}
#if F_CAPCARRY
                            {
                                int pa = 0;
                                try { pa = carry_prio(a.champion_name()); } catch (...) {}
                                const int pm = carry_prio(my_type);
                                if (pa != pm) { if (pa > pm) yield_it = true; continue; }
                            }
#endif
                            if (ag > mine || (ag == mine && k < my_slot)) yield_it = true;
                        }
                    }
                }
#if F_SPLITBIG
                // v14: a 200-gem monolith bag takes 20 turns to tribute; on contest every one of our 200-gem carriers was
                // killed at the altar and the bag went to the enemy. Big rewards are shared by everyone on the tiles.
                if (gemv_[i] >= F_SPLITBIG) yield_it = false;
#endif
                if (yield_it) {
                    contest_until_[i] = now_k + 10;
                    if (current_target_camp == i) { current_target_camp = -1; release_claim(); }
                    cap_group_ = -1;
                    continue;
                }
            }
            // A capture takes 5 rounds. Still here after 12? Someone (maybe hidden in a bush) contests it:
            // stop standing there (rushbait: 70 rounds frozen on a capture tile with 22 gems).
            if (cap_group_ != i || now_k - cap_last_ > 2) { cap_group_ = i; cap_since_ = now_k; }
            cap_last_ = now_k;
            if (now_k - cap_since_ > 12) { contest_until_[i] = now_k + 25; cap_group_ = -1; continue; }
#if F_CAPST
            {   // contested with nobody in sight (an enemy hidden in a bush on the region): give up after 2 rounds
                if (capst_[i] == 2) ++capcont_; else capcont_ = 0;
                bool seen_enemy = false;
                for (const auto& e : vis_champs(bc::team::enemy)) if (e.is_visible() && e.is_alive()) { seen_enemy = true; break; }
                if (capcont_ >= 2 && !seen_enemy) { capcont_ = 0; contest_until_[i] = now_k + 25; cap_group_ = -1; continue; }
            }
#endif
            respawn_until_round[i] = cur_round() + maxresp_[i];
            // Recall while capturing: the channel overlaps the capture. Started the round after we stepped on,
            // the reward lands at the capture phase before the recall completes, and we arrive home with the
            // bag (the altar is closer from spawn), the gold to shop and full health.
            if (now_k - cap_since_ == 1 && recall_safe()) {
                int sharers = 1;
                for (const auto& a : vis_allies_)
                    if (!(a == me) && a.health() > 0 && tiles_[i].is_set(a.position())) ++sharers;
                const int bag = static_cast<int>(me.gem_count()) + static_cast<int>(gemv_[i]) / sharers;
                const int gold_after = static_cast<int>(me.gold_count()) + static_cast<int>(goldv_[i]) / sharers;
                const float hp_r = me.health() / std::max(1.0f, me.max_health());
                bool go = false;
                if (bag >= 30 && recall_bank_better()) go = true;           // bank trip: home is closer to the altar
                if (gold_after >= 150 || hp_r < 0.75f) go = true;              // shop and heal at no cost in turns
                if (go) {
                    try { me.recall(); if (bag >= 30) bank_until_ = now_k + 45; } catch (...) {}
                }
            }
            return true;
        }
        // If an ally is already standing on a spawn tile, let them capture it
        bool ally_capturing = false;
        for (const auto& ally : vis_allies_) {
            if (ally == me) continue;
            if (tiles_[i].is_set(ally.position())) {
#if F_CAPCARRY
                int pa = 0;
                try { pa = carry_prio(ally.champion_name()); } catch (...) {}
                if (pa < carry_prio(my_type)) continue;   // we outrank them: step on, they will yield
#endif
                ally_capturing = true; break;
            }
#if F_CAPCARRY
            // a carry is about to step on (within 3 of the tiles, healthy, not channelling): leave it to them
            {
                int pa = 0; bool busy = false; float hf = 1.f;
                try {
                    pa = carry_prio(ally.champion_name());
                    busy = ally.is_recalling() || ally.is_submitting_gems();
                    hf = ally.health() / std::max(1.0f, ally.max_health());
                } catch (...) {}
                if (pa > carry_prio(my_type) && !busy && hf > 0.4f && ally.health() > 0) {
                    int d = 1 << 30;
                    for (auto t : tile_list_[i]) d = std::min(d, dist(ally.position(), t));
                    if (d <= 3) { ally_capturing = true; break; }
                }
            }
#endif
        }
#if F_SPLITBIG
        if (gemv_[i] >= F_SPLITBIG) ally_capturing = false;
#endif
        if (ally_capturing) continue;
        if (move_towards_goals(tiles_[i], 8)) return true;
    }
    return false;
}

// ── Tribute Banking ───────────────────────────────────────────────────────────
bool Bot::try_gem_tribute(const std::vector<bc::champion>& enemies) {
    auto& me = bc::self();
    const std::uint32_t gems = me.gem_count();
    if (gems == 0) return false;

    const int now_t = static_cast<int>(cur_round());
    auto altar_ok = [&](std::size_t k) {
#if F_UNSTUCK
        return k >= altar_fail_until_.size() || now_t >= altar_fail_until_[k];
#else
        (void)k; return true;
#endif
    };
    // 1. If adjacent to altar: ALWAYS submit gems!
    for (std::size_t ak = 0; ak < altar_tiles.size(); ++ak) {
        const auto altar = altar_tiles[ak];
        if (!altar_ok(ak)) continue;
        if (dist(me.position(), altar) <= bc::constants::submit_gems_range) {
            // Destroy enemy altar lock
            if (bc::vision::has_altar_lock(altar)) {
                try {
                    auto lock = bc::vision::altar_lock_at(altar);
                    if (lock.is_enemy() && me.can_attack()) {
                        me.attack(lock);
                        return true;
                    }
                } catch (...) {}
            }

            // Apply our altar lock if unlocked and owned
            if (!bc::vision::has_altar_lock(altar)) {
                auto& cons = me.consumables()[bc::consumable_type::altar_lock];
                if (cons.count() > 0) {
                    try { cons.use(altar); } catch (...) {}
                }
            }

            try {
                me.submit_gems(altar);
                release_claim();
                current_target_camp = -1;
                return true;
            } catch (...) {
#if F_UNSTUCK
                // v13: this altar refuses us (n13: next to two monoliths; the carrier stepped on and off it for
                // hundreds of rounds). Try the others, or come back later.
                altar_fail_until_[ak] = now_t + 30;
#endif
            }
        }
    }

    // 2. Decide if we should path towards an altar
    int nearest_altar_dist = 99999;
    for (const auto& altar : altar_tiles) {
        nearest_altar_dist = std::min(nearest_altar_dist, dist(me.position(), altar));
    }

    const float hp_ratio = me.health() / std::max(1.0f, me.max_health());
    const bool enemy_visible = !enemies.empty();
    // Bigger bags, fewer trips (fish banks 40-80 gems per trip); bank early only when the altar is close.
    const bool should_bank = (gems >= F_BANKAT)
                          || (gems >= 15 && nearest_altar_dist <= 10)
                          || (enemy_visible && gems >= 5)
                          || (hp_ratio < 0.50f && gems >= 5 && nearest_altar_dist <= 12)
                          || cur_round() > 1850
                          || static_cast<int>(cur_round()) < bank_until_  // committed: no altar <-> camp ping-pong
                          || (gems >= 5 && (bc::global_submitted_gems(bc::team::ally) + gems >= 1000 ||
                                            bc::global_submitted_gems(bc::team::ally) >= 800 ||
                                            bc::global_submitted_gems(bc::team::enemy) >= 800));  // endgame: every gem counts now
    if (should_bank) bank_until_ = static_cast<int>(cur_round()) + 30;

    bool any_altar = false;
    for (std::size_t k = 0; k < altar_tiles.size(); ++k) if (altar_ok(k)) any_altar = true;
    if (!any_altar) return false;
    if (should_bank && gems >= 10 && recall_bank_better() && recall_safe()) {
        try {
            me.recall();
            release_claim();
            current_target_camp = -1;
            bank_until_ = static_cast<int>(cur_round()) + 40;
            return true;
        } catch (...) {}
    }
    if (should_bank) {
        bc::bitboard altar_adj;
        bool plain = true;   // v13 (F_FUEL): goal set == our own altars, so the start-up field can steer
        // Prefer altars on our half: banking on the enemy's side walked carriers into them (packs: Stellar died
        // with 48 gems at tokyo's altar). Use an enemy-side altar only if it is much closer, never a guarded one.
        {
            int best_own = 1 << 30;
            std::vector<char> own(altar_tiles.size(), 1);
            const auto& enemy_sp = enemy_spawn_tiles_;
            for (std::size_t k = 0; k < altar_tiles.size(); ++k) {
                int d_o = 1 << 30, d_t = 1 << 30;
                for (auto a : ally_spawn_tiles) d_o = std::min(d_o, dist(altar_tiles[k], a));
                for (auto a : enemy_sp) d_t = std::min(d_t, dist(altar_tiles[k], a));
                own[k] = d_o <= d_t + 2;
                if (own[k]) best_own = std::min(best_own, dist(me.position(), altar_tiles[k]));
            }
            for (std::size_t k = 0; k < altar_tiles.size(); ++k) {
                const auto altar = altar_tiles[k];
                if (!altar_ok(k)) { plain = false; continue; }
                bool guarded = false;
                for (const auto& e : enemies) if (dist(e.position(), altar) <= 3) { guarded = true; break; }
                if (guarded) { plain = false; continue; }
                if (!own[k] && dist(me.position(), altar) + 8 > best_own) continue;
                if (!own[k]) plain = false;
                altar_adj |= disc(altar, bc::constants::submit_gems_range);
            }
            if (altar_adj.is_empty())
                for (std::size_t k = 0; k < altar_tiles.size(); ++k)
                    if (altar_ok(k)) altar_adj |= disc(altar_tiles[k], bc::constants::submit_gems_range);
            if (altar_adj.is_empty()) return false;   // v13: every altar refused us recently
            if (best_own >= (1 << 30)) plain = false;
        }
#if F_FUEL
        // v13: a fresh search over the whole map every turn cost ~9k fuel per carrier turn (big maps: much more);
        // the walking distance to our altars is already known from start-up. Fall back to the search when blocked.
        if (plain && altar_field_ok_ && !unstuck_mode()) {
            const int r_ = step_by_field(altar_field_);
            if (r_ > 0) return true;
        }
#endif
        if (move_towards_goals(altar_adj)) return true;
    }

    return false;
}

// ── Recall to Shop ────────────────────────────────────────────────────────────
bool Bot::try_recall_to_shop() {
    auto& me = bc::self();
    if (my_type == bc::champion_type::tavi) return false;
    // Fish (2000 Elo) recalls ~30 times a game at ~50% health, often carrying gems: heal, shop, come back.
    const float hp_r = me.health() / std::max(1.0f, me.max_health());
    const int gold = static_cast<int>(me.gold_count());
#if F_SHOP
    // v14: alb shops early: its first emblem (treasure) came at ~r60-140 on every champion; recall as soon as one emblem's
    // worth of gold is in hand while the shop plan is still open.
    const bool worthwhile = gold >= 240 || (gold >= F_SHOP && cur_round() < 600) || (gold >= 150 && hp_r < 0.8f) || hp_r < 0.5f;
#else
    const bool worthwhile = gold >= 240 || (gold >= 150 && hp_r < 0.8f) || hp_r < 0.5f;
#endif
    if (!worthwhile) return false;
    if (me.gem_count() > 0) {
        int altar_d = 1 << 30;
        for (const auto& a : altar_tiles) altar_d = std::min(altar_d, dist(me.position(), a));
        if (altar_d <= 8) return false;  // bank first, it is on the way
    }

    // Check if already on or very near ally spawn
    int min_spawn_d = 999;
    for (const auto& sp : ally_spawn_tiles) {
        min_spawn_d = std::min(min_spawn_d, dist(me.position(), sp));
    }
    if (min_spawn_d <= 4) return false;

    // Must be safe to channel recall: no enemy champion close
    for (const auto& e : vis_champs(bc::team::enemy))
        if (e.is_visible() && e.is_alive() && dist(me.position(), e.position()) <= 7) return false;

    // No awake monster adjacent
    {
        const auto mp = me.position();
        for (const auto& q : cs_)
            if (q.awake && q.hp > 0 && q.range > 0 && dist(mp, q.pos) <= 2) return false;
    }

    try {
        if (static_cast<int>(cur_round()) - last_hit_round_ <= 2) throw 0; me.recall();
        release_claim();
        current_target_camp = -1;
        return true;
    } catch (...) {}

    return false;
}

// ── Camp Group Selection (Gems per turn) ──────────────────────────────────────
// ── Camp Group Selection (Gems per turn) ──────────────────────────────────────
int Bot::pick_best_camp_group(const SharedState& shared) {
    auto& me = bc::self();
    const auto& groups = groups_;
    const float my_str = me.strength();
    const bc::vec2 my_pos = me.position();          // v13 (fuel): hoisted out of the per-group / per-tile loops
    const float my_maxhp = std::max(1.0f, me.max_health());
    const int   my_spd = std::max(1, me.base_stats().base_move_speed);

    // Try first pass: consider only UNCLAIMED camps
    // Try second pass: allow shared camps if all are claimed
    for (int pass = 0; pass < 2; ++pass) {
        int best_idx = -1;
        float best_score = -1e9f;

        for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
            const auto& g = groups[i];

            // Respawning camps: skip, or (WAIT_FOR_RESPAWN) count the wait as part of the cost.
            int wait_left = 0;
            if (i < static_cast<int>(respawn_until_round.size()) && cur_round() < respawn_until_round[i]) {
                if (!WAIT_FOR_RESPAWN) continue;
                wait_left = respawn_until_round[i] - static_cast<int>(cur_round());
            }

            // Skip statically unreachable camps
            if (i < static_cast<int>(camp_group_reachable.size()) && !camp_group_reachable[i]) {
                continue;
            }
#if F_SOSTALL || F_UNSTUCK
            if (static_cast<int>(cur_round()) < skip_until_[i]) continue;
#endif

            // Skip respawning camps in vision (unless we may wait for them); take an uncontested waiting reward immediately
            if (gstate_[i] == 3 && !WAIT_FOR_RESPAWN) continue;
            if (gstate_[i] == 2 && static_cast<int>(cur_round()) < contest_until_[i]) continue;
#if F_CAPST
            if (gstate_[i] == 2 && capst_[i] == 3) {   // enemy capturing: only worth it if we arrive before its timer ends
                int dmin = 1 << 30;
                for (auto t : tile_list_[i]) dmin = std::min(dmin, dist(me.position(), t));
                if (dmin > captm_[i]) continue;
            }
#endif
            if (gstate_[i] == 2) {
                bool ally_capturing = false;
                for (const auto& ally : vis_allies_) {
                    if (ally == me) continue;
                    if (tiles_[i].is_set(ally.position())) { ally_capturing = true; break; }
                }
                if (!ally_capturing) return i;
            }

            // Check how many other living allies claimed this group
            int claims_by_others = 0, melee_claims = 0;
            for (int slot = 0; slot < N_CLAIM; ++slot) {
                if (slot == my_slot) continue;
                if (shared.claims[slot] == static_cast<std::uint8_t>(i + 1)) {
                    claims_by_others++;
                    if (slot < static_cast<int>(ally_melee_.size()) && ally_melee_[slot]) ++melee_claims;
                }
            }
            int max_claims = group_str_[i] >= 60.f ? 3 : (ncamps_[i] >= 3) ? 2 : 1;  // elks/pairs: a team job
#if F_STACK
            if (group_str_[i] >= 60.f) max_claims = 5;
#endif
#if F_CLAIMS == 1
            // v11: mite sends 2-4 champions to a wolf pair; our pairs were soloed (monolith: WW 55-57 rounds by Ryth alone).
            if (ncamps_[i] == 2 && max_claims < 2) max_claims = 2;
#elif F_CLAIMS == 2
            max_claims += 1;
#endif
            if (pass == 0 && claims_by_others >= max_claims) continue;

            // Inspect group camps (static facts cached at start-up)
            const bool has_monolith = group_monolith_[i];
            const bool harmless = group_harmless_[i];
            const float total_hp = group_hp_[i];

            // Never initiate a Monolith (20,000 HP, hits for 200)
            if (has_monolith) continue;
#if F_CONTEST_HOME
            // v11: the gold next to contest's central altars is where mite parks its whole team (47% of its time
            // within 5 of an altar); we died there one at a time. Go there only as a group of 3+.
            if (contest_map_ && !altar_tiles.empty()) {
                int da = 1 << 30;
                for (auto t : tile_list_[i]) for (auto a : altar_tiles) da = std::min(da, dist(t, a));
                if (da <= 8) {
                    int grp = 1;
                    for (const auto& a : vis_allies_)
                        if (!(a == me) && a.health() > 0 && dist(a.position(), my_pos) <= 6) ++grp;
                    if (grp < 3) continue;
                }
            }
#endif

            // Nearest spawn tile distance
            int min_d = 99999;
            for (const auto& sp : tile_list_[i]) {
                min_d = std::min(min_d, dist(my_pos, sp));
            }

#if F_PATHD
            {
                const int w = walk_to_group(i, my_pos);
                if (w >= 0) min_d = std::max(min_d, w);
            }
#endif
            float travel = static_cast<float>(min_d) / static_cast<float>(my_spd);
            // Waiting only costs the part of the respawn we would not spend walking there anyway.
            const float wait = std::max(0.0f, static_cast<float>(wait_left) - travel);
            if (wait > MAX_WAIT) continue;
            (void)total_hp;
            // Remaining health, not full health: a camp someone already weakened is a bargain.
#if F_LEFT
            // v11: this used the group's FULL health, so a half-dead elk looked as expensive as a fresh one and was
            // left for later (single elk: 77 rounds from first hit to kill, 16 of them with a hit; mite 27).
            const float hp_left = (gstate_[i] == 1 && group_left_[i] > 0.f) ? std::min(total_hp, group_left_[i]) : total_hp;
            float kill = hp_left / std::max(1.0f, my_str * (is_ranged ? 1.0f : 1.3f));
#else
            float kill = total_hp / std::max(1.0f, my_str * (is_ranged ? 1.0f : 1.3f));
#endif
#if F_STACK
            // v13: inter put 2.6 champions on an elk group at once (us 1.4) and killed it in 19 rounds (us 44); its casters
            // attack from 3 while a tank holds the monsters. Each teammate already on the group shares the kill.
            if (group_str_[i] >= 60.f) {
                kill = kill * std::max(1.0f, my_str) / (std::max(1.0f, my_str) + 50.0f * static_cast<float>(claims_by_others));
                if (claims_by_others == 0 && static_cast<int>(cur_round()) < F_STACK) kill *= 1.4f;
                // a caster behind a tank attacks from 3 every round instead of waiting out cooldowns at 4
                if (is_ranged && melee_claims > 0) kill *= 0.6f;
            } else if (claims_by_others > 0) kill *= 0.55f;
#else
            if (claims_by_others > 0) kill *= 0.55f;
#endif
#if F_CTEAM
            // v12: a caster alone at an elk can only spell it from range 4 and waits out the cooldowns (unopposed: Stellar
            // idle 21% and Cassi 26% of the first 400 rounds). Nyx's casters farm wolves; elks are a job for a tank, after
            // which the caster can also attack from 3 (the monsters hit the nearer champion).
            if (is_ranged && !group_monolith_[i] && group_str_[i] >= 60.f && claims_by_others == 0) kill *= static_cast<float>(F_CTEAM) / 100.0f;
#endif
#if F_VSPLASH
            // v12: Varg's basic attacks also hit every camp next to the target. Nyx's Varg spent 785 of 1541 attacks on
            // 3-4 camp groups (185 damage per attack, 86 on single camps); ours 109 of 604, and dealt 21 damage per
            // round in the opening to nyx's Varg 38.
            if (my_type == bc::champion_type::varg && max_adj_[i] > 1) kill /= 1.0f + 0.6f * static_cast<float>(std::min(max_adj_[i], 3) - 1);
#endif
            float capture = has_capem_ ? 3.0f : 5.0f;   // v25: capture emblem (5 -> 3 turns)

            float effective_gems = static_cast<float>(gemv_[i]) + static_cast<float>(goldv_[i]) * 0.1f;
            if (gemv_[i] == 0) {
                // Gold-only clusters: nearly worthless when gems are easy, valuable when they are not.
                const bool want_gold = gold_mode_ && (!has_big_packs_ || cur_round() < 350);
                effective_gems = want_gold ? static_cast<float>(goldv_[i]) * 0.5f : 1.0f;
#if F_GOLDFIRST
                // v17 (F_GOLDFIRST): until this champion owns its first emblem (and before round F_GOLDFIRST_R), gold-only
                // groups are worth F_GOLDFIRST gem-equivalents per 100 gold. Ladder vs a top team (40 games, patch 1.0.2):
                // they cleared 9.1 gold-only groups a game by r300 (us 1.2), led gold 680-383 by r150 in 33 of 40 games,
                // bought their first emblem at r185-232 (us r277-534) and item share at r400 tracked the result (r = 0.64).
                if (!want_gold && gold_first_) effective_gems = std::max(1.0f, static_cast<float>(goldv_[i]) * static_cast<float>(F_GOLDFIRST) / 100.0f);
#endif
            } else if (harmless) {
                effective_gems += 15.0f; // bonus for 24-gem safe cluster
            }

            // Contested middle camps: what we take here the enemy does not get, so it counts double-ish.
            bool contested = false;
#if F_FUEL2
            if (!tile_list_[i].empty() && gemv_[i] > 0)
                contested = std::abs(g_dours_[i] - g_dtheirs_[i]) * 4 <= (g_dours_[i] + g_dtheirs_[i]);
#else
            if (!tile_list_[i].empty() && gemv_[i] > 0) {
                const auto t0 = tile_list_[i][0];
                int d_o = 1 << 30, d_t = 1 << 30;
                for (auto a : ally_spawn_tiles) d_o = std::min(d_o, dist(t0, a));
                for (auto a : enemy_spawn_tiles_) d_t = std::min(d_t, dist(t0, a));
                contested = std::abs(d_o - d_t) * 4 <= (d_o + d_t);
            }
#endif
            if (contested) effective_gems *= 1.5f;
            float cost = travel + wait + kill + capture + 1.0f;
            // Danger: damage we expect to soak, as a fraction of our health, costs time to heal back.
            cost += (contested ? 15.0f : 15.0f) * (group_str_[i] * kill * 0.7f) / my_maxhp;
#if F_FUEL2
            if (ENEMY_HALF_COST != 1.0f && !tile_list_[i].empty()) {
                if ((F_FIXHALF ? g_dtheirs_[i] : g_dtheirs0_[i]) < g_dours_[i]) cost *= ENEMY_HALF_COST;
            }
            if (false) {
#else
            if (ENEMY_HALF_COST != 1.0f && !tile_list_[i].empty()) {
#endif
                const auto t = tile_list_[i][0];
                int d_ours = 1 << 30, d_theirs = 1 << 30;
                for (auto a : ally_spawn_tiles) d_ours = std::min(d_ours, dist(t, a));
#if F_FIXHALF
                for (auto a : enemy_spawn_tiles_) d_theirs = std::min(d_theirs, dist(t, a));
#else
                for (auto a : enemy_spawn_tiles_) { d_theirs = std::min(d_theirs, dist(t, a)); break; }
#endif
                if (d_theirs < d_ours) cost *= ENEMY_HALF_COST;
            }
#if F_DANGER
            // v11: mite holds the contested middle camps with its whole team and we walked in one or two at a
            // time (swirl: dead 38% of the game while 192/120/96-gem elk packs next to our spawn were never taken).
            if (!tile_list_[i].empty()) {
                const auto t0 = tile_list_[i][tile_list_[i].size() / 2];
                const int seen = danger_at(t0, 6, 20);
                if (seen >= 2) {
                    int ours = 1;
                    for (const auto& a : vis_allies_)
                        if (!(a == me) && a.health() > 0 && dist(a.position(), t0) <= 7) ++ours;
                    if (seen > ours) cost *= F_DANGER_MUL;
                }
            }
#endif
            float score = effective_gems / cost;

            // STICKY HYSTERESIS: avoid oscillation between two equidistant camps!
            if (i == current_target_camp) {
                score += 15.0f;
            }

            if (claims_by_others >= max_claims) score -= 25.0f;

            if (score > best_score) {
                best_score = score;
                best_idx = i;
            }
        }

        if (best_idx >= 0) return best_idx;
    }

    return -1;
}

// ── Farm Monster Camps (with ranged kiting & sticky targeting) ────────────────
void Bot::farm_camps(const std::vector<bc::champion>& enemies) {
    auto& me = bc::self();
    const auto my_pos = me.position();
    const auto& vis_camps = vis_camps_;
    const auto& groups = groups_;

#if F_CONTEST
    // Contest (gems only in monoliths, two central altars): mite never opens a monolith, farms the gold
    // clusters and parks its team around the altars; every 200-gem carrier we sent died there and they
    // tributed our gems (v8 captured 1000, banked 0). We guard the altars the same way: two champions always
    // from round 100, everyone while a carrier with 60+ gems was seen in the last 40 rounds.
    if (contest_map_ && me.gem_count() < 10) {
        const int now = static_cast<int>(cur_round());
        const SharedState sh = read_shared();
#if F_SHM
        const bool alarm = sh.ping_x != 0 && ((now - sh.ping_round_lo) & 255) <= 40;
#else
        const bool alarm = (sh.ping_x | sh.ping_y) != 0 && ((now - sh.ping_round_lo) & 255) <= 40;
#endif
        bool guard = alarm || (F_CONTEST == 1 && now >= 100 && my_slot >= n_allies_ - 2);
#if F_MONO2
        if (team_call_ >= 0) guard = false;   // v14: everyone on the monolith (alb: 7 monolith kills on contest)
#endif
#if F_CONTEST_HOME
        guard = false;   // v11: guards walked into mite's team at the altars one by one (contest: 99 deaths, dead 49%)
#endif
        if (guard && !altar_tiles.empty() && !unstuck_mode()) {
            bc::bitboard ring;
            for (auto a : altar_tiles) ring |= disc(a, 3);
            ring &= ~(bc::map::walls() | bc::map::holes() | bc::map::altars());
            if (ring.is_set(my_pos)) {
                // stay: farm a camp within reach if there is one, otherwise hold the spot
                for (const auto& c : vis_camps) {
                    if (c.is_visible() && c.health() > 0 && !c.is_monolith() && me.attack_tiles().is_set(c.position()) && me.can_attack()) {
                        try { me.attack(c); } catch (...) {}
                        break;
                    }
                }
                return;
            }
            if (move_towards_goals(ring)) return;
        }
    }
#endif
#if F_SOSTALL
    // v11: expanse (team B): our Cassi stood next to one elk pack from round 65 to 440 while the rest of the team
    // farmed elsewhere (the sticky +15 keeps any target forever). Working ALONE on the same live group for longer
    // than F_SOSTALL rounds drops it for 40 rounds.
    {
        const int now_s = static_cast<int>(cur_round());
        const int g = current_target_camp;
        if (g < 0 || g != stall_group_) { stall_group_ = g; stall_since_ = 0; }
        else if (gstate_[g] == 1 && !group_monolith_[g] && !tile_list_[g].empty() &&
                 dist(me.position(), tile_list_[g][tile_list_[g].size() / 2]) <= 7 && ++stall_since_ > F_SOSTALL) {
            const auto t0 = tile_list_[g][tile_list_[g].size() / 2];
            int helpers = 0;
            for (const auto& a : vis_allies_)
                if (!(a == me) && a.health() > 0 && dist(a.position(), t0) <= 6) ++helpers;
            if (helpers == 0) {
                skip_until_[g] = now_s + 40;
                current_target_camp = -1;
                release_claim();
                stall_group_ = -1;
            }
        }
    }
#endif
#if F_STANDOFF
#if F_FUELGUARD
    if (!unstuck_mode() && bc::fuel_remaining() > 50000 && try_standoff()) return;
#else
    if (!unstuck_mode() && try_standoff()) return;
#endif
#endif
    // 1. Prioritize attacking camps already in range
    const bc::camp* target_camp = nullptr;
    float lowest_hp = 1e9f;

    auto side_gold = [&](const bc::camp& c) {  // a gold-only cluster that is not our job right now
        const int g = tile_group_[tidx(c.spawn_position())];
#if F_SOSTALL
        if (g >= 0 && g != current_target_camp && static_cast<int>(cur_round()) < skip_until_[g]) return true;
#endif
        if (g < 0 || gemv_[g] > 0 || g == current_target_camp) return false;
#if F_GOLDFIRST
        if (gold_first_) return false;
#endif
#if F_PACKV
        // v10 (stampede): mite hit the 360-gem pack from round 42; our team farmed gold clusters on the way and
        // arrived at round 130. While the team is called onto a big pack, gold clusters are not a detour.
        if (current_target_camp >= 0 && !group_monolith_[current_target_camp] && group_str_[current_target_camp] >= 120.f) return true;
#endif
        return !(gold_mode_ && (!has_big_packs_ || cur_round() < 350));
    };
    const auto my_at = me.attack_tiles();   // v13 (F_FUEL): hoisted out of the loop
    const LocalMask lat(my_at);
    for (const auto& q : cs_) {
        const auto& c = *q.c;
        if (q.hp <= 0) continue;
        if (!lat.get(q.pos)) continue;
        if (side_gold(c)) continue;
        if (so_skip(c)) continue;
        if (mono_blocked(c)) continue;
        float h = q.hp;
#if F_VSPLASH
        if (my_type == bc::champion_type::varg) {
            // the camp with the most live camps around it first (splash), then the weakest
            int n = 0;
            for (const auto& o : vis_camps)
                if (o.is_visible() && o.health() > 0 && dist(o.position(), c.position()) <= 1) ++n;
            h -= 1e6f * static_cast<float>(n);
        }
#endif
        if (h < lowest_hp) {
            lowest_hp = h;
            target_camp = &c;
        }
    }

    // Check if an awake monster is at distance 1
    const bc::camp* melee_monster = nullptr;   // (unused since v8; the loop is dropped in v13 to save fuel)

    (void)melee_monster;  // monsters never chase and hit at range 3: stepping back only wasted the attack

#if F_PACKV >= 2
    if (target_camp != nullptr) {
        const int tg = tile_group_[tidx(target_camp->spawn_position())];
        if (tg >= 0 && !group_monolith_[tg] && group_str_[tg] >= 120.f && group_left_[tg] < 0.2f * group_hp_[tg]) {
            int ours = 0, theirs = 0;
            const auto c0 = tile_list_[tg].empty() ? target_camp->position() : tile_list_[tg][0];
            for (const auto& a : vis_allies_) if (a.health() > 0 && dist(a.position(), c0) <= 7) ++ours;
            for (const auto& e : enemies) if (dist(e.position(), c0) <= 9) ++theirs;
            // v10 (stampede, life 3): we dealt 85% of the damage, 3 of ours were there, their whole team waited
            // 5-8 tiles away and took the 360-gem capture. Keep the last monsters alive until we can hold the tiles.
            if (theirs >= 2 && theirs >= ours) target_camp = nullptr;
        }
    }
#endif
    // ── ATTACK IN RANGE ──
    if (target_camp != nullptr) {
#if F_HORDASH
        if (my_type == bc::champion_type::heart_of_ruin && me.can_cast()) {
            bool champ_near = false;
            for (const auto& e : enemies) if (dist(my_pos, e.position()) <= 8) { champ_near = true; break; }
            if (!champ_near) {
                std::vector<std::pair<bc::vec2, float>> tg;
                for (const auto& q : cs_) {
                    if (q.hp <= 0 || dist(my_pos, q.pos) > 4 || mono_blocked(*q.c)) continue;
                    if (q.mono && q.g != current_target_camp) continue;
                    tg.push_back({q.pos, q.str > 0.f ? 1.5f : 1.0f});
                }
                try_strike_dash(tg, 1.5f, target_camp->spawn_position());
            }
        }
#endif
        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (ab.is_shield() && ab.is_ready()) {
                    try { ab.use(); } catch (...) {}
                    break;
                }
            }
        }

        // FIX 3: cast damage spells BEFORE the basic attack. Most damage spells "exclude walking",
        // and a ranged basic attack uses up the walk, so casting afterwards was always skipped
        // (Stellar cast 2 spells in a whole game).
        bool aimed = false;
#if F_AIM
        {
            std::vector<const bc::camp*> near;
            for (const auto& q : cs_) {
                const auto& c = *q.c;
                if (q.hp <= 0 || dist(my_pos, q.pos) > 6) continue;
                if (side_gold(c)) continue;
                if (mono_blocked(c)) continue;
                if (c.is_monolith() && tile_group_[tidx(c.spawn_position())] != current_target_camp &&
                    tile_group_[tidx(c.spawn_position())] != tile_group_[tidx(target_camp->spawn_position())]) continue;
                near.push_back(&c);
            }
            aimed = cast_at_camps(near);
        }
#endif
        if (!aimed && me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash() || ab.is_shield() || ab.is_heal()) continue;
                if (hold_spells_ && (ab.is_damage() || ab.is_aoe_damage() || ab.is_cc())) continue;
                bool ok = false;
                if (ab.can_target_camps()) {
                    try { ok = ab.use(*target_camp); } catch (...) {}
                } else if (ab.can_target_ground()) {
                    try { ok = ab.use(target_camp->position()); } catch (...) {}
                }
                if (ok) break;
            }
        }

        if (me.can_attack() && target_camp->is_visible() && target_camp->health() > 0) {
            try {
                me.attack(*target_camp);
#if F_RESETOK
                second_hit(me, target_camp, nullptr);
#else
                if (try_cast_attack_reset(me) && me.can_attack()) {
                    if (target_camp->is_visible() && target_camp->health() > 0) {
                        me.attack(*target_camp);
                    }
                }
#endif
            } catch (...) {}
        }
        return;
    }

    // 2. Detour to a nearby visible camp. Candidates by straight-line distance (<= 8), committed only if
    //    the WALK is <= 7, and the camp we detoured to last turn is tried first, so two camps (or a camp and
    //    the main target) on opposite sides of a wall can no longer make us step back and forth forever.
#if F_FUELGUARD
    if (!unstuck_mode() && bc::fuel_remaining() > 45000) {
#else
    if (!unstuck_mode()) {
#endif
        std::vector<std::pair<int, const bc::camp*>> cands;
        for (const auto& q : cs_) {
            const auto& c = *q.c;
            if (q.hp <= 0 || q.mono) continue;
            if (side_gold(c)) continue;
            if (so_skip(c)) continue;
            if (mono_blocked(c)) continue;
            const int d = dist(my_pos, q.pos);
            if (d > 8) continue;
            cands.push_back({q.pos == detour_ ? -1 : d, &c});
        }
        std::sort(cands.begin(), cands.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        const int reach = is_ranged ? 2 : 1;
#if F_UNSTUCK
        // v13: the camp we detoured to can drop out of vision on the way (walls, bushes). v12 then forgot it and the
        // target walk stepped back, where the camp was visible again: n14 Cassi walked (33,10) <-> (34,11) for 128
        // rounds. Keep walking to it for up to 10 rounds.
        {
            const int now_d = static_cast<int>(cur_round());
            if (detour_.x >= 0 && now_d < detour_until_) {
                bool listed = false;
                for (const auto& pr : cands) if (pr.first < 0) { listed = true; break; }
                if (!listed) {
                    if (!bc::vision::visible_tiles().is_set(detour_) && move_towards_goals(disc(detour_, reach), 9)) return;
                    detour_ = bc::vec2{-1, -1};
                }
            }
        }
#endif
#if F_SPELLSTEP
        if (!cands.empty() && spell_step(tile_group_[tidx(cands[0].second->spawn_position())], cands[0].second)) return;
#endif
        int tries = 0;
        for (const auto& [d, cp] : cands) {
            if (++tries > 3) break;
            const bc::vec2 cpos = cp->spawn_position();   // v13: no engine read (camps never move; after the move it may be out of vision)
            if (move_towards_goals(disc(cpos, reach), 7)) {
                if (!(cpos == detour_)) detour_until_ = static_cast<int>(cur_round()) + 10;
                detour_ = cpos;
                try {
                    if (!is_ranged && me.can_attack() && dist(me.position(), cpos) <= 1) {
                        me.attack(*cp);
#if F_RESETOK
                        second_hit(me, cp, nullptr);
#else
                        if (try_cast_attack_reset(me) && me.can_attack()) me.attack(*cp);
#endif
                    }
                } catch (...) {}
                return;
            }
        }
        detour_ = bc::vec2{-1, -1};
    }

    // ── TARGET CAMP GROUP VALIDATION & SELECTION ──
    if (current_target_camp >= 0 && current_target_camp < static_cast<int>(groups.size())) {
        const int gs = gstate_[current_target_camp];
        const int left = respawn_until_round[current_target_camp] - static_cast<int>(cur_round());
        if (gs == 3 && WAIT_FOR_RESPAWN && left > 0 && left <= MAX_WAIT) {
            // Wait next to it (standing ON a spawn tile would stop it respawning).
            bc::bitboard ring;
            for (auto t : tile_list_[current_target_camp]) ring |= disc(t, 2);
            ring &= ~tiles_[current_target_camp];
            if (!ring.is_set(my_pos)) move_towards_goals(ring);
            return;
        } else if (gs == 3) {
            current_target_camp = -1;
            release_claim();
        } else if (gs == 2 && static_cast<int>(cur_round()) < contest_until_[current_target_camp]) {
            current_target_camp = -1;
            release_claim();
        } else if (gs == 2) {
            if (tiles_[current_target_camp].is_set(me.position())) return;
            if (move_towards_goals(tiles_[current_target_camp])) return;
        }
    } else {
        current_target_camp = -1;
    }

#if F_MONO2
    // ── TEAM CALL (v14). Alb killed a monolith in 15 of 16 monolith games (first kill r430-r900, then about every 150
    // rounds; up to 7 kills = 1400 gems on contest) with its whole team; ours were hit by one or two champions at a time
    // because the call was dropped whenever the caller banked or recalled. The call now persists (team_call_) until the
    // group dies or is out of reach, and every champion returns to it after banking / healing.
    {
        SharedState shared = read_shared();
        const int now = static_cast<int>(cur_round());
        int leader = -1;
        for (int i = 0; i < std::min(n_allies_, N_CLAIM); ++i) {
            bool alive = true;
            try { alive = allies_[i].is_alive(); } catch (...) {}
            if (alive) { leader = i; break; }
        }
        if (team_call_ >= 0 && !team_target_ok(team_call_)) { team_call_ = -1; if (current_target_camp >= 0 && group_monolith_[current_target_camp]) current_target_camp = -1; }
        if (leader == my_slot) {
            if (team_call_ < 0 && (now % 5 == 0 || current_target_camp < 0)) {
                bool other_gems = false;
                for (std::size_t i = 0; i < groups.size(); ++i)
                    if (!group_monolith_[i] && gemv_[i] > 0 && camp_group_reachable[i]) other_gems = true;
                int alive = 0;
                for (int i = 0; i < n_allies_; ++i) { try { if (allies_[i].is_alive()) ++alive; } catch (...) { ++alive; } }
                const bool pack_time = gold_mode_ && has_big_packs_ && now >= (F_PACKV ? 0 : F_PACK ? 40 : 250);
                const bool mono_ok = (now >= F_MONO_R && alive >= n_allies_ - 1) || (!other_gems && now >= 150);
                if (mono_ok || pack_time) {
                    int best = -1, best_d = 1 << 30;
                    // v14 (F_MONOEST): can the team take it? Kill time from the team's damage, the monsters' damage over that
                    // time against the team's health (the target's hits land on the nearest champion; we rotate and heal).
                    // Corridors: our team died 15 times under a monolith PAIR (400 a round) and never killed it; alb never
                    // touched that pair and killed single monoliths from ~r450. A must-kill group (the only altar behind
                    // it) is allowed at twice the risk.
                    float t_dps = 1.f, t_hp = 1.f;
                    {
                        float f = 0.f; try { f = me.focus(); } catch (...) {}
                        t_dps = static_cast<float>(alive) * (me.strength() + 0.3f * f);
                        t_hp = static_cast<float>(alive) * me.max_health();
                    }
                    for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
                        if (!team_target_ok(i)) continue;
                        if (group_monolith_[i] && !mono_ok) continue;
#if F_MONOEST
                        if (group_monolith_[i]) {
                            const float kill_t = group_hp_[i] / std::max(1.f, t_dps);
                            const float taken = group_str_[i] * camp_mult_ * kill_t;
                            if (taken > (boss_group_[i] ? 2.0f : 1.0f) * F_MONOEST_K * t_hp) continue;
                        }
#endif
                        int d = 1 << 30;
                        for (auto t : tile_list_[i]) d = std::min(d, dist(my_pos, t));
                        if (boss_group_[i]) d -= 1000;   // the altar is behind it
                        if (d < best_d) { best_d = d; best = i; }
                    }
                    if (best >= 0) team_call_ = best;
                }
            }
        } else if (leader >= 0) {
            const int called = static_cast<int>(shared.claims[leader]) - 1;
            if (team_call_ < 0 && team_target_ok(called)) team_call_ = called;
#if F_OPEN
            else if (team_call_ < 0 && now < F_OPEN && called >= 0 && called < static_cast<int>(groups.size()) && current_target_camp != called &&
                     !group_monolith_[called] && gstate_[called] != 3 && now >= respawn_until_round[called] &&
                     group_str_[called] >= 60.f && gemv_[called] > 0 && camp_group_reachable[called] &&
                     (current_target_camp < 0 || gstate_[current_target_camp] != 2)) {
                int d = 1 << 30;
                for (auto t : tile_list_[called]) d = std::min(d, dist(my_pos, t));
                if (d <= F_OPEN_D) { current_target_camp = called; write_claim(called + 1); }
            }
#endif
        }
        if (team_call_ >= 0 && current_target_camp != team_call_ && !(current_target_camp >= 0 && gstate_[current_target_camp] == 2)) {
            current_target_camp = team_call_;
            write_claim(team_call_ + 1);
        }
    }
#else
    // ── TEAM CALL: the first living champion may call everyone onto a monolith (late game, or when
    //    the map has no other gems). Monsters never heal, so the team can retreat, heal and return.
    {
        SharedState shared = read_shared();
        const int now = static_cast<int>(cur_round());
        int leader = -1;
        for (int i = 0; i < std::min(n_allies_, N_CLAIM); ++i) {
            bool alive = true;
            try { alive = allies_[i].is_alive(); } catch (...) {}
            if (alive) { leader = i; break; }
        }
        auto team_target_ok = [&](int g) {
            if (g < 0 || g >= static_cast<int>(groups.size()) || gstate_[g] == 3 || now < respawn_until_round[g] || !camp_group_reachable[g]) return false;
            if (group_monolith_[g]) return true;
            return gold_mode_ && group_str_[g] >= 120.f && gemv_[g] > 0;  // big packs: whole-team job
        };
        if (leader == my_slot) {
            if (!team_target_ok(current_target_camp) && (now % 5 == 0 || current_target_camp < 0)) {
                bool other_gems = false;
                for (std::size_t i = 0; i < groups.size(); ++i)
                    if (!group_monolith_[i] && gemv_[i] > 0 && camp_group_reachable[i]) other_gems = true;
                int alive = 0;
                for (int i = 0; i < n_allies_; ++i) { try { if (allies_[i].is_alive()) ++alive; } catch (...) { ++alive; } }
                // Commit when late (and nearly everyone is alive), or from round 150 on monolith-only maps.
                const bool pack_time = gold_mode_ && has_big_packs_ && now >= (F_PACKV ? 0 : F_PACK ? 40 : 250);
                bool mono_ok = (now >= MONO_ROUND && alive >= n_allies_ - 1) || (!other_gems && now >= 150);
#if F_CONTEST
                if (contest_map_)
                    mono_ok = alive >= n_allies_ - 1 &&
                              ((F_CONTEST == 1 && now >= 1100) || bc::global_submitted_gems(bc::team::enemy) > bc::global_submitted_gems(bc::team::ally));
#endif
                if (mono_ok || pack_time) {
                    int best = -1, best_d = 1 << 30;
                    for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
                        if (!team_target_ok(i)) continue;
                        if (pack_time && group_monolith_[i] && !(now >= MONO_ROUND && alive >= n_allies_ - 1)) continue;
                        int d = 1 << 30;
                        for (auto t : tile_list_[i]) d = std::min(d, dist(my_pos, t));
                        if (d < best_d) { best_d = d; best = i; }
                    }
                    if (best >= 0) {
                        current_target_camp = best;
                        write_claim(best + 1);
                    }
                }
            }
        } else if (leader >= 0) {
            const int called = static_cast<int>(shared.claims[leader]) - 1;
            if (team_target_ok(called) && current_target_camp != called) {
                current_target_camp = called;
                write_claim(called + 1);
            }
#if F_OPEN
            // v13: inter's opening: the whole team on one camp group at a time (5-6 champions, an elk pack in 8-27
            // rounds; the capturer recalls with the reward while the rest walk on). Until round F_OPEN, join the
            // leader's elk group when it is not far.
            else if (now < F_OPEN && called >= 0 && called < static_cast<int>(groups.size()) && current_target_camp != called &&
                     !group_monolith_[called] && gstate_[called] != 3 && now >= respawn_until_round[called] &&
                     group_str_[called] >= 60.f && gemv_[called] > 0 && camp_group_reachable[called] &&
                     (current_target_camp < 0 || gstate_[current_target_camp] != 2)) {
                int d = 1 << 30;
                for (auto t : tile_list_[called]) d = std::min(d, dist(my_pos, t));
                if (d <= F_OPEN_D) { current_target_camp = called; write_claim(called + 1); }
            }
#endif
        }
    }

#endif
#if F_CIPAIR
    // v11: Cassi farms Issac's camp. Alone she picked elk packs she could only hit from range (expanse, team B:
    // 375 rounds at one pack, 62% idle). With Issac there, the monsters hit him and she can attack from 3.
    if (my_type == bc::champion_type::cassi) {
        SharedState shared = read_shared();
        for (int k = 0; k < std::min(n_allies_, N_CLAIM); ++k) {
            bool issac = false, alive = false;
            try { issac = allies_[k].champion_name() == bc::champion_type::issac; alive = allies_[k].is_alive(); } catch (...) {}
            if (!issac || !alive) continue;
            const int g = static_cast<int>(shared.claims[k]) - 1;
            if (g >= 0 && g < static_cast<int>(groups.size()) && !group_monolith_[g] && gstate_[g] != 3 && g != current_target_camp) {
                current_target_camp = g;
                write_claim(g + 1);
            }
            break;
        }
    }
#endif
    if (current_target_camp == -1) {
        SharedState shared = read_shared();
        current_target_camp = pick_best_camp_group(shared);

        if (current_target_camp >= 0) write_claim(current_target_camp + 1);
    }

    // If we have a target camp group:
    if (current_target_camp >= 0 && current_target_camp < static_cast<int>(groups.size())) {
#ifdef F_DBGT
        {
            int dmin = 999;
            for (auto t : tile_list_[current_target_camp]) dmin = std::min(dmin, dist(my_pos, t));
            std::cout << "AP " << cur_round() << " " << bc::to_string(my_type) << " tgt=" << current_target_camp << " d=" << dmin
                      << " st=" << gstate_[current_target_camp] << "\n";
        }
#endif

        // Check if any visible camp belongs to this group or is immediately adjacent (dist <= 2)
        const bc::camp* approach_camp = nullptr;
        int min_d = 999;
        for (const auto& q : cs_) {
            const auto& c = *q.c;
            if (q.hp <= 0) continue;
            if (q.mono && q.g != current_target_camp) continue;
            int d = dist(my_pos, q.pos);
            bool is_our_group = false;
            is_our_group = tile_group_[tidx(c.spawn_position())] == current_target_camp;
            if (!is_our_group && side_gold(c)) continue;
            if (!is_our_group && so_skip(c)) continue;
            if (!is_our_group && (unstuck_mode() || mono_blocked(c))) continue;

            if (is_our_group || d <= 4) {
#if F_VSPLASH
                if (my_type == bc::champion_type::varg && is_our_group) {
                    int n = 0;
                    for (const auto& o : vis_camps)
                        if (o.is_visible() && o.health() > 0 && dist(o.position(), c.position()) <= 1) ++n;
                    d -= 3 * (n - 1);   // a camp in the middle of its group is worth a slightly longer walk
                }
#endif
                if (d < min_d) {
                    min_d = d;
                    approach_camp = &c;
                }
            }
        }

        if (approach_camp != nullptr) {
            int reach = is_ranged ? 2 : 1;
            const bool own = tile_group_[tidx(approach_camp->spawn_position())] == current_target_camp;
            const bc::vec2 apos = approach_camp->spawn_position();   // v13: camps never move; no engine read
#if F_SPELLSTEP
            if (spell_step(tile_group_[tidx(apos)], approach_camp)) return;
#endif
            if (move_towards_goals(disc(apos, reach), own ? (1 << 30) : 6)) {
                try {
                    if (!is_ranged && me.can_attack() && dist(me.position(), apos) <= 1) {
                        me.attack(*approach_camp);
#if F_RESETOK
                        second_hit(me, approach_camp, nullptr);
#else
                        if (try_cast_attack_reset(me) && me.can_attack()) {
                            me.attack(*approach_camp);
                        }
#endif
                    }
                } catch (...) {}
                return;
            }
        }

        // Approach spawn tiles of target camp group
        if (!move_towards_goals(tiles_[current_target_camp])) {
            // Target is unreachable or blocked
            if (current_target_camp >= 0 && current_target_camp < static_cast<int>(camp_group_reachable.size())) {
                camp_group_reachable[current_target_camp] = false;
                unreach_until_[current_target_camp] = static_cast<int>(cur_round()) + 15;
            }
            current_target_camp = -1;
            release_claim();
            bc::bitboard fallback_goals;
            for (size_t i = 0; i < groups.size(); ++i) {
                if (i < camp_group_reachable.size() && camp_group_reachable[i]) {
                    fallback_goals |= tiles_[i];
                }
            }
            move_towards_goals(fallback_goals);
        }
        return;
    }

    // Fallback: approach all living reachable spawn tiles
    bc::bitboard fallback_goals;
    for (size_t i = 0; i < groups.size(); ++i) {
        if (i < camp_group_reachable.size() && camp_group_reachable[i]) {
            fallback_goals |= tiles_[i];
        }
    }
    move_towards_goals(fallback_goals);
}

// ── Turn Dispatcher ───────────────────────────────────────────────────────────
void Bot::play_turn() {
    try { g_round_ = bc::round_number(); } catch (...) {}
    init_if_needed();

    auto& me = bc::self();
    if (!me.is_alive()) {  // dead champions may still shop: spend the 60 rounds productively
        buy_items();
        return;
    }
    {
        const int now_u = static_cast<int>(cur_round());
        const bool dropped = last_hp_ >= 0.f && me.health() < last_hp_ - 0.5f;
        if (dropped) last_hit_round_ = now_u;
#if F_NOFREEHIT
        // v12: chased = we lost health in consecutive rounds while walking, with an enemy champion within 2.
        {
            const auto p = me.position();
            const bool moved = turn_pos_.x >= 0 && !(p == turn_pos_);
            bool close = false;
            for (const auto& e : vis_champs(bc::team::enemy)) {
                try { if (e.is_visible() && e.is_alive() && dist(p, e.position()) <= 2) { close = true; break; } } catch (...) {}
            }
            if (dropped && moved && close) ++chase_cnt_;
            else if (!dropped || !close) chase_cnt_ = 0;
#ifdef F_DBGKO
            if (chase_cnt_ >= 2) std::cout << "CH " << now_u << " " << bc::to_string(my_type) << " " << chase_cnt_ << "\n";
#endif
            turn_pos_ = p;
        }
#endif
        last_hp_ = me.health();
    }
    if (me.is_recalling() || me.is_submitting_gems() || me.is_teleporting())
        return;
#if F_RRESET
    turn_start_pos_ = me.position();
#endif

    log_turn();
#ifdef F_DBGT
    {
        const int now = static_cast<int>(cur_round());
        if (current_target_camp != dbg_prev_tgt_) {
            if (dbg_prev_tgt_ >= 0) {
                int st = gstate_.empty() ? -1 : gstate_[dbg_prev_tgt_];
                int dmin = 999;
                for (auto t : tile_list_[dbg_prev_tgt_]) dmin = std::min(dmin, dist(me.position(), t));
                std::cout << "TCHG " << now << " " << bc::to_string(my_type) << " old=" << dbg_prev_tgt_ << " new=" << current_target_camp
                          << " held=" << (now - dbg_since_) << " reached=" << dbg_reached_ << " st=" << st << " d=" << dmin
                          << " str=" << group_str_[dbg_prev_tgt_] << " gems=" << gemv_[dbg_prev_tgt_] << "\n";
            }
            dbg_prev_tgt_ = current_target_camp; dbg_since_ = now; dbg_reached_ = false;
        }
        if (current_target_camp >= 0) {
            int dmin = 999;
            for (auto t : tile_list_[current_target_camp]) dmin = std::min(dmin, dist(me.position(), t));
            if (dmin <= (is_ranged ? 4 : 2)) dbg_reached_ = true;
        }
    }
#endif
    // An engine error (e.g. touching an enemy that just died or left vision) used to throw away the
    // whole turn (10-26 lost turns a game). Now a failing step just falls through to the next one.
    auto safe = [](auto f) -> bool { try { return f(); } catch (...) { return false; } };
    refresh_groups();
#if F_PATHD
    build_group_fields(cur_round() <= 1 ? 4 : 2);
#endif
    buy_items();
#if F_GOLDFIRST
    gold_first_ = false;
    if (static_cast<int>(cur_round()) < F_GOLDFIRST_R) {
        try {
            const auto cnt = me.item_count();
            int emblems = 0;
            for (std::uint32_t t = 1; t < static_cast<std::uint32_t>(bc::item_type::enum_type::count); t += 2) emblems += static_cast<int>(cnt[static_cast<bc::item_type>(t)]);
            gold_first_ = emblems == 0;
        } catch (...) {}
    }
#endif
#if F_ISLAND
    // v16 (F_ISLAND): a champion with a dash can jump onto a patch of land ringed by holes (01big-world: a 2x2 gem
    // cluster island). Walking out is impossible, our travel dash only follows a walking step, and every turn two
    // map-wide searches ran out of fuel: Vesper stood there with 21 gems for 1,100 rounds. After 3 turns on the same
    // tile, check the walkable patch (walls and holes only, bounded flood); if it is tiny, dash out towards the nearest
    // altar, or hold and hit what is in range until the dash is ready.
    {
        static bc::vec2 last_p[16]; static int same_n[16] = {0};
        const int sl = static_cast<int>(my_type) & 15;
        const auto p = me.position();
        if (p == last_p[sl]) ++same_n[sl]; else { same_n[sl] = 0; last_p[sl] = p; }
        if (same_n[sl] >= 3 && me.can_move()) {
            try {
                const auto terr = bc::map::walls() | bc::map::holes();
                bc::distance_field fl; bc::bitboard patch, here; here.set(p, true);
                fl.compute(terr, here, patch, 6);
                if (patch.count() <= 24) {
                    bool exit_on_foot = false;
                    for (auto t : patch.positions()) if (static_cast<int>(fl.get(t)) >= 6) { exit_on_foot = true; break; }
                    if (!exit_on_foot) {
                        bool done = false;
                        if (me.can_cast()) {
                            for (const auto& ab : me.abilities()) {
                                if (!ab.is_dash() || !ab.is_ready()) continue;
                                float rng = 2.f; try { rng = ab.get<bc::ability_dash>().range; } catch (...) {}
                                const auto blk = get_blocked_mask(p);
                                bc::vec2 best = p; int bd = 1 << 30;
                                for (bc::vec2 t : disc(p, static_cast<int>(rng + 0.01f)).positions()) {
                                    if (patch.is_set(t) || blk.is_set(t)) continue;
                                    int da = 1 << 30; for (auto a : altar_tiles) da = std::min(da, dist(t, a));
                                    if (da < bd) { bd = da; best = t; }
                                }
                                if (!(best == p)) { try { done = ab.use(best); } catch (...) {} }
                                break;
                            }
                        }
                        if (!done) {
                            for (const auto& q : cs_) {
                                if (q.hp <= 0 || q.mono) continue;
                                try { if (me.can_attack() && me.attack_tiles().is_set(q.pos)) { me.attack(*q.c); break; } } catch (...) {}
                            }
                        }
                        same_n[sl] = done ? 0 : same_n[sl];
                        return;
                    }
                }
            } catch (...) {}
        }
    }
#endif
#if F_CAMPRET2
    {   // damage taken from camps: jungle emblem -30%, durability emblem -10% (any stat variant)
        camp_mult_ = 1.0f;
        try {
            using it = bc::item_type;
            const auto cnt = me.item_count();
            if (cnt[it::jungle_emblem_of_strength] + cnt[it::jungle_emblem_of_focus] + cnt[it::jungle_emblem_of_health] > 0) camp_mult_ *= 0.7f;
            if (cnt[it::durability_emblem_of_strength] + cnt[it::durability_emblem_of_focus] + cnt[it::durability_emblem_of_health] > 0) camp_mult_ *= 0.9f;
            has_capem_ = cnt[it::capture_emblem_of_strength] + cnt[it::capture_emblem_of_focus] + cnt[it::capture_emblem_of_health] > 0;
        } catch (...) {}
    }
#endif
    // Wards are a luxury; moving one costs a lot of fuel, so only every 10 rounds.
#if F_FUELGUARD
    // v14: the ward search (~20k fuel) ran before the turn's real work; it now runs at the end of the turn, when fuel is left
    struct WardLater { Bot* b; ~WardLater() { try { if (b->ward_due_ && bc::fuel_remaining() > 30000) b->manage_ward(); } catch (...) {} } } ward_later_{this};
    ward_due_ = me.ward_cooldown() == 0;
#else
    if ((cur_round() + my_slot * 2) % 10 == 0) manage_ward();
#endif

    // Query visible enemies
    // FIX 2: skip enemies standing on their own spawn: they heal every turn there, so attacking
    // them wastes the whole game (rushbait-v2: 4 champions hit an idle Issac for 1,345 rounds).
    std::vector<bc::champion> enemies;
    const auto& enemy_spawn = bc::map::spawn_region(bc::team::enemy);
    for (const auto& e : vis_champs(bc::team::enemy)) {
        if (e.is_visible() && e.is_alive() && e.health() > 0 && !enemy_spawn.is_set(e.position())) {
            enemies.push_back(e);
        }
    }

#if F_UNSTUCK
    // v13: stuck detector. On new maps our champions walked back and forth between two tiles 7x more than on the
    // pool maps (77 spells of 8+ rounds in 40 unopposed games, vs 5 in 34), when two rules disagreed about the next
    // step (detour vs target walk, standoff vs approach, a refused altar vs a camp). Pattern A,B,A,B with no enemy
    // near and no damage taken: farm only the target for 15 rounds; still stuck after that: drop the target, the
    // nearby rewards and the altar next to us for a while.
    {
        const int now_o = static_cast<int>(cur_round());
        const auto p = me.position();
        for (int k = 3; k > 0; --k) pos_hist_[k] = pos_hist_[k - 1];
        pos_hist_[0] = p;
        bool quiet = now_o - last_hit_round_ > 1;
        for (const auto& e : enemies) if (dist(p, e.position()) <= 8) { quiet = false; break; }
        const bool osc = pos_hist_[3].x >= 0 && pos_hist_[0] == pos_hist_[2] && pos_hist_[1] == pos_hist_[3] &&
                         !(pos_hist_[0] == pos_hist_[1]);
        if (osc && quiet) {
            if (now_o >= osc_until_) { osc_until_ = now_o + 15; osc_strikes_ = 0; }
            else if (++osc_strikes_ >= 3) {
                if (current_target_camp >= 0) {
                    skip_until_[current_target_camp] = now_o + 40;
                    current_target_camp = -1;
                    release_claim();
                }
                for (std::size_t i = 0; i < groups_.size(); ++i) {
                    if (gstate_[i] != 2) continue;
                    int dmin = 1 << 30;
                    for (auto t : tile_list_[i]) dmin = std::min(dmin, dist(p, t));
                    if (dmin <= 8) contest_until_[i] = now_o + 30;
                }
                for (std::size_t k = 0; k < altar_tiles.size(); ++k)
                    if (dist(p, altar_tiles[k]) <= 3) altar_fail_until_[k] = now_o + 40;
                detour_ = bc::vec2{-1, -1};
                osc_strikes_ = 0;
                osc_until_ = now_o + 15;
            }
        }
    }
#endif
#if F_DANGER
    {
        const int now_d = static_cast<int>(cur_round());
        if (seen_enemies_.empty() || seen_enemies_.back().first != now_d) {
            std::vector<bc::vec2> ps;
            for (const auto& e : enemies) ps.push_back(e.position());
            seen_enemies_.push_back({now_d, std::move(ps)});
            while (!seen_enemies_.empty() && now_d - seen_enemies_.front().first > 30) seen_enemies_.erase(seen_enemies_.begin());
        }
    }
#endif
#if F_KEEPOUT
    // v11 ladder data (team B vs mite): 65% of our champions killed by champions had walked TOWARDS the nearest enemy in
    // the 4 rounds before the first hit, which landed from 4-5 tiles in 38 of 89 cases. Farming kept walking into them.
    keepout_ = bc::bitboard{};
    keepout_on_ = false;
    for (const auto& e : enemies) {
        bool weak = false;
        try { weak = e.health() < 0.35f * e.max_health() || e.is_recalling() || e.is_submitting_gems(); } catch (...) {}
        if (!weak) keepout_ |= disc(e.position(), F_KEEPOUT);
    }
#endif
#if F_BURST
    // v12: most of our deaths to nyx came from walking into the reach of a rich caster: hit once, dead within two rounds
    // (in 30 of 44 deaths the victim never hit back). Every visible enemy's READY spells are summed (modifier x focus, what
    // the engine deals); if that burst is at least F_BURST% of our health, farming, capture and banking steps stay out of
    // its reach (spell range + area radius; these spells cannot be cast on a turn the caster moves). Poor casters (our
    // local test opponents, most of the early game) do not trigger it; nyx's and mite's Stellar (486 per cast) do.
    keepout_ = bc::bitboard{};
    keepout_on_ = false;
    burst_src_.clear();
    {
        const float my_hp = me.health();
        for (const auto& e : enemies) {
            int reach = 0;
            try { if (e.is_recalling() || e.is_submitting_gems()) continue; } catch (...) { continue; }
            const float burst = ready_burst(e, &reach);
            if (reach > 0 && burst >= (static_cast<float>(F_BURST) / 100.0f) * my_hp) {
                keepout_ |= disc(e.position(), reach);
                burst_src_.push_back({e.position(), reach});
            }
        }
    }
#endif
    hold_spells_ = false;
#if F_HOLD
    // v10: with an enemy champion within 6, damage spells are not spent on camps (mite: 56-60% of its casts near
    // our champions hit champions; v9's Stellar spent 56% on camps and Prism 85%).
    for (const auto& e : enemies)
        if (dist(me.position(), e.position()) <= 6) { hold_spells_ = true; break; }
#endif

#if F_RETHIT
    // after the step: a target may be in reach only now (mode 1: retreat turns only; mode 2: every turn)
    retreating_ = false;
#if F_SHIELDUF || F_RRESET || F_CAMPHIT
    struct HitLater { Bot* b; const std::vector<bc::champion>* en; ~HitLater() { try { if (F_RETHIT >= 2 || b->retreating_) b->free_hit(*en); } catch (...) {} try { b->end_extras(*en); } catch (...) {} } } hit_later_{this, &enemies};
#else
    struct HitLater { Bot* b; const std::vector<bc::champion>* en; ~HitLater() { try { if (F_RETHIT >= 2 || b->retreating_) b->free_hit(*en); } catch (...) {} } } hit_later_{this, &enemies};
#endif
#endif
    bool enemy_threatening = false;
    for (const auto& e : enemies) {
        if (dist(me.position(), e.position()) <= 3) {
            enemy_threatening = true;
            break;
        }
    }

    // FIX 1: heal on spawn before leaving. Spawn heals only at the END of a turn spent on it,
    // so walking off the turn we arrive caused endless recall loops at ~35% HP.
    {
        const bool on_spawn = bc::map::spawn_region(bc::team::ally).is_set(me.position());
        if (on_spawn && me.health() < me.max_health() * 0.9f) {
            for (const auto& e : enemies)
                if (me.attack_tiles().is_set(e.position()) && me.can_attack()) {
                    try { me.attack(e); } catch (...) {}
                    break;
                }
            return;
        }
    }

    // 1. Critical defense / recall if low HP
    if (safe([&] { return try_defensive_recovery(enemies); })) return;

    // 2. Combat / interrupt channeling enemies (if enemy is threatening or in attack range)
    if (safe([&] { return try_interrupt_or_combat(enemies); })) return;

    // Just escaped a fight we were losing, and the enemy slipped out of sight (bushes): keep going home, or
    // recall with the bag, instead of walking straight back towards them (monolith: 70 rounds of
    // altar <-> retreat ping-pong while carrying 66 gems).
    if (static_cast<int>(cur_round()) < flee_until_ &&
        !bc::map::spawn_region(bc::team::ally).is_set(me.position())) {
        bool close = false;
        for (const auto& e : enemies) { try { if (dist(me.position(), e.position()) <= 7) close = true; } catch (...) {} }  // an enemy may have died this turn
        if (!close && (me.gem_count() >= 15 || me.health() < 0.8f * me.max_health())) {
            try { if (static_cast<int>(cur_round()) - last_hit_round_ <= 2) throw 0; me.recall(); release_claim(); current_target_camp = -1; return; } catch (...) {}
        }
        if (move_towards_goals(bc::map::spawn_region(bc::team::ally))) return;
    }

    // 3. Immediate altar submission if already adjacent to altar (safe if no immediate threat)
    if (!enemy_threatening) {
        for (const auto& altar : altar_tiles) {
            if (dist(me.position(), altar) <= bc::constants::submit_gems_range && me.gem_count() > 0) {
                if (safe([&] { return try_gem_tribute(enemies); })) return;
            }
        }
    }

    // 4. Capture cleared camp groups (stand on tile for 5 turns)
#if F_KEEPOUT || F_BURST
    keepout_on_ = true;
    {
        const bool done = safe([&] { return try_camp_capture(); });
        keepout_on_ = false;
        if (done) return;
    }
#else
    if (safe([&] { return try_camp_capture(); })) return;
#endif

    // 5. Ally healing support
    if (safe([&] { return try_ally_support(); })) return;

    // 6. Gem tribute (pathing to altar when safe)
#if F_KEEPOUT || F_BURST
    keepout_on_ = true;
    {
        const bool done = safe([&] { return try_gem_tribute(enemies); });
        keepout_on_ = false;
        if (done) return;
    }
#else
    if (safe([&] { return try_gem_tribute(enemies); })) return;
#endif

    // 7. Safe recall to base for shopping & healing
    if (safe([&] { return try_recall_to_shop(); })) return;

    // 8. Farm camps
#if F_KEEPOUT || F_BURST
    keepout_on_ = true;
#endif
    try { farm_camps(enemies); } catch (...) {}
#if F_KEEPOUT || F_BURST
    keepout_on_ = false;
#endif

    // Dynamic scheduling priority for next round
    int priority = 50;
    const float hp_ratio = me.health() / std::max(1.0f, me.max_health());
    if (hp_ratio < 0.35f) {
        priority = 95; // act first to recall safely
    } else if (my_type == bc::champion_type::ryth || my_type == bc::champion_type::marcella) {
        priority = 88;
    } else if (my_type == bc::champion_type::vesper_vale || my_type == bc::champion_type::varg) {
        priority = 84;
    } else if (my_type == bc::champion_type::stellar) {
        priority = 80;
    }
    me.set_priority(priority);
}
