<p align="center"><img src="app/icon.svg" width="124" alt="GHWoR PS5 guitar icon"></p>

# Guitar Hero: Warriors of Rock — Ultimate Edition for PS5

An unofficial native PS5 homebrew port of [Gustavo Garcia and the GHWoR team's Ultimate Edition 2.2.0](https://github.com/ElGuslml/GHWoR-Ultimate-Edition). Play offline with a DualSense or compatible guitar. Import optional Xbox 360 discs into Quickplay+ and keep progress separate for each local PS5 user.

**[Download v1.1.0 for PS5](https://github.com/gangouskhan/GHWoR-PS5/releases/download/v1.1.0/GHWoR-PS5-v1.1.0-native.zip)** · [Release notes](https://github.com/gangouskhan/GHWoR-PS5/releases/tag/v1.1.0) · [Installation guide](docs/console.md) · [Troubleshooting](docs/console.md#storage-and-troubleshooting)

## Guitar Setup RC2 needs PS5 testers

**Guitar support requires testing on a PS5.** RC2 adds the **CRKD Gibson Les Paul Blueberry Burst Pro (multi-platform)**. We also welcome logs for the PlayStation RIFFMASTER, Gibson SG (including the 20th Anniversary edition), Kramer and wired Xbox 360 Xplorer. Stable v1.1.0 remains available above.

[Download the RC2 native ZIP](https://github.com/gangouskhan/GHWoR-PS5/releases/download/v1.1.1-rc2/GHWoR-PS5-v1.1.1-rc2-native.zip) · [Release notes](https://github.com/gangouskhan/GHWoR-PS5/releases/tag/v1.1.1-rc2) · [Full registration guide](https://github.com/gangouskhan/GHWoR-PS5/blob/v1.1.1-rc2/README.md#register-a-guitar)

If you already have the game, replace only the `PPSA98683` app folder in its current location. Keep `/data/ghwor/` intact. Launch **Guitar Setup RC2** from the game tile.

**Multi-platform Les Paul** — Set the slider to **P3** and use **dial 1**. Connect a wired USB data cable first. RC2 recognizes this mode as **Guitar Hero P3** (`12ba:0100`). RC1 skips this USB ID. To test the paired 2.4 GHz receiver, save the wired log first and repeat with only the receiver connected.

After Disc Setup and the profile screen, press **Triangle** at **Connect a guitar** or **Confirm your guitar**. Follow the prompts. At **Review controls** on the Les Paul, tap **Start** and **Select** separately and note what changes for Pause and Star button. Press **Cross** on the DualSense to save. The earlier Fret Test cannot create a registration log.

### Share your guitar log on GitHub

1. Complete registration and try a song in **Quickplay+**. If setup stalls, **hold Options on the DualSense for two seconds** to finish the report and keep your previous settings.
2. Close the game and use your PS5 file manager to copy `/data/ghwor/logs/guitar-registration.log` to your computer. If the problem appears when you reopen the game, also copy `/data/ghwor/logs/guitar-reconnect.log` from that launch.
3. Review the files for personal information. Open a matching issue or [create a GitHub issue](https://github.com/gangouskhan/GHWoR-PS5/issues/new). Drag the log into the comment box and wait for the upload to finish. If GitHub rejects the extension, rename the copy to `guitar-registration.txt`.
4. Include **v1.1.1-rc2**, PS5 firmware, exact guitar model, mode (for example P3, dial 1), cable or receiver, and front or rear USB port. Say which checks passed, how the guitar played in a song and whether it reconnected. For a failed check, say what you pressed and what the screen showed. Submit the issue or comment.

Only the guitar logs are needed. Nothing is uploaded automatically. Keep your full boot and game logs, saves, ISOs and game files private.

## Stable release

**New in v1.1.0** — Import 189 song entries from Guitar Hero II, Guitar Hero III and Aerosmith, plus 321 character looks from eight games. [How to select imported characters](#how-to-select-imported-characters)

> [!IMPORTANT]
> You need a PS5 homebrew setup that launches directory-style native apps and your own compatible Xbox 360 **Warriors of Rock** ISO. Choose the **native ZIP** under Releases. GitHub's source archives contain the port code. The player package includes the recompiled code and runtime. It contains no disc images, original game executable, music, charts or installed game assets.

## Install and play

Extract the native ZIP. Copy the **`PPSA98683`** folder from `data/homebrew/` to **one** of these locations. Keep `eboot.bin` directly inside `PPSA98683`.

| App storage | App folder on PS5 | Data folder on PS5 |
| --- | --- | --- |
| Internal storage | `/data/homebrew/PPSA98683/` | `/data/ghwor/` |
| M.2 SSD | `/mnt/ext1/homebrew/PPSA98683/` | `/data/ghwor/` |

1. On a first install, copy `data/ghwor` into `/data/` **even if the app is on M.2**. Leave an existing `/data/ghwor/` in place.
2. Put your **Warriors of Rock** ISO directly in `/data/ghwor/isos/`. Use an uncompressed, single-file Xbox 360 image. Optional discs can go in the same folder.
3. Refresh the homebrew list and launch the **Guitar Hero: Warriors of Rock** tile. Let Disc Setup finish. Leave enough space for the ISOs, about 6 GiB for the base installation, and extra space for imported songs.
4. Choose **Quickplay+** to browse imported songs, or start **Quest** to play the Warriors of Rock campaign.

**Updating the app?** Close the app and replace only `PPSA98683` in its current location. Keep `/data/ghwor/` intact. That folder holds the installation, shared songs, settings, shader cache and local saves. Switch PS5 users and restart the app to change the save owner. These saves are managed by the app and do not sync to PS Plus.

## Song and character imports

**Updating from v1.0.0?** Replace only the app folder. Keep `/data/ghwor/` intact. Put any optional ISO you removed back in `/data/ghwor/isos/` if you want its characters. Disc Setup checks songs and characters separately. It can add the cast without reinstalling your tracklist or resetting scores. You can do this one disc at a time.

On first install, put your **Warriors of Rock** Xbox 360 ISO in the same directory. You can add optional discs now or later. Finish transferring the files with the app closed, then launch the tile. The PS5 converts the files locally. It never deletes an ISO.

| Optional Xbox 360 disc | Songs | Character looks |
| --- | ---: | ---: |
| Guitar Hero II | 74 | Unsupported |
| Guitar Hero III: Legends of Rock | 73 | 75 |
| Guitar Hero: Aerosmith | 42 | 154 |
| Guitar Hero World Tour | 86 | 9 |
| Guitar Hero: Metallica | 49 | 16 |
| Guitar Hero Smash Hits | 48 | 1 |
| Guitar Hero: Van Halen | 47 | 8 |
| Guitar Hero 5 | 85 | 21 |
| Band Hero | 65 | 37 |

**Find the songs** in **Quickplay+**. Sort by **Source** and use the yellow **Jump** prompt (Triangle on DualSense) to switch games. Imported songs are available immediately. Keep earning stars and setting high scores as usual. Quest and existing rewards are unchanged. Duplicate song IDs can reduce the number of new entries.

### How to select imported characters

**Imported characters do not appear when you first create a profile.** The initial **Choose a rocker** screen shows only the 20 starting rockers. If you already have a profile, go straight to step 2.

1. Pick any starting rocker and finish creating your profile.
2. Open **Quickplay+** and select your player card in the lobby.
3. Select **Change Rocker**, then choose the game, rocker and outfit.
4. Select **Accept** to confirm.

The Rocker Creator also groups imported looks by game. Each outfit counts as one look.

### Import details and storage

**Guitar Hero II, Guitar Hero III and Aerosmith** provide guitar and bass or rhythm charts across the four difficulties. They add no playable drum or vocal charts. The app generates stage cues and estimates the difficulty bars. GH II requires the matching retail Xbox 360 disc layout and uses one arrangement per song, choosing the co-op version when needed for the second part. The three GH III battles play as ordinary tracks. The six later tracklists still use the original disc importer without separate desktop export packs.

**Aerosmith** includes both Joe Perry battle arrangements. The importer leaves out a developer test and the end credits copy of “Kings and Queens”. Its 154 looks belong to 20 character groups. **Smash Hits** adds Mario Greendale, the one standalone character model on that disc. The other rockers use Create-a-Rocker profiles.

**Guitar Hero II audio** — The app decodes the instruments and backing track together in advance to reduce playback pops and keep notes in sync. Existing imports use the improvement automatically.

**Import totals** — The nine optional discs provide 569 song entries and 321 character looks. Disc Setup counts only new imports on each run. If a transfer was interrupted, leave the original ISO in `/data/ghwor/isos/` and launch the app again to retry.

**Storage** — With all ten ISOs already transferred, allow 28 GiB free on internal storage for a clean install. If the base game and all six v1.0.0 song packs are installed, allow 5 GiB for the three older libraries and eight character packs. Add 2 GiB if you still need the Smash Hits songs. After checking the songs and characters in-game, close the app and remove only the verified ISO copies from `/data/ghwor/isos/` if you want the space back. Keep your original backups. The installation, `assets/` and `userdata/` stay in place.

## DualSense controls

Choose **Guitar** or **Bass** in the lobby. The DualSense uses the Guitar Hero III controller layout during a song. **Pressing a fret plays the note automatically.** Press the buttons together for a chord, hold them for a sustain, and release and press again for repeated notes.

| In a song | DualSense |
| --- | --- |
| 🟢 Green | **L2** |
| 🔴 Red | **L1** |
| 🟡 Yellow | **R1** |
| 🔵 Blue | **R2** |
| 🟠 Orange | **Cross (×)** |
| Open bass note | **Circle (○)** |
| Star Power | Any D-pad direction or click the touchpad |
| Whammy | Move either analog stick during a sustain |
| Pause / resume | Options |

**Menu prompts use Xbox buttons.** Use the D-pad to navigate. A means Cross (confirm), B means Circle (back), X means Square, and Y means Triangle. Start means Options and Back means a touchpad click. Once a song starts, Cross plays **orange**.

A physical guitar uses its own fret buttons and strum bar. Use the whammy bar for sustains, tilt the neck or press Share / Create for Star Power, and press Options to pause.

## Supported guitars

Use a **PlayStation** model in PS5 mode. Attach the USB receiver or a supported wired data cable before launch. PS4 mode is also recognized for the devices below.

| Guitar | Connection | Recognized PS5 USB IDs |
| --- | --- | --- |
| PDP / Turtle Beach RIFFMASTER | USB receiver | `0e6f:0249` |
| CRKD Gibson SG | Wired / USB receiver | `3651:1600` / `3651:5600` |
| CRKD Gibson SG 2026 | Wired / USB receiver | `3651:8600` / `3651:8610` |
| RedOctane Games Gibson Kramer | USB | `3958:5600` |

**Gibson SG 20th Anniversary** — Check the PlayStation version against the SG IDs above. The port recognizes both generations of SG reports. The anniversary edition still needs a physical test.

**Testing status** — DualSense gameplay has been tested on PS5. Guitar support is experimental. The USB decoder has been tested with sample reports, and live guitar pairing, input timing and compatibility still need confirmation. The PS4 Mad Catz Stratocaster and PDP Jaguar have report decoders only. This build cannot pair Bluetooth guitars. Xbox and six-fret guitars are unsupported.

**Test before installing a disc.** Hold **Triangle** on your DualSense during the opening screen for Fret Test. Look for `RECEIVING` and try every fret, the strum bar, whammy and tilt. Hold Options for two seconds to return. See [Fret Test](docs/diagnostic.md), [guitar IDs and mappings](docs/guitars.md) and [USB troubleshooting](docs/usb.md).

## Graphics

Hold **Options** as your profile appears after Disc Setup. Choose with the D-pad, save with Cross, or cancel with Circle. The app remembers each player's choice. Leave the default **Rhythm** mode selected for 2× upscaling and the original split between gameplay and stage updates.

| Mode | Output from 720p | Notes and HUD target | Stage target |
| --- | --- | ---: | ---: |
| **Rhythm** | 1440p · FSR 1 at 2× | 60 FPS | 30 FPS |
| Stage 60 | 1440p · FSR 1 at 2× | 60 FPS | 60 FPS |
| Performance | 1080p · FSR 1 at 1.5× | 60 FPS | 30 FPS |
| Original | 1080p · Bilinear | 60 FPS | 30 FPS |

Stage 60 increases CPU and GPU load. Try Performance if a busy venue affects note scrolling. The [display notes](docs/video.md) explain frame pacing and shader caching.

## Build and report issues

See [building from source](BUILDING.md) and [reporting a problem](CONTRIBUTING.md). Include the port version, mode and controller model. Keep disc images, game files, saves and private logs off GitHub.

## Credits

This is an unofficial PS5 adaptation of **[GHWoR: Ultimate Edition 2.2.0](https://github.com/ElGuslml/GHWoR-Ultimate-Edition)** by **Gustavo Garcia (ElGuslml) and the GHWoR contributors**. Their original recompilation, fixes and features make this port possible.

- [GXNova Launcher](https://github.com/ElGuslml/GXNovaLauncher) provides the disc reader, song and character conversion and library indexing. [NativeXRenderer](https://github.com/ElGuslml/NativeXRenderer) supplies shared interfaces and the [AMD FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR) headers.
- [ReXGlue](https://github.com/ElGuslml/rexglue-sdk), [ReXGlue for PS5](https://github.com/renan-marcel/rexglue-sdk-ps5), [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk), [Prospero platform support](https://github.com/mihawk-99/PS5_PayloadSDK), [PS5 Mesa](https://github.com/mihawk-99/PS5_Mesa) and [PS5 Native App Boilerplate](https://github.com/drakmor/ps5-native-app-boilerplate) provide the runtime, rendering and application foundations.
- [Onyx and ArkTool](https://github.com/mtolly/onyx), [vgmstream](https://github.com/vgmstream/vgmstream) and [FFmpeg](https://ffmpeg.org/) support the older disc formats and audio playback.
- Thanks to [PlasticBand](https://github.com/TheNathannator/PlasticBand) and the Linux HID contributors for documenting guitar reports. The [guitar guide](docs/guitars.md) lists the sources and device IDs.

See the [original team](AUTHORS.md), [required credits](NOTICES.md), [GPL v3 license](LICENSE), [additional terms](ADDITIONAL-TERMS.md) and [third-party notices](THIRD_PARTY_NOTICES.md). Guitar Hero and the original game content belong to their respective rights holders. This fan port is unaffiliated with the original publisher and platform owners.
