# CAMBC 2026 bot — handoff notes (to start a new chat)

**How to use this:** start the new chat, upload `cambc_handoff.zip`, and say:
"Read HANDOFF.md first, then continue."
Also attach, when relevant:
- your current bot folder, or `bot_v8/`, which is inside the zip;
- `maps.zip`, `GameRules.md` and `BotAPICpp.md`;
- the new replay zips.

## 1. Project and goal

- **Project:** Zeus's (Pratyush) C++ bot for Cambridge Battlecode 2026 (cambc2026a).
- **Ratings:** our ladder Elo is about 1550. Other teams: alfungus ~1620, fish ~2000, fur ~1590, plus snow, skurr, inter, mite, tokyo, velvet, proc, hing.
- **Working style:**
  - I study ladder replays, find why we lose, and test changes locally with deterministic gauntlets.
  - I deliver versions with a README that says what changed, in which file and why.
  - Be honest about test bias. Don't blindly implement suggestions; learn from the idea.
- **Current version: v8** (`bot_v8/`). Only `bot.cpp` and `bot.h` differ from v7. `draft.cpp`, `main.cpp`, `draft.h` and `random.h` are unchanged; main.cpp, draft.h and random.h come from the user's original bot zip.

## 2. Game rules that matter (verified in GameRules.md)

- **Win:** 1000 tributed gems, or the most at round 2000. Tiebreak: lifetime gold, then kills.
- **Tribute:**
  - Takes ceil(gems/10) turns next to an altar.
  - **Damage does NOT cancel a tribute**; stun, death or an altar lock do.
- **Recall:**
  - 5 turns; **damage cancels it**.
  - Spawn heals at the end of a turn spent there.
  - You can shop on spawn or while dead.
- **Death:**
  - The killer gets the bag plus 50 gold; a camp kill destroys the bag.
  - You respawn 60 rounds later.
  - Cassi and Issac die together.
- **Camps:**
  - They never heal and never chase.
  - They hit the **nearest** champion within **range 3**, and sleep after 2 rounds with nobody in range.
  - Wolf: 1350 HP, str 20, 22 gems, 90 gold, respawn 40.
  - Elk: 2400 HP, str 60, 36 gems, 160 gold, respawn 60.
  - Gem cluster: 500 HP, 24 gems. Gold cluster: 500 HP, 35 gold.
  - Monolith: 20000 HP, str 200, 200 gems, 300 gold, respawn 150.
- **Capture:**
  - After all monsters in a 4-connected group die, stand on a group tile for 5 rounds with no enemy present.
  - The reward is split among the allies standing there.
- **Spells:**
  - Range 4 for Stellar, Prism, Cassi, Ren, Tavi and Marcella's slot 1, and for Ryth's area stun. Monsters reach only 3, so **spells can hit camps from out of range**.
  - Cooldown 8 per slot; one cast per turn.
  - A ranged champion can either move or basic-attack each turn, not both.
- **Items:**
  - A shard costs 30 gold; 5 shards make an emblem.
  - **The family gives the passive; the stat variant (strength, focus or health) decides which stat grows.**
  - Monster: +10% damage to camps. Power: counts as 6 shards. Durability: −10% damage taken. Treasure: +20% gold. Jungle: −30% damage from camps. Home: recall in 3 turns. Bruiser: a spread of stats.
  - A second emblem of the same family adds no extra passive.
- **Champion notes:**
  - Varg's basic attacks splash adjacent targets.
  - Ren retaliates for 0.2 × focus each time he is hit.
  - Vendetta's kills (camps included) reset her cooldowns.
  - Ryth gains strength equal to 1% of bonus health.
  - Tavi can buy items in the field.
- **Shared memory:** 8 bytes; a write is visible to teammates the next round.
- **Fuel:** 100k per turn; v7 and v8 run out on about 0.3% of turns.

## 3. Bot architecture (v7 base, still in v8)

- **Turn loop:** dead → shop; channelling → wait; on spawn below 90% health → heal. Then:
  1. defensive recovery
  2. combat or retreat (Lanchester: health × damage; retreat below 0.8, or 1.3 when carrying 30+ gems)
  3. flee memory
  4. tribute if next to an altar
  5. capture
  6. heal an ally
  7. bank
  8. recall to shop
  9. farm
- **Camp score:** gems ÷ (travel + respawn wait + kill time + 5 + danger).
  - Contested camps ×1.5; camps in the enemy half cost ×1.5.
  - Claims go in shared-memory bytes 0–4; up to 3 champions on camps with strength ≥ 60.
  - The team leader calls everyone onto monoliths and big packs.
- **Banking:** 44+ gems, or earlier near an altar, with enemies around, or in the endgame (800+). Only altars on our half.
- **Draft:** Ren, Stellar, C&I, Ryth, Varg. Re-tested with v8: Varg-first scored 121 and snow's draft 112, against 136.

## 4. v8 changes and evidence (from the 34 v7 games vs snow and skurr)

**Findings vs snow and skurr:**
- Gems captured were about equal (858 vs 847); they were just faster.
- They took about 40% less camp damage per gem (12–15 vs 21), and were dead 5.5–7.6% of the time to our 11–12%.
- They captured alone, recalled while capturing, and hit respawned camps within 1–9 rounds; ours often sat alive for 20–48 rounds.

| Feature | What it does |
|---|---|
| **S** | One capturer: the champion with fewer gems leaves the reward; it skips that camp for 10 rounds. |
| **Y** | **Recall while capturing** (biggest gain, +25 wins/204), started one round after stepping on, if safe (not hit for 2 rounds, no enemy within 8, no awake monster in reach) and gold after the reward ≥ 150, or health < 75%, or bag ≥ 30 with B. The reward still lands (verified 15/15). |
| **B** | Recall-to-bank: a distance field to our altars, computed at the start of the match. Recall if walk > 5 + spawn→altar + 3. |
| **J** | Jungle health instead of durability health. |
| **N** | Ren goes power focus first. |
| **D** | Retreat when health < 2.5 × (camp damage aimed at us) + 40. |

**Test results:**
- v8 gauntlet: 138/204 wins, gem margin +25,434. v7 is about 104.
- Out-of-sample: 89 vs 83 wins out of 136, gem margin +27.5k vs +17.3k.
- Rejected:
  - R (rally at monoliths): 131.
  - C (capture before recall): 135.
  - Eager Y (90 gold / 90% health): 126.

**Remaining weaknesses:**
- Contest: carriers die at the central altar; the enemy finishes the monoliths we wear down.
- Eight vs skurr: their team pushes in and focuses C&I.
- Single elks are slow (72 rounds vs 40).
- Elkring and pilgrimage.

## 5. Study of mite (2026-10-18; mite vs hing 4–1, proc vs mite 2–3 for mite) — NOT yet implemented

1. **Items:**
   - Mite's order: bruiser health → **jungle of the main stat** → **durability of the main stat** → power of the main stat.
   - That gives both passives while still growing damage.
   - Camp damage per gem: 6.6–10.5 for mite, 14–17 for its opponents, 21 for v7.
2. **Area spells aimed at the tile covering the most monsters:**
   - Mite's Stellar hits 1.7–1.9 monsters per cast; ours hits 1.3.
   - Mite's Ryth area stun hits 2.5.
   - Their late Stellar casts deal 640–1600 total.
   - mkv60 feature A already has a draft of this, untested.
3. **Out-of-range kills:**
   - On stampede, mite drafted Prism, Stellar, C&I, Ryth, Tavi.
   - From round 54 they killed the 6-elk/6-gem pack **with spells from distance 4 only**, taking zero damage, three times. Final score 1008–0 by round 453.
   - mkv40 feature S is a standoff draft for Stellar and Prism only.
4. **Per-map draft:** Varg first on most maps, casters on stampede, Ren/Stellar/C&I on packs.
5. **Team play:**
   - They farm as a group: 3–4 hitters, WW killed in 8–16 rounds (ours 35–40), still a single capturer. Cohesion 1.2–1.6 allies within 4 (ours ~1.1).
   - Big bags: median tribute 57 (v7: 30). About 30 recalls a game.
   - They kill 2–3× more than they die, focusing C&I and Tavi.

**Planned v9 order:**
1. Mite's item build.
2. Area-spell aiming.
3. Out-of-range pack kills plus a caster draft for big-pack maps.
4. Per-map draft.

**Wanted from the user:**
- v8 ladder replays, especially losses on contest and eight.
- Mite games on rows, lanes, expanse, elkring, rushbait, monolith, contest and ambush.
- Top teams on contest.
- Team Elos, and which bot version played each replay.

## 6. Environment setup (fresh container)

1. Install cambc and the toolchain:
   - `pip install --break-system-packages --upgrade cambc` (v2.2.5); `export CAMBC_NO_UPDATE_CHECK=1`.
   - The cambc download of wasi-sdk/cmake fails TLS. Fetch them with curl through the proxy CA (`--cacert /root/.ccr/ca-bundle.crt`) into `/root/.cache/cambc/`:
     - `wasi-sdk-33` (tar `--strip-components=1`, from github WebAssembly/wasi-sdk release wasi-sdk-33 `wasi-sdk-33.0-x86_64-linux.tar.gz`)
     - `cmake-3.31.8-linux-x86_64` (Kitware release tarball, extract as is)
     - `ninja-1.12.1-linux-x86_64/ninja` (ninja-build v1.12.1 `ninja-linux.zip`)
2. Create the workspace: `cambc init --yes /home/claude/ws2`, copy the 17 `.map26a` maps into `ws2/maps`, and put bots in `ws2/bots/NAME/src`.
   - Build with `cambc build B`, then `cambc build B --release`. The normal build must come first, and never run parallel release builds of the same bot.
3. Run games:
   - `python3 tools/evalbots.py BOT OPP all 2` plays 34 games (17 maps × both sides, about 45 s).
   - `KEEP=1` keeps replays. A local `.repl26a` is a zip containing `replay.repl26a`.
   - `tools/gaunt.sh OUT BOT...` runs a gauntlet against `$OPPS`; the default is `w34 w34_p1 w34_p2 w34_p3 snowp skurrp`.
   - `tools/mkopp.py` builds those opponents from w34 (v7). Builders `mkv80.py` and `mkv81.py` add features (`python3 mkv80.py NAME BASE FEATS`); `setdraft.py` changes the draft.
4. Decoder:
   - Run `cambc view <replay> --port 7040` in the background.
   - Fetch `/`, find `assets/index-*.js`, grep it for `v0_0_3-*.wasm`, and download it to `/home/claude/vis3/v3.wasm`.
   - `COMPACT=1 node tools/decode.js replay out.json` writes one state per round, plus `acts` (`[idx, kind, x, y, slot]`) and `ev` damage events (`[actorKind 1 champion/2 camp, actorIdx, stepKind, targetKind 1/2, targetIdx, dHP or 'D'/'R']`).
5. Analysis:
   - `python3 -I tools/prep.py SET zip...` decodes a set into `/home/claude/m3`. It identifies the map from `tools/mapsig.txt` and finds our side from `team-x.stdout`. For other teams' games, edit `index.json` `our`.
   - Tools: `stats1–5`, `timeuse`, `cycle`, `caplog`, `trace`, `deaths`, `gemflow`, `items1`, `lives`, `fightcamp`.
   - The maps are dumped as text in `maps_txt/` (`#` wall, `o` hole, `A` altar, `S`/`s` spawns, `"` bush).
6. Step kinds:
   - 4 Move, 5 Attack, 6 Cast, 8 EndTurn, 11 Recall, 12 Submit, 13 Shop, 18 GemsSubmitted, 20 AltarLock, 26 FuelExhausted.
   - Types: 0 ryth, 1 vesper, 2 vendetta, 3 cassi, 4 issac, 5 stellar, 6 prism, 7 marcella, 8 willow, 9 ren, 10 varg, 11 tavi.
   - Camps: 0 wolf, 1 elk, 2 gem cluster, 3 gold cluster, 4 monolith.
   - Draft ids: 0 Ryth, 1 Vesper, 2 Vendetta, 3 C&I, 4 Stellar, 5 Prism, 6 Marcella, 7 Willow, 8 Ren, 9 Varg, 10 Tavi.
7. Opponent bots:
   - v7 = `w34` (rebuild v7 from the v7 files if needed; v8 is in `bot_v8`).
   - The user's original bot is `user`.
   - Untrusted archives go in their own directories; run Python with `-I`.
