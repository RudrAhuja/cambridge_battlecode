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

constexpr int MONO_ROUND = 450;
constexpr bool WAIT_FOR_RESPAWN = true;   // a nearby camp coming back soon can beat a long walk
constexpr float ENEMY_HALF_COST = 1.5f;   // >1 makes camps in the enemy's half less attractive
constexpr int MAX_WAIT = 25;              // longest respawn wait worth considering  // earliest round the team commits to a monolith together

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
            if (c.is_wolf() || c.is_elk() || c.is_monolith()) harmless = false;
        }
        group_hp_.push_back(hp);
        group_monolith_.push_back(mono);
        group_harmless_.push_back(harmless);
    }
    gstate_.assign(groups_.size(), 0);
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        float str = 0;
        for (const auto& c : groups_[i].camps())
            str += c.is_monolith() ? 200.f : c.is_elk() ? 60.f : c.is_wolf() ? 20.f : 0.f;
        group_str_.push_back(str);
    }
    group_left_ = group_hp_;
    // How many gems per round do the "easy" camps on this map supply (no monolith, not a big pack)?
    // Near zero (contest, stampede) means gems are locked in monoliths/big packs: then gold matters
    // most (it makes us strong enough, and lifetime gold is the first tiebreaker at round 2000).
    {
        float easy = 0;
        for (std::size_t i = 0; i < groups_.size(); ++i)
            if (!group_monolith_[i] && group_str_[i] < 120.f)
                easy += static_cast<float>(groups_[i].gem_value()) / static_cast<float>(groups_[i].max_respawn_timer() + 30);
        gold_mode_ = easy < 1.5f;
        for (std::size_t i = 0; i < groups_.size(); ++i)
            if (!group_monolith_[i] && group_str_[i] >= 120.f && groups_[i].gem_value() > 0) has_big_packs_ = true;
    }
    try { n_allies_ = static_cast<int>(bc::champions(bc::team::ally).size()); allies_ = bc::champions(bc::team::ally); } catch (...) {}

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

    initialized = true;
}

// Once per turn: which groups are visible and in what state (one engine query per visible group).
void Bot::refresh_groups() {
    const auto vis = bc::vision::visible_tiles();
    const int now = static_cast<int>(bc::round_number());
    // A path blocked once (a champion standing in a corridor) used to write a camp off for the whole game
    // (eight: Ryth lost 5 of 8 camps; rushbait: two champions idle for 150+ rounds). Retry after 15 rounds.
    for (std::size_t i = 0; i < camp_group_reachable.size(); ++i)
        if (!camp_group_reachable[i] && now >= unreach_until_[i]) camp_group_reachable[i] = true;
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        gstate_[i] = 0;
        bool seen = false;
        for (auto t : tile_list_[i]) if (vis.is_set(t)) { seen = true; break; }
        if (!seen) continue;
        const auto h = static_cast<std::uint32_t>(static_cast<bc::handle_camp_group_t>(groups_[i]));
        std::uint32_t st = 0;
        if (bc::detail::sdk_camp_group_state(h, &st) != 0) continue;
        gstate_[i] = static_cast<int>(st);
        if (st == 3) {
            std::int32_t timer = 0;
            bc::detail::sdk_camp_group_cooldown(h, &timer);
            respawn_until_round[i] = now + timer;
            group_left_[i] = group_hp_[i];
        }
    }
    vis_camps_ = bc::vision::camps();
    vis_allies_ = bc::vision::champions(bc::team::ally);
    // Monsters never regenerate: remember how much health each fully visible group has left.
    std::vector<float> seen(groups_.size(), -1.f);
    for (const auto& c : vis_camps_) {
        const int g = tile_group_[tidx(c.spawn_position())];
        if (g < 0 || gstate_[g] != 1) continue;
        if (seen[g] < 0) seen[g] = 0;
        seen[g] += c.health();
    }
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        if (gstate_[i] != 1 || seen[i] < 0) continue;
        bool all_visible = true;
        for (auto t : tile_list_[i]) if (!vis.is_set(t)) { all_visible = false; break; }
        if (all_visible) group_left_[i] = seen[i];
    }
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
    field.compute_to(blocked, walkable_goals, here, visited);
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
        if (best == my_pos) return false;
        try {
            if (me.move_absolute(best)) {
                // Dashes are "walking compatible": walk + dash = 3 tiles this turn (fish dashes ~30x a game).
                if (best_d >= 3 && me.can_cast() && me.health() >= 0.4f * me.max_health()) {
                    for (const auto& ab : me.abilities()) {
                        if (!ab.is_dash() || !ab.is_ready()) continue;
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
    std::vector<std::pair<it, it>> plan;
    it forever = it::power_shard_of_strength;
    if (my_type == ct::ryth) {
        plan = {{it::bruiser_shard_of_health, it::bruiser_emblem_of_health}, {it::durability_shard_of_health, it::durability_emblem_of_health}};
    } else if (my_type == ct::ren) {
        plan = {{it::bruiser_shard_of_health, it::bruiser_emblem_of_health}, {it::power_shard_of_focus, it::power_emblem_of_focus},
                {it::durability_shard_of_health, it::durability_emblem_of_health}};
        forever = it::power_shard_of_focus;
    } else if (my_type == ct::cassi) {
        plan = {{it::bruiser_shard_of_health, it::bruiser_emblem_of_health}, {it::durability_shard_of_focus, it::durability_emblem_of_focus}};
        forever = it::power_shard_of_focus;
    } else if (my_type == ct::stellar || my_type == ct::prism || my_type == ct::willow) {
        plan = {{it::power_shard_of_focus, it::power_emblem_of_focus}, {it::durability_shard_of_health, it::durability_emblem_of_health}};
        forever = it::power_shard_of_focus;
    } else {  // varg, issac, vendetta, vesper, marcella, tavi
        plan = {{it::power_shard_of_strength, it::power_emblem_of_strength}, {it::durability_shard_of_health, it::durability_emblem_of_health}};
    }
    for (int guard = 0; guard < 30; ++guard) {
        it shard = forever;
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
        for (const auto& c : vis_camps_) {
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
            if (static_cast<int>(bc::round_number()) - last_hit_round_ <= 2) throw 0; me.recall();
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

    // Count who is close. Lone champions were dying to 2-3 enemies.
    int allies_near = 1, enemies_near = 0;
    for (const auto& a : vis_allies_)
        if (!(a == me) && a.health() > 0 && dist(me.position(), a.position()) <= 5) ++allies_near;
    for (const auto& e : enemies)
        if (dist(me.position(), e.position()) <= 5) ++enemies_near;
    bool killable_now = false;
    for (const auto& e : enemies)
        if (me.attack_tiles().is_set(e.position()) && e.health() <= me.strength() * 1.5f) killable_now = true;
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
    const float adv = (a_hp * a_dp) / std::max(1.0f, e_hp * e_dp);
    const bool losing = e_hp > 0.f && adv < (me.gem_count() >= 30 ? 1.3f : 0.8f);
    fight_adv_ = adv;
    if (losing) flee_until_ = static_cast<int>(bc::round_number()) + 6;
    if ((losing || (enemies_near > allies_near && adv < 1.5f)) && !killable_now) {
        // Outnumbered: fall back towards the nearest ally that is not in trouble, else home.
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
        try { score += static_cast<float>(e.gem_count()) * 15.0f; } catch (...) {}  // a kill steals their bag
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

    // Only chase good fights: not outnumbered, and the target is hurt, carrying gems, or right here.
    {
        bool carrying = false;
        try { carrying = closest_enemy->gem_count() > 0; } catch (...) {}
        if (!(allies_near >= enemies_near && fight_adv_ >= 1.2f &&
              (closest_enemy->health() < closest_enemy->max_health() * 0.6f || carrying || min_enemy_dist <= 3)))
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
    for (int i = 0; i < static_cast<int>(groups_.size()); ++i) {
        if (gstate_[i] != 2) continue;  // only groups whose reward is waiting
        const int now_k = static_cast<int>(bc::round_number());
        if (now_k < contest_until_[i]) continue;
        // If we are already on a spawn tile, stay put to capture!
        if (tiles_[i].is_set(me.position())) {
            // A capture takes 5 rounds. Still here after 12? Someone (maybe hidden in a bush) contests it:
            // stop standing there (rushbait: 70 rounds frozen on a capture tile with 22 gems).
            if (cap_group_ != i || now_k - cap_last_ > 2) { cap_group_ = i; cap_since_ = now_k; }
            cap_last_ = now_k;
            if (now_k - cap_since_ > 12) { contest_until_[i] = now_k + 25; cap_group_ = -1; continue; }
            respawn_until_round[i] = bc::round_number() + groups_[i].max_respawn_timer();
            return true;
        }
        // If an ally is already standing on a spawn tile, let them capture it
        bool ally_capturing = false;
        for (const auto& ally : vis_allies_) {
            if (ally == me) continue;
            if (tiles_[i].is_set(ally.position())) { ally_capturing = true; break; }
        }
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
    // Bigger bags, fewer trips (fish banks 40-80 gems per trip); bank early only when the altar is close.
    const bool should_bank = (gems >= 44)
                          || (gems >= 15 && nearest_altar_dist <= 10)
                          || (enemy_visible && gems >= 5)
                          || (hp_ratio < 0.50f && gems >= 5 && nearest_altar_dist <= 12)
                          || bc::round_number() > 1850
                          || static_cast<int>(bc::round_number()) < bank_until_  // committed: no altar <-> camp ping-pong
                          || (gems >= 5 && (bc::global_submitted_gems(bc::team::ally) + gems >= 1000 ||
                                            bc::global_submitted_gems(bc::team::ally) >= 800 ||
                                            bc::global_submitted_gems(bc::team::enemy) >= 800));  // endgame: every gem counts now
    if (should_bank) bank_until_ = static_cast<int>(bc::round_number()) + 30;

    if (should_bank) {
        bc::bitboard altar_adj;
        // Prefer altars on our half: banking on the enemy's side walked carriers into them (packs: Stellar died
        // with 48 gems at tokyo's altar). Use an enemy-side altar only if it is much closer, never a guarded one.
        {
            int best_own = 1 << 30;
            std::vector<char> own(altar_tiles.size(), 1);
            const auto enemy_sp = bc::map::spawn_region(bc::team::enemy).positions();
            for (std::size_t k = 0; k < altar_tiles.size(); ++k) {
                int d_o = 1 << 30, d_t = 1 << 30;
                for (auto a : ally_spawn_tiles) d_o = std::min(d_o, dist(altar_tiles[k], a));
                for (auto a : enemy_sp) d_t = std::min(d_t, dist(altar_tiles[k], a));
                own[k] = d_o <= d_t + 2;
                if (own[k]) best_own = std::min(best_own, dist(me.position(), altar_tiles[k]));
            }
            for (std::size_t k = 0; k < altar_tiles.size(); ++k) {
                const auto altar = altar_tiles[k];
                bool guarded = false;
                for (const auto& e : enemies) if (dist(e.position(), altar) <= 3) { guarded = true; break; }
                if (guarded) continue;
                if (!own[k] && dist(me.position(), altar) + 8 > best_own) continue;
                altar_adj |= disc(altar, bc::constants::submit_gems_range);
            }
            if (altar_adj.is_empty())
                for (const auto& altar : altar_tiles) altar_adj |= disc(altar, bc::constants::submit_gems_range);
        }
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
    const bool worthwhile = gold >= 240 || (gold >= 150 && hp_r < 0.8f) || hp_r < 0.5f;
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
    for (const auto& e : bc::vision::champions(bc::team::enemy))
        if (e.is_visible() && e.is_alive() && dist(me.position(), e.position()) <= 7) return false;

    // No awake monster adjacent
    for (const auto& c : vis_camps_) {
        if (c.is_visible() && c.is_awake() && c.health() > 0 && dist(me.position(), c.position()) <= 2) {
            return false;
        }
    }

    try {
        if (static_cast<int>(bc::round_number()) - last_hit_round_ <= 2) throw 0; me.recall();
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
            if (i < static_cast<int>(respawn_until_round.size()) && bc::round_number() < respawn_until_round[i]) {
                if (!WAIT_FOR_RESPAWN) continue;
                wait_left = respawn_until_round[i] - static_cast<int>(bc::round_number());
            }

            // Skip statically unreachable camps
            if (i < static_cast<int>(camp_group_reachable.size()) && !camp_group_reachable[i]) {
                continue;
            }

            // Skip respawning camps in vision (unless we may wait for them); take an uncontested waiting reward immediately
            if (gstate_[i] == 3 && !WAIT_FOR_RESPAWN) continue;
            if (gstate_[i] == 2 && static_cast<int>(bc::round_number()) < contest_until_[i]) continue;
            if (gstate_[i] == 2) {
                bool ally_capturing = false;
                for (const auto& ally : vis_allies_) {
                    if (ally == me) continue;
                    if (tiles_[i].is_set(ally.position())) { ally_capturing = true; break; }
                }
                if (!ally_capturing) return i;
            }

            // Check how many other living allies claimed this group
            int claims_by_others = 0;
            for (int slot = 0; slot < 5; ++slot) {
                if (slot == my_slot) continue;
                if (shared.claims[slot] == static_cast<std::uint8_t>(i + 1)) {
                    claims_by_others++;
                }
            }
            int max_claims = group_str_[i] >= 60.f ? 3 : (g.camps().size() >= 3) ? 2 : 1;  // elks/pairs: a team job
            if (pass == 0 && claims_by_others >= max_claims) continue;

            // Inspect group camps (static facts cached at start-up)
            const bool has_monolith = group_monolith_[i];
            const bool harmless = group_harmless_[i];
            const float total_hp = group_hp_[i];

            // Never initiate a Monolith (20,000 HP, hits for 200)
            if (has_monolith) continue;

            // Nearest spawn tile distance
            int min_d = 99999;
            for (const auto& sp : tile_list_[i]) {
                min_d = std::min(min_d, dist(me.position(), sp));
            }

            float travel = static_cast<float>(min_d) / static_cast<float>(my_spd);
            // Waiting only costs the part of the respawn we would not spend walking there anyway.
            const float wait = std::max(0.0f, static_cast<float>(wait_left) - travel);
            if (wait > MAX_WAIT) continue;
            (void)total_hp;
            // Remaining health, not full health: a camp someone already weakened is a bargain.
            float kill = total_hp / std::max(1.0f, my_str * (is_ranged ? 1.0f : 1.3f));
            if (claims_by_others > 0) kill *= 0.55f;
            float capture = 5.0f;

            float effective_gems = static_cast<float>(g.gem_value()) + static_cast<float>(g.gold_value()) * 0.1f;
            if (g.gem_value() == 0) {
                // Gold-only clusters: nearly worthless when gems are easy, valuable when they are not.
                const bool want_gold = gold_mode_ && (!has_big_packs_ || bc::round_number() < 350);
                effective_gems = want_gold ? static_cast<float>(g.gold_value()) * 0.5f : 1.0f;
            } else if (harmless) {
                effective_gems += 15.0f; // bonus for 24-gem safe cluster
            }

            // Contested middle camps: what we take here the enemy does not get, so it counts double-ish.
            bool contested = false;
            if (!tile_list_[i].empty() && g.gem_value() > 0) {
                const auto t0 = tile_list_[i][0];
                int d_o = 1 << 30, d_t = 1 << 30;
                for (auto a : ally_spawn_tiles) d_o = std::min(d_o, dist(t0, a));
                for (auto a : bc::map::spawn_region(bc::team::enemy).positions()) d_t = std::min(d_t, dist(t0, a));
                contested = std::abs(d_o - d_t) * 4 <= (d_o + d_t);
            }
            if (contested) effective_gems *= 1.5f;
            float cost = travel + wait + kill + capture + 1.0f;
            // Danger: damage we expect to soak, as a fraction of our health, costs time to heal back.
            cost += (contested ? 15.0f : 15.0f) * (group_str_[i] * kill * 0.7f) / std::max(1.0f, me.max_health());
            if (ENEMY_HALF_COST != 1.0f && !tile_list_[i].empty()) {
                const auto t = tile_list_[i][0];
                int d_ours = 1 << 30, d_theirs = 1 << 30;
                for (auto a : ally_spawn_tiles) d_ours = std::min(d_ours, dist(t, a));
                for (auto a : bc::map::spawn_region(bc::team::enemy).positions()) { d_theirs = std::min(d_theirs, dist(t, a)); break; }
                if (d_theirs < d_ours) cost *= ENEMY_HALF_COST;
            }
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

    // 1. Prioritize attacking camps already in range
    const bc::camp* target_camp = nullptr;
    float lowest_hp = 1e9f;

    auto side_gold = [&](const bc::camp& c) {  // a gold-only cluster that is not our job right now
        const int g = tile_group_[tidx(c.spawn_position())];
        if (g < 0 || groups[g].gem_value() > 0 || g == current_target_camp) return false;
        return !(gold_mode_ && (!has_big_packs_ || bc::round_number() < 350));
    };
    for (const auto& c : vis_camps) {
        if (!c.is_visible() || c.health() <= 0) continue;
        if (!me.attack_tiles().is_set(c.position())) continue;
        if (side_gold(c)) continue;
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

    (void)melee_monster;  // monsters never chase and hit at range 3: stepping back only wasted the attack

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

        // FIX 3: cast damage spells BEFORE the basic attack. Most damage spells "exclude walking",
        // and a ranged basic attack uses up the walk, so casting afterwards was always skipped
        // (Stellar cast 2 spells in a whole game).
        if (me.can_cast()) {
            for (const auto& ab : me.abilities()) {
                if (!ab.is_ready() || ab.is_attack_reset() || ab.is_dash() || ab.is_shield() || ab.is_heal()) continue;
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
                if (try_cast_attack_reset(me) && me.can_attack()) {
                    if (target_camp->is_visible() && target_camp->health() > 0) {
                        me.attack(*target_camp);
                    }
                }
            } catch (...) {}
        }
        return;
    }

    // 2. Detour to a nearby visible camp. Candidates by straight-line distance (<= 8), committed only if
    //    the WALK is <= 7, and the camp we detoured to last turn is tried first, so two camps (or a camp and
    //    the main target) on opposite sides of a wall can no longer make us step back and forth forever.
    {
        std::vector<std::pair<int, const bc::camp*>> cands;
        for (const auto& c : vis_camps) {
            if (!c.is_visible() || c.health() <= 0 || c.is_monolith()) continue;
            if (side_gold(c)) continue;
            const int d = dist(my_pos, c.position());
            if (d > 8) continue;
            cands.push_back({c.position() == detour_ ? -1 : d, &c});
        }
        std::sort(cands.begin(), cands.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        const int reach = is_ranged ? 2 : 1;
        int tries = 0;
        for (const auto& [d, cp] : cands) {
            if (++tries > 3) break;
            if (move_towards_goals(disc(cp->position(), reach), 7)) {
                detour_ = cp->position();
                if (!is_ranged && me.can_attack() && dist(me.position(), cp->position()) <= 1) {
                    try {
                        me.attack(*cp);
                        if (try_cast_attack_reset(me) && me.can_attack()) me.attack(*cp);
                    } catch (...) {}
                }
                return;
            }
        }
        detour_ = bc::vec2{-1, -1};
    }

    // ── TARGET CAMP GROUP VALIDATION & SELECTION ──
    if (current_target_camp >= 0 && current_target_camp < static_cast<int>(groups.size())) {
        const int gs = gstate_[current_target_camp];
        const int left = respawn_until_round[current_target_camp] - static_cast<int>(bc::round_number());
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
        } else if (gs == 2 && static_cast<int>(bc::round_number()) < contest_until_[current_target_camp]) {
            current_target_camp = -1;
            release_claim();
        } else if (gs == 2) {
            if (tiles_[current_target_camp].is_set(me.position())) return;
            if (move_towards_goals(tiles_[current_target_camp])) return;
        }
    } else {
        current_target_camp = -1;
    }

    // ── TEAM CALL: the first living champion may call everyone onto a monolith (late game, or when
    //    the map has no other gems). Monsters never heal, so the team can retreat, heal and return.
    {
        SharedState shared = read_shared();
        const int now = static_cast<int>(bc::round_number());
        int leader = -1;
        for (int i = 0; i < std::min(n_allies_, 5); ++i) {
            bool alive = true;
            try { alive = allies_[i].is_alive(); } catch (...) {}
            if (alive) { leader = i; break; }
        }
        auto team_target_ok = [&](int g) {
            if (g < 0 || g >= static_cast<int>(groups.size()) || gstate_[g] == 3 || now < respawn_until_round[g] || !camp_group_reachable[g]) return false;
            if (group_monolith_[g]) return true;
            return gold_mode_ && group_str_[g] >= 120.f && groups[g].gem_value() > 0;  // big packs: whole-team job
        };
        if (leader == my_slot) {
            if (!team_target_ok(current_target_camp) && (now % 5 == 0 || current_target_camp < 0)) {
                bool other_gems = false;
                for (std::size_t i = 0; i < groups.size(); ++i)
                    if (!group_monolith_[i] && groups[i].gem_value() > 0 && camp_group_reachable[i]) other_gems = true;
                int alive = 0;
                for (int i = 0; i < n_allies_; ++i) { try { if (allies_[i].is_alive()) ++alive; } catch (...) { ++alive; } }
                // Commit when late (and nearly everyone is alive), or from round 150 on monolith-only maps.
                const bool pack_time = gold_mode_ && has_big_packs_ && now >= 250;
                if ((now >= MONO_ROUND && alive >= n_allies_ - 1) || (!other_gems && now >= 150) || pack_time) {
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
                        shared.claims[my_slot] = static_cast<std::uint8_t>(best + 1);
                        write_shared(shared);
                    }
                }
            }
        } else if (leader >= 0) {
            const int called = static_cast<int>(shared.claims[leader]) - 1;
            if (team_target_ok(called) && current_target_camp != called) {
                current_target_camp = called;
                if (my_slot < 5) { shared.claims[my_slot] = static_cast<std::uint8_t>(called + 1); write_shared(shared); }
            }
        }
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

        // Check if any visible camp belongs to this group or is immediately adjacent (dist <= 2)
        const bc::camp* approach_camp = nullptr;
        int min_d = 999;
        for (const auto& c : vis_camps) {
            if (!c.is_visible() || c.health() <= 0) continue;
            if (c.is_monolith() && tile_group_[tidx(c.spawn_position())] != current_target_camp) continue;
            int d = dist(my_pos, c.position());
            bool is_our_group = false;
            is_our_group = tile_group_[tidx(c.spawn_position())] == current_target_camp;
            if (!is_our_group && side_gold(c)) continue;

            if (is_our_group || d <= 4) {
                if (d < min_d) {
                    min_d = d;
                    approach_camp = &c;
                }
            }
        }

        if (approach_camp != nullptr) {
            int reach = is_ranged ? 2 : 1;
            const bool own = tile_group_[tidx(approach_camp->spawn_position())] == current_target_camp;
            if (move_towards_goals(disc(approach_camp->position(), reach), own ? (1 << 30) : 6)) {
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
        if (!move_towards_goals(tiles_[current_target_camp])) {
            // Target is unreachable or blocked
            if (current_target_camp >= 0 && current_target_camp < static_cast<int>(camp_group_reachable.size())) {
                camp_group_reachable[current_target_camp] = false;
                unreach_until_[current_target_camp] = static_cast<int>(bc::round_number()) + 15;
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
    init_if_needed();

    auto& me = bc::self();
    if (!me.is_alive()) {  // dead champions may still shop: spend the 60 rounds productively
        buy_items();
        return;
    }
    {
        const int now_u = static_cast<int>(bc::round_number());
        if (last_hp_ >= 0.f && me.health() < last_hp_ - 0.5f) last_hit_round_ = now_u;
        last_hp_ = me.health();
    }
    if (me.is_recalling() || me.is_submitting_gems() || me.is_teleporting())
        return;

    log_turn();
    // An engine error (e.g. touching an enemy that just died or left vision) used to throw away the
    // whole turn (10-26 lost turns a game). Now a failing step just falls through to the next one.
    auto safe = [](auto f) -> bool { try { return f(); } catch (...) { return false; } };
    refresh_groups();
    buy_items();
    // Wards are a luxury; moving one costs a lot of fuel, so only every 10 rounds.
    if ((bc::round_number() + my_slot * 2) % 10 == 0) manage_ward();

    // Query visible enemies
    // FIX 2: skip enemies standing on their own spawn: they heal every turn there, so attacking
    // them wastes the whole game (rushbait-v2: 4 champions hit an idle Issac for 1,345 rounds).
    std::vector<bc::champion> enemies;
    const auto& enemy_spawn = bc::map::spawn_region(bc::team::enemy);
    for (const auto& e : bc::vision::champions(bc::team::enemy)) {
        if (e.is_visible() && e.is_alive() && e.health() > 0 && !enemy_spawn.is_set(e.position())) {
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
    if (static_cast<int>(bc::round_number()) < flee_until_ &&
        !bc::map::spawn_region(bc::team::ally).is_set(me.position())) {
        bool close = false;
        for (const auto& e : enemies) { try { if (dist(me.position(), e.position()) <= 7) close = true; } catch (...) {} }  // an enemy may have died this turn
        if (!close && (me.gem_count() >= 15 || me.health() < 0.8f * me.max_health())) {
            try { if (static_cast<int>(bc::round_number()) - last_hit_round_ <= 2) throw 0; me.recall(); release_claim(); current_target_camp = -1; return; } catch (...) {}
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
    if (safe([&] { return try_camp_capture(); })) return;

    // 5. Ally healing support
    if (safe([&] { return try_ally_support(); })) return;

    // 6. Gem tribute (pathing to altar when safe)
    if (safe([&] { return try_gem_tribute(enemies); })) return;

    // 7. Safe recall to base for shopping & healing
    if (safe([&] { return try_recall_to_shop(); })) return;

    // 8. Farm camps
    try { farm_camps(enemies); } catch (...) {}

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
