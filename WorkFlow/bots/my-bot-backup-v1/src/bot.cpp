#include <cambc.h>
#include "bot.h"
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

using cambc::vec2;
using cambc::team;

namespace {

struct TeamPing {
    std::uint16_t round;
    std::uint8_t x;
    std::uint8_t y;
    std::uint8_t type; // 1 = enemy spotted
    std::uint8_t pad[3];
};
static_assert(sizeof(TeamPing) == 8);

int distance(vec2 a, vec2 b) {
    return static_cast<int>(a.chebyshev_distance(b));
}

cambc::bitboard tiles_around(vec2 position, int radius) {
    cambc::bitboard tiles;
    tiles.clear();
    tiles.draw_chebyshev(position, static_cast<float>(radius));
    return tiles;
}

cambc::bitboard blocked_tiles() {
    auto blocked = cambc::map::walls() | cambc::map::holes() | cambc::map::altars()
        | cambc::map::spawn_region(team::enemy) | cambc::vision::champion_tiles()
        | cambc::vision::camp_tiles() | cambc::vision::teleport_tiles();
    blocked.set(cambc::self().position(), false);
    return blocked;
}

bool is_exclusive_with_movement(const cambc::ability& ab) {
    if (!ab.info().has_value()) return false;
    return std::visit([](const auto& val) {
        return val.exclusive_with_movement;
    }, *ab.info());
}

bool move_towards_goals(cambc::bitboard goals) {
    auto& me = cambc::self();
    if (!me.can_move()) return false;
    if (goals.is_set(me.position())) return false;

    const auto blocked = blocked_tiles();
    goals &= ~blocked;
    if (goals.is_empty()) return false;

    if (goals.count() == 1) {
        vec2 single_goal = goals.positions()[0];
        if (!blocked.is_set(single_goal)) {
            try {
                if (me.move_towards(single_goal)) return true;
            } catch (...) {}
        }
    }

    cambc::distance_field field;
    cambc::bitboard visited;
    field.compute_to(blocked, goals, tiles_around(me.position(), 0), visited);

    const auto current_pos = me.position();
    const auto current_dist = field.get(current_pos);
    if (current_dist == cambc::distance_field::unreachable) return false;

    auto candidates = blocked.reachable_tiles(current_pos, static_cast<std::uint16_t>(me.base_stats().base_move_speed)).positions();
    std::sort(candidates.begin(), candidates.end(), [&](vec2 a, vec2 b) {
        return field.get(a) < field.get(b);
    });

    for (vec2 next_step : candidates) {
        if (field.get(next_step) >= current_dist) continue;
        try {
            if (me.move_absolute(next_step)) {
                return true;
            }
        } catch (...) {}
    }
    return false;
}

bool try_cast_attack_reset(cambc::champion& me) {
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

void Bot::init_if_needed() {
    if (initialized) return;
    auto& me = cambc::self();
    my_type = me.champion_name();
    is_ranged = (me.attack_range() > 1);
    initialized = true;
}

void Bot::buy_items() {
    auto& me = cambc::self();
    const bool at_spawn = cambc::map::spawn_region(team::ally).is_set(me.position());

    if (!at_spawn && my_type != cambc::champion_type::tavi) return;

    cambc::item_type shard_to_buy = cambc::item_type::power_shard_of_strength;

    switch (my_type) {
        case cambc::champion_type::vesper_vale: {
            auto items = me.item_count();
            if (items[cambc::item_type::treasure_emblem_of_strength] == 0) {
                shard_to_buy = cambc::item_type::treasure_shard_of_strength;
            } else {
                shard_to_buy = cambc::item_type::power_shard_of_strength;
            }
            break;
        }
        case cambc::champion_type::ryth:
        case cambc::champion_type::marcella:
            shard_to_buy = cambc::item_type::power_shard_of_health;
            break;
        case cambc::champion_type::varg:
        case cambc::champion_type::vendetta:
        case cambc::champion_type::ren:
        case cambc::champion_type::issac:
        case cambc::champion_type::tavi:
            shard_to_buy = cambc::item_type::power_shard_of_strength;
            break;
        case cambc::champion_type::stellar:
        case cambc::champion_type::willow:
        case cambc::champion_type::prism:
        case cambc::champion_type::cassi:
            shard_to_buy = cambc::item_type::power_shard_of_focus;
            break;
    }

    try {
        const unsigned count = me.gold_count() / shard_to_buy.cost();
        if (count > 0 && me.can_buy(shard_to_buy, count)) {
            me.buy(shard_to_buy, count);
        }
    } catch (...) {}

    if (at_spawn && me.gold_count() >= 10) {
        try {
            if (me.can_buy(cambc::consumable_type::altar_lock)) {
                me.buy(cambc::consumable_type::altar_lock);
            }
        } catch (...) {}
    }
}

void Bot::manage_ward() {
    auto& me = cambc::self();
    if (me.ward_cooldown() != 0) return;

    auto existing_wards = me.ward_positions();
    if (!existing_wards.empty()) {
        if (distance(me.position(), existing_wards[0]) <= 5) return;
    }

    auto placement_tiles = me.ward_placement_tiles();
    auto bush_targets = placement_tiles & cambc::map::bushes();
    if (!bush_targets.is_empty()) {
        try {
            if (me.place_ward(bush_targets.positions()[0])) return;
        } catch (...) {}
    }

    for (auto altar : cambc::map::altars().positions()) {
        auto altar_approach = placement_tiles & tiles_around(altar, 2) & ~cambc::map::altars() & ~cambc::map::walls();
        if (!altar_approach.is_empty()) {
            try {
                if (me.place_ward(altar_approach.positions()[0])) return;
            } catch (...) {}
        }
    }

    const auto my_pos = me.position();
    const auto enemy_spawn = cambc::map::spawn_region(team::enemy).positions()[0];
    int best_dist = distance(my_pos, enemy_spawn);
    vec2 best_tile = my_pos;

    for (vec2 tile : placement_tiles.positions()) {
        if (cambc::map::walls().is_set(tile) || cambc::map::holes().is_set(tile) || cambc::map::altars().is_set(tile)) continue;
        int d = distance(tile, enemy_spawn);
        if (d < best_dist) {
            best_dist = d;
            best_tile = tile;
        }
    }

    if (best_tile != my_pos) {
        try {
            me.place_ward(best_tile);
        } catch (...) {}
    }
}

bool Bot::try_defensive_recovery(const std::vector<cambc::champion>& enemies) {
    auto& me = cambc::self();
    const bool at_spawn = cambc::map::spawn_region(team::ally).is_set(me.position());
    if (at_spawn) return false;

    const bool low_hp = (me.health() < me.max_health() * 0.35f);
    if (!low_hp) return false;

    bool enemy_threatening = false;
    for (const auto& enemy : enemies) {
        if (distance(me.position(), enemy.position()) <= 5) {
            enemy_threatening = true;
            break;
        }
    }

    if (!enemy_threatening) {
        try {
            me.recall();
            return true;
        } catch (...) {}
    }

    if (me.can_cast()) {
        for (const auto& ab : me.abilities()) {
            if (ab.is_dash() && ab.is_ready()) {
                const auto ally_spawn = cambc::map::spawn_region(team::ally).positions()[0];
                int best_dist = distance(me.position(), ally_spawn);
                vec2 best_dash = me.position();
                auto blocked = blocked_tiles();

                for (vec2 tile : tiles_around(me.position(), 2).positions()) {
                    if (tile == me.position() || blocked.is_set(tile) || cambc::map::holes().is_set(tile)) continue;
                    int d = distance(tile, ally_spawn);
                    if (d < best_dist) {
                        best_dist = d;
                        best_dash = tile;
                    }
                }
                if (best_dash != me.position()) {
                    try {
                        if (ab.use(best_dash)) return true;
                    } catch (...) {}
                }
            }
        }
    }

    cambc::bitboard spawn_goals = cambc::map::spawn_region(team::ally);
    return move_towards_goals(spawn_goals);
}

bool Bot::try_ally_support() {
    auto& me = cambc::self();
    if (!me.can_cast()) return false;

    for (const auto& ab : me.abilities()) {
        if (ab.is_heal() && ab.is_ready()) {
            const auto allies = cambc::vision::champions(team::ally);
            const cambc::champion* best_heal_target = nullptr;
            float max_missing_hp = 0.0f;

            for (const auto& ally : allies) {
                if (ally.position() == me.position()) continue;
                if (distance(me.position(), ally.position()) > 4) continue;
                float missing = ally.max_health() - ally.health();
                if (missing > 80.0f && missing > max_missing_hp) {
                    max_missing_hp = missing;
                    best_heal_target = &ally;
                }
            }

            if (best_heal_target != nullptr) {
                try {
                    if (ab.use(*best_heal_target)) return true;
                } catch (...) {}
            }
        }
    }
    return false;
}

bool Bot::try_combat(const std::vector<cambc::champion>& enemies) {
    auto& me = cambc::self();
    if (enemies.empty()) return false;

    // Report first enemy position to team shared memory
    TeamPing ping{};
    ping.round = static_cast<std::uint16_t>(cambc::round_number());
    ping.x = static_cast<std::uint8_t>(enemies[0].position().x);
    ping.y = static_cast<std::uint8_t>(enemies[0].position().y);
    ping.type = 1;
    cambc::shared_memory.write(0, std::span{&ping, 1});

    // Score enemies within attack range
    const cambc::champion* target_in_range = nullptr;
    float best_target_score = -1e9f;

    for (const auto& enemy : enemies) {
        if (!me.attack_tiles().is_set(enemy.position())) continue;
        float score = 0.0f;
        if (enemy.health() <= me.strength()) {
            score += 10000.0f;
        }
        score += (1.0f - enemy.health() / std::max(1.0f, enemy.max_health())) * 500.0f;
        if (enemy.max_health() <= 900.0f) {
            score += 150.0f;
        }
        score -= distance(me.position(), enemy.position()) * 10.0f;
        if (score > best_target_score) {
            best_target_score = score;
            target_in_range = &enemy;
        }
    }

    if (target_in_range != nullptr) {
        // Defensive self-shield (e.g. Varg)
        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (ab.is_shield() && ab.is_ready()) {
                    try { ab.use(); } catch (...) {}
                    break;
                }
            }
        }

        // Offensive CC or damaging spells before attacking
        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash()) continue;
                if (is_exclusive_with_movement(ab) && !me.can_move()) continue;

                if (ab.can_target_enemies()) {
                    try {
                        if (ab.use(*target_in_range)) break;
                    } catch (...) {}
                } else if (ab.can_target_ground()) {
                    try {
                        if (ab.use(target_in_range->position())) break;
                    } catch (...) {}
                }
            }
        }

        // Basic attack
        if (me.can_attack()) {
            try {
                me.attack(*target_in_range);
            } catch (...) {}

            // Attack reset combo
            if (try_cast_attack_reset(me) && me.can_attack()) {
                try {
                    if (target_in_range->is_visible() && target_in_range->health() > 0) {
                        me.attack(*target_in_range);
                    } else {
                        for (const auto& next_enemy : enemies) {
                            if (me.attack_tiles().is_set(next_enemy.position()) && next_enemy.health() > 0) {
                                me.attack(next_enemy);
                                break;
                            }
                        }
                    }
                } catch (...) {}
            }
        }

        // Ranged kiting with Dash
        if (is_ranged && me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (ab.is_dash() && ab.is_ready()) {
                    int min_enemy_dist = 999;
                    for (const auto& enemy : enemies) {
                        min_enemy_dist = std::min(min_enemy_dist, distance(me.position(), enemy.position()));
                    }
                    if (min_enemy_dist <= 2) {
                        auto blocked = blocked_tiles();
                        vec2 best_kite = me.position();
                        int max_dist = min_enemy_dist;

                        for (vec2 tile : tiles_around(me.position(), 2).positions()) {
                            if (tile == me.position() || blocked.is_set(tile) || cambc::map::holes().is_set(tile)) continue;
                            int d = 999;
                            for (const auto& enemy : enemies) d = std::min(d, distance(tile, enemy.position()));
                            if (d > max_dist) {
                                max_dist = d;
                                best_kite = tile;
                            }
                        }
                        if (best_kite != me.position()) {
                            try { ab.use(best_kite); } catch (...) {}
                        }
                    }
                }
            }
        }
        return true;
    }

    // No enemy currently in basic attack range: Close distance or use ranged abilities
    const cambc::champion* closest_enemy = nullptr;
    int min_dist = 999;
    for (const auto& enemy : enemies) {
        int d = distance(me.position(), enemy.position());
        if (d < min_dist) {
            min_dist = d;
            closest_enemy = &enemy;
        }
    }

    if (closest_enemy == nullptr) return false;

    // Melee: Try Dash into attack range (distance 1)
    if (!is_ranged && me.can_cast() && min_dist <= 3) {
        for (const auto& ab : me.abilities()) {
            if (ab.is_dash() && ab.is_ready()) {
                auto blocked = blocked_tiles();
                vec2 best_dash = me.position();
                for (vec2 tile : tiles_around(me.position(), 2).positions()) {
                    if (tile == me.position() || blocked.is_set(tile) || cambc::map::holes().is_set(tile)) continue;
                    if (distance(tile, closest_enemy->position()) <= 1) {
                        best_dash = tile;
                        break;
                    }
                }
                if (best_dash != me.position()) {
                    try {
                        if (ab.use(best_dash)) {
                            if (me.can_attack() && distance(me.position(), closest_enemy->position()) <= 1) {
                                me.attack(*closest_enemy);
                                if (try_cast_attack_reset(me) && me.can_attack()) {
                                    me.attack(*closest_enemy);
                                }
                            }
                            return true;
                        }
                    } catch (...) {}
                }
            }
        }
    }

    // Ranged spells at range 4
    if (me.can_cast() && min_dist <= 4) {
        for (const auto& ab : me.abilities()) {
            if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash()) continue;
            if (is_exclusive_with_movement(ab) && !me.can_move()) continue;

            if (ab.can_target_enemies()) {
                try {
                    if (ab.use(*closest_enemy)) return true;
                } catch (...) {}
            } else if (ab.can_target_ground()) {
                try {
                    if (ab.use(closest_enemy->position())) return true;
                } catch (...) {}
            }
        }
    }

    // Approach enemy
    int target_reach = is_ranged ? 3 : 1;
    cambc::bitboard approach_goals = tiles_around(closest_enemy->position(), target_reach);
    if (move_towards_goals(approach_goals)) {
        if (!is_ranged && me.can_attack() && distance(me.position(), closest_enemy->position()) <= 1) {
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

bool Bot::try_gem_tribute() {
    auto& me = cambc::self();
    if (me.gem_count() == 0) return false;

    // Adjacent altar tribute
    for (auto altar : cambc::map::altars().positions()) {
        if (distance(me.position(), altar) <= cambc::constants::submit_gems_range) {
            if (cambc::vision::has_altar_lock(altar)) {
                try {
                    auto lock = cambc::vision::altar_lock_at(altar);
                    if (lock.is_enemy()) {
                        if (me.can_attack()) {
                            me.attack(lock);
                            return true;
                        }
                    }
                } catch (...) {}
            }

            if (me.consumables()[cambc::consumable_type::altar_lock].count() > 0
                && !cambc::vision::has_altar_lock(altar)) {
                try {
                    me.consumables()[cambc::consumable_type::altar_lock].use(altar);
                } catch (...) {}
            }

            try {
                me.submit_gems(altar);
                return true;
            } catch (...) {}
        }
    }

    // Path to altar if carrying substantial gems
    if (me.gem_count() >= 15) {
        cambc::bitboard altar_goals;
        altar_goals.clear();
        for (auto altar : cambc::map::altars().positions()) {
            altar_goals |= tiles_around(altar, cambc::constants::submit_gems_range);
        }
        if (move_towards_goals(altar_goals)) return true;
    }

    return false;
}

bool Bot::try_camp_capture() {
    auto& me = cambc::self();
    const auto visible = cambc::vision::visible_tiles();

    for (const auto& group : cambc::map::camp_groups()) {
        if ((group.spawn_tiles() & visible).is_empty()) continue;
        try {
            auto st = group.state();
            if (std::holds_alternative<cambc::map::camp_group_reward_available>(st)) {
                // Currently on capture tile: hold position and collect rewards
                if (group.spawn_tiles().is_set(me.position())) {
                    return true;
                }
                // Check if an ally is already capturing this group
                bool ally_capturing = false;
                for (const auto& ally : cambc::vision::champions(team::ally)) {
                    if (group.spawn_tiles().is_set(ally.position())) {
                        ally_capturing = true;
                        break;
                    }
                }
                if (!ally_capturing) {
                    if (move_towards_goals(group.spawn_tiles())) return true;
                }
            }
        } catch (...) {}
    }
    return false;
}

void Bot::farm_camps() {
    auto& me = cambc::self();

    // 1. Attack visible camps in range
    const auto visible_camps = cambc::vision::camps();
    const cambc::camp* target_camp = nullptr;
    float lowest_camp_hp = 1e9f;

    for (const auto& camp : visible_camps) {
        if (!camp.is_visible() || camp.health() <= 0) continue;
        if (!me.attack_tiles().is_set(camp.position())) continue;
        if (camp.health() < lowest_camp_hp) {
            lowest_camp_hp = camp.health();
            target_camp = &camp;
        }
    }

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
                    me.attack(*target_camp);
                }
            } catch (...) {}
        }

        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash()) continue;
                if (ab.can_target_camps()) {
                    try { ab.use(*target_camp); } catch (...) {}
                    break;
                }
            }
        }
        return;
    }

    // 2. Approach visible camp not in range
    const cambc::camp* nearest_camp = nullptr;
    int min_camp_dist = 999;
    for (const auto& camp : visible_camps) {
        if (!camp.is_visible() || camp.health() <= 0) continue;
        // Avoid Monolith early/solo
        if (camp.is_monolith() && me.health() < 1200.0f) continue;
        int d = distance(me.position(), camp.position());
        if (d < min_camp_dist) {
            min_camp_dist = d;
            nearest_camp = &camp;
        }
    }

    if (nearest_camp != nullptr) {
        int reach = is_ranged ? 2 : 1;
        cambc::bitboard camp_goals = tiles_around(nearest_camp->position(), reach);
        if (move_towards_goals(camp_goals)) {
            if (!is_ranged && me.can_attack() && distance(me.position(), nearest_camp->position()) <= 1) {
                try {
                    me.attack(*nearest_camp);
                    if (try_cast_attack_reset(me) && me.can_attack()) {
                        me.attack(*nearest_camp);
                    }
                } catch (...) {}
            }
            return;
        }
    }

    // 3. Approach nearest static camp group
    cambc::bitboard static_goals;
    static_goals.clear();
    const auto visible_mask = cambc::vision::visible_tiles();

    for (const auto& group : cambc::map::camp_groups()) {
        const bool group_vis = !(group.spawn_tiles() & visible_mask).is_empty();
        if (group_vis) {
            try {
                if (std::holds_alternative<cambc::map::camp_group_respawning>(group.state())) {
                    continue;
                }
            } catch (...) {}
        }
        static_goals |= group.spawn_tiles();
    }

    if (move_towards_goals(static_goals)) return;

    // 4. Team ping fallback: move towards last reported enemy
    TeamPing ping{};
    cambc::shared_memory.read(0, std::span{&ping, 1});
    if (ping.type == 1 && cambc::round_number() - ping.round <= 6) {
        vec2 ping_pos{ static_cast<std::int32_t>(ping.x), static_cast<std::int32_t>(ping.y) };
        if (move_towards_goals(tiles_around(ping_pos, 2))) return;
    }
}

void Bot::play_turn() {
    init_if_needed();

    auto& me = cambc::self();

    if (!me.is_alive() || me.is_recalling() || me.is_submitting_gems() || me.is_teleporting())
        return;

    buy_items();

    manage_ward();

    std::vector<cambc::champion> enemies;
    for (const auto& enemy : cambc::vision::champions(team::enemy)) {
        if (enemy.is_visible() && enemy.is_alive() && enemy.health() > 0) {
            enemies.push_back(enemy);
        }
    }

    // 1. Critical defense / kiting
    if (try_defensive_recovery(enemies)) return;

    // 2. Ally support
    if (try_ally_support()) return;

    // 3. Combat micro against enemy champions
    if (try_combat(enemies)) return;

    // 4. Gem banking at altars
    if (try_gem_tribute()) return;

    // 5. Camp group capture
    if (try_camp_capture()) return;

    // 6. Farm monster camps
    farm_camps();

    // Dynamic scheduling priority for next round
    int priority_val = 50;
    if (me.health() < me.max_health() * 0.35f) {
        priority_val = 95;
    } else if (my_type == cambc::champion_type::ryth) {
        priority_val = 90;
    } else if (my_type == cambc::champion_type::marcella) {
        priority_val = 88;
    } else if (my_type == cambc::champion_type::vesper_vale || my_type == cambc::champion_type::stellar
               || my_type == cambc::champion_type::vendetta || my_type == cambc::champion_type::varg) {
        priority_val = 82;
    } else if (my_type == cambc::champion_type::willow) {
        priority_val = 78;
    }
    me.set_priority(priority_val);
}
