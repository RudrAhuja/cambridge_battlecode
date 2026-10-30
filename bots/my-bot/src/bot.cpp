// ─────────────────────────────────────────────────────────────────────────────
// bot.cpp – Cambridge Battlecode 2026 Champion Bot
// ─────────────────────────────────────────────────────────────────────────────

#include <cambc.h>
#include "bot.h"
#include "draft.h"
#include "random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace bc = cambc;

namespace {

int dist(bc::vec2 a, bc::vec2 b) {
    return static_cast<int>(a.chebyshev_distance(b));
}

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

} // namespace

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
    SharedState s = read_shared();
    s.ping_round_lo = static_cast<std::uint8_t>(bc::round_number() % 256);
    s.ping_x = static_cast<std::uint8_t>(pos.x);
    s.ping_y = static_cast<std::uint8_t>(pos.y);
    write_shared(s);
}

void Bot::release_claim() {
    if (my_slot >= 0 && my_slot < 5) {
        SharedState s = read_shared();
        if (s.claims[my_slot] != 0) {
            s.claims[my_slot] = 0;
            write_shared(s);
        }
    }
}

// ── Initialization ────────────────────────────────────────────────────────────
void Bot::init_if_needed() {
    if (initialized) return;
    auto& me = bc::self();
    my_type   = me.champion_name();
    is_ranged = (me.attack_range() > 1);

    // Cache static locations
    ally_spawn_tiles    = bc::map::spawn_region(bc::team::ally).positions();
    altar_tiles         = bc::map::altars().positions();
    respawn_until_round.assign(bc::map::camp_groups().size(), 0);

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
    camp_group_reachable.assign(bc::map::camp_groups().size(), true);

    initialized = true;
}

// ── Lightweight Logging ───────────────────────────────────────────────────────
void Bot::log_turn() const {
#if BOT_LOGGING
    debug_block({
        try {
            auto& me = bc::self();
            std::cout << "[R" << bc::round_number() << " " << bc::to_string(my_type) << " #" << my_slot << "]"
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
bool Bot::move_towards_goals(bc::bitboard goals) {
    auto& me = bc::self();
    if (!me.can_move()) return false;
    const auto my_pos = me.position();
    if (goals.is_set(my_pos)) return false;

    auto blocked = get_blocked_mask(my_pos);
    auto walkable_goals = goals & ~blocked;

    if (walkable_goals.is_empty()) {
        // Expand goals to adjacent walkable tiles if exact tiles are blocked (e.g. camps/altars)
        for (auto g : goals.positions()) {
            walkable_goals |= disc(g, 1) & ~blocked;
        }
    }
    if (walkable_goals.is_empty()) return false;

    // Fast path: sort walkable goal positions by distance and try engine-native move_towards!
    auto goal_positions = walkable_goals.positions();
    std::sort(goal_positions.begin(), goal_positions.end(), [&](bc::vec2 a, bc::vec2 b) {
        return dist(my_pos, a) < dist(my_pos, b);
    });

    int tries = std::min(6, static_cast<int>(goal_positions.size()));
    for (int k = 0; k < tries; ++k) {
        try {
            if (me.move_towards(goal_positions[k])) return true;
        } catch (...) {}
    }

    // Direct neighbor step towards closest goal if blocked by units
    if (!goal_positions.empty()) {
        const bc::vec2 target = goal_positions[0];
        const std::array<bc::vec2, 8> neighbors = {
            my_pos + bc::vec2{0, 1},  my_pos + bc::vec2{0, -1},
            my_pos + bc::vec2{1, 0},  my_pos + bc::vec2{-1, 0},
            my_pos + bc::vec2{1, 1},  my_pos + bc::vec2{-1, 1},
            my_pos + bc::vec2{1, -1}, my_pos + bc::vec2{-1, -1}
        };
        bc::vec2 best_step = my_pos;
        int best_d = dist(my_pos, target);
        for (auto n : neighbors) {
            if (!bc::map::is_in_bounds(n) || blocked.is_set(n)) continue;
            int d = dist(n, target);
            if (d < best_d) {
                best_d = d;
                best_step = n;
            }
        }
        if (best_step != my_pos) {
            try {
                if (me.move_absolute(best_step)) return true;
            } catch (...) {}
        }
    }

    return false;
}

bool Bot::move_to_tile(bc::vec2 destination) {
    bc::bitboard goals;
    goals.set(destination, true);
    return move_towards_goals(goals);
}

// ── Shopping ──────────────────────────────────────────────────────────────────
void Bot::buy_items() {
    auto& me = bc::self();
    const bool at_spawn = bc::map::spawn_region(bc::team::ally).is_set(me.position());
    if (!at_spawn && my_type != bc::champion_type::tavi) return;

    // Archetype-based shard choice
    bc::item_type shard = bc::item_type::power_shard_of_strength;
    switch (my_type) {
        case bc::champion_type::vesper_vale: {
            auto items = me.item_count();
            if (items[bc::item_type::treasure_emblem_of_strength] == 0) {
                shard = bc::item_type::treasure_shard_of_strength;
            } else {
                shard = bc::item_type::power_shard_of_strength;
            }
            break;
        }
        case bc::champion_type::stellar:
        case bc::champion_type::willow:
        case bc::champion_type::prism:
        case bc::champion_type::cassi:
            shard = bc::item_type::power_shard_of_focus;
            break;
        case bc::champion_type::ryth:
        case bc::champion_type::marcella:
        case bc::champion_type::varg:
        default:
            shard = bc::item_type::power_shard_of_strength;
            break;
    }

    // Spend gold immediately on shards
    try {
        unsigned count = me.gold_count() / shard.cost();
        if (count > 0 && me.can_buy(shard, count)) {
            me.buy(shard, count);
        }
    } catch (...) {}

    // Buy altar lock consumable if on spawn
    if (at_spawn) {
        try {
            if (me.can_buy(bc::consumable_type::altar_lock)) {
                me.buy(bc::consumable_type::altar_lock);
            }
        } catch (...) {}
    }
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
    const bool low_hp = (hp_ratio < 0.40f);
    if (!low_hp) return false;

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
        for (const auto& c : bc::vision::camps()) {
            if (c.is_visible() && c.is_awake() && c.health() > 0) {
                if (dist(my_pos, c.position()) <= c.attack_range() + 1) {
                    awake_monster_near = true;
                    break;
                }
            }
        }
    } catch (...) {}

    // Safe to channel recall ONLY if no enemy champion and no awake camp adjacent
    if (!enemy_near && !awake_monster_near) {
        try {
            me.recall();
            release_claim();
            current_target_camp = -1;
            return true;
        } catch (...) {}
    }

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
            for (const auto& ally : bc::vision::champions(bc::team::ally)) {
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

    update_enemy_ping(enemies[0].position());

    // 1. Check for channeling enemy to interrupt (stun/CC or kill)
    const bc::champion* channeling_enemy = nullptr;
    for (const auto& e : enemies) {
        if (e.is_submitting_gems() || e.is_recalling()) {
            channeling_enemy = &e;
            break;
        }
    }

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
        if (!me.attack_tiles().is_set(e.position())) continue;
        float score = 0.0f;
        if (e.health() <= me.strength()) score += 10000.0f;
        score += (1.0f - e.health() / std::max(1.0f, e.max_health())) * 500.0f;
        if (e.is_submitting_gems()) score += 2000.0f;
        score -= dist(me.position(), e.position()) * 10.0f;
        if (score > best_score) {
            best_score = score;
            target_in_range = &e;
        }
    }

    if (target_in_range != nullptr) {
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
                if (try_cast_attack_reset(me) && me.can_attack()) {
                    if (target_in_range->is_visible() && target_in_range->health() > 0) {
                        me.attack(*target_in_range);
                    }
                }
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

    // 3. Out of range decisions:
    // If carrying gems (>= 10) AND enemy is far away (min_enemy_dist > 3), disengage to tribute!
    if (me.gem_count() >= 10 && min_enemy_dist > 3) {
        return false;
    }

    // Approach enemy to attack reach
    int reach = is_ranged ? 3 : 1;
    if (move_towards_goals(disc(closest_enemy->position(), reach))) {
        if (!is_ranged && me.can_attack() && dist(me.position(), closest_enemy->position()) <= 1) {
            try {
                me.attack(*closest_enemy);
                if (try_cast_attack_reset(me) && me.can_attack()) {
                    me.attack(*closest_enemy);
                }
            } catch (...) {}
        }
        return true;
    }

    return false;
}

// ── Camp Group Capture (standing on spawn tile for 5 turns) ───────────────────
bool Bot::try_camp_capture() {
    auto& me = bc::self();
    const auto vis = bc::vision::visible_tiles();
    const auto groups = bc::map::camp_groups();

    for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
        const auto& group = groups[i];
        if ((group.spawn_tiles() & vis).is_empty()) continue;
        try {
            auto st = group.state();
            if (auto* r = std::get_if<bc::map::camp_group_respawning>(&st)) {
                if (i < static_cast<int>(respawn_until_round.size())) {
                    respawn_until_round[i] = bc::round_number() + r->timer;
                }
                continue;
            }
            if (!std::holds_alternative<bc::map::camp_group_reward_available>(st)) continue;

            // If we are already on a spawn tile, stay put to capture!
            if (group.spawn_tiles().is_set(me.position())) {
                if (i < static_cast<int>(respawn_until_round.size())) {
                    respawn_until_round[i] = bc::round_number() + group.max_respawn_timer();
                }
                return true;
            }

            // If an ally is already standing on a spawn tile, let them capture it
            bool ally_capturing = false;
            for (const auto& ally : bc::vision::champions(bc::team::ally)) {
                if (ally == me) continue;
                if (group.spawn_tiles().is_set(ally.position())) {
                    ally_capturing = true;
                    break;
                }
            }
            if (ally_capturing) continue;

            // Move onto spawn tile
            if (move_towards_goals(group.spawn_tiles())) return true;
        } catch (...) {}
    }
    return false;
}

// ── Tribute Banking ───────────────────────────────────────────────────────────
bool Bot::try_gem_tribute(const std::vector<bc::champion>& enemies) {
    auto& me = bc::self();
    const std::uint32_t gems = me.gem_count();
    if (gems == 0) return false;

    // 1. If adjacent to altar: ALWAYS submit gems!
    for (const auto& altar : altar_tiles) {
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
            } catch (...) {}
        }
    }

    // 2. Decide if we should path towards an altar
    int nearest_altar_dist = 99999;
    for (const auto& altar : altar_tiles) {
        nearest_altar_dist = std::min(nearest_altar_dist, dist(me.position(), altar));
    }

    const float hp_ratio = me.health() / std::max(1.0f, me.max_health());
    const bool enemy_visible = !enemies.empty();
    const bool should_bank = (gems >= 15)
                          || (enemy_visible && gems >= 5)
                          || (hp_ratio < 0.50f && gems >= 5);

    if (should_bank) {
        bc::bitboard altar_adj;
        for (const auto& altar : altar_tiles) {
            altar_adj |= disc(altar, bc::constants::submit_gems_range);
        }
        if (move_towards_goals(altar_adj)) return true;
    }

    return false;
}

// ── Recall to Shop ────────────────────────────────────────────────────────────
bool Bot::try_recall_to_shop() {
    auto& me = bc::self();
    if (my_type == bc::champion_type::tavi) return false;
    if (me.gem_count() > 0) return false;
    // Recall to shop if we have enough for a full emblem (150 gold) and took damage, or if hoarding gold (>= 240)
    const bool worthwhile = (me.gold_count() >= 240) || (me.gold_count() >= 150 && me.health() < me.max_health() * 0.75f);
    if (!worthwhile) return false;

    // Check if already on or very near ally spawn
    int min_spawn_d = 999;
    for (const auto& sp : ally_spawn_tiles) {
        min_spawn_d = std::min(min_spawn_d, dist(me.position(), sp));
    }
    if (min_spawn_d <= 4) return false;

    // Must be safe to channel recall: no visible enemies
    if (!bc::vision::champions(bc::team::enemy).empty()) return false;

    // No awake monster adjacent
    for (const auto& c : bc::vision::camps()) {
        if (c.is_visible() && c.is_awake() && c.health() > 0 && dist(me.position(), c.position()) <= 2) {
            return false;
        }
    }

    try {
        me.recall();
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
    const auto groups = bc::map::camp_groups();
    const auto vis    = bc::vision::visible_tiles();
    const float my_str = me.strength();
    const int   my_spd = std::max(1, me.base_stats().base_move_speed);

    // Try first pass: consider only UNCLAIMED camps
    // Try second pass: allow shared camps if all are claimed
    for (int pass = 0; pass < 2; ++pass) {
        int best_idx = -1;
        float best_score = -1e9f;

        for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
            const auto& g = groups[i];

            // Skip respawning camps known from tracking
            if (i < static_cast<int>(respawn_until_round.size()) && bc::round_number() < respawn_until_round[i]) {
                continue;
            }

            // Skip statically unreachable camps
            if (i < static_cast<int>(camp_group_reachable.size()) && !camp_group_reachable[i]) {
                continue;
            }

            // Skip respawning camps in vision
            if (!(g.spawn_tiles() & vis).is_empty()) {
                try {
                    auto st = g.state();
                    if (auto* r = std::get_if<bc::map::camp_group_respawning>(&st)) {
                        if (i < static_cast<int>(respawn_until_round.size())) {
                            respawn_until_round[i] = bc::round_number() + r->timer;
                        }
                        continue;
                    }
                    // If reward is available and uncontested, take it immediately!
                    if (std::holds_alternative<bc::map::camp_group_reward_available>(st)) {
                        bool ally_capturing = false;
                        for (const auto& ally : bc::vision::champions(bc::team::ally)) {
                            if (ally == me) continue;
                            if (g.spawn_tiles().is_set(ally.position())) {
                                ally_capturing = true;
                                break;
                            }
                        }
                        if (!ally_capturing) return i;
                    }
                } catch (...) {}
            }

            // Check how many other living allies claimed this group
            int claims_by_others = 0;
            for (int slot = 0; slot < 5; ++slot) {
                if (slot == my_slot) continue;
                if (shared.claims[slot] == static_cast<std::uint8_t>(i + 1)) {
                    claims_by_others++;
                }
            }
            int max_claims = (g.camps().size() >= 3) ? 2 : 1;
            if (pass == 0 && claims_by_others >= max_claims) continue;

            // Inspect group camps
            bool has_monolith = false;
            bool harmless = true;
            float total_hp = 0.0f;
            int dangerous_monsters = 0;
            float pack_dps = 0.0f;
            for (const auto& camp : g.camps()) {
                if (camp.is_monolith()) {
                    has_monolith = true;
                    dangerous_monsters++;
                    pack_dps += 200.0f;
                } else if (camp.is_wolf()) {
                    harmless = false;
                    dangerous_monsters++;
                    pack_dps += 35.0f;
                } else if (camp.is_elk()) {
                    harmless = false;
                    dangerous_monsters++;
                    pack_dps += 40.0f;
                } else if (!camp.is_gem_cluster() && !camp.is_gold_cluster()) {
                    harmless = false;
                }

                try {
                    total_hp += camp.is_visible() ? camp.health() : camp.base_stats().base_health;
                } catch (...) {
                    total_hp += camp.base_stats().base_health;
                }
            }

            // Never initiate a Monolith (20,000 HP, hits for 200)
            if (has_monolith) continue;

            // Nearest spawn tile distance
            int min_d = 99999;
            for (const auto& sp : g.spawn_tiles().positions()) {
                min_d = std::min(min_d, dist(me.position(), sp));
            }

            float travel = static_cast<float>(min_d) / static_cast<float>(my_spd);
            float kill = total_hp / std::max(1.0f, my_str * (is_ranged ? 1.0f : 1.3f));
            if (claims_by_others > 0) kill *= 0.55f;
            float capture = 5.0f;

            float effective_gems = static_cast<float>(g.gem_value()) + static_cast<float>(g.gold_value()) * 0.1f;
            if (g.gem_value() == 0) {
                effective_gems = 1.0f; // low priority for 0-gem gold clusters
            } else if (harmless) {
                effective_gems += 15.0f; // bonus for 24-gem safe cluster
            }

            float score = effective_gems / (travel + kill + capture + 1.0f);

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
    const auto vis_camps = bc::vision::camps();
    const auto groups = bc::map::camp_groups();
    const auto vis = bc::vision::visible_tiles();

    // 1. Prioritize attacking camps already in range
    const bc::camp* target_camp = nullptr;
    float lowest_hp = 1e9f;

    for (const auto& c : vis_camps) {
        if (!c.is_visible() || c.health() <= 0) continue;
        if (!me.attack_tiles().is_set(c.position())) continue;
        if (c.health() < lowest_hp) {
            lowest_hp = c.health();
            target_camp = &c;
        }
    }

    // Check if an awake monster is at distance 1
    const bc::camp* melee_monster = nullptr;
    for (const auto& c : vis_camps) {
        if (c.is_visible() && c.is_awake() && c.health() > 0 && dist(my_pos, c.position()) == 1) {
            melee_monster = &c;
            break;
        }
    }

    // ── RANGED KITING LOGIC ──
    if (is_ranged && melee_monster != nullptr) {
        // Can we finish the monster this turn?
        if (target_camp != nullptr && target_camp->health() <= me.strength()) {
            if (me.can_attack()) {
                try { me.attack(*target_camp); } catch (...) {}
                return;
            }
        }

        // Cannot finish it: step back to distance >= 2!
        if (me.can_move()) {
            auto blocked = get_blocked_mask(my_pos);
            bc::vec2 best_retreat = my_pos;
            int max_retreat_dist = 1;
            for (bc::vec2 t : disc(my_pos, 1).positions()) {
                if (t == my_pos || blocked.is_set(t)) continue;
                int d = dist(t, melee_monster->position());
                if (d > max_retreat_dist) {
                    max_retreat_dist = d;
                    best_retreat = t;
                }
            }
            if (best_retreat != my_pos) {
                try {
                    if (me.move_absolute(best_retreat)) {
                        if (me.can_cast()) {
                            for (const auto& ab : me.abilities()) {
                                if (ab.is_ready() && !ab.is_attack_reset() && !ab.is_dash() && !is_exclusive_with_move(ab)) {
                                    if (ab.can_target_camps()) {
                                        try { if (ab.use(*melee_monster)) break; } catch (...) {}
                                    } else if (ab.can_target_ground()) {
                                        try { if (ab.use(melee_monster->position())) break; } catch (...) {}
                                    }
                                }
                            }
                        }
                        return;
                    }
                } catch (...) {}
            }
        }
    }

    // ── ATTACK IN RANGE ──
    if (target_camp != nullptr) {
        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (ab.is_shield() && ab.is_ready()) {
                    try { ab.use(); } catch (...) {}
                    break;
                }
            }
        }

        if (me.can_attack()) {
            try {
                me.attack(*target_camp);
                if (try_cast_attack_reset(me) && me.can_attack()) {
                    if (target_camp->is_visible() && target_camp->health() > 0) {
                        me.attack(*target_camp);
                    }
                }
            } catch (...) {}
        }

        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash() || ab.is_shield()) continue;
                if (is_exclusive_with_move(ab) && !me.can_move()) continue;
                bool ok = false;
                if (ab.can_target_camps()) {
                    try { ok = ab.use(*target_camp); } catch (...) {}
                } else if (ab.can_target_ground()) {
                    try { ok = ab.use(target_camp->position()); } catch (...) {}
                }
                if (ok) break;
            }
        }
        return;
    }

    // 2. Approach nearest visible camp within sight (dist <= 6)
    const bc::camp* nearest_vis_camp = nullptr;
    int min_vis_d = 999;
    for (const auto& c : vis_camps) {
        if (!c.is_visible() || c.health() <= 0 || c.is_monolith()) continue;
        int d = dist(my_pos, c.position());
        if (d < min_vis_d) {
            min_vis_d = d;
            nearest_vis_camp = &c;
        }
    }

    if (nearest_vis_camp != nullptr && min_vis_d <= 6) {
        int reach = is_ranged ? 2 : 1;
        if (move_towards_goals(disc(nearest_vis_camp->position(), reach))) {
            if (!is_ranged && me.can_attack() && dist(me.position(), nearest_vis_camp->position()) <= 1) {
                try {
                    me.attack(*nearest_vis_camp);
                    if (try_cast_attack_reset(me) && me.can_attack()) {
                        me.attack(*nearest_vis_camp);
                    }
                } catch (...) {}
            }
            return;
        }
    }

    // ── TARGET CAMP GROUP VALIDATION & SELECTION ──
    if (current_target_camp >= 0 && current_target_camp < static_cast<int>(groups.size())) {
        const auto& g = groups[current_target_camp];
        if (!(g.spawn_tiles() & vis).is_empty()) {
            try {
                auto st = g.state();
                if (std::holds_alternative<bc::map::camp_group_respawning>(st)) {
                    current_target_camp = -1;
                    release_claim();
                } else if (std::holds_alternative<bc::map::camp_group_reward_available>(st)) {
                    if (g.spawn_tiles().is_set(me.position())) return;
                    if (move_towards_goals(g.spawn_tiles())) return;
                }
            } catch (...) {}
        }
    } else {
        current_target_camp = -1;
    }

    if (current_target_camp == -1) {
        SharedState shared = read_shared();
        current_target_camp = pick_best_camp_group(shared);

        if (current_target_camp >= 0 && my_slot >= 0 && my_slot < 5) {
            shared.claims[my_slot] = static_cast<std::uint8_t>(current_target_camp + 1);
            write_shared(shared);
        }
    }

    // If we have a target camp group:
    if (current_target_camp >= 0 && current_target_camp < static_cast<int>(groups.size())) {
        const auto& target_group = groups[current_target_camp];

        // Check if any visible camp belongs to this group or is immediately adjacent (dist <= 2)
        const bc::camp* approach_camp = nullptr;
        int min_d = 999;
        for (const auto& c : vis_camps) {
            if (!c.is_visible() || c.health() <= 0 || c.is_monolith()) continue;
            int d = dist(my_pos, c.position());
            bool is_our_group = false;
            try { is_our_group = (c.camp_group() == target_group); } catch (...) {}

            if (is_our_group || d <= 4) {
                if (d < min_d) {
                    min_d = d;
                    approach_camp = &c;
                }
            }
        }

        if (approach_camp != nullptr) {
            int reach = is_ranged ? 2 : 1;
            if (move_towards_goals(disc(approach_camp->position(), reach))) {
                if (!is_ranged && me.can_attack() && dist(me.position(), approach_camp->position()) <= 1) {
                    try {
                        me.attack(*approach_camp);
                        if (try_cast_attack_reset(me) && me.can_attack()) {
                            me.attack(*approach_camp);
                        }
                    } catch (...) {}
                }
                return;
            }
        }

        // Approach spawn tiles of target camp group
        if (!move_towards_goals(target_group.spawn_tiles())) {
            // Target is unreachable or blocked
            if (current_target_camp >= 0 && current_target_camp < static_cast<int>(camp_group_reachable.size())) {
                camp_group_reachable[current_target_camp] = false;
            }
            current_target_camp = -1;
            release_claim();
            bc::bitboard fallback_goals;
            for (size_t i = 0; i < groups.size(); ++i) {
                if (i < camp_group_reachable.size() && camp_group_reachable[i]) {
                    fallback_goals |= groups[i].spawn_tiles();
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
            fallback_goals |= groups[i].spawn_tiles();
        }
    }
    move_towards_goals(fallback_goals);
}

// ── Turn Dispatcher ───────────────────────────────────────────────────────────
void Bot::play_turn() {
    init_if_needed();

    auto& me = bc::self();
    if (!me.is_alive() || me.is_recalling() || me.is_submitting_gems() || me.is_teleporting())
        return;

    log_turn();
    buy_items();
    manage_ward();

    // Query visible enemies
    std::vector<bc::champion> enemies;
    for (const auto& e : bc::vision::champions(bc::team::enemy)) {
        if (e.is_visible() && e.is_alive() && e.health() > 0) {
            enemies.push_back(e);
        }
    }

    bool enemy_threatening = false;
    for (const auto& e : enemies) {
        if (dist(me.position(), e.position()) <= 3) {
            enemy_threatening = true;
            break;
        }
    }

    // 1. Critical defense / recall if low HP
    if (try_defensive_recovery(enemies)) return;

    // 2. Combat / interrupt channeling enemies (if enemy is threatening or in attack range)
    if (try_interrupt_or_combat(enemies)) return;

    // 3. Immediate altar submission if already adjacent to altar (safe if no immediate threat)
    if (!enemy_threatening) {
        for (const auto& altar : altar_tiles) {
            if (dist(me.position(), altar) <= bc::constants::submit_gems_range && me.gem_count() > 0) {
                if (try_gem_tribute(enemies)) return;
            }
        }
    }

    // 4. Capture cleared camp groups (stand on tile for 5 turns)
    if (try_camp_capture()) return;

    // 5. Ally healing support
    if (try_ally_support()) return;

    // 6. Gem tribute (pathing to altar when safe)
    if (try_gem_tribute(enemies)) return;

    // 7. Safe recall to base for shopping & healing
    if (try_recall_to_shop()) return;

    // 8. Farm camps
    farm_camps(enemies);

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
