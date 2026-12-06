# Viewtiful Joe: Revival (`GVFJ08`) — Six Majin Boss Mechanics & Clean-Room Simulation Reference

> **Language**: English · [简体中文](BOSS_STRATEGY_AND_MECHANICS_GUIDE.zh-CN.md)  
> **Clean-Room Source References**: [Act 1 Boss AI Header](../src/decompiled/vj_decomp_boss_ai_act1.hpp) · [Act 2 Boss AI Header](../src/decompiled/vj_decomp_boss_ai_act2.hpp) · [Trilingual Glossary Reference](GLOSSARY_TRILINGUAL_REFERENCE.md)

This guide documents the combat phases, VFX counter windows, difficulty scaling, and Rainbow-V clear rank criteria for all six major bosses modeled in the Viewtiful Joe WinPort clean-room simulation layer (`vj::decompiled::VjBossAiAct1Model` and `vj::decompiled::VjBossAiAct2Model`).

## 1. VFX Power Multipliers & Difficulty Scaling

All encounter models step deterministically at `60 Hz` using player VFX inputs (`Slow` via GameCube `L` button, `Mach Speed` via `R` button, and `Zoom In` via `Z` button):

| Mechanic / Parameter | Clean-Room Model Behavior | Tactical Impact |
| :--- | :--- | :--- |
| **Slow (`L` button)** | Slows enemy projectiles, stalactites, rockets, and sea mines; enables `counter_strike` deflection windows | Primary stun opener against Act 1 bosses and Fire Leo's lunge patterns |
| **Mach Speed (`R` button)** | Accelerates hit cadence and ignites flame/afterimage multi-hits | Peels Fire Leo's 5-ring flame armor and punishes exposed stunned bosses |
| **Zoom In (`Z` button)** | Tightens camera FOV and stacks with `Slow` inside `compute_vfx_damage_multiplier()` | Maximizes burst damage during `Vulnerable`, `Stunned`, or `CockpitExposed` phases |
| **Difficulty Aggression (`Sweet` .. `Ultra V-Rated`)** | Controlled by `BossAct1Difficulty` / `BossAct2Difficulty` (`Sweet`, `Kids`, `Adult`, `VRated`, `UltraVRated`) | Higher tiers shorten telegraph frames; `Ultra V-Rated` disables skull warning prompts (`skull_hint_shown = false`) |

## 2. Act 1 Boss Encounters (`VjBossAiAct1Model`)

Modeled in [vj_decomp_boss_ai_act1.hpp](../src/decompiled/vj_decomp_boss_ai_act1.hpp) with six deterministic states (`Idle`, `Telegraph`, `Attack`, `Vulnerable`, `Stunned`, `Defeated`):

### 2.1 Charles III (Episode 2 — Bat Gentleman)
- **Signature Moves**: `CharlesBatDive` (aerial swoop across the arena) and `CharlesCeilingHang` (drops stalactites from the rafters).
- **Counter Window**: Trigger `Slow` when Charles III hangs upside-down and begins dropping stalactites (`is_slow_counter_vulnerable`), then strike a falling stalactite or dodge-counter his dive to force `Stunned`.
- **Optimal Punish**: Combine `Slow` + `Zoom In` during the stunned recovery window to clear an entire health bar rapidly.

### 2.2 Hulk Davidson (Episode 3 — Flaming Rhino)
- **Signature Moves**: `HulkAxeSweep`, `HulkWallCharge`, and `HulkRocketBarrage`.
- **Counter Window**: Bait `HulkWallCharge` so he slams into the arena boundary for a `Stunned` opening, or activate `Slow` during `HulkRocketBarrage` to deflect incoming missiles back into him (`counter_strike = true`).
- **Optimal Punish**: Avoid trading during `HulkAxeSweep`; punish immediately after rocket reflection or wall-impact stun with `Slow` + `Zoom In` Red Hot combos.

### 2.3 Gran Bruce (Episode 3 / 4 — Deep-Sea Shark)
- **Signature Moves**: `BruceUnderwaterDash` and `BruceSeaMineDrop`.
- **Counter Window**: When Gran Bruce deploys floating sea mines (`BruceSeaMineDrop`), activate `Slow` and launch a mine back into his jaws (`counter_strike = true`) to cancel his dash and open a `Stunned` window.
- **Optimal Punish**: Stay mobile above his bite arc during `BruceUnderwaterDash`, then unload `Slow` + `Zoom In` bursts as soon as the mine shockwave staggers him.

## 3. Act 2 Multi-Phase Boss Encounters (`VjBossAiAct2Model`)

Modeled in [vj_decomp_boss_ai_act2.hpp](../src/decompiled/vj_decomp_boss_ai_act2.hpp) with phase-aware armor, clone, and cockpit shields (`Idle`, `Telegraph`, `Attack`, `ArmorProtected`, `CockpitExposed`, `Stunned`, `Defeated`):

### 3.1 Another Joe (Episode 4 — Shadow Rival)
- **Key Mechanics**: Summons up to `4` shadow clones (`kBossAct2CloneSlotCount = 4`) where exactly one slot holds `real_clone_slot`, and initiates `Six Cannon` lock-on (`six_cannon_locked = true`).
- **Counter Strategy**: Track the authentic rival (`is_real_clone_slot(target_clone_slot)`) before committing attacks; striking decoys wastes VFX gauge. Use `Slow` to dodge `Six Cannon` salvos and land a direct punish on the real slot.

### 3.2 Fire Leo (Episode 5 — Magma Beast)
- **Key Mechanics**: Protected by `5` orbiting flame armor rings (`kBossAct2FireLeoMaxRings = 5`, `ArmorProtected` phase) and periodic `Magma Burst` eruptions (`magma_burst_active = true`).
- **Counter Strategy**: Direct hits against active flame rings deal heavily mitigated damage. Use `Mach Speed` or `Slow` perfect dodges (`perfect_dodge = true`) to peel all `5` flame rings until `flame_rings_remaining == 0`, forcing `Stunned` for full-multiplier `Slow` + `Zoom In` punishes.

### 3.3 King Blue (Episode 7 — Thunder Sovereign)
- **Key Mechanics**: Multi-stage encounter (`encounter_stage` transitions from Phase `1` to Phase `2`), guarded by a homing lightning barrier (`lightning_barrier_up = true`) and a breakable cockpit shield (`cockpit_shield_hp`).
- **Counter Strategy**: Time `Slow` evasions through the lightning barrier and shatter `cockpit_shield_hp` to trigger `CockpitExposed` (`cockpit_vulnerable = true`). Save VFX gauge for maximum `Slow` + `Zoom In` damage while the cockpit is exposed.

## 4. Rainbow-V Clear Rank Thresholds

Stage clear grading (`D` / `C` / `B` / `A` / `V` / `Rainbow-V`) evaluates three independent axes across every Episode (`1` through `7`):

| Evaluation Axis | Target for `V` Rank | Practical Optimization Tip |
| :--- | :--- | :--- |
| **Viewtiful (V-Points)** | Chain multi-enemy `Slow` + `Zoom In` finishers to build high combo multipliers | Never break chains on small mooks; group enemies before finishing |
| **Defense (Damage Taken)** | Zero damage (or minimal hits on lower tiers) across all chapters | Use `Slow` dodge-counters (`perfect_dodge`) and avoid VFX `Burnout` |
| **Time (Clear Speed)** | Beat the Episode par time without stalling between encounters | Use `Mach Speed` for traversal and stun-lock bosses in one or two cycles |
| **Rainbow-V** | Achieve **`V` Rank in all three categories** (Viewtiful + Defense + Time) | Unlocks maximum V-Points bonus for V-Watch Shop upgrades |
