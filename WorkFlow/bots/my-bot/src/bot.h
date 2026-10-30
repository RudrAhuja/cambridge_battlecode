#pragma once

#include <cambc.h>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// ── Logging flag ─────────────────────────────────────────────────────────────
// Set to 1 for lightweight per-turn diagnostics, 0 to silence completely.
#ifndef BOT_LOGGING
#define BOT_LOGGING 1
#endif

// ── Shared-memory layout (exact 8 bytes) ──────────────────────────────────────
// Byte 0..4 : Claimed camp group ID + 1 for champion slot 0..4 (0 = none, 1..N = group index + 1)
// Byte 5    : Round % 256 of last enemy spotted (0 = none)
// Byte 6    : Enemy spotted tile X
// Byte 7    : Enemy spotted tile Y
struct SharedState {
    std::uint8_t claims[5];     // 0 = none; (group_idx + 1) = claimed group
    std::uint8_t ping_round_lo; // round % 256
    std::uint8_t ping_x;        // position X of spotted enemy
    std::uint8_t ping_y;        // position Y of spotted enemy
};
static_assert(sizeof(SharedState) == 8);

// ── Bot class ─────────────────────────────────────────────────────────────────
class Bot {
    bool initialized             = false;
    cambc::champion_type my_type = cambc::champion_type::ryth;
    bool is_ranged               = false;
    int  my_slot                 = 0;     // slot 0..4 among allied champions
    int  current_target_camp     = -1;    // currently targeted camp group index

    // Cached static locations
    std::vector<cambc::vec2> ally_spawn_tiles;
    std::vector<cambc::vec2> altar_tiles;
    std::vector<int>         respawn_until_round;
    std::vector<bool>        camp_group_reachable;

    void init_if_needed();
    void log_turn() const;

    // Subsystem actions
    void buy_items();
    void manage_ward();

    bool try_defensive_recovery(const std::vector<cambc::champion>& enemies);
    bool try_ally_support();
    bool try_interrupt_or_combat(const std::vector<cambc::champion>& enemies);
    bool try_gem_tribute(const std::vector<cambc::champion>& enemies);
    bool try_camp_capture();
    bool try_recall_to_shop();
    void farm_camps(const std::vector<cambc::champion>& enemies);

    // Helpers
    SharedState read_shared() const;
    void write_shared(const SharedState& s) const;
    void release_claim();
    void update_enemy_ping(cambc::vec2 pos) const;

    int pick_best_camp_group(const SharedState& shared);
    bool move_towards_goals(cambc::bitboard goals);
    bool move_to_tile(cambc::vec2 destination);

public:
    void play_turn();
};
