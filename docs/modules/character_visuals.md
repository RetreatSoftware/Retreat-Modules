# character_visuals (built)

Rules: `modules/retreat_module_character_visuals/include/modules/retreat_module_character_visuals/module.hpp`. Data: `CharacterVisualsConfig` (model, clips,
colors, thresholds, smoothing); the default is the engine's plain shape with its facing.
Commands: `assert.visuals_state|facing|color|hidden` (looks follow shared state, so nothing is commanded),
and for layered characters `visuals.freeze <player|me> <on|off>` (the pose holds for a picture),
`visuals.pose <player|me> <clip|off> [seconds]` (one clip alone at a time, a close-up of any clip),
`assert.visuals_clip <player|me> <base|arms|upper> <clip|nothing>`.

## Two kinds of model

- **Basic** (`model: CharacterModel`, the arena's fox): four clips (idle, walk, run, air), facing where
  the character moves, the dead hidden.
- **Layered** (`layered: LayeredModel`, the crawler's human, 2026-12-01): a skinned body whose clips come
  from a separate file (the engine's `AnimationSetup`) and play in three layers chosen each frame by the
  pure `Animator` (`src/layered`), from shared state only, the same on every machine:

| Layer (bone mask) | What plays | From |
|---|---|---|
| base (whole body) | idle; walk / jog / run / sprint by ground speed, the four directions of jog and run blended by the angle to the facing (walk and sprint forward only, other directions use jog and run); jump start, air, land; a dodge in four directions; death (held) | velocity, `CharacterGround`, `ShownActions::dodges`, `Health` |
| arms | the weapon's stance while alive and not dodging (bare hands: only for a few seconds after a punch or a hit) | `ShownActions::main_hand` |
| upper (spine and above) | the attack of the last attack's weapon at rate = clip length / attack time; a melee combo step (2026-12-08) plays its own clip (`WeaponClips::attacks`, step by `ShownActions::attack_step`, wrapping) with its part before `ClipInfo::hit_time` over the step's wind-up and the rest over its longest recovery (`combo_attack_action`; a chained step cuts it); block raise then hold; cast or buff; a hit flinch | `ShownActions::attacks`, `Guard`, `ShownActions::abilities`, a drop of `Health` |

**The hit reaction cancels everything else (the user's rule, 2026-12-09):** a drop of `Health` (alive)
plays the hit flinch on the upper body at once, cutting an attack, cast or buff there, and ends a dodge,
jump start or landing on the base; while the flinch plays nothing new starts on either layer (attack,
cast, buff, dodge, jump), and counts that rise meanwhile are passed over. The game holds the character
still and refuses every action for the same time (contract `HitStun`, given by `crawler_health` for its
`hit_stun_seconds`, which the game sets to the flinch clip's length). Test
`a_hit_cancels_a_dodge_and_nothing_starts_over_the_flinch`.

Rules: the character faces where its player looks (`LookAngles`), so it walks backwards and sideways.
Locomotion clips share one phase (the left foot touches down at phase 0 in every gait), so a crossfade
keeps the feet in step; playback rate = ground speed / the clip's authored speed. Every layer crossfades
over `crossfade_seconds`. The dead play the death clip instead of being hidden. `tint_players` off keeps
the model's own colors. Clip times are the module's own clock (the engine's `ClipPlayback::time`), the
frame time of the virtual clock, so a script's pictures are the same every run.

**Hits land at the clip's hit time (the user's rule, 2026-12-01, replacing "hits at the
command"):** `melee`, `ranged` and `abilities` keep each attack pending until the hit time the game
gives in the contract's `AttackTiming` (the clip's hit time scaled by its playback rate), so the
damage, the arrow or bolt and the ability's effect happen in the frame the animation shows them.
Rules: `retreat_gameplay_api/src/attack_timing`.

**Worn items (2026-12-08):** `CharacterVisualsConfig::item_looks` (game data: per item base a model,
an `AttachmentMount` (a socket joint, or skinned to the body's skeleton) and the body parts it
replaces) turns every player's contract `ShownEquipment` into the engine's `CharacterOutfit` each
frame (only when it differs; pure `outfit_for`, tested): weapons, shields and helmets ride their
socket, armor replaces the body part under it so the two never overlap. A base without a look is
not drawn. Empty `item_looks` draws no equipment.

Not built: turning smoothly (the body turns with the look at once), aiming the upper body up and down
with the look's pitch, a block impact (no shared count of blocked hits reaches other machines), animation level of detail.
