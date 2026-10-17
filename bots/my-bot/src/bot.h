#pragma once
#include <cambc.h>
#include <array>
#include <cstdint>
#include <vector>

// What one champion remembers about one camp group (monsters that are killed and
// captured together). Static facts come from the map at start-up; the "live" part
// is refreshed whenever the group is inside this champion's vision.
struct GroupMem {
    cambc::bitboard tiles;              // the group's spawn tiles (stand on one to capture)
    std::vector<cambc::vec2> tile_list; // same tiles as a list (cheaper to loop over)
    cambc::vec2 center{0, 0};           // first spawn tile, used for rough geometry
    int gems = 0, gold = 0;             // capture reward
    int respawn = 0;                    // respawn time after capture
    int hp_total = 0;                   // sum of max health of every member
    int str_total = 0;                  // damage per turn if every member is awake
    bool monolith = false;              // contains a 20k-health monolith (we never fight these)
    int altar_dist = 0;                 // walking distance from the group to the nearest altar
    // Live memory
    int ready_at = 0;                   // round when the group is (expected to be) alive again
    bool reward_ready = false;          // all monsters dead, waiting to be captured
    float hp_seen = -1;                 // remaining health last time we saw it
    int seen_round = -1;
};

class Bot {
    // ---- one-time setup (first turn) ----
    bool initialised = false;
    int slot = 0;                       // my index among allied champions (shared-memory claim byte)
    int n_allies = 1;
    int n_free = 0, squad = 0;          // freelancer count and my squad id (0 = main squad)
    cambc::champion_type kind{};
    std::vector<cambc::champion> allies_cache;          // ally handles, cached once
    std::vector<cambc::map::camp_group> live_groups;    // engine camp-group handles, cached once
    std::vector<GroupMem> groups;       // my memory of every camp group (same order as live_groups)
    std::vector<int> tile_group;        // tile index -> group index (-1 if none)
    cambc::bitboard static_block;       // walls | holes | altars | enemy spawn
    cambc::bitboard all_camp_tiles;     // union of every group's spawn tiles
    cambc::bitboard altar_goal;         // walkable tiles from which we can tribute
    std::vector<cambc::vec2> reachable_altars;           // altars we can actually walk to
    cambc::distance_field altar_field, spawn_field;      // distance to nearest altar / to our spawn

    // ---- per-turn caches (engine queries cost fuel, so each is made once per turn) ----
    cambc::distance_field my_field;     // walking distance from me (built lazily)
    cambc::bitboard my_reach;           // tiles my_field reached
    bool field_ready = false;
    cambc::vec2 field_origin{-1, -1};
    std::vector<cambc::camp> vis_camps; // camps in vision this turn
    std::array<std::uint8_t, 8> sm_cache{};  // shared memory snapshot
    float dps_cache = 50, hp_cache = 1, maxhp_cache = 1;
    float last_health = -1;
    float damage_taken = 0;             // health lost since my previous turn
    std::uint64_t min_fuel = 1u << 30;  // debug: leanest turn since the last status line

    // ---- plan ----
    int target = -1;                    // camp group I am working on
    int wait_turns = 0;                 // turns spent waiting for the squad at the current target

    // Memory and geometry
    void init();
    void update_memory();
    void ensure_field();
    int dist_to(cambc::vec2 p);
    int group_distance(int g);
    int altar_distance(cambc::vec2 p) const;
    float compute_dps() const;
    float my_dps() const;

    // Team coordination through shared memory
    void write_claim(int g);
    int squad_of(int s) const;
    int claimers_other_squads(int g) const;

    // Target selection
    bool too_dangerous(int gi, int helpers) const;
    int choose_target(int helpers);

    // Movement
    cambc::bitboard blocked_now() const;
    bool step_towards(cambc::bitboard goals, bool allow_dash = true);
    bool try_dash(const cambc::bitboard& goals, const cambc::distance_field& field);

    // Behaviours, in turn-priority order
    void shop();
    bool use_altar_lock();
    bool survive();
    bool fight_champions();
    bool bank_gems(bool force);
    bool try_tribute();
    void farm();

    // Combat helpers
    bool attack_unit(const cambc::unit& target);
    bool cast_damage_on_camp(const cambc::camp& c, bool need_to_move);
    bool cast_damage_on_champion(const cambc::champion& c, bool need_to_move);
    void cast_support();

public:
    void play_turn();
};
