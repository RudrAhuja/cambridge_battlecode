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
    std::vector<int>         unreach_until_;   // a blocked path is retried after this round

    // FIX 4 (fuel): engine data cached once, group states computed once per turn
    std::vector<cambc::map::camp_group> groups_;
    std::vector<cambc::bitboard> tiles_;                 // spawn tiles per group
    std::vector<std::vector<cambc::vec2>> tile_list_;
    std::vector<int> tile_group_;                        // tile index -> group index
    std::vector<float> group_hp_;
    std::vector<char> group_monolith_, group_harmless_;
    std::vector<int> gstate_;                            // this turn: 0 unseen, 1 alive, 2 reward, 3 respawning
    std::vector<cambc::camp> vis_camps_;
    std::vector<cambc::champion> vis_allies_;
    std::vector<float> group_str_, group_left_;
    bool gold_mode_ = false;
    bool has_big_packs_ = false;
    float last_hp_ = -1.f; int last_hit_round_ = -100;  // health last turn / last round we lost health
    int flee_until_ = 0;                  // just escaped a losing fight: do not walk back into it
    int cap_group_ = -1, cap_since_ = 0, cap_last_ = -10;   // capture we are standing on, since when, last seen
    std::vector<int> contest_until_;      // a stalled capture is skipped until this round
    float fight_adv_ = 1.0f;     // last local fight evaluation (ours / theirs)
    int bank_until_ = 0;                  // once we head for the altar, keep going for up to 30 rounds
    cambc::vec2 detour_{-1, -1};  // nearby camp we walked towards last turn (sticky)  // map has elk/gem packs worth a whole-team trip  // map has (almost) no easy gems: farm gold
    std::vector<cambc::champion> allies_;
    int n_allies_ = 1;
    void refresh_groups();
    int tidx(cambc::vec2 p) const { return p.y * cambc::map::width() + p.x; }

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
    bool move_towards_goals(cambc::bitboard goals, int max_path = 1 << 30);
    bool move_to_tile(cambc::vec2 destination);

public:
    void play_turn();
};
