# Reporting a problem

Use the [issue tracker](https://github.com/gangouskhan/GHWoR-PS5/issues) for the PS5 port. Give the PS5 port version, what you expected, what happened, and the steps that reproduce it. If you're updating from an older build, include the previous version.

- **Guitars** — After Disc Setup, press Triangle at the controls prompt. If stuck, hold Options on the DualSense for two seconds. Review and attach `/data/ghwor/logs/guitar-registration.log` to the issue. For a failure on a later launch, also include `guitar-reconnect.log`. Give the firmware, exact guitar, mode, connection, USB port and last successful check. Describe any differences between registration and gameplay. Omit unrelated logs.
- **Disc Setup** — Include the game title, region, any on-screen message and the relevant lines from `/data/ghwor/logs/boot.log`.
- **Song timing** — Include the difficulty, controller, graphics preset, whether it happens on replay, and the `[PS5 pacing]`, `[PS5 FSR1]`, `[PS5 frames]` and `[frames]` lines from your most recent game log.

Remove names, user IDs, filenames and network details before posting excerpts. Keep your ISOs, executables, saves, generated game code and game assets private.

## Building and testing

[BUILDING.md](https://github.com/gangouskhan/GHWoR-PS5/blob/main/BUILDING.md) covers the source layout and tests. Include a small test with synthetic data for importer, input or timing changes when possible. Please describe any hardware tests separately from host tests.

## License and credit

Preserve the copyright notices, [additional terms](ADDITIONAL-TERMS.md) and [attribution](NOTICES.md). The [original contributors](AUTHORS.md) created GHWoR: Ultimate Edition. Submit PS5-specific changes here and see the [upstream contribution guide](https://github.com/ElGuslml/GHWoR-Ultimate-Edition/blob/main/CONTRIBUTING.md) for changes to the original project.
