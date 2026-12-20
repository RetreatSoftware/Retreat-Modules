# first_person_camera (built 2026-12-11)

Rules: `modules/retreat_module_first_person_camera/include/modules/retreat_module_first_person_camera/module.hpp`. Numbers: `FirstPersonConfig::default()` in
`src/config` (`forward` 0.12 m, `fov_degrees` 80). Commands: `first_person.follow <camera> [player]`,
`first_person.stop <camera>`, `assert.first_person_eyes <camera>`.

The camera sits at the followed player's eyes (`CharacterSize::eye_height` above the drawn feet, `forward` ahead
on the ground) and looks along its `LookAngles`, every frame. While it does, the player has the contract's
`SeenFromEyes`, and `character_visuals` hides `CharacterVisualsConfig::eye_view` (the head, what is worn on the
head's socket) on this machine only.

**Who drives a camera** (contract `CameraDriver`, 2026-12-11): every camera module's follow command sets itself as
the camera's driver and places only cameras it drives, so `shoulder.follow` on a first-person camera takes it over
(and back) without a stop. A game can keep both modules: one for play, one for review pictures.
