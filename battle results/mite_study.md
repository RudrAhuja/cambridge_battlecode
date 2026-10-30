# Mite vs our v8: what mite does and what we can take

## The games

- **Games:** 17 unique games, one per map; 3 of the 20 zips were duplicates.
- **Sides:** in every game we are team A and mite is team B. Our items prove the bot was v8: jungle-health emblems and Ren power-focus first.
- **Result:** mite won 16–1. We only won swirl, 1012–932.
- **Speed:** mite reached 1000 by rounds 360–690 on 15 maps. Contest went to round 1611 and stampede to round 614.

Our bot and mite played the same games, so every number below compares like with like.

## 1. The headline numbers (per game, average of 17)

| | v8 (us) | mite |
|---|---|---|
| Gems captured | 629 | 1009 |
| Camps captured before round 200 | 6.4 | 9.1 |
| Gold earned by r200 / r400 (team) | 1021 / 1992 | 1534 / 3255 |
| Camp damage taken per captured gem | 22.2 | 7.2 |
| Camp damage taken per 100 dealt (r<100 → r400+) | 25 → 32 | 15 → 5 |
| Damage per champion-round spent hitting camps (r<100 → r400+) | 71 → 111 | 82 → 255 |
| Single-elk kill time (rounds) | 63 | 22 |
| EE kill time (rounds) | 84 | 38 |
| Champion deaths | 6.9 | 1.8 |
| Time dead | 12.2% | 3.6% |
| C&I pair deaths (each kills 2 champions for 60 rounds) | 2.1 | 0.35 |
| Damage dealt to champions | 3058 | 7338 |
| Median tribute bag | 36 | 44 |

**Hitting time does not explain the gap.**
- Both teams have about the same number of champions hitting camps each round: 1.3 vs 1.6 early, then 0.9 vs 0.9.
- Mite simply deals more per hit and takes far less back.
- They are already 60% ahead on gold by round 200. That lead compounds through items into the fights and the late-game farm.

## 2. What mite does

### A. Item build: every emblem grows the main stat

Emblem completion order, read from the item counts in all 17 games. Every mite champion follows it:

**Jungle (main stat) → Durability (main stat) → Bruiser health → Power (main stat), repeated forever.**

- **Main stat:**
  - Strength for Varg, Issac, Ryth and Ren (except lanes and pilgrimage, where Ren uses focus).
  - Focus for Stellar, Cassi, Prism and Tavi.
- **Contest:** **Treasure (main stat)** comes first instead of jungle, because contest is a gold map.
- **Correction to the old handoff:** bruiser comes third, not first.
- **Timing:** the jungle emblem lands very early, at rounds 18–130.

What we buy instead:
- Power first, then **jungle-health**. Ryth and Cassi buy bruiser/durability health.
- Our health emblems add no damage. That shows up in late damage per basic attack:

| Champion | v8 | mite |
|---|---|---|
| Varg | 117 | 395 |
| Issac | 120 | 180 |
| Ryth | 92 | 157 |

- Our champions actually have **more** max health (Ryth 1962 vs 1509 at round 350).
- So mite wins on damage and damage reduction, not on health.

### B. Casters stand off at range 4 and only cast

Monsters reach 3 tiles; Stellar's and Prism's spells reach 4.

**Example: expanse, rounds 487–505.**
- Mite's Stellar stands at exactly distance 4 from the EEGG pack.
- She casts slot 0 (800 damage), then slot 1 (an area spell, 800 to each target). Then she **waits 6 rounds doing nothing** until the cooldown ends.
- She took **zero damage** while killing two elks alone.
- She soloed that 120-gem pack in 91, 43, 33 and 18 rounds over the game. We needed 3.5 champions and 93–218 rounds.

| Caster | Damage dealt from 4+ tiles (v8 / mite) | Camp damage taken per 100 dealt (v8 / mite) | Near-camp rounds spent waiting at distance 4 (v8 / mite) |
|---|---|---|---|
| Stellar | 3% / **39%** | 12.9 / **3.8** | 1% / **17%** |
| Prism | – / 60% | – / 0 | – / 22% |

- Mite's Stellar still basic-attacks from distance 3 (14% of near-camp rounds; ours 30%).
- The habit starts at round 0. Before round 100 her camp damage taken was 1.6 per 100 dealt; ours was 10.8.

### C. Area spells aimed at clusters

- Stellar slot 1, Prism slot 1 and Ryth slot 0 all have radius 1, measured as the distance from the target tile to each camp hit.
- Mite aims between camps: Prism hits more camps at distance 1 than at the centre.

| Spell | v8 camps/cast | mite camps/cast | v8 dmg/cast | mite dmg/cast |
|---|---|---|---|---|
| Stellar slot 1 | 1.41 | 1.78 | 280 | 554 |
| Ryth slot 0 | 1.28 (1.51 when it hits) | 1.29 (1.84 when it hits) | 150 | 261 |
| Prism slot 1 | – | 2.38 (3.16 when it hits) | – | 336 |

Our `farm_camps` casts on the lowest-health camp **inside basic-attack range**, at that camp's own tile. That wastes the area spell, and it makes Stellar walk into monster range to cast.

### D. Draft per map

Champions are not exclusive between teams; both sides had Varg, Stellar and C&I on ambush. So the draft is free to tune.

| Maps | Mite's draft |
|---|---|
| Most maps (13 of 17) | Varg first, then Stellar, C&I, then Ryth and/or Tavi or Ren |
| Expanse, packs (4-champion maps) | Ren, Stellar, C&I |
| Collision, fragment (4-champion maps) | Varg, Ryth or Stellar, C&I |
| Contest, stampede | Prism, Stellar, C&I, Ryth, Tavi — all ranged or area spells |

Our Varg is our last pick. He gets the least gold (342 at round 400 vs mite's Varg at 876) and lands 15 hitting rounds per game before round 100, against mite's 27.

### E. Contest: they never touch the monoliths

- Mite farmed only the gold clusters, with a treasure emblem (126 gold per OOO).
- Their whole team **idled around the two central altars** (29.5% of their time). They locked the altars at rounds 175 and 201.
- We spent rounds 226–670 (444 rounds) killing the first monolith. We killed monoliths 5 times. **Every 200-gem carrier died on the way to the centre.**
- Mite tributed our gems: we captured 1000, banked 0, and lost 1000 on death.
- Mite was also ahead on gold at round 1500: 12.2k vs 3.8k. So even a 0–0 game loses on the tiebreak.

### F. Stampede: the big pack from range, early

- Mite killed the 6-elk + 6-gem pack (360 gems) at rounds 54–125, 223–267, 341–406 and 477–569. The damage came mostly from Stellar, Prism and Ryth.
- We never captured it, and never started on it before round 245.

### G. Fights: they win even when outnumbered

- 56% of mite's damage to champions is dealt while it is locally outnumbered (attackers vs defenders within 5). They are just stronger: items, gold and focus.
- **C&I is our weak spot.** 36 pair-deaths, which is 72 of our 117 champion deaths.
  - 33 of the 36 were killed by champions.
  - The victim was Cassi 17 times and Issac 19 times.
  - In 13 of them the two halves were more than 8 tiles apart.
- Many of our deaths happen walking or recalling, from 70%+ health, to 1–3 attackers inside 8 rounds.

### H. Smaller habits

- **They hit respawned camps sooner:** a wolf 10.5 rounds after respawn vs our 17; EO 2.2 vs 20. They wait at the camp ("idle" 10.8% vs 1.6%).
- **More recalls started on a capture tile:** 13 per game vs 9.
- **Bigger, fewer bags:** median 44 vs 36.
- **Altar locks:** both teams buy and place them, and they almost never block a tribute. This is not a difference.
- **Map halves:** neither team invades more. Mite took 8% of its gems in our half; we took 13% in theirs.

## 3. What to take, in order

Each change is its own feature, so we test them one at a time in the gauntlet.

1. **Item build** (`buy_items`): jungle(main) → durability(main) → bruiser-health → power(main) forever. Treasure first when `gold_mode_` (contest). Ren uses strength unless the map is lanes or pilgrimage, or just test both.
   - Cheapest change; it affects every game.
2. **Caster standoff** (`farm_camps`), for Stellar, Prism and Cassi:
   - Pick a tile within spell range 4 of the target and **more than 3 from every awake monster**. Cast from it.
   - While spells are on cooldown, basic-attack from 3 only if some ally is closer to every monster that could hit us. Otherwise wait at 4.
   - mkv40 feature S was a start on this.
3. **Area aiming** (Stellar slot 1, Prism slot 1, Ryth slot 0): choose the target tile that covers the most live camps within radius 1. Break ties by lowest total health. mkv60 feature A has a draft.
4. **Draft per map:**
   - Varg first on the 6-champion maps.
   - Caster team (Prism, Stellar, C&I, Ryth, Tavi) on contest and stampede.
   - Test each map on its own, because our gauntlet opponents are not mite.
5. **Stampede:** with casters plus standoff, go for the big pack from round ~50.
6. **Contest:**
   - Don't open a monolith while enemies are within ~8 of the central altars, or while we cannot escort the carrier.
   - Farm the gold clusters with treasure, and hold the altars ourselves.
7. **C&I safety:** treat the pair as one unit.
   - Retreat on the *weaker* half's health.
   - Keep the halves within ~4 tiles when enemies are visible.
   - Add ~1.3× caution to the fight threshold when either half is in the fight, because a loss costs two champions.
8. **Respawn camping:** wait next to camps that respawn soon. We already have `WAIT_FOR_RESPAWN`, but our delays are still higher.

## 4. Caveats

- This is one opponent, 17 games, all against v8. Mite's numbers are partly a reflection of v8's weaknesses.
- Positions are start-of-round snapshots. Damage is charged to the actor of the step it happened in.
- Spell radius and range were inferred from where damage landed, not read from the API.
- The gauntlet has no mite-like opponent. Before trusting a gain, build one with mkv80-style flags: mite items + standoff + area aiming + mite draft.

---

# Part 2: v9 vs mite (2026-10-19, 17 games, all maps; 3 of 20 zips were duplicates)

**Result:** v9 won 3–14 (ambush, collision, expanse); v8 won 1–16. Mite has changed its draft: Ren now replaces Tavi on most 6-champion maps, and on contest and stampede.

| Per game | v8 | v9 | mite (vs v9) |
|---|---|---|---|
| Camp damage taken per captured gem | 22.2 | **14.4** | 7.8 |
| Gems lost on death | 88 | **36** | 24 |
| Champion deaths | 6.9 | 7.6 | 1.8 |
| Hit back when hit by a champion | 16% | 15% | 35% |
| Ran when hit by a champion | 50% | 52% | 30% |

## Fights are still the gap, and now the reason is clear

- **Mite strikes first, from range.**
  - It started 101 of 131 fights.
  - In the first 3 rounds of a fight it dealt 59.8k damage to our 17.9k.
  - 63% of its damage on us came from 4+ tiles away, measured at the start of the round. Stellar's casts alone are 32%.
- **It spends its spells on champions, not camps.** These are casts made while an enemy champion was within 7:

  | Caster | mite on champions / on camps | v9 on champions / on camps |
  |---|---|---|
  | Stellar | 56% / 24% | 37% / 56% |
  | Prism | 60% / 36% | 15% / 85% |
  | Ryth | 58% / 11% | 41% / 16% |

  Hits on champions per game: mite's Stellar area spell 4.1, ours 1.2; Cassi 3.1 vs 1.2.
- **Our spells are ready but unused.** About 76% of our casters' spell slots were ready at fight start (mite 81%). But `try_interrupt_or_combat` decides to flee *before* casting whenever its strength estimate says we're losing, and against mite that's almost always.
- **Outnumbering doesn't help.** We usually outnumber them locally at fight start (2.57 vs 2.02 within 7 tiles; we had more champions in 68 of 131 fights), and still lose.
- **Our deaths are bursts.** 82% go from 80%+ health to dead within 8 rounds. In 53%, no enemy is within 4 tiles at the moment of death. 64 of 130 are C&I.

## Stampede (0–1080)

- Mite hits the 360-gem pack from round 42. Our team arrives around round 130, after farming gold clusters on the top edge first.
- While the pack is alive, mite keeps 40% of its champion-time within 4 tiles of it; v9 15%, v8 6%.
- **The vulture play.** In the third pack life (rounds 364–404) we did 85% of the damage (14.8k of 17.4k), but only 3 of our 6 champions were there.
  - Mite's whole team waited about 5–8 tiles south.
  - When the pack died they killed our Cassi (590 burst) and Stellar.
  - Four of them captured together (90 gems each), then all recalled.
- They also hit the respawned pack 1 round after it came back, waiting next to it.

## Swirl (496–1027)

- Both teams fight only over the 4–5 central groups: the two 4-wolf camps and the two central EOOO.
- Neither team ever took the big outer packs: 2× 4-elk + 2-gem (192 gems each), 2× EEGG (120), 2× EEG (96), 2× EEOO (72). Mite only went outside once we were dead.
- The score was 408–444 at round 450. Then our champions fed in 2–3 at a time and got wiped: 2 alive at 450, 0 at 500, 1 at 600. Mite farmed freely from then on.

## Contest (0–400 at round 2000)

- With `F_CONTEST` we opened the monoliths late: rounds 1194–1503 and 1672–1805. Both 200-gem carriers died near the altars, and mite tributed those gems.
- **Gold:** mite earned 22.4k lifetime gold, we earned 3.2k. Our altar guards stood idle instead of farming the gold clusters, so even 0–0 would lose the tiebreak.

## v10 candidates (each one to be A/B-tested)

1. **Spells first:** if an enemy champion is inside a ready damage spell's range, cast it (area spells aimed at their cluster) *before* deciding to flee.
2. **Hold spells:** with an enemy champion visible within ~6, don't spend damage spells on camps unless they finish a kill.
3. **Burst in the fight estimate:** add ready spell damage to the strength estimate, and focus our casts on the lowest-health enemy.
4. **Big packs (stampede):**
   - The whole team goes to the pack from the start.
   - Don't kill the last monster while enemies wait nearby and our team isn't assembled.
   - Capture together when contested.
   - Wait next to the pack for its respawn.
5. **Contest:** everyone farms gold clusters (treasure). Guard only on alarm. Open a monolith only when the enemy's casters are dead or far away.
6. **Swirl-type maps:** send standoff casters to the outer elk packs when the centre is contested; regroup instead of trickling back in one at a time.

---

# Part 3: v10 vs mite (2026-10-19, 17 games, all maps; 3 of 20 zips were duplicates)

**Result:** v10 won 2–15 (ambush, expanse). The rows and expanse games are byte-identical to the v9 set: no fights happen on those maps, so v10's changes never trigger, and mite's bot is unchanged.

| Per game vs mite | v8 | v9 | v10 |
|---|---|---|---|
| Our champion deaths | 6.9 | 7.6 | **8.9** |
| Mite champion deaths | 1.8 | 1.8 | 1.5 |
| Our time dead | 12.2% | 13.9% | 16.7% |
| Fights started by us (lost / won) | 46 (14 / 6) | 30 (7 / 7) | **53 (21 / 5)** |
| Fights started by mite (lost / won) | 80 (28 / 8) | 101 (29 / 9) | 80 (37 / 10) |

- **`F_SPELLFIRST` backfired on the ladder.** Locally it beat v9 22–12. Against mite it started fights we then lost.
- **Example, collision round 38:** our Ren, alone in the middle at 640 health, fired a spell at mite's Issac. Mite's Ryth, Cassi and Varg answered within 3 rounds. Ryth chased Ren down with melee hits. Our Issac, 3 tiles away, walked off.

## 1. Mite is not a faster farmer: it farms at full speed and cuts ours

| Gems captured | v10 alone (vs idle bot) | mite vs v10 | v10 vs mite |
|---|---|---|---|
| By round 200 | 334 | 335 | 219 |
| By round 300 | 548 | 556 | 344 |
| Gold by r200 / r400 | 1437 / 3312 | 1511 / 3360 | 964 / 1758 |

On the contested maps, mite halves our farming by round 300:

| Map | v10 alone (r300) | v10 vs mite (r300) | mite (r300) |
|---|---|---|---|
| fragment | 524 | 176 | 546 |
| eight | 694 | 276 | 490 |
| packs | 688 | 308 | 756 |
| corners | 844 | 386 | 660 |
| collision | 548 | 256 | 462 |
| pilgrimage | 416 | 204 | 492 |
| rushbait | 490 | 278 | 562 |
| elkring | 720 | 432 | 648 |
| interlock | 530 | 336 | 690 |

Unopposed we would out-farm mite on corners.

## 2. How: mite owns the centre

- **Corners:** mite captured all 4 central camps around the central altar before round 300 (2 elk, 2 wolf; 15 captures, 428 gems), including the two on our side of the middle. Its Varg, Stellar, Cassi, Ryth and Ren sit there from round 35 and tribute at the central altar.
- **Fragment:** both 58-gem elk+wolf camps went to mite 8 times, and to us 0 times, including ours, twice after we had done most of the damage.
- **Eight:** mite took the middle 4-wolf camp and everything on its side; we kept only our two corner camps.
- **Presence and grouping, rounds 0–300:**
  - Mite spends 23% of its champion-time in the middle; we spend 14% (23% when we play alone).
  - Mite has 1.8–1.9 allies within 5 tiles of each champion; we have 1.35–1.5.

## 3. Our casters waste the early game, and our gold goes to the wrong champions

- **Cassi, rounds 0–300:** idle 21% and dead 14%; mite's Cassi is idle 6% and dead 4%. The standoff rule (`F_STANDOFF=3`) makes her wait out cooldowns next to single elks, though her spell is weak early.
- **Stellar on corners:** she idled next to our corner elk for 125 rounds while the centre fight went on.
- **Captures with 2+ champions present:**
  - Mite spreads them: Cassi takes 46%, Issac 39%, Stellar 33%, Varg 31%, Ren 28%.
  - Ours go to Ren (68%) and Cassi gets 15%, because v8's rule S hands the reward to whoever already carries more gems.
- **Gold by round 400:**

  | | Cassi | Stellar |
  |---|---|---|
  | Ours | 116 | 271 |
  | Mite's | 600 | 871 |

## 4. Late game: one-spell kills

- **66 of our deaths** in the v10 set came within one round from above 50% health. In 58 of them a single enemy spell did it: Stellar 41, Cassi 15.
- **56 of the 66 came after round 350.** Victims were usually at their *base* maximum health (Cassi 700, Stellar/Tavi 750, Ryth 1200), meaning no health items.
- **These are a symptom of the gold gap,** not a positioning error. Both teams' casters keep 5–8 tiles from the nearest enemy.

## 5. Contest and stampede

- **Contest (0–200 at round 2000):**
  - We were **dead 38% of the game** and farming 4%. Our altar guards walked into mite's team camped in the middle and died one at a time.
  - Mite earned 19.5k lifetime gold to our 2.7k.
  - We still opened the monoliths, at rounds 1129 and 1341, and both carriers died.
- **Stampede (0–1008):**
  - We now reach the pack in time and do about a third of its damage.
  - Mite still captured all 3 pack lives with 4–5 champions on the tiles. Our C&I died at round 60.

## v11 plan (each change on its own switch; ladder data is the judge, because local tests rewarded spells-first)

1. **Spells-first only when it can't backfire:** a target is killable or channelling, or the local fight is favourable (health × damage ≥ 1.0). No lone pokes.
2. **Spread the gold:** when two allies stand on a reward, the *poorer* one (gold + item value) keeps it, instead of the one carrying more gems.
3. **Cassi out of standoff:** she farms normally behind Issac.
4. **Centre control and grouping:** no lone trips to the middle. Middle camps get a bonus when 2+ allies are near, and a penalty when going alone.
5. **Contest:** no static guards; everyone farms the gold clusters; monoliths only when the enemy has banked more than us.
6. **Varg-first draft:** re-test with the current logic. Varg is the centre brawler in every mite game.

---

# Part 4: v10 vs the #3 team, "R3" (2026-10-19, 17 games, all maps; 3 of 20 zips were duplicates)

**Result:** R3 won 16–1 (we won expanse). Swirl ended 36–1016 and eight 116–1020.

| Per game | v10 | R3 |
|---|---|---|
| Champion deaths | **10.3** | 1.8 |
| Time dead | 20% | 4% |
| Gems captured | 525 | 1062 |
| Gold by r200 / r400 | 884 / 1517 | 1501 / 3472 |
| Fights won (draws 93) | 10 | 70 |
| Champion damage dealt | 4804 | 9888 |

## R3's setup

- **Draft:** Stellar, C&I and Tavi on every map. Ren and/or Varg join on 5–6 champion maps; Varg replaces Tavi on expanse.
- **Items:** a different build from mite's:
  - Damage dealers: **power first**. Stellar finishes a power-focus emblem between round 29 and 143.
  - Then **durability (health)**, then **monster** (+10% damage to camps), then power repeated.
  - Tavi: **treasure first**, then durability, monster, power. Tavi can shop in the field.
  - Cassi: bruiser health first.
  - Almost no jungle.
- **Gold carry:** Issac had 991 gold by round 400. Mite's carry is Stellar.

## Same pattern as mite: normal farming, and they suppress ours

- **R3 farms 546 gems by round 300.** That's our pace with no opponent (548) and mite's pace (556). Against R3 we get 305.
- **R3 starts more fights** than us (103 vs 70). Its single champions out-damage our groups:

  | Ours vs theirs | Our damage | Their damage |
  |---|---|---|
  | 2 vs 1 | 9.4k | 23.7k |
  | 3 vs 1 | 6.4k | 11.8k |
  | 4 vs 1 | 0.9k | 4.2k |

- **Inside our own attack range**, our champions hit back 31% of the time and walk away 37%. R3 hits back 56%.
- **Pokes go unanswered.** Example, packs rounds 75–82: R3's Tavi (590 health, carrying 48 gems) took our Ren from 398 to 36 health next to 3 more of our champions. They kept hitting camps.
- **Spell damage on champions per game, R3 vs ours:**

  | Source | R3 | v10 |
  |---|---|---|
  | Stellar | 3343 | 1776 |
  | Tavi | **2048** | – |
  | Cassi | 1061 | 511 |
  | Varg attacks | 1004 | small |

  More casters, and more gold behind every spell: about 300 per Stellar cast on champions vs our 216, and 355 per Tavi cast.
- **Single-round kills:** 57 of our deaths came within one round from above 50% health; killers were Stellar 21, Tavi 17.
- **Where we die:** 75% of our deaths are in our own half (70% vs mite). R3 spends 10–14% of its time in our half; mite about 2%.
- **Swirl:** the middle camps are only 5–7 tiles from our spawn. R3's 5 champions held the area 4–9 tiles from our spawn while ours came out one or two at a time. We had nobody alive at rounds 50–75.
- **Contest (0–1000 at round 1144):**
  - R3 farmed gold, then killed monoliths itself: 5 kills from round 549. The first took 176 rounds, the later ones only 26–45. It banked all of them.
  - We were dead 40% of the game (48 deaths) and earned 1.2k gold to R3's 9.6k.
- **Capture timing:** R3 leaves the camp tile on the turn the reward lands 84% of the time; we manage 52%.

# What both top teams share (and what to build)

1. **They don't out-farm us; they suppress us.** Both farm at our unopposed pace and cut ours by 40–45% by round 300.
2. **Fights decide everything, and spells decide fights.**
   - Their casters are richer.
   - They land spells on champions whenever they can.
   - They fight back when hit, while ours walk away under fire.
3. **They arrive together.** Cohesion: mite 1.8–1.9 allies within 5 tiles, R3 1.6, us 1.35–1.4. Our champions reach contested ground one at a time: after a respawn, a recall, or a capture somewhere else.
4. **Late game, their casters one-shot ours.** Our late-game champions are often at base health, with no health items.
5. **Contest is a disaster for us either way:** about 40% dead time against both teams.

**v11 changes, in order of safety** (local tests can't judge fights against stronger teams, so the ladder decides):

1. **Contest:** no altar guards and no lone trips to the middle. Farm gold on our side. Open a monolith only with the whole team alive and no enemy seen near it recently.
2. **Arrive together:**
   - Don't enter the middle or a contested camp alone; wait on our side until a teammate is within ~5.
   - After respawning, if enemies were seen near our spawn in the last ~20 rounds, wait on the spawn tiles (they heal) until 2+ teammates are ready.
3. **Spells-first only when backed:** our champions within 5 must be at least theirs, or the target is killable or channelling. No lone pokes.
4. **Leave the capture tile on the turn the reward lands.**
5. **Draft / item experiments for later ladder sets:**
   - Tavi instead of Ryth (R3's second-biggest damage source, and a field shopper).
   - Power-first for Stellar (R3).
   - Varg first (mite).
