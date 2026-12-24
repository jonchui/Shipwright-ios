# Cheats verification (Dec 23, iPhone Air simulator build)

- Table tests: `scripts/test-diorama.sh` -> 312 checks, 0 failures.
- Simulator app rebuilt from `feature/diorama` @ 339a82e (`scripts/build-sim.sh`), launched on iPhone Air (iOS 26.5) with the remote console on port 28765.
- Diorama hands: `hands_try.py cd` -> 0 failures (fingertip collects a rupee, pinch lifts Link, all six drops safe).
- Cheats menu: Enhancements > Cheats opens in the simulator (sim-screen-cheats.png).
- Infinite Health, end to end through the real checkbox (click Health):
  control (cheat off), Link dropped in the fire at entrance 0x165: health 224 -> 207.
  with Health ticked: health 224 -> 224 over 8 s in the fire.
- All 22 Cheats-menu CVars read/write as gCheats.<Name> (InfiniteMoney, InfiniteAmmo, ... DropsDontDie).
- Note: setting a cheat CVar through the remote console (`cvar gCheats.X 1`) after boot does NOT register
  the cheat's frame hook; the Cheats menu checkbox and the config at boot do. Use the menu.
- cheat_boot_test.py: same Infinite Health check with the cheat set in shipofharkinian.json before launch.
