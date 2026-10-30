# CAMBC 2026 bot: handoff (v20ab candidate, 2026-10-22)

**How to use:** start a new chat, attach `cambc_handoff_v20.zip`, and say *"Read HANDOFF_v20.md first, then continue."*

- The zip unpacks to the same layout this work used. All scripts use absolute paths under `/home/claude`, so unzip into `/home/claude`.
- Older notes are in `history/`:
  - `HANDOFF_v19.md`: the previous version of this file.
  - `HANDOFF.md` (v14), `HANDOFF_v13.md` (toolchain setup details), `HANDOFF_v12.md`.
  - `mite_study.md`, `inter_study.md`, `patch_week2.txt`.

## 0. Ground rules from Zeus (always apply)

**Goal.** A broadly strong C++ bot, about 2000+ Elo against a varied field, not a bot tuned to one team. Finals are played on new maps.

**Map rules.** No map-specific hardcoding: no map names, IDs, coordinates or replay-specific rules. Map-aware logic must use general map or game-state features and must work on unseen maps.

**Experiment rules:**
- One switch per experiment, as a `#define` in `flags.h` with a comment.
- Compare against frozen baselines on identical maps, both sides, with several opponents, and include held-out maps.
- Don't rely on self-play alone.

**Reporting.** Keep measured facts separate from hypotheses. Be honest about noise: 492 paired games give about ±11 wins per 1 sd.

**Baselines.** Never modify them: `v14best`, `v15ds`, `v16`, `v17g`, `v19r2`. Build every candidate as a copy with a new name.

**Approval:**
- **Never submit a bot without Zeus's explicit approval.**
- Package a ZIP only when the results pass.

**Files.** Don't create README or handoff files unless asked. This one was asked for.

## 1. Status right now

| bot | what it is | state |
|---|---|---|
| `v17g` | v16 + F_GOLDFIRST | **Last submitted / current ladder bot** (as far as known). ZIP `out/v17g/cambc_v17g_submit.zip`, sha256 `05b857c8…` |
| **`v20ab`** | v19r2 + **F_RESETOK=1** + **F_SHIELDUF=1** | **Newest and best candidate. Passed. ZIP ready, NOT submitted.** `out/v20ab/cambc_v20ab_submit.zip`, sha256 `50ae2edb111326f4dc23b26ccadd6050b5b8b8582001cc270a25cfcd41cf9ade`. Report: `out/v20ab/v20ab_report.md` |
| `v19r2` | v17g + F_RETHIT=2 (hit while retreating; spend any unused basic attack on an enemy champion in reach at end of turn) | Passed earlier; ZIP ready, not submitted. Now a **frozen baseline** (v20ab's parent). `out/v19r2/cambc_v19r2_submit.zip`, sha256 `a9de7ab7…6b7a19` |
| `v20c`, `v20d`, `v20e` | single v20 switches (see §2) | **rejected** |
| `v19r`, `v19h`, `v19h2`, `v18s` | earlier candidates | rejected or superseded |
| `v16`, `v15ds`, `v14best` | older bots | frozen baselines |

**Lineage:** v13 → v14 → v14best → v15ds → v16 → v17g → v19r2 → **v20ab**.

**Waiting on Zeus.** He decides whether to submit v20ab (or v19r2). If he submits and sends new ladder replays, run the ladder study (§6) and compare with the v17g study. Otherwise continue with §7.

## 2. Key results (all local, CLI 3.0.4, all 246 maps × 2 sides)

### v20ab vs v19r2 (paired on identical (map, side))

| opp | wins v19r2→v20ab | +/− | p | our deaths |
|---|---|---|---|---|
| xa_top (proxy) | 342→356 | 69/55 | 0.24 | 6.5→6.4 |
| v16 | 296→308 | 85/73 | 0.38 | 7.5→6.8 |
| o2x | 341→354 | 78/65 | 0.32 | 7.3→6.5 |
| xa_fb (proxy) | 298→326 | 94/66 | 0.03 | 6.6→6.0 |
| o1x | 350→368 | 69/51 | 0.12 | 6.4→5.9 |
| dO2T | 288→338 | 102/52 | <0.001 | 8.1→7.5 |
| v17g | 285→295 | 87/77 | 0.48 | 7.2→7.0 |
| **pooled 3,444** | **2200→2345** | **584/439** | **<0.001** | 7.1→6.6 |

- **By map set:**
  - Held-out: +61 (152/91, p < 0.001).
  - Other known maps: +67 (p = 0.001).
  - Pool: +17 (p = 0.17).
  - Boss-generated: 0.
- **Head to head:** vs v19r2 258/492 (p = 0.30, not significant); vs v17g 295/492 (p < 0.001). Starter bot: 492/492.
- **Fuel:** exhaustion events 5.5 → 5.9 a game.
- **ZIP check:** the ZIP, rebuilt as `v20abzip`, reproduced 984/984 games against v16 and o2x exactly.
- **Caveat:** each fix alone was near-neutral when screened against xa_top and v16 (+10 and +2). The combination gained more than the sum, partly from dO2T and xa_fb. Whether that is real interaction or screening noise is unknown.

### Single-switch screens, each on v19r2 (paired against xa_top + v16, plus h2h vs v19r2)

| switch | what | paired | h2h | verdict |
|---|---|---|---|---|
| F_RESETOK (`v20a`) | attack reset only when a second hit can land; retarget after a kill | +10 (140/130) | 243/492 | in v20ab |
| F_SHIELDUF=1 (`v20b`) | Heart shield at end of any turn she lost health | +2 (134/132) | 251/492 | in v20ab |
| F_RRESET (`v20c`) | ranged: move → reset → attack an enemy champion | −12 | 243/492 | rejected |
| F_CAMPHIT (`v20d`) | unused attack at end of turn → awake non-monolith camp | −22 (pool maps −15, p = 0.014) | 246/492 | rejected |
| F_SPELLSTEP (`v20e`) | Ryth/Marcella cast at the destination camp instead of stepping | −5 | 243/492 | rejected |

Don't retry the rejected ones as-is. If revisited, narrow them first, for example camp hits only for camps currently targeting us, or ranged reset only when retreating.

### v19r2 vs v17g (for reference)

- **Head to head:** 285/492 (p = 0.0005).
- **Paired across 7 opponents:** +113 (436/323, p < 0.001).
- **Report:** `out/v19r2/v19r2_combat_report.md`.
- **Correction:** v19r2's gain came from melee champions only. Its ranged "hit after the step" almost never fires (§4).

### Earlier results

- F_GOLDFIRST vs v16: h2h 227–165 (p = 0.002).
- v16's draft beat the old draft 292–100.

## 3. Ladder studies (the main opponent is very likely the same top team each time)

| study | our bot | result | report |
|---|---|---|---|
| alb (older) | v13 | 1–39 | `history/HANDOFF.md` |
| r3 (40 games) | v16 | 1–39 | earlier doc (see §8) |
| r4 (40 games) | v17g | 2–38 (both wins as side A) | `out/v17g_ladder/v17g_ladder_report.md` |

**Opponent drafts:**
- 5-pick: Vesper, Ryth, Vendetta, Tavi, Marcella. In the v16 study it used Heart instead of Tavi.
- 4-pick: Heart, Vesper, Marcella, Ryth.
- 3-pick: Marcella, Vendetta, Tavi.

Replays carry no team names, so "same team" is inferred from the drafts.

**v17g study findings (measured):**
- **Combat is the main loss driver.**
  - Deaths 11.6 vs 4.1 a game.
  - We lose fights even with equal or better numbers, health and items before r300 (kills 13 vs 46).
  - Under fire we hit back 26% of the time; they hit back 56%.
- **F_GOLDFIRST barely moved our own economy.** Gold share rose 25% → 33%, mostly because the opponent's gold fell.
- **Elk clears:** 7.8 vs 16.8 a game. They use 2 champions for 18 rounds, we use 3 for 26. Team damage 109 vs 189 a round.
- **Side B:** we die about 5 more times a game; this looks structural.
- **00contest:** always 0–1000.
- **Stuns:** about 23 turns a game unable to act in reach of an enemy.
- **Resets:** the opponent wasted **0** attack resets a game; v17g wasted 27.6. v20ab fixes this.

## 4. Engine and game facts (verified)

**Version:**
- CLI **3.0.4** = game **v1_0_2**. `ws/cambc.toml`: `sdk_version = "3.0.4"`.
- Decode replays with the matching visualiser wasm: v1_0_2 → `vis3/v102.wasm` (v1_0_1 → `v101.wasm`, v1_0_0 → `v10.wasm`). A wrong wasm gives "load rc 11".

**Moving and attacking:**
- **Melee champions** (Heart, Vendetta, Ryth, Marcella; reach 1, a square including diagonals) can attack then move, or move then attack.
- **Ranged champions** (Vesper, Tavi; reach 3, square): a move uses up the attack, and an attack uses up the move.
  - Only an attack reset restores the attack after a move.
  - All 410 of the opponent's ranged move-then-attack turns cast the reset in between.
- Spells marked `exclusive_with_movement` cannot be cast on a turn the champion moves.

**Abilities** (engine probe; every ability has an 8-round cooldown):

| champion | ability slot 0 | ability slot 1 |
|---|---|---|
| Heart | self shield (absorbs about 1.5 × focus; doesn't block movement) | damaging stun dash (lands for 150 at 100 focus) |
| Vendetta | attack reset (her kills also reset her cooldowns) | dash |
| Vesper | attack reset | dash |
| Ryth | area damage (blocks movement) | attack reset |
| Marcella | attack reset (enhanced, stunning) | damage spell (blocks movement) |
| Tavi (opponent) | attack reset | stun spell (blocks movement) |

**Gold and items:**
- Gold is per champion. A kill is worth 100 gold plus an assist pool.
- Vesper gets +33% gold. Marcella gets 2 gold per tributed gem.
- A shard costs 30; an emblem costs 150.
- Items are bought on spawn or while dead (`buy_items`).

**Fuel log** (`team-x.fuel` in a bundle): 13-byte header, then a u64 per turn; ≥ 100000 means the turn hit the cap. `bc::fuel_remaining()` can be read in-bot.

**Replay bundles** (zip): `replay.repl26a`, `team-{a,b}.stdout|.debug|.fuel`.

**Stdout logging pitfall.** All champions of a team share one stdout file and overwrite each other (NUL-filled). Log **one champion type per build**; `analysis/aud/mkaud.py` and `bin/mkdbg.py` do this.

**Decoded replay format** (`tools/decode.js`):
- `acts`: `[idx, kind, x, y, slot]` in turn order. Kinds:
  - 4 = move (to x, y); 5 = basic attack (target tile); 6 = cast (slot = ability index); 8 = end of turn at (x, y).
  - 9 = most likely the `set_priority` call (harmless).
  - 13 = shop; 11 / 12 / 18 = recall / tribute.
  - 3 = idle filler.
- `ev`: `[attacker_kind, attacker_idx, kind, target_kind, target_idx, delta]`. Kind 1 = champion, 2 = camp.
- Camp entries have no awake flag. Use "hp below max" as a proxy for a camp that is fighting.

## 5. Setting up the bench in a fresh container

1. **Install the CLI:** `pip install --break-system-packages cambc==3.0.4`, then `export CAMBC_NO_UPDATE_CHECK=1`.
2. **Toolchain.** The first `cambc build` needs `/root/.cache/cambc/{wasi-sdk-33, cmake-3.31.8-linux-x86_64, ninja-1.12.1-linux-x86_64}`.
   - It downloads them itself. If that is blocked, fetch them with curl `--cacert /root/.ccr/ca-bundle.crt` (see `history/HANDOFF_v13.md` §5.1).
   - Node 22 is needed for `tools/decode.js`.
3. **Workspace:**
   - If `ws/` doesn't exist: `cambc init --yes /home/claude/ws`.
   - Unzip this bundle into `/home/claude`. It restores `ws/bots/*/src`, `ws/maps` (246 maps), `ws/cambc.toml`, `tools/`, `bin/`, `analysis/`, `runs/res`, `runs/mapfeat`, `vis3/`, the raw ladder bundles (`m3/r3_*/_outer`, `m3/r4_*/_outer`), and `out/`.
4. **Build:** `cd /home/claude/ws && cambc build BOT --release`. Never build the same bot twice in parallel.
5. **Sanity check:** `python3 bin/gaunt.py v20ab v16 0` must match `runs/res/v20ab__v16.jsonl` on the `0*` maps (games are deterministic). If anything differs, the engine or toolchain version is wrong.

**Machine:** 2 CPUs. One game takes about 1.5–3 s. One gaunt run (bot vs opponent, 246 maps × 2 sides) takes about 12–15 minutes.

**The container can restart without warning** (it happened once). Background queues die, but files in `/home/claude` survive.
- gaunt writes a result file only when a whole run finishes. After a restart, delete `runs/tmp/<bot>_*` and re-queue the unfinished runs.

## 6. Tools (the ones that matter)

**Testing:**
- `bin/gaunt.py BOT OPP[,OPP] PREFIXES`: both sides on every map matching the prefixes.
  - Full set: `0,p_,n,g,h_,b` = 35 pool + 17 old pool + 20 inter + 64 generated + 60 held-out + 50 boss-generated maps.
  - Results are cached per bot name in `runs/res/BOT__OPP.jsonl`, so **a changed bot needs a new name**.
- `analysis/ce/queue.sh "BOT OPP SPEC" …` runs gaunt jobs in order. Use `nohup … > log &`.
- `analysis/ce/cmpres.py BASE CAND OPP,OPP…`: paired flips, sign test, deaths, tribute rate, gold, fuel, by map set. **This is the main verdict tool.**
- `bin/expsum.py`, `bin/paired2.py`: older paired summaries.
- **Standard protocol for a candidate:**
  - Screen: h2h vs parent + paired vs xa_top and v16.
  - Full: v16, o2x, o1x, dO2T, xa_top, xa_fb, v17g, starter-cpp, plus h2h vs the parent.
  - Then the ZIP check: rebuild from the ZIP as `<name>zip`, replay against v16 and o2x, require identical results.
- **Packaging:** zip `ws/bots/<bot>/src/*` as `src/<file>` with fixed timestamps. See `out/v20ab/` and the snippet in `analysis/v20/`.

**v20 switch generator:**
- `analysis/v20/mkv20.py NAME FLAG=VAL …` copies v19r2 and adds the v20 switches: F_RESETOK, F_SHIELDUF, F_RRESET, F_CAMPHIT, F_SPELLSTEP.
- All switches default to 0; with everything off the bot is identical to v19r2 (checked 70/70).
- New candidates on top of v20ab: copy `ws/bots/v20ab` and add a new `#define` switch.

**Audit of unused actions:**
- `analysis/aud/mkaud.py SRC NAME TYPE` builds a one-champion-type audit bot. At every turn's end it logs the branch, whether the champion moved, whether the attack/move/cast is still unused, what is in reach, and which abilities are ready with a target.
- `runaud.sh` runs the audit games; `audsum.py` and `auddeep.py` summarize them.
- Replay-side checks (both teams): `repwaste.py`, `abuse.py`, `resetwaste.py`, `resettgt.py`.
- `analysis/v20/mech.py TAG…`: per-switch mechanism metrics from kept replays.
- The raw audit logs (29 MB) are not in the bundle; regenerate them with `runaud.sh`.

**Replays and analysis:**
- `analysis/ce/dbgrun.sh BOT OPP OUTDIR MAP…` keeps full replay bundles. `analysis/ce/keepset.py DIR TAG` decodes them into `m3/TAG`.
- `analysis/ce/turns.py` reconstructs each champion's turns. Built on it: `cmpkeep.py`, `order.py`, `deathctx.py`, `skipped.py`.
- **Decoding a new ladder ZIP:** `WASM=/home/claude/vis3/v102.wasm MAPSIG=/home/claude/tools/mapsig_hn.txt python3 -I tools/prep.py r5_<i> <i>.zip`.
  - Then build a manifest like `analysis/manifest4.json` and run `analysis/ladder_rows.py`, `analysis/ladder_compare.py` and the scripts in `out/v17g_ladder/*.py`.
- **The decoded ladder JSON (7 GB) is not bundled.** Rebuild a set from its raw zips:

  ```
  cd /home/claude/m3/r4_1/_outer && zip -q /tmp/r4_1.zip *.zip && cd /home/claude && WASM=/home/claude/vis3/v102.wasm MAPSIG=/home/claude/tools/mapsig_hn.txt python3 -I tools/prep.py r4_1 /tmp/r4_1.zip
  ```

  Repeat for r4_1…8 and r3_1…8.
- **Unknown ladder map signatures:** `b7f468e6`, `c341f7bb`, `4357d029`, `e7eb756c`, `758c4bf9`.

**Shell pitfalls:**
- Never `pkill -f queue.sh` / `pkill -f 'cambc run'`: the pattern kills the calling shell (exit 144). Kill by PID.
- Foreground commands time out after 10 minutes. Wait for long jobs with `until grep -q DONE log; do sleep 20; done` in the background.

## 7. Open items / next experiments (ranked by evidence)

1. **Ship-or-not decision on v20ab** (Zeus).
   - If shipped, run the ladder study on the new replays.
   - Compare with v17g's: deaths 11.6 a game, hit-back 26%, 27.6 wasted resets, about 53 skipped hits a game.
2. **Elk-clear throughput** (biggest economy gap).
   - Diagnose first: why do champions engaged on an elk group skip 32% of rounds?
   - The audit tools can be extended for this.
3. **Marcella as a frontline fighter.** The opponent's Marcella deals 8.7k damage to champions a game; ours 1.6k. The opponent spends 8.2 resets a game on champions, we spend 2.1.
4. **Narrower versions of the rejected v20 ideas** (see §2), only with a clear new rationale.
5. **Fuel:** v20ab runs out about 0.4 more times a game than v19r2, mostly from the reset retarget's vision reads. A cheaper retarget is an option (needs a new name and a re-test).
6. **Lower priority:**
   - Side-B effect.
   - Carried gems lost at death (about 54 a game).
   - 00contest / monolith-only maps.
   - Champions idle next to a respawning group (58 turns a game).

## 8. Where everything is (in the bundle)

**Bots** (`ws/bots/<name>/src`):
- Current: `v20ab`.
- Baselines: `v19r2`, `v17g`, `v16`, `v15ds`, `v14best`.
- Other v20 builds: `v20base` (all switches off), `v20a`–`v20e`, `v20abe` (built, untested).
- Older: `v13`, `v14b`, `v18s`, `v19r`.
- Test opponents: `o1x`, `o2x`, `dO2T`, `dR`, `starter-cpp`.
- Proxies:
  - `xa_top`: the ladder opponent's 5-pick + F_FIGHTBACK=2 + F_HUNT=15.
  - `xa_fb`: F_FIGHTBACK=2.
- `dbgce`: v17g with decision-branch logging.

**Reports and ZIPs** (`out/`):
- `v20ab/`: report, ZIP, all v20 jsonl results, scripts.
- `audit_v19r2/`: audit of unused actions (`v19r2_waste_audit.md`) and scripts.
- `v19r2/`: report (with the ranged correction), ZIP, results.
- `v17g_ladder/`: ladder report, per-match CSV/JSON, fight data.
- `v17g/`, `v16/`: ZIPs.

**Docs (claude.ai):** v16-vs-top-team analysis at https://claude.ai/artifact/4MtcPKdmsaXZotE3FNApof (earlier v15 and patch/v16 reports exist too).

**Data:**
- Results: `runs/res/*.jsonl`.
- Map features: `runs/mapfeat/features.json`.
- Ladder manifests: `analysis/manifest3.json` (v16), `analysis/manifest4.json` (v17g).
