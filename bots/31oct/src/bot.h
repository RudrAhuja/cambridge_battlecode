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

#include "flags.h"
// ── Shared-memory layout (exact 8 bytes) ──────────────────────────────────────
#if F_SHM
// v13: one claim byte per champion (C&I make 6 champions; v12 had 5 slots, so the 6th never claimed). Each champion
// writes only its own byte (whole-struct writes could overwrite a teammate's claim made earlier in the same round).
// Byte 0..5 : claimed camp group + 1 for champion slot 0..5
// Byte 6    : round % 256 of the last alarm (contest: enemy carrier seen)
// Byte 7    : 1 = an alarm was raised
constexpr int N_CLAIM = 6;
struct SharedState {
    std::uint8_t claims[6];
    std::uint8_t ping_round_lo;
    std::uint8_t ping_x;        // used as a flag (non-zero = alarm raised)
};
#else
constexpr int N_CLAIM = 5;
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
#endif
static_assert(sizeof(SharedState) == 8);

// ── Bot class ─────────────────────────────────────────────────────────────────
class Bot {
    friend struct WardLater;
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
    std::vector<int> capst_, captm_;   // v25 (F_CAPST): capture state / timer of reward groups in vision
    int capcont_ = 0;
    std::vector<cambc::bitboard> tiles_;
    std::vector<cambc::bitboard> mono_zone_;             // v13.1 (F_MONOPATH): reach of each monolith group (+1)                 // spawn tiles per group
    std::vector<std::vector<cambc::vec2>> tile_list_;
    std::vector<int> tile_group_;                        // tile index -> group index
    std::vector<float> group_hp_;
    std::vector<char> group_monolith_, group_harmless_;
    std::vector<int> gstate_;                            // this turn: 0 unseen, 1 alive, 2 reward, 3 respawning
    std::vector<cambc::camp> vis_camps_;
    std::vector<cambc::champion> vis_allies_;
    std::vector<float> group_str_, group_left_;
    // v13 (F_FUEL): static per-group facts cached at start-up (each engine query costs fuel; pick_best_camp_group
    // cost ~80-100k on maps with 30-40 groups and caused most of our fuel-exhausted turns)
    std::vector<int> gemv_, goldv_, ncamps_, maxresp_;
    std::vector<cambc::vec2> enemy_spawn_tiles_;
    std::vector<int> g_dours_, g_dtheirs_, g_dtheirs0_;   // v14 (F_FUEL2): static group -> spawn distances
    std::vector<char> ally_melee_;   // v13: per slot, melee champion (casters prefer groups a tank works on)
    bool gold_mode_ = false;
    bool has_big_packs_ = false;
    bool contest_map_ = false;            // v9: gems only in monoliths (contest)
    cambc::distance_field altar_field_;   // static walking distance to the nearest of our altars
    bool altar_field_ok_ = false;
    int spawn_altar_d_ = 1 << 20;         // walk from our spawn to that altar
    void init_altar_field();
    bool recall_safe() const;             // nothing can hit us during the 5-turn channel
    bool recall_bank_better() const;      // recall + walk from spawn beats walking to the altar
    float last_hp_ = -1.f; int last_hit_round_ = -100;  // health last turn / last round we lost health
    int flee_until_ = 0;                  // just escaped a losing fight: do not walk back into it
    int cap_group_ = -1, cap_since_ = 0, cap_last_ = -10;   // capture we are standing on, since when, last seen
    std::vector<int> contest_until_;      // a stalled capture is skipped until this round
    float fight_adv_ = 1.0f;     // last local fight evaluation (ours / theirs)
    int bank_until_ = 0;                  // once we head for the altar, keep going for up to 30 rounds
    cambc::vec2 detour_{-1, -1};          // nearby camp we walked towards last turn (sticky)
    // v13 (F_UNSTUCK): committed detour, oscillation detector, altar backoff
    int detour_until_ = 0;
    cambc::vec2 pos_hist_[4] = {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}};
    int osc_until_ = 0, osc_strikes_ = 0, osc_last_ = -100;
    int so_last_round_ = -100;   // v13 (F_SOHYST): last round we stood off
    int camp_flee_until_ = 0;    // v13 (F_CAMPRET): retreating from camps, keep going
    int ally_wait_ = 0;          // v13 (F_UNSTUCK): turns spent waiting for a teammate blocking our path
    std::vector<int> altar_fail_until_;
    bool unstuck_mode() const;
    bool mono_blocked(const cambc::camp& c) const;
    std::vector<cambc::champion> allies_;
    // v13 (fuel): per-turn snapshots of visible camps and allies (see refresh_groups)
    struct CampSnap { const cambc::camp* c = nullptr; cambc::vec2 pos{-1, -1}; float hp = 0.f; bool awake = false; int g = -1;
                      bool mono = false, elk = false, wolf = false; float str = 0.f; int range = 0; };
    struct AllySnap { const cambc::champion* c = nullptr; cambc::vec2 pos{-1, -1}; float hp = 0.f; bool me = false; };
    std::vector<CampSnap> cs_;
    std::vector<AllySnap> as_;
    // v11 (F_DANGER): enemy champions seen in recent rounds (team vision), to stay away from where their team is.
    std::vector<std::pair<int, std::vector<cambc::vec2>>> seen_enemies_;
    // v11 (F_SOSTALL): a target we have worked on alone for too long is dropped and skipped for a while.
    std::vector<int> skip_until_;
    int stall_group_ = -1, stall_since_ = 0;
    int so_group_ = -1, so_rounds_ = 0;      // v11: group we are standing off and for how many rounds
    cambc::vec2 turn_pos_{-1, -1}; int chase_cnt_ = 0;
    cambc::vec2 turn_start_pos_{-1, -1};   // v20 (F_RRESET)   // v12 (F_NOFREEHIT): position at our last turn, rounds chased
    int dbg_prev_tgt_ = -1, dbg_since_ = 0; bool dbg_reached_ = false; int dbg_last_round_ = 0;   // F_DBGT bookkeeping
    // v12 (F_PATHD): walking distance to every camp group (static obstacles), built lazily (2 groups per turn).
    bool gold_first_ = false;   // v17 (F_GOLDFIRST)
    bool has_capem_ = false;    // v25: owns a capture emblem
    std::vector<cambc::distance_field> gfield_;
    std::vector<char> gfield_ok_;
    int gfield_next_ = 0;
    void build_group_fields(int budget);
    int walk_to_group(int g, cambc::vec2 from) const;   // -1 when unknown
    std::vector<int> max_adj_;               // v12: most camps of the group within one tile of a single camp (Varg splash)
    // v11 (F_KEEPOUT): tiles within F_KEEPOUT of a visible enemy champion; farming / capture / banking moves avoid them.
    cambc::bitboard keepout_;
    std::vector<std::pair<cambc::vec2, int>> burst_src_;   // v12 (F_BURST): dangerous casters and their reach
    bool keepout_on_ = false;   // stall_since_: rounds spent within 7 of the target
    int danger_at(cambc::vec2 p, int radius, int window) const;
    int n_allies_ = 1;
    void refresh_groups();
    int tidx(cambc::vec2 p) const { return p.y * cambc::map::width() + p.x; }

    void init_if_needed();
    void log_turn() const;

    // Subsystem actions
    void buy_items();
    void manage_ward();
    bool ward_due_ = false;   // v14 (F_FUELGUARD)
    float camp_mult_ = 1.0f;  // v14 (F_CAMPRET2)
    int team_call_ = -1;      // v14 (F_MONO2): persistent team target (monolith / big pack)
    bool altar_blocked_ = false; std::vector<char> boss_group_;
    bool team_target_ok(int g) const;
    bool try_strike_dash(const std::vector<std::pair<cambc::vec2, float>>& tgts, float min_score, cambc::vec2 adj);   // v14 (F_HORDASH)

    bool try_defensive_recovery(const std::vector<cambc::champion>& enemies);
    bool try_ally_support();
    bool try_interrupt_or_combat(const std::vector<cambc::champion>& enemies);
    bool try_gem_tribute(const std::vector<cambc::champion>& enemies);
    bool try_camp_capture();
    bool try_recall_to_shop();
    void farm_camps(const std::vector<cambc::champion>& enemies);
    bool cast_at_camps(const std::vector<const cambc::camp*>& live);   // v9: aimed spells at camps
    bool try_standoff();
    bool group_engaged(int g) const;            // v12: a teammate is fighting group g
    bool so_skip(const cambc::camp& c) const;   // v12 (F_SOWHO): casters ignore this elk / monolith
    bool cast_at_champions(const std::vector<cambc::champion>& enemies);  // v10: spells at champions first
    bool hold_spells_ = false;            // v10: enemy champion close: no damage spells on camps
    bool free_hit(const std::vector<cambc::champion>& enemies, bool before_move = false);   // v19 (F_RETHIT): basic attack on the best enemy in reach
    bool retreating_ = false;
    bool end_extras(const std::vector<cambc::champion>& enemies);   // v20 (F_SHIELDUF / F_RRESET / F_CAMPHIT)
    bool spell_step(int group, const cambc::camp* dest);           // v20 (F_SPELLSTEP)
    bool pinned(const std::vector<cambc::champion>& enemies) const;   // v9: cannot escape, so fight                                                  // v9: casters stay out of monster range

    // Helpers
    SharedState read_shared() const;
    void write_shared(const SharedState& s) const;
    void write_claim(int group_plus1) const;   // v13: write only our own claim byte
    void release_claim();
    void update_enemy_ping(cambc::vec2 pos) const;

    int pick_best_camp_group(const SharedState& shared);
    bool move_towards_goals(cambc::bitboard goals, int max_path = 1 << 30);
    bool move_to_tile(cambc::vec2 destination);
    int step_by_field(const cambc::distance_field& f);

public:
    void play_turn();
};
