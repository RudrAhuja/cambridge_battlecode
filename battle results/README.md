# Danger Bille — CAMBC 2026 bot (version 7)

A C++ bot for the Cambridge Battlecode 2026 champion game. Five champions farm monster camps, carry the
gems to an altar and race to **1000 tributed gems** (or the most gems at round 2000).

The whole strategy fits in one sentence: **farm efficiently as a team, never die for nothing, bank
safely, and only fight when the numbers say we win.** Almost every rule below came from decoding
platform replays (ours and the top teams': fish, inter, alfungus, mite, tokyo, velvet). Each rule was
then checked in thousands of local test matches.

| File | What it does |
|---|---|
| `src/draft.cpp` | Draft order (Ren first) |
| `src/bot.h` | Bot state, shared-memory layout |
| `src/bot.cpp` | Everything else: turn loop, farming, banking, combat, shopping |
| `src/main.cpp`, `draft.h`, `random.h` | Unchanged entry point and helpers |

---

## 1. The rules that shape the strategy

- **Gems only count once tributed.** A champion who dies drops its bag to the killer. Tribute
  takes `ceil(gems / 10)` turns at an altar, so a 360-gem bag takes 36 turns.
- **Camps never heal**, attack the nearest champion within range 3, don't chase, and fall asleep after
  2 rounds with nobody in range. So a big camp can be worn down over several trips.
- **Capture = stand on a camp tile for 5 rounds after every monster is dead.** The capture fails while an
  enemy is in the area. Only champions standing on the area at the end get the reward, split between them.
- **Recall** (go home) takes 5 turns and is **cancelled by any damage**. Standing on your spawn heals you.
  You can shop on spawn or while dead.
- **Cassi and Issac share one life:** kill either one and both die.
- **Shared memory is 8 bytes, and a write only becomes visible to teammates on the next round.**

---

## 2. Draft — Ren first

```
Ren, Stellar, Cassi & Issac, Ryth, Varg   (then Vesper, Vendetta, Prism, Marcella, Willow, Tavi)
```

This is the order used by fish and inter, the strongest teams on the ladder.

- **Picks are not exclusive**, so both teams can draft the same champion.
- On 3- and 4-pick maps, our old Varg-first order never got Ren, and Ren is the champion top teams
  always have. He brings a range-4 stun, a dash and damage reflection, and becomes a stunning tank
  with a health build.
- **Tested:** Ren first won 119 vs 117 matches against Varg first, killed more and died less. Varg + Ren
  as the first two picks was worse (108).

---

## 3. The turn loop (priority order)

Every turn, each champion runs down this list and does the first thing that applies:

| # | Step | Why |
|---|---|---|
| 0 | **Dead?** Shop. | Dead champions can shop: use the respawn time. |
| 0 | **Channeling** (recall/tribute)? Do nothing. | Any other action cancels the channel. |
| 0 | **On spawn below 90% health?** Stay and heal. | Spawn heals at the *end* of a turn there. Leaving the turn you arrive caused endless recall loops. |
| 1 | **Below 40% health:** recall if safe, otherwise run home (dash if possible). | Survive first. |
| 2 | **Enemy champions visible:** fight or retreat (section 7). | Combat decisions come before farming. |
| 2b | **Just lost a fight** (last 6 rounds) and the enemy slipped into a bush: keep going home, or recall with the bag. | Stops altar ↔ retreat ping-pong. |
| 3 | **Next to an altar with gems, no threat:** tribute. | Free points. |
| 4 | **A reward is waiting** on a camp we're on or near: capture it. | |
| 5 | Heal an ally (if we have a heal). | |
| 6 | **Bank** if the bag is big enough (section 5). | |
| 7 | **Recall to heal/shop** (section 6). | |
| 8 | **Farm** (section 4). | |

Each step is wrapped in a `safe()` guard. Touching a unit that just died or left vision throws an
engine error, which used to waste the whole turn (10–26 lost turns a game). Now the failing step is
skipped and the next one runs.

---

## 4. Farming: choosing a camp

### 4.1 The score

Each champion picks the camp group with the best **gems per turn**:

```
score = value / cost

value = gems + 0.1 × gold
        +15 if the camp is harmless (gem clusters)
        ×1.5 if the camp is "contested" (about as close to the enemy spawn as to ours):
             what we take there, the enemy doesn't get
cost  = travel + max(0, respawn wait − travel) + kill time + 5 (capture) + 1
        + danger = 15 × (camp strength × kill time × 0.7) / my max health
        ×1.5 if the camp is in the enemy's half
kill time = camp health / (my strength × 1.3 for melee, ×1.0 for ranged), ×0.55 if a teammate is on it
```

- **Gold-only clusters** are worth almost nothing (value 1) unless the map is in *gold mode* (4.4).
- **Hysteresis:** +15 to the current target, so champions don't flip between two equal camps.
- **Respawn waiting:** a camp coming back within 25 rounds can still be chosen. We wait *beside* it,
  never on its tile, because an occupied tile delays the respawn.

### 4.2 Teamwork: claims and team-ups

- Each champion writes its target into shared memory. **Small camps get one champion. Elk camps and
  wolf pairs (strength ≥ 60) take up to three.**
- Team-ups were the single biggest gain in testing. Under the old one-champion rule, a lone elk was a
  solo job that took ~37 rounds and ~1,500 damage, so it never got finished.
- On fragment, every top-team game was decided by the two middle elk+wolf camps: winners captured them
  10–15 times, losers 0–2.
- A second pass allows shared camps when everything else is claimed.

### 4.3 Team calls (everyone on one target)

The first living champion is the "leader" and can call the whole team onto one camp:

- **Monoliths** (20,000 health, hits for 200): from round 450 when nearly everyone is alive, or from
  round 150 on monolith-only maps. Monsters never heal, so the team can retreat, heal and come back.
- **Big packs on gold-mode maps** (e.g. stampede's 12-camp pack): from round 250. Before that we farm gold.

### 4.4 Gold mode

If the "easy" camps (no monolith, strength < 120) supply fewer than 1.5 gems per round, gems are locked
in big packs and monoliths. In that case:

- Gold clusters are worth `0.5 × gold`, until round 350 if the map also has big packs.
- Elsewhere, champions ignore gold clusters, even as side trips. On ambush they used to spend 28% of
  their hits on them; fish spends about 0%.

### 4.5 Movement

- **One breadth-first search per move** (a distance field from the goal back to us) instead of the
  engine's path search, to save fuel.
- **Side trips:** a visible camp within 8 tiles is attacked on the way, but only if the *walk* is ≤ 7
  tiles. The camp we detoured to last turn is tried first.
  - This fixed champions stepping back and forth for hundreds of rounds when a camp was close in a
    straight line but far around a wall.
- **Walk + dash in the same turn** (dashes don't block walking): 3 tiles per turn when the goal is 3+
  steps away. Fish dashes ~30 times a game.
- **Blocked paths:** a camp whose path is blocked (e.g. a champion in a corridor) is marked unreachable
  for **15 rounds**, not forever. The old permanent mark wrote off 5 of 8 camps on eight and left two
  champions idle for 150+ rounds on rushbait.
- **Waiting rewards:** a reward tile is only walked to if it's within 8 tiles on foot. Its visibility
  flickers, and long detours flip-flopped with the main plan.

### 4.6 Capturing

- Stand on the tile until the reward is ours. If a teammate is already standing on it, go elsewhere.
- **Capture timeout:** still on the tile after 12 rounds? Someone (maybe hidden in a bush) is contesting
  it. Skip that camp for 25 rounds. This fixed a 70-round freeze on rushbait.

---

## 5. Banking gems

- **Bag size:** bank at **44 gems** (two captures), or earlier when:
  - an altar is within 10 tiles and we carry 15+,
  - an enemy is visible and we carry 5+,
  - we're below 50% health near an altar,
  - it's after round 1850.
- Fish banks 40–90 per trip. Bigger bags mean fewer trips, and each trip is a chance to be caught.
  A 66-gem bag tested worse.
- **Commitment:** once a champion heads for the altar it keeps going (for up to 30 rounds). Before this,
  champions flipped between "bank" and "farm" because the altar was close in a straight line but far on foot.
- **Our side of the map:** only bank at altars on our half unless an enemy-side altar is 8+ tiles closer.
  Never walk to an altar with an enemy champion within 3 tiles of it. (Packs: our Stellar died with 48
  gems at tokyo's altar.)
- **Endgame:** when we can reach 1000, or either team has 800+, everyone banks immediately. (We lost a
  monolith game 996–1002 while carrying ~100 unbanked gems.)
- At the altar: break an enemy altar lock, place our own if we have one, then tribute.

---

## 6. Health, recalls and shopping

### 6.1 Recall policy (copied from fish, ~30 recalls a game)

- Recall when **below 50% health**, or with **150+ gold and below 80% health**, or with **240+ gold**.
  This is allowed even while carrying gems, unless an altar is within 8 tiles: then bank first.
- Only when no enemy champion is within 7 tiles and no awake monster is adjacent.
- **Never right after being hit** (within 2 rounds): damage cancels the recall, and a champion standing
  still re-trying it dies. (Packs: Issac tried three times next to tokyo's Varg.) A champion that was
  just hit runs instead.

### 6.2 Item build (copied from fish)

Shards cost 30 gold; 5 shards of a family make an emblem. **Power** emblems count as 6 shards of
stats; **durability** gives −10% damage taken from everything.

| Champion | Build order, then repeat the last item forever |
|---|---|
| Varg, Issac, Vendetta, Vesper, Marcella, Tavi | power strength emblem → durability health emblem → power strength |
| Ryth | bruiser health emblem (bonus health becomes strength) → durability health → power strength |
| Ren | bruiser health → power focus → durability health → power focus |
| Cassi | bruiser health → durability focus → power focus |
| Stellar, Prism, Willow | power focus → durability health → power focus |

There are **no jungle emblems**. Leftover gold buys an altar lock.

---

## 7. Combat

### 7.1 Should we fight? (Lanchester's square law)

```
side strength = (total health) × (total damage per turn)
damage per turn ≈ strength + focus / 4     (spells: ~2 × focus every 8 turns)
advantage = our side (us + allies within 5) / their side (enemies within 7)
```

- **Losing** if advantage < 0.8, or < 1.3 while carrying 30+ gems. Then retreat to the nearest ally who
  isn't in trouble, or home, unless an enemy in range can be killed right now.
- Also retreat when outnumbered by head count, unless the advantage is ≥ 1.5.
- **Chase** only when not outnumbered, the advantage is ≥ 1.2, and the target is hurt, carrying gems,
  or within 3 tiles.
- This replaced a pure head count, which sent half-dead champions into fights with full-health enemies.
  Against fish we were dead 24% of the game; deaths against our aggressive test bot dropped by ~40%.

### 7.2 Who to hit

- An enemy we can kill in one hit gets +10,000 priority, then low health %.
- An enemy who is **channeling** (tributing or recalling): +2,000. We also try to interrupt them with
  stuns or damage spells.
- An enemy **carrying gems**: +15 per gem, because killing them takes the bag.
- Spells come before basic attacks (most spells block walking, and a ranged attack uses the walk), plus
  a self-shield and attack resets. Ranged champions dash away when an enemy gets within 2.
- **Enemies standing on their own spawn are ignored.** They heal every turn there. Once, four of our
  champions hit an idle Issac for 1,345 rounds.

---

## 8. How it was built and tested

1. **Replay decoding.** The engine's own WebAssembly build (from the viewer) replays every match step by
   step. A set of scripts measures, for both teams: time dead/walking/fighting/idle, captures per camp,
   kill speed, deaths and their causes, recall and tribute habits, item builds, and where champions stand.
   We decoded ~150 platform games, including 25 of inter against other teams and the top-team fragment games.
2. **Local testing.** Each candidate plays 34 deterministic games (17 maps × both sides) against each of:
   v3, v4, v5, v6 and **"hunter"**, an aggressive test bot that packs up early, buys the fish build and
   chases anything it isn't losing to. That's 170 games per candidate. Scores are compared across all
   opponents, because winning against one bot often doesn't carry over to the others.
3. **Bug scans.** On all 17 maps we check for any champion stuck for 40+ rounds and for engine errors.
   Version 7 has zero bot errors.

### Version history

| Version | Main change | Result |
|---|---|---|
| v3 | Teammate's bot + fixes (fuel, recall loop, spawn trap, Stellar casting) | |
| v4 | Gold mode, danger cost, territory | Avoided elks, so opponents took them |
| v5 | Wall-oscillation fix, contested-camp bonus, error guard | Lost ~25% of the game to deaths vs top teams |
| v6 | Fish recall and build, bigger bags, dash travel, fight evaluation, loop fixes | Dead time vs alfungus 25% → 12%; won stampede 1080–0 |
| **v7** | **Ren first, elk team-ups, recall guard, our-side altars, endgame banking** | **131/170 locally (v6: ~110), deaths −23%** |

### Tried and rejected (all tested; each scored lower)

- **Pack opening** (whole team on the first camp): 118.
- **Single capturer**: neutral.
- **Spreading across rows**: 101–108.
- **Stricter retreat for Cassi/Issac**: 107–108.
- **Trip-cost scoring** for camps one champion can't finish: 120–123, though it fixed expanse targeting.
- **Focus fire on Cassi/Issac**, **poorest champion captures**, **same-round claim fix**: not better as a set.
- **"Don't leave a dying pack"**: 124.
- **Planning paths through teammates**: 63.

Some of these target top-team fights that local opponents can't reproduce. They're ready to switch on
if platform replays show the need.

---

## 9. Known weaknesses and next steps

- **Team fights against fish/inter.** They open as a pack on small maps (eight, swirl, fragment,
  collision) and focus our Cassi first (one kill = two bodies: 46 of our deaths against inter).
  Next: arrive at contested camps together, focus fire, keep Cassi behind the front line.
- **Big-pack contests** (stampede): whoever is standing on the pack when it dies captures it. We tend
  to recall at half health just before the kill. A "finish it" rule was built and is ready to test on the platform.
- **Lanes:** we under-use the middle and bottom rows of wolves (the map is open; this is a targeting
  issue, not walls).
- **Monolith maps** (contest): the enemy waits at the centre altar and kills our 200-gem carriers.
  Carriers need an escort, or should wait until the altar is clear.
- **Tuning:** the numbers above (bag 44, losing below 0.8, danger 15, ×1.5 contested, 25-round wait…)
  are hand-set. An automatic search (e.g. Optuna or CMA-ES over the local test setup) is the natural next step.

### Main tuning knobs

| Constant | Value | Where |
|---|---|---|
| `MONO_ROUND` | 450 | earliest team call on a monolith |
| `MAX_WAIT` | 25 | longest respawn wait worth considering |
| `ENEMY_HALF_COST` | 1.5 | cost multiplier for camps in the enemy half |
| contested bonus | ×1.5 | `pick_best_camp_group` |
| danger weight | 15 | `pick_best_camp_group` |
| max claimers (strength ≥ 60) | 3 | `pick_best_camp_group` |
| bag size | 44 | `try_gem_tribute` |
| endgame threshold | 800 | `try_gem_tribute` |
| recall | <50% health, or 150 gold & <80% | `try_recall_to_shop` |
| emergency recall | <40% health | `try_defensive_recovery` |
| losing / carrier losing / chase | 0.8 / 1.3 / 1.2 | `try_interrupt_or_combat` |
| unreachable timeout | 15 rounds | `farm_camps` |
| capture timeout / skip | 12 / 25 rounds | `try_camp_capture` |
| pack team call / gold cut-off | rounds 250 / 350 | `farm_camps` / scoring |
