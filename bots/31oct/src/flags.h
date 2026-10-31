#pragma once
// Feature switches. v14 = v13.1 (patch week 2 fixes: camp stats from the engine, F_RELMODE, F_MONOPATH) plus the v14
// switches at the end of this file, from the study of 40 ladder games vs alb (1-39): alb's draft and item builds, an aimed
// Heart of Ruin dash, a persistent monolith team call with a readiness estimate, nearest-champion camp retreat, fuel fixes.
// v13 = v12 (F_SPELLGATE=3, F_BURST=40, F_NOFREEHIT=1) plus the v13 switches at the end of this file
// (on: F_UNSTUCK, F_SOHYST, F_MONOGRP, F_CAMPRET, F_FUEL, F_SHM, F_TGT, F_OPEN, F_STAGGER, F_ALLYPATH; off: F_STACK).
#ifndef F_ITEMS
#define F_ITEMS 4      // v14: 4 = alb's builds (treasure first, health emblems; see buy_items). 1: mite build jungle(main) -> durability(main) -> bruiser health -> power(main) forever
#endif                 //    (2 / 3 = power emblem first / second: both tested worse; 0 = v8 build)
#ifndef F_REN_STR
#define F_REN_STR 0    // Ren builds strength instead of focus (tested worse)
#endif
#ifndef F_STANDOFF
#define F_STANDOFF 3   // ranged casters stay out of monster range near elks/monoliths (1 = near any monster, 2 = also 2+ wolves; both worse)
#endif
#ifndef F_AIM
#define F_AIM 1        // area spells aimed at the tile that hits the most camps
#endif
#ifndef F_CI
#define F_CI 0         // more cautious Cassi & Issac (tested worse)
#endif
#ifndef F_DRAFT
#define F_DRAFT 4      // v14: 4 = Heart, Ren, Stellar, Ryth, Marcella on every map (alb's draft with Marcella for Varg; F_DRAFT5=9 gives Varg). v13.1: 0 = same draft on every map (the caster draft scored 0 gems on stampede vs mite and n17 vs inter). Old: 3: v8 draft, but Prism/Stellar/C&I/Ryth/Tavi on monolith/big-pack gold maps (contest, stampede)
#endif
#ifndef F_PACK
#define F_PACK 1       // big-pack maps: whole team on the pack from round 40 (v8: 250)
#endif
#ifndef F_CONTEST
#define F_CONTEST 1    // contest: guard the altars, open monoliths only late or when behind
#endif
#ifndef F_FIGHTBACK
#define F_FIGHTBACK 0  // stand and trade instead of fleeing (tested worse)
#endif
#ifndef F_ASSIST
#define F_ASSIST 1     // join a fight where a teammate is in contact, if the local fight is good enough
#endif
#ifndef F_ASSIST_ADV
#define F_ASSIST_ADV 0.8f
#endif
#ifndef F_SPELLFIRST
#define F_SPELLFIRST 1 // v10: fire ready spells at enemy champions in range before deciding to flee
#endif
#ifndef F_HOLD
#define F_HOLD 0       // v10: no damage spells on camps while an enemy champion is within 6 (tested: no gain on top of F_SPELLFIRST)
#endif
#ifndef F_PACKV
#define F_PACKV 2      // v10: 1 = team on the big pack from round 0, no gold detours; 2 = also keep the last monsters alive while their team waits
#endif
// ── v11 (study of 16 ladder games as team B vs mite) ──
#ifndef F_FIXHALF
#define F_FIXHALF 0    // v11: "enemy half" test used only the FIRST enemy spawn tile (side-dependent); use the nearest one
#endif
#ifndef F_LEFT
#define F_LEFT 0       // v11: camp choice uses the group's remaining health (the comment always said so; code used full health)
#endif
#ifndef F_CASSI_SO
#define F_CASSI_SO 1   // v11: 0 = Cassi never stands off (expanse: 375 rounds idle at one elk pack; 20% idle before r400 vs mite 6%)
#endif
#ifndef F_SOSTALL
#define F_SOSTALL 0    // v11: give up a standoff target after this many rounds without the group dying (0 = never)
#endif
#ifndef F_SPELLGATE
#define F_SPELLGATE 3  // v11: 1 = spells-first only when backed (allies within 5 >= enemies, adv >= 1), under fire, or at a weak / channelling target; 2 = only under fire or at a weak / channelling target; 3 = like 2 but only when we are about to retreat (keeps the aim when we fight)
#endif
#ifndef F_DANGER
#define F_DANGER 0     // v11: camps where 2+ enemy champions were seen in the last 20 rounds cost xF_DANGER_MUL unless our group there matches them
#endif
#ifndef F_DANGER_MUL
#define F_DANGER_MUL 3.0f
#endif
#ifndef F_CLAIMS
#define F_CLAIMS 0     // v11: 1 = two champions may claim a 2-camp group (wolf pairs); 2 = one more claimer on every group
#endif
#ifndef F_EHC
#define F_EHC 1.5f     // cost multiplier for camps nearer the enemy spawn (v10: 1.5)
#endif
#ifndef F_CIPAIR
#define F_CIPAIR 0     // v11: Cassi takes Issac's camp as her target (and only stands off at that camp)
#endif
#ifndef F_KEEPOUT
#define F_KEEPOUT 0    // v11: >0 = farming, capture and banking moves never step within this many tiles of a visible healthy enemy champion
#endif
#ifndef F_TREASURE
#define F_TREASURE 0   // v11: treasure emblem (+20% gold) first on every map, like nyx (rank 4): treasure -> jungle -> durability -> bruiser -> power
#endif
#ifndef F_SO_START
#define F_SO_START 0   // v11: no caster standoff before this round (0 = from the start)
#endif
#ifndef F_VSPLASH
#define F_VSPLASH 0    // v12: Varg targets the camp with the most neighbours (splash) and values multi-camp groups
#endif
#ifndef F_CAPCARRY
#define F_CAPCARRY 0   // v12: capture rewards go to the casters first (Stellar > Prism/Cassi > Tavi > others), like mite and nyx
#endif
#ifndef F_SOWHO
#define F_SOWHO 0      // v12: casters stand off (and attack / detour to) elks only at their own target or where a teammate is fighting
#endif
#ifndef F_PATHD
#define F_PATHD 0      // v12: camp choice uses walking distance (distance fields per group) instead of straight-line distance
#endif
#ifndef F_CTEAM
#define F_CTEAM 0      // v12: >0 = a caster's kill-time estimate for an elk group nobody else claims is multiplied by F_CTEAM/100
#endif
#ifndef F_BURST
#define F_BURST 40      // v12: >0 = keep farming/capture/banking steps out of the reach of a visible enemy whose ready spell burst >= F_BURST% of our health
#endif
#ifndef F_NOFREEHIT
#define F_NOFREEHIT 1  // v12: after 2 rounds of losing health while walking away with an enemy within 2, fight the chaser instead of running
#endif
#ifndef F_BURSTADV
#define F_BURSTADV 0   // v12: the fight estimate adds each side's READY spell damage (modifier x focus) over a 4-round fight
#endif
#ifndef F_CONTEST_HOME
#define F_CONTEST_HOME 0 // v11: contest: no altar guards and no trips to the centre while alone (99 of 197 deaths were on contest)
#endif

// ── v13 (study of the 20 ladder games vs inter on new maps) ──
#ifndef F_UNSTUCK
#define F_UNSTUCK 1    // v13: anti-stuck: no engine reads after a move, committed detours, oscillation detector, failed-altar backoff
#endif
#ifndef F_SOHYST
#define F_SOHYST 1     // v13: standoff hysteresis (keep standing off the group we stood off last turn while within 7)
#endif
#ifndef F_MONOGRP
#define F_MONOGRP 1    // v13: never attack/detour to camps of a group whose monolith is alive (unless the team called that group)
#endif
#ifndef F_CAMPRET
#define F_CAMPRET 1    // v13: retreat from camps while we can still walk out of their range; retreat to the nearest safe tile
#endif
#ifndef F_FUEL
#define F_FUEL 1       // v13: cached static data (enemy spawn tiles, group values); altar walk uses the precomputed field
#endif
#ifndef F_SHM
#define F_SHM 1        // v13: one claim byte per champion (6 slots), each champion writes only its own byte
#endif
#ifndef F_TGT
#define F_TGT 1        // v13: champion targeting by absolute health / kill speed, C&I pair bonus, Ren retaliation penalty
#endif
#ifndef F_STACK
#define F_STACK 0      // v13: >0 = elk groups are a team job: kill time uses all claimers' strength, solo elks cost more
#endif
#ifndef F_OPEN
#define F_OPEN 150     // v13: >0 = until this round, champions join the leader's elk group (inter's team opening)
#endif
#ifndef F_OPEN_D
#define F_OPEN_D 20    // v13: ... when it is at most this far away
#endif
#ifndef F_STAGGER
#define F_STAGGER 1    // v13: far visible groups have their state queried every 4th round only (fuel)
#endif
#ifndef F_ALLYPATH
#define F_ALLYPATH 1   // v13: plan walks through teammates and wait up to 4 turns for them to step aside
#endif
#ifndef F_RELMODE
#define F_RELMODE 1    // v13.1: gold mode = most gems locked in monoliths / big packs (relative), not an absolute gem rate
#endif
#ifndef F_MONOPATH
#define F_MONOPATH 1   // v13.1: plan walks around the reach of live monoliths that are not our target (range 5 since patch week 2)
#endif

// ── v14 (patch week 2 + study of 40 ladder games vs alb, 1-39) ──
#ifndef F_FUEL2
#define F_FUEL2 1      // v14: static group <-> spawn distances cached at start-up (pick_best_camp_group: ~65k fuel -> less)
#endif
#ifndef F_FUELGUARD
#define F_FUELGUARD 1  // v14: ward placement moved to the end of the turn; caster standoff / detour searches skipped when fuel is low
#endif
#ifndef F_MONO2
#define F_MONO2 1      // v14: persistent monolith team call (kept through banking / recalls), contest guards join it, altar-blocking camps first
#endif
#ifndef F_MONO_R
#define F_MONO_R 450   // v14: earliest round for the monolith team call (v13: MONO_ROUND 450; contest waited until 1100)
#endif
#ifndef F_CAMPRET2
#define F_CAMPRET2 1   // v14: camp retreat counts only the hits until a teammate is nearer the monster, and our camp damage reduction
#endif
#ifndef F_MONOEST
#define F_MONOEST 1    // v14: monolith team call only when (group damage x kill time) fits in the team's health
#endif
#ifndef F_MONOEST_K
#define F_MONOEST_K 0.6f
#endif
#ifndef F_SPLITBIG
#define F_SPLITBIG 60  // v14: >0 = rewards of at least this many gems are captured by everyone near (split bags, short tributes)
#endif
#ifndef F_HORDASH
#define F_HORDASH 1    // v14: Heart of Ruin's damage dash aimed at the landing tile that hits the most enemies / camps
#endif
#ifndef F_HUNT
#define F_HUNT 0       // v14: >0 = chase any visible enemy within 6 when the local fight advantage is >= F_HUNT/10 (15: 121/244, neutral)
#endif
#ifndef F_SHOP
#define F_SHOP 0       // v14: >0 = recall to shop with this much gold before round 600 (150: 120/244, neutral)
#endif
#ifndef F_SAFEVIS
#define F_SAFEVIS 1    // v14: vision::champions() can throw error 98 (a champion waiting for a spawn tile); fall back instead of losing the turn
#endif
#ifndef F_STUNROT
#define F_STUNROT 0    // v14 test (H2): stun spells at camps go to the strongest awake monster that is not already stunned
#endif
#ifndef F_LOCKDENY
#define F_LOCKDENY 0   // v14 test (H4): >0 = place our altar lock on an altar where a visible enemy tributes >= this many gems
#endif
#ifndef F_SWAPJ
#define F_SWAPJ 0      // v14 test (H5): 1 = monster emblem instead of jungle, 2 = home emblem instead of jungle
#endif
#ifndef F_NOTREAS
#define F_NOTREAS 0    // v14 test (H5): 1 = no opening treasure emblem
#endif
#ifndef F_HORLOW
#define F_HORLOW 20    // v24: Heart of Ruin retreats only below this % health while enemies are near (default 40). r8 ladder team Z
                       //    (our five champions, beat the top team 5-0) kept fighting at low health; Heart deals up to +50% then
#endif
#ifndef F_BANKAT
#define F_BANKAT 44    // carried gems that always send us to bank (v8-v14: 44); H4 test: lower
#endif
#ifndef F_MARCARRY
#define F_MARCARRY 0   // v14 test (H3): capture rewards near Marcella go to her (use with F_CAPCARRY=1)
#endif
#ifndef F_BAGHUNT
#define F_BAGHUNT 0    // v14 test: >0 = chase a visible enemy carrying at least this many gems in an even fight
#endif

// ── v15 candidates (one switch per candidate; v14best stays frozen) ──
#ifndef F_GOLDFIRST
#define F_GOLDFIRST 25   // v17: >0 = gold-only groups worth this many gem-equivalents per 100 gold until the champion's first emblem
#endif
#ifndef F_GOLDFIRST_R
#define F_GOLDFIRST_R 450 // v17: ... and only before this round
#endif
#ifndef F_ISLAND
#define F_ISLAND 1     // v16: stuck 3 turns on a tiny patch ringed by walls/holes (dashed onto an island): dash out
#endif
#ifndef F_DASHSAVE
#define F_DASHSAVE 1   // v15: damaging dashes (Heart of Ruin) are kept for strikes, never used to walk faster
#endif

// ── v19 candidates (one switch per candidate; v17g stays frozen) ──
#ifndef F_RETHIT
#define F_RETHIT 2     // v19: our retreat steps (low-health recovery, losing-fight flee) walked away without the basic attack, even
#endif                 //    with an enemy champion in reach (moving and attacking are separate per-turn actions). 1 = hit the best enemy in
                       //    reach before / after every retreat step; 2 = also spend any unused basic attack on an enemy in reach at end of turn

// ── v20 candidates (audit of v19r2's unused actions; one switch per candidate; v19r2 stays frozen) ──
#ifndef F_RESETOK
#define F_RESETOK 1    // v20: cast the attack reset only if something is left to hit after the first attack, and hit the best
#endif                 //    remaining target (v19r2 cast it after killing blows: 27.6 wasted resets a game on the ladder, opponent 0)
#ifndef F_SHIELDUF
#define F_SHIELDUF 1   // v20: 1 = Heart of Ruin's shield (not exclusive with moving) at end of any turn under fire;
#endif                 //    2 = only with an enemy champion within 4 (v19r2 cast it only in two branches: ~30 lost casts a game)
#ifndef F_RRESET
#define F_RRESET 0     // v20: ranged champions (a move uses up their attack): after a move, attack reset + hit an enemy champion in reach
#endif
#ifndef F_CAMPHIT
#define F_CAMPHIT 0    // v20: an unused basic attack at end of turn goes to an awake (fighting) non-monolith camp in reach
#endif
#ifndef F_SPELLSTEP
#define F_SPELLSTEP 0  // v20: detour / approach: a ready spell that blocks moving and reaches the destination group is cast instead of the step
#endif

// ── v21 candidates (map-aware strategy study; one switch per candidate; v20ab stays frozen) ──
#ifndef F_TEAMDRAFT
#define F_TEAMDRAFT 3  // v21: draft by champions per team (a map setting, read in the draft). 1 = 3-champion maps: Heart,
#endif                 //    Vendetta, Marcella (v20ab took Heart, Vendetta, Vesper); 2 = also 4-champion maps: Marcella for Ryth;
                       //    3 = like 1, but only on maps without a monolith

// ── v22 candidates (r5 ladder study; one switch per candidate; v21m stays frozen) ──
#ifndef F_BRUISERFOREVER
#define F_BRUISERFOREVER 1  // v22: once the build plan is done, buy bruiser shards instead of power shards (a bruiser emblem =
#endif                      //    5 main-stat shards + 1 of each other stat; a power emblem = 6 main-stat shards). The r5 opponent
                            //    stacked bruiser emblems on its carries (Vesper 10.5, Tavi 11.5 at game end)

// ── v23 (local study 2026-10-24; analysis/v24/NOTES.md, out/v23/prereg*.txt) ──
#define F_CHASEHALF 1   // v23: the 'only chase good fights' branch no longer chases an enemy standing in its own half (nearer
                        //    its spawn than ours) unless two of our basic attacks kill it. Ladder r6 00collision r826-847: two of
                        //    ours chased a Heart carrying 15 gems into its base for 20 rounds and both died to its respawned team.
                        //    Head-to-head vs v22b: 286/492 (flips +96/-56); fresh s_ maps 165/300 (+46/-31); deaths -20-25%
                        //    against every opponent; vs xa_top 364/492 (381): fewer kills on weak opponents.

#ifndef F_CHASECAP
#define F_CHASECAP 12   // v23: >0 = chase cap on; with F_CHASEHALF the cap is the enemy half (else this many tiles from its spawn)
#endif

#ifndef F_HFOC
#define F_HFOC 1        // v24: Heart of Ruin builds focus: treasure focus > power focus > jungle focus > durability health
#endif                  //    (r8 team Z's Heart, its main killer: 2.4 emblems by r300). v22b/v23: treasure health > jungle focus > ...

// ── v25 (patch: engine 2.0.0 / CLI 4.0.0; one switch per candidate; v24 stays frozen) ──
// v25 = v24 + F_BUYFUEL 1 + F_DSUB 6 + F_CAPST 1 (out/v25/prereg.txt). Screen vs v24 on 117 used maps: draft swap 138/234,
// capture state 124/234 (flips +11/-4). Fresh u_ maps vs v24: 159/300 (pre-registered bar p < .05 missed, p = .22), deaths
// 4.6 -> 4.0; vs v22b, xa_fb, xr5g, dO2T 883/1200 (v24 860). Packaged on Zeus's request for a ladder test.
// Patch facts used here: treasure emblem 20% -> 10% gold; monster emblem 10% -> 15% camp damage; new emblem families:
// capture (capture 5 -> 3 turns when any capturer owns one), prospector (+25% of each owner's share of cluster gold/gems),
// greed (25 shards combine into 35 shards of stats), tribute, hunter, skirmish, collectors. Nerfs to our draft: Heart
// str/shard 3.5->3 and focus/shard 12->10, Vesper strength 55->45, Ryth str/shard 5->4.5, Marcella str/shard 5->4.5 and
// focus/shard 15->14. Vendetta unchanged. Buffs: Ren stun 0.75->1.1 x focus, Varg/Issac strength 40->45, Tavi S2 1.4->1.6.
#ifndef F_OPENEM
#define F_OPENEM 0     // v25: the opening treasure emblem (same stat) becomes 1 = capture, 2 = prospector, 3 = nothing (next
#endif                 //    emblem first), 4 = prospector if gem clusters hold >= 25% of the map's camp gems (in-bot), else capture,
                       //    5 = treasure kept, capture emblem second, 6 = capture first, then prospector (gated like 4)
#ifndef F_GREED
#define F_GREED 0      // v25: after the build plan, buy greed shards of the main stat (25 combine into 35 shards of stats)
#endif                 //    instead of bruiser shards (5 -> 5 main + 1 of each other stat)
#ifndef F_DSUB
#define F_DSUB 6       // v25: draft swap on every team size: 1 = Tavi for Vesper, 2 = Ren for Vesper, 3 = Varg for Ryth,
#endif                 //    4 = Varg for Marcella, 5 = Tavi for Ryth,
                       //    6 = Tavi for Vesper and Varg for Marcella
#ifndef F_COLL
#define F_COLL 0       // v25: collectors emblem (+1% damage per completed emblem family owned, itself included), main stat:
#endif                 //    1 = after the build plan, 2 = in place of the opening treasure emblem
#ifndef F_BUYFUEL
#define F_BUYFUEL 1    // v25: buy_items ran its whole build-plan loop every turn (~1,000 fuel a turn, ~2,500 with F_OPENEM) though
#endif                 //    shards can only be bought on our spawn or while dead (Tavi: anywhere): skip it elsewhere
#ifndef F_CAPST
#define F_CAPST 1      // v25: use the new capture-state query (reward groups in vision): skip a reward an enemy will finish capturing
#endif                 //    before we can reach it, and leave a capture tile after 2 contested rounds with no enemy in sight (was 12)
