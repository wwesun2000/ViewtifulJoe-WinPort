# Viewtiful Joe: Revival (`GVFJ08`) — Playable Heroes Comparison (`Joe`, `Silvia`, `Alastor`, `Captain Blue`)

> **Language**: English · [简体中文](PLAYABLE_HEROES_COMPARISON.zh-CN.md)  
> **Clean-Room References**: [Hero Variants Header](../src/decompiled/vj_decomp_hero_variants.hpp) · [Trilingual Glossary Reference](GLOSSARY_TRILINGUAL_REFERENCE.md)

This reference compares all four playable heroes modeled in `vj::decompiled::VjDecompHeroVariants` (`HeroVarId`), detailing unlock prerequisites, exclusive secondary VFX powers, combat multipliers, `GVFJ08` Revival `Sweet Mode` modifiers, and V-Watch Shop moveset differences.

## 1. Roster Unlock Prerequisites & Exclusive VFX Overview

Character unlock bits are checked deterministically via `VjDecompHeroVariants::is_hero_unlocked(hero, g_sys_unlock_flags)` (`g_sys+0x00D4`):

| Hero (`HeroVarId`) | Canonical Names (`en_US` / `zh_CN` / `ja_JP`) | Unlock Requirement (`HeroVarUnlockRequirement`) | Secondary VFX (`HeroVarSecondaryVfx`) | Signature Special & Archetype |
| :--- | :--- | :--- | :--- | :--- |
| **Viewtiful Joe** | Viewtiful Joe / 红侠乔 / ビューティフル ジョー | `DefaultUnlocked` (available from Episode 1) | `MachSpeed` (afterimage flurry + fire ignition) | Balanced all-rounder; full classic V-Watch kit |
| **Silvia** | Silvia / 希尔维娅 / シルヴィア | `ClearAdult` (clear campaign on `Adult`) | **`Replay`** (`replay_echo_hits = 3`, 3x hit echo) | Glass-cannon burst specialist (`incoming_damage_mult = 2.00x` on vanilla rules) |
| **Alastor** | Alastor / 魔剑阿拉斯托尔 / アラストル | `ClearVRated` (clear campaign on `V-Rated`) | `MachSpeed` | `has_vortex_and_air_dive = true` — Devil sword vortex, aerial dive, and high-mobility rushdown |
| **Captain Blue** | Captain Blue / 蓝队长 / キャプテン・ブルー | `ClearUltraVRated` (clear campaign on `Ultra V-Rated`) | `MachSpeed` | `has_lightning_boost = true` — Extended lightning attack reach + hovering aerial control |

## 2. Combat Multipliers & VFX Economy Comparison (`HeroVarProfile`)

| Attribute | Viewtiful Joe | Silvia | Alastor | Captain Blue |
| :--- | :--- | :--- | :--- | :--- |
| **Base Melee Output (`melee_damage_mult`)** | `1.00x` baseline | Scales via `Replay` 3x echo bursts | Elevated sword combo cadence (`Vortex` multi-hit) | Extended-reach lightning melee & projectile arcs |
| **Incoming Damage (`incoming_damage_mult`)** | `1.00x` standard | **`2.00x` glass-cannon** (double heart damage without `Sweet Mode`) | `1.00x` standard | `1.00x` standard |
| **Attack Reach (`attack_range_mult`)** | `1.00x` close-quarters | Pom-pom & ranged Desperado blasts | Wide sword arcs + diving plunge | Boosted lightning reach (`has_lightning_boost`) |
| **Secondary VFX Utility** | `Mach Speed` ignites turbines, peels Fire Leo rings, accelerates traversal | **`Replay`** repeats every connected strike `3` times (`replay_echo_triggered = true`), shredding stunned bosses | `Mach Speed` + `Vortex` air-dive chains keep aerial pressure nonstop | `Mach Speed` + hover lets Captain Blue stay above ground hazards |
| **Optimal Playstyle** | Safe Rainbow-V consistency across every Episode | High-risk, ultra-fast stunned-boss melts | Relentless aerial combo strings and fast stage clears | Long-range boss control and hazard-free positioning |

## 3. Exclusive Ability Deep-Dive

### 3.1 Viewtiful Joe — `Mach Speed`
- Joe is the baseline hero for every VFX puzzle (`Mach Speed` turbines, `Slow` heavy presses, `Zoom In` spotlights) and unlocks every standard V-Watch Shop ability (`Sliding`, `Air Joe`, `Red Hot One Hundred`, `Viewtiful Forever`, `Ukemi`, `Shocking Pink`, `Voomerang`).

### 3.2 Silvia — `Replay` (`3x` Hit Echo)
- Replaces `Mach Speed` with **`Replay`** (`HeroVarSecondaryVfx::Replay`). When `secondary_vfx_active` is held during a hit, `evaluate_combat_exchange()` applies `replay_echo_hits = 3` (`replay_echo_triggered = true`), multiplying single-strike damage and Stylish V-Point generation.
- **Risk Management**: Because Silvia takes `2.00x` incoming damage under standard rules, players rely on `Slow` dodge-counters, `Ukemi` air recovery, and `Life Up` upgrades to protect `Defense` rank.

### 3.3 Alastor — `Vortex` & Aerial Dive
- Retains `Mach Speed` while adding signature sword skills (`has_vortex_and_air_dive = true`).
- `Vortex` spins through clustered enemies with continuous hitboxes, and aerial dive attacks convert double-jump height directly into guard-breaking slam starters.

### 3.4 Captain Blue — `Lightning` Boost & Hover
- Reward for clearing `Ultra V-Rated` (`ClearUltraVRated`), granting `has_lightning_boost = true` for expanded melee/shockwave range and sustained aerial hovering.
- Hover mobility simplifies platforming skips and keeps Captain Blue cleanly out of ground-sweep hitboxes (such as Hulk Davidson's axe sweep and Gran Bruce's dash).

## 4. `GVFJ08` Revival `Sweet Mode` Interaction (`HeroVarSweetModeState`)

On the Japanese Revival release (`GVFJ08`), enabling `Sweet Mode` (`configure_sweet_mode(true, true, 3)`) applies uniform survivability modifiers across any selected hero:
- **Shield Absorption**: Starts with `3` shield charges (`shield_charges_remaining = 3`) that completely absorb incoming hits (`sweet_shield_absorbed = true`).
- **Halved Heart Damage**: Once shields are spent, incoming heart damage scales by `0.50x` (`heart_damage_scale = 0.50f`), neutralizing Silvia's `2.00x` glass-cannon vulnerability back to an effective `1.00x` baseline.
- **Generous VFX Economy**: Boosts recharge by `1.60x` (`vfx_recharge_boost = 1.60f`) and reduces drain by `0.70x` (`vfx_drain_reduction = 0.70f`), allowing extended `Replay` or `Mach Speed` strings with minimal `Burnout` risk.

## 5. V-Watch Shop Moveset Differences

- **Shared Core Upgrades**: All four heroes benefit from `Life Up`, `VFX Turbo Charger`, `Take 2`, `Ukemi`, `Sliding`, and `Viewtiful Forever`.
- **Signature Adjustments**:
  - **Joe**: Full `Red Hot One Hundred`, `Voomerang`, and `Shocking Pink` kit.
  - **Silvia**: Uses Desperado pistol/pom-pom variations paired with `Replay` bursts instead of `Mach Speed` ignition.
  - **Alastor**: Integrates `Vortex` and Air Raid sword cancels into `Air Joe` and `Red Hot One Hundred` windows.
  - **Captain Blue**: Leverages `Lightning` shockwaves and hover cancels to chain multi-target `Zoom In` finishers from mid-range.
