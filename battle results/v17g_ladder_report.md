# v17g ladder review: 40 matches against one top team

v17g lost 38 of 40 matches (2 wins, no draws). The biggest recurring cause in this set is **combat**, not the early gold economy. We lose fights even when we bring more champions, more health and more items. Our champions answer enemy fire about half as often as the opponent's do (26% vs 56% of rounds under fire). The gold-first theory explains only part of the gap, and the opponent's economy itself partly comes from killing us.

Data: `v17g_ladder_matches.csv` / `.json` (one row per match). `v16_ladder_matches_recomputed.*` is the earlier v16 study, recomputed with the same script. `fights_v17g.json` / `fights_v16.json` hold every champion-vs-champion fight. All numbers are measured unless marked **Hypothesis**.

## 1. Validation (measured)

- **Count and version:** 40 replays, all game version v1_0_2. Each decodes with the v1_0_2 visualiser and is refused by v1_0_1 and v1_0_0. Match IDs are all distinct.
- **Pairing:** 20 map layouts (by camp-layout signature), each played once as A and once as B. Our side comes from which team's logs (`team-a.*` / `team-b.*`) each bundle holds.
- **Maps:**
  - 15 layouts are pool maps from the v16 study.
  - 5 layouts are not in any local map file (signatures `b7f468e6`, `c341f7bb`, `4357d029`, `e7eb756c`, `758c4bf9`). These are new or changed ladder maps, labelled by signature.
  - Five v16-study maps are absent: 00rows, 00rushbait-v2, 00split, 00stampede, 00swirl.
- **Our draft:** v17g's in all 40 games (Heart, Vendetta, Vesper, Ryth, Marcella; first 3 or 4 on smaller maps).
- **Opponent identity:** replays carry no team names, so one team is inferred from the draft fingerprint.
  - 3-pick (Marcella, Vendetta, Tavi) and 4-pick (Heart, Vesper, Marcella, Ryth) drafts are identical to the v16 study's opponent.
  - Its 5-pick draft changed from Heart, Vesper, Marcella, Ryth, Vendetta to **Vesper, Ryth, Vendetta, Tavi, Marcella** (Heart replaced by Tavi).
  - **Hypothesis:** same team, adapted draft.

## 2. Results and the v16 comparison (measured)

| | v16 study (40) | v17g study (40) | v16, 15 shared maps (30) | v17g, 15 shared maps (30) |
|---|---|---|---|---|
| wins | 1 | 2 | 0 | 1 |
| tributed / 100 rounds (us vs them) | 40.4 vs 97.0 | 41.1 vs 97.6 | 40.9 vs 99.2 | 41.6 vs 92.7 |
| gold gained per game (us vs them) | 3,462 vs 10,205 | 3,620 vs 6,886 | 3,256 vs 9,849 | 4,180 vs 7,869 |
| our share of gold | 25% | 33% | 25% | 34% |
| gold at r100 (behind in) | 234 vs 416 (33) | 223 vs 308 (26) | 242 vs 412 (25) | 263 vs 336 (19) |
| gold at r200 (behind in) | 530 vs 960 (34) | 474 vs 760 (32) | 499 vs 961 (27) | 542 vs 837 (24) |
| gold at r300 (behind in) | 857 vs 1,597 (35) | 726 vs 1,272 (36) | 848 vs 1,604 (27) | 824 vs 1,392 (27) |
| tributed at r100 / r200 / r300 | 18/22, 53/62, 97/114 | 18/20, 47/70, 86/122 | 20/25, 56/65, 104/122 | 19/21, 45/65, 85/117 |
| gold-only clusters cleared per game | 5.3 vs 27.7 | 6.4 vs 13.5 | 4.2 vs 24.8 | 7.8 vs 17.2 |
| gold-only cleared by r300 | 1.2 vs 9.1 | 2.4 vs 5.5 | | |
| median first emblem (champions that bought one) | r288 vs r192 | r319 vs r209 | r265 vs r195 | r280 vs r199 |
| champion-games with no emblem all game | 20 of 178 | 28 of 182 | | |
| deaths per game (us vs them) | 10.5 vs 2.4 | 11.6 vs 4.1 | 10.9 vs 2.1 | 11.4 vs 3.7 |
| fuel-capped turns per game | 6.5 | 7.7 | 7.1 | 7.4 |

**Did F_GOLDFIRST narrow the gap?**

- **Partly, and mostly on paper.** Our gold-only clears doubled by r300 (1.2 → 2.4), and our share of gold rose from 25% to 33%.
- **Our own early gold did not rise:** 383 → 329 by r150 and 857 → 726 by r300 (all 40 games). First emblems did not come earlier (median r288 → r319).
- **Most of the share gain is the opponent earning less.** Their gold fell from 10,205 to 6,886 a game, which coincides with their dropping Heart, their top gold-cluster farmer in the v16 study (10.8 clears a game).
- **Comparability is limited:** different opponent 5-pick draft, 5 different maps. Treat this as directional only.

## 3. Recurring causes (measured, both studies)

### 3a. Combat: we lose fights we should win (largest effect)

| fights (gap of 5+ rounds ends a fight) | v16 study | v17g study |
|---|---|---|
| fights per game | 69 | 69 |
| kills in fights (us vs them) | 71 vs 382 | 114 vs 426 |
| we initiated: kills | 43 vs 151 | 43 vs 130 |
| they initiated: kills | 28 vs 231 | 71 vs 296 |
| decisive fights where **we had more champions nearby**: kills | 34 vs 161 | 55 vs 176 |
| equal numbers, **our items ≥ theirs**: kills | 6 vs 29 | 21 vs 47 |
| **before r300**, our items ≥ theirs: kills | 15 vs 30 | 13 vs 46 |

- **Early fights are lost before any item gap exists.** In v17g's fights before r300 where our items were equal or better, we also had more champions (2.3 vs 1.9) and more health (2,176 vs 1,783), and still lost 13 kills to 46. Economy does not explain this.
- **Under fire we rarely fight back.** Rounds where one of our champions takes enemy champion damage: 177 a game for us, 95 for them.
  - Our champion damages a champion that round 26% of the time; theirs 56% (v16 study: 31% vs 45%).
  - Otherwise we **walk 50%** of the time (them 20%), no action 22% (them 23%, which includes stuns), and hit a camp 1%.
- **Free hits while adjacent:** walking without attacking while next to the champion hitting us happens 981 times in 40 games (24.5 a game; opponent 3.4).
  - These happen mostly at health under 70% (802 of 981) and mostly with fewer than 10 gems carried (780).
  - **Hypothesis:** these are failed escapes. Walking away from an adjacent melee champion of equal speed does not gain distance (only 24% of such walks increased the distance).
- **Damage dealt to champions, per game:** we deal 12.5k, they deal 29k.
  - Their Marcella alone deals 8.7k (45 basic hits a game, 136 per hit); ours deals 1.6k (11 hits).
  - Their Vendetta hits for 220 per hit, ours for 105. Item strength explains part of this.
- **Kills feed their economy.** Our 10.5 champion deaths a game hand them about 1,000+ gold a game in kill and assist gold (base kill gold 100 per kill).
- **Gems carried when we die:** 54 a game in the v17g study (them 38), about 13% of what we tribute.
- **Wins and close games follow kills, not gold.**
  - Win `83c33bbf` (00fragment, A): our gold at r200 was 886 vs 270, and they died 27 times to our 4.
  - Win `51f217eb` (`758c4bf9`, A): we died 0 times to their 6.
  - Across 40 games, our share of deaths correlates with our final gem share at r = −0.56. Gold share at r200 correlates at +0.50. Gold share at game end correlates at +0.81, but that is partly an effect of winning fights.

### 3b. Elk clearing efficiency (measured, both studies)

- **They clear more than twice as many elk-class groups** (2,760 health typical): 16.8 vs 7.8 a game.
- **They do it with fewer champions and more damage:** median 2 champions vs our 3; team damage 189 a round vs 109; first hit → clear 18 vs 26 rounds.
- **Not a per-champion damage problem early.** Before r300 our damage per hitting round is similar to theirs (Vendetta 86 vs 109, Ryth 86 vs 82, Vesper 64 vs 63). After r300 theirs is 1.5–2× ours (items).
- **Our team hits in 68% of engagement rounds** (them 78%).
- **Hypothesis:** retreats, kiting and walking between targets during elk fights cost us rounds. This is not proven.

### 3c. Economy (measured)

- **We still trail gold** at r100 in 26 of 40 games and at r300 in 36 of 40.
- **Gold is no more concentrated in one champion than theirs:** top champion's share by r400 is 0.43 vs 0.42.
- **Our team simply earns less:** 1,019 vs 1,794 gold by r400. Some of the difference is kill gold (3a) and elk throughput (3b), not gold clusters alone.
- **Tribute:** 19.5 trips a game at 22 gems vs their 29 trips at 31 gems.

### 3d. Other patterns

- **Side B is worse for everyone (measured).** On the ladder our deaths are 14.2 a game as B vs 9.1 as A; both wins came as A. The same holds in local self-play for *every* bot pairing on the pool maps: the B side dies about 3–4 more times a game, whichever bot plays it. **Hypothesis:** a structural engine/map effect (e.g. turn order), not a v17g bug; not a priority to fix.
- **Monolith-only maps (measured).** 00contest was 0–1,000 in both games for the third ladder study in a row; monolith and golem clears are 0.23 vs 0.72 a game.
- **Draft (measured).** Both teams draft four or five of the same champions. The difference is use: their Marcella is a frontline damage dealer; ours deals one fifth of the champion damage.
- **Fuel (measured).** 7.7 capped turns a game, flat across wins and losses; not a cause.

## 4. Challenges to our current assumptions

1. **"Gold-first is the main lever."** Not supported. F_GOLDFIRST raised our gold-cluster clears, but our early gold total and emblem timing did not improve on the ladder. We lose fights before item gaps exist.
2. **"Deaths are downstream of the item gap."** Contradicted for early fights: we lose with equal or better items, more champions and more health.
3. **"Self-play gains will transfer."** Our local opponents share v17g's fight logic, so self-play cannot reveal a fight-execution weakness that both sides have. F_GOLDFIRST's +41 paired wins did not show up as an early-economy gain on the ladder.
4. **"F_PACKDEFER or other farming changes are next."** The evidence ranks combat ahead of farming coordination, which already failed locally (v18s).

## 5. Prioritized next experiments

| # | experiment | evidence | expected effect | risk / cost |
|---|---|---|---|---|
| 1 | **Commit-or-escape in fights.** When an enemy champion that is hitting us can keep reaching us (adjacent melee, or ranged within its range and we are not faster), attack the best target in reach (lowest effective health, already focused by allies) instead of walking. Disengage earlier, at higher health, only when the escape actually gains distance. | 26% vs 56% hit-back; 24.5 adjacent free-hit walks a game; early fights lost 13–46 with more numbers, health and items | fewer deaths, fewer free kills and kill gold to the opponent, fewer carried gems lost | medium cost. A broad "always stand and fight" (F_FIGHTBACK) tested worse long ago, so the rule must be narrow. Self-play may understate the gain. |
| 2 | **Diagnose elk-fight downtime, then fix it.** First measure why our champions on an elk group skip 32% of rounds (walking, kiting, retreats, standoff), then target the largest cause. | 109 vs 189 team damage a round; 26 vs 18 rounds per clear; 7.8 vs 16.8 clears a game | faster clears, more gems and gold, earlier items | low cost for the diagnosis; the fix is unknown until then |
| 3 | **Marcella's fight role.** Use her stun immunity and enhanced (stunning) attack to front fights instead of farming through them. | their Marcella 8.7k champion damage a game vs ours 1.6k | better fight trades | medium; overlaps #1, so test after it |

Not recommended now:

- **More gold-farming changes:** F_SPREAD was rejected locally, and the ladder shows gold is not the first-order problem.
- **Side-specific rules:** the effect looks structural.
- **Contest-map rules:** one layout.

How to test #1:

- One switch on v17g, against frozen v17g and v16 on all 196 maps, both sides.
- Plus a proxy whose fight rule is unchanged.
- Metrics: deaths, kill ratio in fights, hit-back share under fire, gems carried at death, tributed per 100 rounds, wins.
- Because self-play shares our fight logic, judge it first on the fight metrics, then confirm on the ladder.

## Files

- **Data:**
  - `v17g_ladder_matches.csv` / `.json` — one row per match. Columns: map signature, side, both drafts, result, tributed gems, rounds, gold gained, gold-only / single-elk / 2+-elk pack / golem / monolith clears, each champion's first-emblem round, deaths, gems carried at death, fuel-capped turns, gold and tributed gems at r100 / r200 / r300.
  - `v16_ladder_matches_recomputed.*` — the same for the v16 study.
  - `compare.json` — the comparison table above.
  - `fights_*.json` — one record per fight.
- **Scripts:**
  - `ladder_rows.py`, `ladder_compare.py`, `fights.py`
  - `fightmicro.py`, `underfire.py`, `walkdir.py`, `adjwalk.py` (combat)
  - `elkanat.py`, `campdps.py` (elk clearing and camp damage)
  - Decoding: `WASM=vis3/v102.wasm MAPSIG=<hash name list> python3 -I tools/prep.py r4_<i> <i>.zip`
- **Definitions:**
  - Gold gained counts every increase in a champion's gold.
  - Clears credit the team that dealt the killing blow on a group's last camp.
  - A fight is champion-vs-champion damage with no gap longer than 4 rounds.
  - Numbers and items in a fight are measured within 8 tiles of the first victim at its start.
