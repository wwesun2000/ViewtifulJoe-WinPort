# Viewtiful Joe: Revival (`GVFJ08`) — Rainbow-V Speedrunning & Challenge Mechanics Guide

> **Language**: English · [简体中文](SPEEDRUNNER_AND_CHALLENGE_GUIDE.zh-CN.md)  
> **Clean-Room References**: [Boss Strategy & Mechanics Guide](BOSS_STRATEGY_AND_MECHANICS_GUIDE.md) · [Stage FSM Header](../src/decompiled/vj_decomp_stage_fsm.hpp) · [VFX Economy Header](../src/decompiled/vj_decomp_vfx_economy.hpp)

This handbook details the exact deterministic grading formulas, VFX gauge drain economics, Slow-Zoom burst stacking, Dodge-Counter timing windows, and difficulty tier mechanics (`Sweet` through `Ultra V-Rated`) modeled in the Viewtiful Joe WinPort clean-room simulation layer.

## 1. Rainbow-V Clear Rank Formula (`StageFsm`)

Every campaign Episode (`Episode 1` through `Episode 7`, `kTotalEpisodes = 7`) evaluates three independent axes inside `evaluate_episode_clear()` using `StageClearMetrics` (`clear_time_seconds`, `damage_taken`, `v_points`, `continues_used`) and assigns grades from `D` (`0`) to `V` (`4`), culminating in `Rainbow-V` (`5`):

| Axis | Evaluator | `V` Rank Criterion | Speedrun & Challenge Optimization |
| :--- | :--- | :--- | :--- |
| **Time** | `evaluate_time_rank(clear_time_seconds, par_time_seconds)` | Clear strictly at or below Episode `par_time_seconds` | Chain `Mach Speed` movement across corridors, skip non-mandatory skirmishes, and finish bosses in 1 to 2 stun cycles |
| **Defense** | `evaluate_defense_rank(damage_taken, continues_used)` | Zero damage taken (`damage_taken == 0`) and zero continues (`continues_used == 0`) | Rely on `Slow` dodge-counters and never let the VFX gauge hit `0.0` (avoiding `Burnout` human-Joe vulnerability) |
| **Viewtiful (V-Points)** | `evaluate_v_points_rank(v_points, par_v_points)` | Reach or exceed Episode `par_v_points` through exponential Stylish chains | Group mooks before triggering `Slow` + `Zoom In` finishers to reach `Viewtiful` rank multipliers |
| **Rainbow-V** | `StageClearEvaluation::overall_rank` | Achieve **`V` Rank on all three axes simultaneously** | Grants maximum `bonus_v_points_awarded` toward V-Watch Shop progression |

### Episode Campaign Structure & Film Gates
- Each Episode holds up to `5` scenes (`kMaxScenesPerEpisode = 5`), transitioning across `EpisodeIntro -> ActiveScene -> FilmGateTransition -> BossEncounter -> EpisodeResult -> InterEpisodeShop`.
- Crossing a Film Gate (`trigger_film_gate()` / `complete_film_gate_transition()`) acts as a deterministic scene checkpoint; speedrunners preserve full VFX gauge prior to entering the gate so the boss room opens with an immediate `Slow` + `Zoom In` opener.

## 2. VFX Gauge Economy, Burnout & Stylish Multipliers (`VjDecompVfxEconomy`)

The clean-room VFX economy (`VfxEconConfig`) governs gauge depletion (`max_gauge = 100.0`), stacked power penalties, `Burnout` recovery, and exponential Stylish payouts:

| Parameter | Default Value | Mechanical Effect |
| :--- | :--- | :--- |
| **Slow Drain (`L` button)** | `14.0` units/sec | Primary defensive and projectile-deflection tool |
| **Mach Speed Drain (`R` button)** | `12.0` units/sec | Fastest sustained traversal and flame-ignition DPS |
| **Zoom In Drain (`Z` button)** | `10.0` units/sec | Lowest standalone drain; amplifies melee knockback and spin kicks |
| **Combo Stack Penalty** | `1.25x` (`combo_stack_penalty`) | Applied whenever `2` or more VFX powers stack simultaneously (e.g., `Slow` + `Zoom In` drains `(14 + 10) * 1.25 = 30.0` units/sec) |
| **Normal Recharge** | `18.0` units/sec | Active whenever all VFX powers are released while Henshin is active |
| **Burnout Penalty** | `11.0` units/sec until `50` percent (`0.50`) | Hitting `0.0` forces demorph to human Joe (`henshin_active = false`); re-Henshin locks until gauge reaches `50.0` |
| **V-Film Pickup** | `+25.0` units (`v_film_refill_amount`) | Immediately refills gauge and clears `Burnout` once the `50.0` recovery threshold is met |

### Stylish Combo Payout Ladder (`cash_out_combo`)
- Hits registered via `register_combo_hit(base_v_points, vfx_enhanced)` build the chain rank across `None -> Good -> Cool -> Awesome -> Viewtiful`.
- Always trigger `Zoom In` + `Slow` on the final blow of a grouped enemy wave so every staggered target feeds into the same `VfxEconStylishRank::Viewtiful` multiplier before `cash_out_combo()` settles `total_v_points`.

## 3. Slow-Zoom Damage Stacking & Dodge-Counter Windows

### Slow + Zoom In Burst Stacking
1. **Stun Opener**: Use bare `Slow` (`14.0` units/sec) during an enemy or boss telegraph to dodge or deflect projectiles (Charles III stalactites, Hulk Davidson rockets, Gran Bruce sea mines).
2. **Burst Window**: Only engage `Zoom In` (`Z`) alongside `Slow` (`L`) once the target enters `Vulnerable`, `Stunned`, or `CockpitExposed`. Because stacked drain jumps to `30.0` units/sec, release both buttons at roughly `15.0` gauge remaining to avoid `Burnout`.
3. **Red Hot One Hundred / Mach Speed Finisher**: Against Fire Leo's `5` flame rings (`ArmorProtected`), alternate `Mach Speed` rapid strikes and `Slow` perfect dodges to peel all rings before committing `Slow` + `Zoom In`.

### Dodge-Counter Timing Discipline
- **High vs. Low Skull Prompts**: On `Sweet`, `Kids`, `Adult`, and `V-Rated`, incoming strikes display high (duck/down) or low (jump/up) skull indicators. Holding `Slow` expands the reaction frame budget without penalizing your `Defense` rank.
- **Zero-Frame Counter Follow-Up**: Dodging an attack places the attacker into a brief dizzy state. Immediately tap `Zoom In` and launch an uppercut or Red Hot Kick to trigger a screen-wide shockwave and lock adjacent enemies into the same Stylish combo chain.

## 4. Revival `Sweet Mode` vs. `Ultra V-Rated` Comparison

The Japanese Revival disc (`GVFJ08`) introduces `Sweet Mode` alongside the full difficulty ladder unlocked via `g_sys+0x00D4` (`kDifficultyFlagVRated = 0x01`, `kDifficultyFlagUltraVRated = 0x02`):

| Dimension | `Sweet` (`GVFJ08` Revival) | `Kids` / `Adult` | `V-Rated` (`0x01`) | `Ultra V-Rated` (`0x02`) |
| :--- | :--- | :--- | :--- | :--- |
| **Unlock Requirement** | Available immediately on `GVFJ08` | Default campaign tiers | Clear `Adult` (`g_sys+0x00D4` bit `0x01`) | Clear `V-Rated` (`g_sys+0x00D4` bit `0x02`) |
| **Skull Dodge Prompts** | Enabled (`skull_hint_shown = true`) | Enabled | Enabled (tighter telegraph) | **Disabled (`skull_hint_shown = false`)** — read animations and audio cues directly |
| **Incoming Heart Damage** | Mitigated (`0.50x` scale + shield charges) | Standard baseline | Elevated boss/mook damage | Severe damage; single mistakes threaten `Defense` rank |
| **VFX Gauge Economy** | Faster recharge (`1.60x`) & reduced drain (`0.70x`) | Baseline `VfxEconConfig` | Baseline drain; tighter stun windows | Strict gauge discipline; `Burnout` is frequently lethal |
| **Speedrun Category Notes** | Fastest Any-percent learning route; forgiving `Burnout` safety net | Standard `Adult` Rainbow-V benchmark | Introduces Skull traps in bonus crates | Ultimate mastery test; requires memorized boss startup frames |

## 5. High-Efficiency Speedrun Route Checkpoints

1. **V-Watch Shop Priority**: Purchase `Sliding` and `Air Joe` early for mobility skips, followed by `VFX Turbo Charger` and `Red Hot One Hundred` to maximize single-cycle boss clears.
2. **Boss Cycle Compression**: Memorize each boss's vulnerability trigger from [BOSS_STRATEGY_AND_MECHANICS_GUIDE.md](BOSS_STRATEGY_AND_MECHANICS_GUIDE.md) so Episode 6 (Magnificent Five gauntlet) clears without taking damage or waiting on secondary attack loops.
3. **Zero-Burnout Discipline**: Treat `20.0` VFX gauge as your hard floor outside of guaranteed kill shots; collecting a single `V-Film` (`+25.0`) mid-combo sustains an entire boss phase without dropping Henshin.
