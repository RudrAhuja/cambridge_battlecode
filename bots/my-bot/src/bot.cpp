// Zeus bot — champion logic. main.cpp calls Bot::play_turn() once per turn.
//
// Turn priorities (first one that applies wins):
//   dead          -> shop, release claim
//   channelling   -> let recall / tribute / teleport finish
//   on spawn      -> shop, heal to ~90% before leaving
//   altar lock    -> cancel an enemy tribute we can reach
//   survive       -> low health: walk out of danger, then recall
//   win now       -> bank if carried gems finish the game
//   fight         -> hit enemy champions in range when the local fight is fair
//   bank          -> carry gems to the nearest altar once the bag is worth it
//   shop trip     -> recall to buy shards when lots of gold is unspent
//   farm          -> pick the best camp group by gems per turn, kill it, capture it
#include <cambc.h>
#include "bot.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <span>
#include <string>
#include <variant>

namespace bc = cambc;
using bc::team;
using bc::vec2;

namespace {

constexpr int CAMP_HP[5] = {1350, 2400, 500, 500, 20000};
constexpr int CAMP_STR[5] = {20, 60, 0, 0, 200};
constexpr std::uint16_t FAR = 60000;

// Tunables (kept together so they are easy to experiment with).
constexpr int BANK_AT = 60;            // carry this many gems before walking to an altar
constexpr int BANK_IF_ALTAR_WITHIN = 6; // ...or fewer if an altar is this close
constexpr float RETREAT_HP = 0.30f;    // fraction of max health that triggers retreat
constexpr float LEAVE_SPAWN_HP = 0.90f;
constexpr int SHOP_TRIP_GOLD = 210;    // recall to shop with this much unspent gold
constexpr int CORE = 99;               // champions in the main squad; extra ones freelance (99 = everyone in one squad)
constexpr bool DEBUG = false;          // true: print a status line per champion every 25 rounds (see replay logs)

int cheb(vec2 a, vec2 b) { return static_cast<int>(a.chebyshev_distance(b)); }

int tile_index(vec2 p) { return p.y * bc::map::width() + p.x; }

bool ability_excludes_walking(const bc::ability& ab) {
    try {
        const auto& inf = ab.info();
        if (!inf) return false;
        return std::visit([](const auto& v) { return v.exclusive_with_movement; }, *inf);
    } catch (...) { return false; }
}

bool in_cast_range(const bc::ability& ab, vec2 p) {
    try { return ab.valid_tiles().is_set(p); } catch (...) { return false; }
}

// Recall, ignoring the rare case where the engine refuses (e.g. stunned this turn).
bool safe_recall() {
    try { bc::self().recall(); return true; } catch (...) { return false; }
}

}  // namespace

// --------------------------------------------------------------------------
// Setup and memory
// --------------------------------------------------------------------------

void Bot::init() {
    initialised = true;
    auto& me = bc::self();
    kind = me.champion_name();

    allies_cache = bc::champions(team::ally);
    const auto& allies = allies_cache;
    n_allies = static_cast<int>(allies.size());
    for (int i = 0; i < n_allies; ++i)
        if (allies[i] == me) slot = i;
    n_free = std::max(0, n_allies - CORE);
    squad = squad_of(slot);

    static_block = bc::map::walls() | bc::map::holes() | bc::map::altars() | bc::map::spawn_region(team::enemy);

    // Everything we can walk to from our spawn (some altars sit behind walls).
    bc::bitboard reach_from_spawn;
    spawn_field.compute(static_block, bc::map::spawn_region(team::ally), reach_from_spawn);

    // Tiles from which we can tribute, and a distance field towards the nearest one.
    altar_goal.clear();
    for (auto a : bc::map::altars().positions()) {
        bc::bitboard around;
        around.draw_chebyshev(a, static_cast<float>(bc::constants::submit_gems_range));
        around &= ~static_block;
        around &= reach_from_spawn;
        if (around.is_empty()) continue;
        reachable_altars.push_back(a);
        altar_goal |= around;
    }
    bc::bitboard visited;
    altar_field.compute(static_block, altar_goal, visited);

    // Static camp-group facts.
    tile_group.assign(bc::map::width() * bc::map::height(), -1);
    live_groups = bc::map::camp_groups();
    const auto& all = live_groups;
    groups.resize(all.size());
    for (std::size_t i = 0; i < all.size(); ++i) {
        auto& g = groups[i];
        g.tiles = all[i].spawn_tiles();
        g.tile_list = g.tiles.positions();
        g.gems = static_cast<int>(all[i].gem_value());
        g.gold = static_cast<int>(all[i].gold_value());
        g.respawn = all[i].max_respawn_timer();
        bool first = true;
        for (const auto& c : all[i].camps()) {
            const int k = static_cast<int>(c.kind());
            g.hp_total += CAMP_HP[k];
            g.str_total += CAMP_STR[k];
            if (c.is_monolith()) g.monolith = true;
            if (first) { g.center = c.spawn_position(); first = false; }
            tile_group[tile_index(c.spawn_position())] = static_cast<int>(i);
        }
        all_camp_tiles |= g.tiles;
        g.altar_dist = altar_distance(g.center);
        if (g.altar_dist >= FAR) g.altar_dist = 60;
    }
}

void Bot::update_memory() {
    const int now = static_cast<int>(bc::round_number());
    const auto visible = bc::vision::visible_tiles();
    const auto& live = live_groups;
    for (std::size_t i = 0; i < live.size() && i < groups.size(); ++i) {
        auto& g = groups[i];
        bool seen = false;
        for (auto t : g.tile_list) if (visible.is_set(t)) { seen = true; break; }
        if (!seen) continue;
        // Same as camp_group::state(), minus the per-call vision rebuild (we already checked vision).
        const auto handle = static_cast<std::uint32_t>(static_cast<bc::handle_camp_group_t>(live[i]));
        std::uint32_t st = 0;
        if (bc::detail::sdk_camp_group_state(handle, &st) != 0 || st == 0) continue;
        {
            if (st == 3) {
                std::int32_t timer = 0;
                bc::detail::sdk_camp_group_cooldown(handle, &timer);
                g.ready_at = now + timer;
                g.reward_ready = false;
                g.hp_seen = -1;
            } else if (st == 2) {
                g.ready_at = 0;
                g.reward_ready = true;
                g.hp_seen = 0;
            } else {
                g.ready_at = 0;
                g.reward_ready = false;
                g.hp_seen = -1;  // filled below from visible camps
            }
            g.seen_round = now;
        }
    }
    // Remaining health of visible, living groups.
    vis_camps = bc::vision::camps();  // cached for the rest of the turn
    for (const auto& c : vis_camps) {
        const int gi = tile_group[tile_index(c.spawn_position())];
        if (gi < 0) continue;
        auto& g = groups[gi];
        if (g.hp_seen < 0 && g.seen_round == now) g.hp_seen = 0;
        if (g.seen_round == now) g.hp_seen += c.health();
    }
}

void Bot::ensure_field() {
    if (field_ready && field_origin == bc::self().position()) return;
    field_origin = bc::self().position();
    bc::bitboard roots;
    roots.set(field_origin, true);
    my_reach.clear();
    my_field.compute(static_block, roots, my_reach);
    field_ready = true;
}

int Bot::dist_to(vec2 p) {
    ensure_field();
    if (!my_reach.is_set(p)) return FAR;
    return my_field.get(p);
}

int Bot::group_distance(int gi) {
    int best = FAR;
    for (auto t : groups[gi].tile_list) best = std::min(best, dist_to(t));
    return best;
}

int Bot::altar_distance(vec2 p) const {
    const int d = altar_field.get(p);
    return d == 0 && !altar_goal.is_set(p) ? FAR : d;
}

float Bot::my_dps() const { return dps_cache; }

float Bot::compute_dps() const {
    auto& me = bc::self();
    float dps = me.strength();
    // Damage spells add roughly (multiplier * focus) every 8 turns.
    for (const auto& ab : me.abilities()) {
        if (ab.is_damage() || ab.is_aoe_damage() || ab.is_cc()) dps += me.focus() * 1.5f / 8.0f;
        if (ab.is_attack_reset()) dps += me.strength() / 8.0f;
    }
    return std::max(dps, 10.0f);
}

// Shared memory bytes 0..5 hold each ally's claimed group (+1, 0 = none).
void Bot::write_claim(int g) {
    if (slot >= 6) return;
    bc::shared_memory[slot] = static_cast<std::uint8_t>(g < 0 ? 0 : (g + 1) & 0xFF);
}

// Squad 0 is the core group; every freelancer gets its own id so claims keep them apart.
int Bot::squad_of(int s) const { return s >= n_allies - n_free ? 1 + s : 0; }

int Bot::claimers_other_squads(int g) const {
    int n = 0;
    for (int i = 0; i < std::min(n_allies, 6); ++i)
        if (squad_of(i) != squad && static_cast<int>(sm_cache[i]) == g + 1) ++n;
    return n;
}

// --------------------------------------------------------------------------
// Movement
// --------------------------------------------------------------------------

bc::bitboard Bot::blocked_now() const {
    auto blocked = static_block | bc::vision::champion_tiles() | bc::vision::camp_tiles() | bc::vision::teleport_tiles();
    blocked.set(bc::self().position(), false);
    return blocked;
}

// Use a dash (Vesper, Vendetta, Issac, Ren) to cover two tiles toward the goal.
bool Bot::try_dash(const bc::bitboard& goals, const bc::distance_field& field) {
    auto& me = bc::self();
    if (!me.can_cast()) return false;
    for (const auto& ab : me.abilities()) {
        if (!ab.is_dash() || !ab.is_ready()) continue;
        const auto here = me.position();
        const int cur = field.get(here);
        if (cur < 3) return false;  // close enough to just walk
        bc::bitboard land;
        try { land = ab.valid_tiles(); } catch (...) { return false; }
        land &= ~blocked_now();
        vec2 best = here;
        int best_d = cur;
        for (auto t : land.positions()) {
            const int d = field.get(t);
            if (d < best_d) { best_d = d; best = t; }
        }
        if (best == here || best_d > cur - 2) return false;
        try { return ab.use(best); } catch (...) { return false; }
    }
    return false;
}

bool Bot::step_towards(bc::bitboard goals, bool allow_dash) {
    auto& me = bc::self();
    if (goals.is_set(me.position())) return false;
    const auto blocked = blocked_now();
    goals &= ~blocked | bc::vision::camp_tiles();
    if (goals.is_empty()) return false;

    const auto path_walls = blocked & ~goals;
    bc::distance_field field;
    bc::bitboard visited, dest;
    dest.set(me.position(), true);
    field.compute_to(path_walls, goals, dest, visited);
    if (!visited.is_set(me.position())) {
        // Blocked by units: fall back to terrain-only path.
        bc::bitboard v2;
        field.compute_to(static_block & ~goals, goals, dest, v2);
        if (!v2.is_set(me.position())) return false;
    }
    bool moved = false;
    if (allow_dash) moved = try_dash(goals, field);
    if (!me.can_move()) return moved;

    for (int attempt = 0; attempt < 3; ++attempt) {
        auto step = me.position();
        int best = field.get(step);
        const auto now_blocked = blocked_now();
        for (auto t : now_blocked.reachable_tiles(me.position(), 1).positions()) {
            if (t == me.position()) continue;
            const int d = field.get(t);
            if (d < best) { best = d; step = t; }
        }
        if (step == me.position()) return moved;
        try {
            if (me.move_absolute(step)) return true;
        } catch (...) {
            return moved;
        }
        // Hidden unit in a bush blocked us; the tile is now revealed, retry.
    }
    return moved;
}

// --------------------------------------------------------------------------
// Shopping
// --------------------------------------------------------------------------

void Bot::shop() {
    auto& me = bc::self();
    using it = bc::item_type;

    // One altar lock (10 gold) so we can cancel enemy tributes.
    try {
        if (me.gold_count() >= 40 && me.can_buy(bc::consumable_type::altar_lock)) me.buy(bc::consumable_type::altar_lock);
    } catch (...) {}

    // Strength build for everyone: the first two emblems carry camp passives.
    //  Monster (+10% damage to camps) -> Jungle (-30% damage from camps) -> Power (6 shards' worth) forever.
    const std::array<std::pair<it, it>, 3> plan{{
        {it::monster_shard_of_strength, it::monster_emblem_of_strength},
        {it::jungle_shard_of_strength, it::jungle_emblem_of_strength},
        {it::power_shard_of_strength, it::power_emblem_of_strength},
    }};
    for (int guard = 0; guard < 20; ++guard) {
        const auto counts = me.item_count();
        it shard = plan.back().first;
        for (const auto& [s, e] : plan) {
            if (counts[e] == 0) { shard = s; break; }
        }
        if (!me.can_buy(shard, 1)) break;
        try { me.buy(shard, 1); } catch (...) { break; }
    }
}

// --------------------------------------------------------------------------
// Altar locks: cancel an enemy tribute within reach.
// --------------------------------------------------------------------------

bool Bot::use_altar_lock() {
    auto& me = bc::self();
    if (bc::vision::champion_tiles(team::enemy).is_empty()) return false;
    const auto& lock = me.consumables()[bc::consumable_type::altar_lock];
    try {
        if (lock.count() == 0) return false;
    } catch (...) { return false; }
    for (const auto& enemy : bc::vision::champions(team::enemy)) {
        bool tributing = false;
        try { tributing = enemy.is_submitting_gems(); } catch (...) {}
        if (!tributing) continue;
        for (auto a : bc::map::altars().positions()) {
            if (cheb(a, enemy.position()) > bc::constants::submit_gems_range) continue;
            if (cheb(a, me.position()) > 2 || bc::vision::has_altar_lock(a)) continue;
            try {
                if (lock.use(a)) return true;
            } catch (...) {}
        }
    }
    return false;
}

// --------------------------------------------------------------------------
// Combat helpers
// --------------------------------------------------------------------------

// Basic attack, then spend an attack-reset ability for a second hit.
bool Bot::attack_unit(const bc::unit& t) {
    auto& me = bc::self();
    if (!me.can_attack() || !t.is_visible() || t.health() <= 0 || !me.attack_tiles().is_set(t.position())) return false;
    try { me.attack(t); } catch (...) { return false; }
    if (me.can_cast()) {
        for (const auto& ab : me.abilities()) {
            if (!ab.is_attack_reset() || !ab.is_ready()) continue;
            if (!t.is_visible() || t.health() <= 0) break;
            try {
                if (ab.use() && me.can_attack() && t.is_visible() && t.health() > 0) me.attack(t);
            } catch (...) {}
            break;
        }
    }
    return true;
}

bool Bot::cast_damage_on_camp(const bc::camp& c, bool need_to_move) {
    auto& me = bc::self();
    if (!me.can_cast()) return false;
    for (const auto& ab : me.abilities()) {
        if (!(ab.is_damage() || ab.is_aoe_damage() || ab.is_cc()) || !ab.is_ready()) continue;
        if (!ab.can_target_camps() && !ab.can_target_ground()) continue;
        if (need_to_move && ability_excludes_walking(ab)) continue;
        if (!in_cast_range(ab, c.position())) continue;
        try {
            const bool ok = ab.can_target_camps() ? ab.use(c) : ab.use(c.position());
            if (ok) return true;
        } catch (...) {}
    }
    return false;
}

bool Bot::cast_damage_on_champion(const bc::champion& e, bool need_to_move) {
    auto& me = bc::self();
    if (!me.can_cast()) return false;
    for (const auto& ab : me.abilities()) {
        if (!(ab.is_damage() || ab.is_aoe_damage() || ab.is_cc()) || !ab.is_ready()) continue;
        if (!ab.can_target_enemies() && !ab.can_target_ground()) continue;
        if (need_to_move && ability_excludes_walking(ab)) continue;
        if (!in_cast_range(ab, e.position())) continue;
        try {
            const bool ok = ab.can_target_enemies() ? ab.use(e) : ab.use(e.position());
            if (ok) return true;
        } catch (...) {}
    }
    return false;
}

// Heals (Willow) and shields (Varg) — used whenever they help.
void Bot::cast_support() {
    auto& me = bc::self();
    if (!me.can_cast()) return;
    for (const auto& ab : me.abilities()) {
        if (!ab.is_ready()) continue;
        if (ab.is_heal()) {
            const bc::champion* best = nullptr;
            float best_missing = 0;
            const auto allies = bc::vision::champions(team::ally);
            for (const auto& a : allies) {
                if (a == me || !in_cast_range(ab, a.position())) continue;
                const float missing = a.max_health() - a.health();
                if (missing > best_missing) { best_missing = missing; best = &a; }
            }
            if (best && best_missing >= ab.heal_amount() * 0.6f) {
                try { if (ab.use(*best)) return; } catch (...) {}
            }
        } else if (ab.is_shield()) {
            if (damage_taken > 0 && me.health() < me.max_health() * 0.9f) {
                try { if (ab.use()) return; } catch (...) {}
            }
        }
    }
}

// --------------------------------------------------------------------------
// Survival: leave danger, then recall to heal.
// --------------------------------------------------------------------------

bool Bot::survive() {
    auto& me = bc::self();
    const float hp = me.health(), mx = me.max_health();
    const bool at_spawn = bc::map::spawn_region(team::ally).is_set(me.position());
    if (at_spawn) return false;

    const bool low = hp < mx * RETREAT_HP || (damage_taken > 0 && hp < damage_taken * 3.0f);
    if (!low) return false;

    // Nearby threats: visible enemy champions or camps that are hitting us.
    bool threatened = damage_taken > 0;
    for (const auto& e : bc::vision::champions(team::enemy))
        if (cheb(e.position(), me.position()) <= 5) threatened = true;

    // Finish a nearly dead monster rather than throwing the fight away.
    if (target >= 0 && damage_taken > 0 && hp > damage_taken * 2.0f) {
        for (const auto& c : vis_camps) {
            const int gi = tile_index(c.spawn_position());
            if (tile_group[gi] == target && c.health() <= me.strength() * 1.5f && me.attack_tiles().is_set(c.position())) {
                attack_unit(c);
                return true;
            }
        }
    }

    if (!threatened && safe_recall()) return true;
    // Walk toward spawn; that also walks out of most camp ranges.
    bc::bitboard goal = bc::map::spawn_region(team::ally);
    if (!step_towards(goal)) {
        // Cornered: hit back.
        for (const auto& e : bc::vision::champions(team::enemy)) if (attack_unit(e)) return true;
        for (const auto& c : vis_camps) if (attack_unit(c)) return true;
    }
    return true;
}

// --------------------------------------------------------------------------
// Enemy champions
// --------------------------------------------------------------------------

bool Bot::fight_champions() {
    auto& me = bc::self();
    if (bc::vision::champion_tiles(team::enemy).is_empty()) return false;
    const auto enemies = bc::vision::champions(team::enemy);
    if (enemies.empty()) return false;
    const auto allies = bc::vision::champions(team::ally);

    float our_power = 0, their_power = 0;
    for (const auto& a : allies)
        if (cheb(a.position(), me.position()) <= 6) our_power += a.health() * a.strength();
    for (const auto& e : enemies)
        if (cheb(e.position(), me.position()) <= 6) their_power += e.health() * e.strength();

    // Best enemy we can hit right now: one we can finish, then gem carriers (a kill steals the bag), then the weakest.
    const bc::champion* best = nullptr;
    float best_score = -1e9f;
    const auto reach = me.attack_tiles();
    for (const auto& e : enemies) {
        if (e.health() <= 0 || !reach.is_set(e.position())) continue;
        float gems = 0;
        try { gems = static_cast<float>(e.gem_count()); } catch (...) {}
        float score = -e.health() + gems * 15.0f;
        if (e.health() <= me.strength() * 2.0f) score += 5000.0f;
        if (score > best_score) { best_score = score; best = &e; }
    }
    const bool favourable = our_power >= their_power * 0.8f;
    if (best && (favourable || best->health() <= me.strength() * 2)) {
        cast_damage_on_champion(*best, false);
        if (best->is_visible() && best->health() > 0) attack_unit(*best);
        return true;
    }

    // Chase a fragile enemy that is close, if we are healthy and the fight is ours.
    if (favourable && me.health() > me.max_health() * 0.6f) {
        for (const auto& e : enemies) {
            if (cheb(e.position(), me.position()) <= 4 && e.health() < me.health() * 0.6f) {
                if (cast_damage_on_champion(e, false)) return true;
                bc::bitboard goal;
                goal.draw_chebyshev(e.position(), static_cast<float>(me.attack_range()));
                if (step_towards(goal)) {
                    if (attack_unit(e)) return true;
                    return true;
                }
            }
        }
    }
    return false;
}

// --------------------------------------------------------------------------
// Banking gems
// --------------------------------------------------------------------------

bool Bot::bank_gems(bool force) {
    auto& me = bc::self();
    const int carried = static_cast<int>(me.gem_count());
    if (carried == 0) return false;
    const int dA = altar_distance(me.position());
    const int now = static_cast<int>(bc::round_number());
    const int left = static_cast<int>(bc::constants::max_rounds) - now;
    const int need_to_win = static_cast<int>(bc::constants::winning_gems) - static_cast<int>(bc::global_submitted_gems(team::ally));

    bool want = force || carried >= BANK_AT || dA <= BANK_IF_ALTAR_WITHIN || carried >= need_to_win ||
                left < dA + (carried + 9) / 10 + 25;
    if (!want) return false;

    if (try_tribute()) return true;

    // Head for reachable altars, preferring ones we have not seen locked.
    bc::bitboard goals, open_goals;
    for (auto a : reachable_altars) {
        bc::bitboard around;
        around.draw_chebyshev(a, static_cast<float>(bc::constants::submit_gems_range));
        goals |= around;
        if (!bc::vision::has_altar_lock(a)) open_goals |= around;
    }
    goals &= altar_goal;
    open_goals &= altar_goal;
    if (!open_goals.is_empty()) goals = open_goals;
    if (goals.is_empty()) return false;
    const bool moved = step_towards(goals);
    if (try_tribute()) return true;
    return moved;
}

// Start a tribute at an altar in range; if every altar in range is locked, break the lock.
bool Bot::try_tribute() {
    auto& me = bc::self();
    if (me.gem_count() == 0) return false;
    vec2 locked{-1, -1};
    for (auto a : reachable_altars) {
        if (cheb(me.position(), a) > bc::constants::submit_gems_range) continue;
        if (!bc::vision::has_altar_lock(a)) {
            try { me.submit_gems(a); return true; } catch (...) {}
        } else {
            locked = a;
        }
    }
    if (locked.x >= 0 && me.can_attack()) {
        try {
            const auto lock = bc::vision::altar_lock_at(locked);
            if (lock.is_enemy()) { me.attack(lock); return true; }
        } catch (...) {}
        try { me.submit_gems(locked); return true; } catch (...) {}  // engine turns this into a lock attack
    }
    return false;
}

// --------------------------------------------------------------------------
// Farming camps
// --------------------------------------------------------------------------

// Is this group too dangerous for `helpers` champions like me to kill without dying?
bool Bot::too_dangerous(int gi, int helpers) const {
    const auto& g = groups[gi];
    if (g.reward_ready || g.str_total == 0) return false;
    const int now = static_cast<int>(bc::round_number());
    const float remaining = g.hp_seen >= 0 && now - g.seen_round < 30 ? g.hp_seen : static_cast<float>(g.hp_total);
    const float kill = remaining / (my_dps() * helpers);
    // The nearest champion soaks every hit; allies rotate aggro a little.
    const float damage_in = g.str_total * kill * (helpers > 1 ? 0.7f : 0.9f);
    const float pool = std::max(hp_cache, maxhp_cache * 0.8f) * (helpers > 1 ? 1.4f : 1.0f);
    return damage_in > pool * 0.8f;
}

// Score every group by (gems + some gold) per turn of travel, kill and capture time.
int Bot::choose_target(int helpers) {
    const int now = static_cast<int>(bc::round_number());
    const float dps = my_dps() * helpers;
    const bool early = now < 600;
    int best = -1;
    float best_score = -1;
    for (int gi = 0; gi < static_cast<int>(groups.size()); ++gi) {
        const auto& g = groups[gi];
        if (g.monolith) continue;
        const int d = group_distance(gi);
        if (d >= FAR) continue;
        const int wait = std::max(0, g.ready_at - (now + d));
        if (wait > 20) continue;
        if (too_dangerous(gi, helpers)) continue;
        const float remaining = g.reward_ready ? 0.0f : (g.hp_seen >= 0 && now - g.seen_round < 30 ? g.hp_seen : static_cast<float>(g.hp_total));
        const float kill = remaining / dps;

        float value = g.gems + (early ? 0.12f : 0.02f) * g.gold;
        if (value <= 0) continue;
        // Another squad already heading there: leave it to them.
        if (claimers_other_squads(gi) > 0) value *= 0.3f;

        const float cost = d + wait + kill + bc::constants::capture_time + 0.3f * g.altar_dist + 5.0f;
        float score = value / cost;
        if (gi == target) score *= 1.3f;
        if (score > best_score) { best_score = score; best = gi; }
    }
    return best;
}

void Bot::farm() {
    auto& me = bc::self();
    const int now = static_cast<int>(bc::round_number());

    // ---- squad bookkeeping ----
    const auto& allies = allies_cache;
    int squad_alive = 0, leader = -1;
    for (int i = 0; i < n_allies; ++i) {
        if (squad_of(i) != squad) continue;
        bool alive = true;
        try { alive = allies[i].is_alive(); } catch (...) {}
        if (!alive) continue;
        ++squad_alive;
        if (leader < 0) leader = i;
    }
    squad_alive = std::max(squad_alive, 1);
    const int sm = 6;  // shared-memory byte holding the core squad's target

    int chosen = -1;
    if (squad != 0) {
        // Freelancer: farm whatever is safe alone, otherwise reinforce the core squad.
        chosen = bc::fuel_remaining() > 45000 ? choose_target(1) : target;
        if (chosen < 0) chosen = static_cast<int>(sm_cache[6]) - 1;
    } else if (leader == slot) {
        const bool stale = target < 0 || target >= static_cast<int>(groups.size()) || groups[target].ready_at > now ||
                           now % 4 == 0 || static_cast<int>(sm_cache[6]) != target + 1;
        // Re-planning is the priciest step; skip it on turns already short of fuel.
        chosen = stale && bc::fuel_remaining() > 45000 ? choose_target(squad_alive) : target;
        bc::shared_memory[sm] = static_cast<std::uint8_t>(chosen < 0 ? 0 : chosen + 1);
    } else {
        const int t = static_cast<int>(static_cast<std::uint8_t>(bc::shared_memory[sm])) - 1;
        chosen = t;
        // Ignore the leader's order only if we know it is pointless (respawning far into the future).
        if (chosen >= 0 && groups[chosen].ready_at > now + group_distance(chosen) + 20) chosen = -1;
        if (chosen < 0 && bc::fuel_remaining() > 45000) chosen = choose_target(1);
    }
    if (chosen != target) { target = chosen; wait_turns = 0; }
    write_claim(target);

    // Never stand on a respawning group's tile: it freezes the respawn.
    for (const auto& g : groups) {
        if (g.ready_at > now && g.tiles.is_set(me.position())) {
            bc::bitboard away;
            away.draw_chebyshev(me.position(), 2.0f);
            away &= ~all_camp_tiles;
            away &= ~static_block;
            step_towards(away, false);
            break;
        }
    }

    if (target < 0) {
        if (me.gem_count() > 0) bank_gems(true);
        return;
    }
    auto& g = groups[target];

    std::vector<bc::camp> mine;
    for (const auto& c : vis_camps)
        if (tile_group[tile_index(c.spawn_position())] == target && c.health() > 0) mine.push_back(c);

    if (mine.empty()) {
        if (g.tiles.is_set(me.position())) { cast_support(); return; }  // capturing
        if (g.ready_at > now) {
            // Waiting for a respawn: hover next to it.
            bc::bitboard ring;
            for (auto t : g.tiles.positions()) ring.draw_chebyshev(t, 2.0f);
            ring &= ~g.tiles;
            ring &= ~static_block;
            step_towards(ring);
            return;
        }
        step_towards(g.tiles);
        return;
    }

    // ---- wait for the squad before waking a dangerous group ----
    bool untouched = true;
    for (const auto& c : mine) if (c.health() < c.max_health()) untouched = false;
    if (untouched && too_dangerous(target, 1) && wait_turns < 25) {
        int near = 1;
        for (const auto& a : bc::vision::champions(team::ally))
            if (!(a == me) && cheb(a.position(), me.position()) <= 5) ++near;
        int need = 1;
        while (need < squad_alive && too_dangerous(target, need)) ++need;
        if (near < need) {
            ++wait_turns;
            bc::bitboard ring;
            for (const auto& c : mine) ring.draw_chebyshev(c.position(), 5.0f);
            bc::bitboard danger;
            for (const auto& c : mine) danger.draw_chebyshev(c.position(), 3.0f);
            ring &= ~danger;
            ring &= ~static_block;
            if (!ring.is_set(me.position())) step_towards(ring);
            cast_support();
            return;
        }
    }

    // Kill order: most damage per remaining health first, harmless clusters last.
    std::sort(mine.begin(), mine.end(), [](const bc::camp& a, const bc::camp& b) {
        const float ka = a.strength() / std::max(1.0f, a.health());
        const float kb = b.strength() / std::max(1.0f, b.health());
        if (ka != kb) return ka > kb;
        return a.health() < b.health();
    });

    const bc::camp* in_range = nullptr;
    for (const auto& c : mine)
        if (me.attack_tiles().is_set(c.position())) { in_range = &c; break; }

    if (in_range) {
        cast_damage_on_camp(*in_range, false);
        if (in_range->is_visible() && in_range->health() > 0) attack_unit(*in_range);
        cast_support();
        return;
    }

    const auto& focus = mine.front();
    bc::bitboard goal;
    goal.draw_chebyshev(focus.position(), static_cast<float>(me.attack_range()));
    goal &= ~static_block;
    cast_damage_on_camp(focus, true);
    step_towards(goal);
    for (const auto& c : mine)
        if (attack_unit(c)) break;
    cast_support();
}

// --------------------------------------------------------------------------
// Turn entry point
// --------------------------------------------------------------------------

void Bot::play_turn() {
    auto& me = bc::self();
    if (!initialised) init();
    // Track the leanest turn for the debug log, whichever branch returns.
    struct FuelWatch { std::uint64_t& m; ~FuelWatch() { if (DEBUG && bc::round_number() > 2) m = std::min<std::uint64_t>(m, bc::fuel_remaining()); } } watch{min_fuel};

    if (!me.is_alive()) {
        write_claim(-1);
        shop();
        last_health = -1;
        return;
    }

    const float hp = me.health();
    damage_taken = last_health >= 0 ? std::max(0.0f, last_health - hp) : 0.0f;
    last_health = hp;

    if (DEBUG && bc::round_number() % 25 == 0) {
        std::cout << "R" << bc::round_number() << " s" << slot << " " << bc::to_string(kind) << " pos" << bc::to_string(me.position())
                  << " hp" << static_cast<int>(me.health()) << "/" << static_cast<int>(me.max_health()) << " gems" << me.gem_count()
                  << " gold" << me.gold_count() << " str" << me.strength() << " tgt" << target
                  << (me.is_recalling() ? " RECALL" : "") << (me.is_submitting_gems() ? " TRIBUTE" : "") << " ldr" << static_cast<int>(sm_cache[6]) << " minfuel" << min_fuel << "\n";
        min_fuel = 1u << 30;
    }
    if (me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()) return;
    update_memory();
    dps_cache = compute_dps();
    hp_cache = hp;
    maxhp_cache = me.max_health();
    bc::shared_memory.read(0, std::span{sm_cache.data(), sm_cache.size()});
    field_ready = false;  // distance map is built lazily (it is the most expensive query on big maps)

    const bool at_spawn = bc::map::spawn_region(team::ally).is_set(me.position());
    if (at_spawn || kind == bc::champion_type::tavi) shop();
    if (at_spawn) {
        if (hp < me.max_health() * LEAVE_SPAWN_HP && damage_taken == 0) { cast_support(); return; }
    }

    if (!me.can_move() && !me.can_attack() && !me.can_cast()) return;

    use_altar_lock();

    if (survive()) return;

    // Win immediately if our bag finishes the game.
    const int need = static_cast<int>(bc::constants::winning_gems) - static_cast<int>(bc::global_submitted_gems(team::ally));
    if (me.gem_count() > 0 && static_cast<int>(me.gem_count()) >= need && bank_gems(true)) return;

    if (fight_champions()) return;

    // Hold a capture in progress rather than leaving to bank.
    const bool capturing = target >= 0 && groups[target].tiles.is_set(me.position()) && groups[target].reward_ready;
    if (!capturing && bank_gems(false)) return;

    // Shopping trip: lots of unspent gold, nothing in the bag, not mid-fight.
    if (!capturing && kind != bc::champion_type::tavi && me.gem_count() == 0 && damage_taken == 0 &&
        me.gold_count() >= SHOP_TRIP_GOLD && !at_spawn && spawn_field.get(me.position()) > 6) {
        bool camp_near = false;
        for (const auto& c : vis_camps)
            if (cheb(c.position(), me.position()) <= 4) camp_near = true;
        if (!camp_near && safe_recall()) {
            write_claim(-1);
            return;
        }
    }

    farm();
}
