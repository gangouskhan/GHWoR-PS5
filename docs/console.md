# Guitar Hero Warriors of Rock • Ultimate Edition 2.2.0 for PS5

## PS5 homebrew v1.1.2-rc2

**Updating to this test build?** Replace only the existing `PPSA98683` folder with the one from this ZIP. Keep `/data/ghwor/` intact, including the shader cache, profiles, guitar settings and imports.

**Wireless Guitar RC2** adds experimental support for Xbox 360 wireless guitars through a USB receiver. One guitar registration now works across local users. Scores, saves, achievements and game settings stay with the PS5 user who launches the game.

For a frame pacing report, keep the same graphics mode, instrument, song, difficulty and venue. Finish the song twice, then look for `[PS5 frames]`, `[PS5 pacing]`, `[PS5 pipelines]` and `[frames] the song:` in the newest `/data/ghwor/logs/ghwor_*.log`. Share just those lines for each run. The timing figures describe the game and its Vulkan queue. Your TV or overlay can report different values.

**Guitar support requires testing on a PS5.** Please share a registration log for each guitar and connection you try, even if setup fails or everything works. Results from the PlayStation RIFFMASTER, Gibson SG, Kramer, wired Xbox 360 Xplorer and older Guitar Hero receivers are particularly helpful. See **Share your guitar log on GitHub** below.

### Register a guitar

**Guitar Setup** runs from the game tile after Disc Setup. Players updating from v1.1.0 or a v1.1.1 **PS5 buttons** setup should register once. RC2 can import an unambiguous RC1 player assignment or a matching USB or PS5 guitar preference. If old profiles disagree, register again. Leave your profile folders in place.

**Xbox 360 wireless test** — Turn off OmniPad CE for the native test. Plug a Microsoft Xbox 360 Wireless Gaming Receiver for Windows directly into the PS5. Start the game, press **Triangle** after Disc Setup, then switch on the guitar. Pair it with the receiver if needed. If setup is waiting for a guitar link, turn the guitar off and back on while the screen is open. Look for **Xbox 360 wireless** and follow the checks below. Keep the DualSense handy to save. RC2 takes one guitar per receiver on any of its four radio slots. Physical compatibility with the Logitech guitar still needs confirmation.

**If you use OmniPad CE** — Test it separately. Put the DualSense on P1 and the guitar on P2. Sign in both users and register the mapped guitar as **PS5 buttons**. Either user can launch the game. Keep the guitar on the same user and port. If the mapper combines both devices into one controller, the game cannot separate their buttons.

The app tries the saved input method first for a matching USB guitar. If it fails to open or stops delivering valid input, the app tries the remaining compatible methods, including **USB FS** and **USBD**. A working fallback applies to this session. Register again to change the saved preference.

**Multi-platform Les Paul** — Set the slider to **P3** and the mode dial to **1** before connecting. Try a wired USB data cable first. To test the paired 2.4 GHz receiver too, save a copy of the wired log, close the game and repeat registration with only the receiver connected. Label each log with its connection. The app calls this input **Guitar Hero P3** because several guitars and adapters share USB ID `12ba:0100`.

1. Keep a DualSense handy. Connect one guitar. For a PlayStation RIFFMASTER, CRKD Gibson SG or Kramer, start in **PS5 mode** with the paired receiver or a supported wired data cable. Power on and choose a PS5 user if asked. For the wired Xbox 360 Xplorer, plug it directly into the console.
2. Launch the game. **After Disc Setup and the profile screen**, press **Triangle** at **Connect a guitar** or **Saved guitar**. The earlier Fret Test is optional and cannot save a registration.
3. Press and release **green, red, yellow, blue, orange** in order on the same guitar. Strum up, then down. Hold **green + red**, strum down and release.
4. Push and release the whammy bar, then raise and lower the neck. Tap **Options** to skip an unavailable motion. **PS5 buttons** mode skips these checks because it receives only button presses.
5. At **Review controls**, try the guitar’s pause and Star Power buttons. On the multi-platform Les Paul, tap **Start**, release it, then tap **Select**. Note whether **Pause** and **Star button** each change to **OK**. Press **Cross** on the DualSense to save and play, or **Triangle** to retry. Release all buttons. Try the guitar in **Quickplay+**.

Pressing **Cross** at review saves one guitar preference and its calibration in `/data/ghwor/userdata/guitar.cfg`. Changing the registration changes it for every local user. Each user keeps their own game saves. In **PS5 buttons** mode the guitar will reconnect automatically. Turn it on for the same local player, release the controls and let the **Saved guitar** countdown finish. If the guitar disconnects, reconnect to the same player and release the controls again.

**To use a DualSense instead of a button mapping**, press **Circle** at **Saved guitar**. This applies for one launch. A DualSense on the exact same player and port can look identical to a mapped guitar. Press **Triangle** to change the saved registration.

#### Share your guitar log on GitHub

1. Complete registration and try a song in **Quickplay+**. If setup stalls, **hold Options on the DualSense for two seconds** to finish the report and keep your previous settings.
2. Close the game and use your PS5 file manager to copy `/data/ghwor/logs/guitar-registration.log` to your computer. If the problem appears when you reopen the game, also copy `/data/ghwor/logs/guitar-reconnect.log` from that launch. For an Xbox 360 wireless guitar, include the receiver model, whether OmniPad CE was running, which user launched and which user had the guitar. Use P1 and P2 in place of account names.
3. Review the files for personal information. Open a matching issue or [create a GitHub issue](https://github.com/gangouskhan/GHWoR-PS5/issues/new). Drag the log into the comment box and wait for the upload to finish. If GitHub rejects the extension, rename the copy to `guitar-registration.txt`.
4. Include the build number from the top of your log, PS5 firmware, exact guitar model, mode (for example P3, dial 1), cable or receiver, and front or rear USB port. Say which checks passed, how the guitar played in a song and whether it reconnected. For a failed check, say what you pressed and what the screen showed. Submit the issue or comment.

Only the guitar logs are needed. Nothing is uploaded automatically. Keep your full boot and game logs, saves, ISOs and game files private.

The registration log records input methods, timing, control checks and the handoff to gameplay. It omits account names, user IDs, serial numbers and raw button streams. Starting another manual registration moves your last report to `guitar-registration-previous.log`.

**Reading the result.** An earlier `direct=13` can appear alongside successful input. Check `selected source` and `gameplay USB receiving` for the working method. Manual registration can include up to four `unrecognised HID` entries from known guitar vendors. These list model and interface details only. Other accessories may share the vendor, so tell us what you connected.

**RecompStore installation.** Select Guitar Hero: Warriors of Rock. On a first install, launch the game once to create `/data/ghwor/isos/`, then copy your own discs there and launch again.

**Launch from the PS5 home screen.** This folder contains a native application, a built-in guitar test and an ISO installer. It requires an existing homebrew environment that supports directory-style applications, such as ShadowMountPlus. The release contains no disc images, original game executable, installed assets or song packs.

### Install or update

Extract the native ZIP on your computer. Choose **one** location for the app. All game data stays in `/data/ghwor/` on internal storage, including when you run the app from an M.2 SSD.

| App storage | Copy `data/homebrew/PPSA98683` into | Final app folder |
| --- | --- | --- |
| Internal storage | `/data/homebrew/` | `/data/homebrew/PPSA98683/` |
| M.2 SSD | `/mnt/ext1/homebrew/` | `/mnt/ext1/homebrew/PPSA98683/` |

**Updating or reinstalling?** Close the game. Replace only the existing `PPSA98683` app folder at the location you used. Keep `/data/ghwor/` intact. The app reuses your installed game, tracklists, settings and saves. If an older app folder contains personal files, move them out first. Leave ISOs in `/data/ghwor/isos/`. If you still use a shared save from before v1.0.0, launch first with the PS5 user who should keep it.

1. Copy the `PPSA98683` folder to your chosen location above. If that ID belongs to an unrelated app, keep it intact.
2. Check that `eboot.bin`, `sce_sys` and `sce_module` are directly inside `PPSA98683`.
3. On first install, copy `data/ghwor` into `/data/` **for either app location**. The empty file `UPLOAD ISOS HERE` keeps the `isos` folder visible during file-only transfers. The app also creates missing folders at startup.
4. Place your own uncompressed Xbox 360 **Warriors of Rock** ISO in `/data/ghwor/isos/`. Keep a backup. You can close your file manager after transferring the files. The game reads them directly.
5. Refresh the homebrew app list and launch **Guitar Hero: Warriors of Rock - Ultimate Edition** from its tile. Disc Setup checks the discs, installs the base game, imports supported songs and characters and starts the game offline. Keep the console on until setup finishes. Check the songs and characters before archiving the ISOs.

```text
/mnt/ext1/homebrew/PPSA98683/    M.2 example (internal uses /data/homebrew/PPSA98683/)
    eboot.bin
    sce_sys/
        param.json
        icon0.png
    sce_module/
        libc.prx

/data/ghwor/                     same for both app locations
    isos/
        UPLOAD ISOS HERE
        Warriors of Rock.iso     supplied by you
        World Tour.iso           optional
```

To check the app before transferring a large ISO, launch with an empty `isos` directory. You should see Disc Setup followed by **Warriors of Rock required**. This screen stays open. After a file transfer finishes, press **Cross** to retry or **Triangle** to open Fret Test. Use **Close Game** from the PS5 menu to quit. Leave files untouched while scanning or installing.

### Song and character imports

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

#### How to select imported characters

**Imported characters do not appear when you first create a profile.** The initial **Choose a rocker** screen shows only the 20 starting rockers. If you already have a profile, go straight to step 2.

1. Pick any starting rocker and finish creating your profile.
2. Open **Quickplay+** and select your player card in the lobby.
3. Select **Change Rocker**, then choose the game, rocker and outfit.
4. Select **Accept** to confirm.

The Rocker Creator also groups imported looks by game. Each outfit counts as one look.

#### Import details and storage

**Guitar Hero II, Guitar Hero III and Aerosmith** provide guitar and bass or rhythm charts across the four difficulties. They add no playable drum or vocal charts. The app generates stage cues and estimates the difficulty bars. GH II requires the matching retail Xbox 360 disc layout and uses one arrangement per song, choosing the co-op version when needed for the second part. The three GH III battles play as ordinary tracks. The six later tracklists still use the original disc importer without separate desktop export packs.

**Aerosmith** includes both Joe Perry battle arrangements. The importer leaves out a developer test and the end credits copy of “Kings and Queens”. Its 154 looks belong to 20 character groups. **Smash Hits** adds Mario Greendale, the one standalone character model on that disc. The other rockers use Create-a-Rocker profiles.

**Guitar Hero II audio** — The app decodes the instruments and backing track together in advance to reduce playback pops and keep notes in sync. Existing imports use the improvement automatically.

**Import totals** — The nine optional discs provide 569 song entries and 321 character looks. Disc Setup counts only new imports on each run. If a transfer was interrupted, leave the original ISO in `/data/ghwor/isos/` and launch the app again to retry.

**Storage** — With all ten ISOs already transferred, allow 28 GiB free on internal storage for a clean install. If the base game and all six v1.0.0 song packs are installed, allow 5 GiB for the three older libraries and eight character packs. Add 2 GiB if you still need the Smash Hits songs. After checking the songs and characters in-game, close the app and remove only the verified ISO copies from `/data/ghwor/isos/` if you want the space back. Keep your original backups. The installation, `assets/` and `userdata/` stay in place.

### DualSense controls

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

Use the guitar’s frets and strum bar. On PlayStation, **Options** pauses. Try **P1** (R3) or a touchpad click for Star Power. Full guitar reports can also provide whammy and tilt. Direct guitar reports can include Share / Create. **PS5 buttons** combines both fret banks and lacks analog whammy and tilt. On Xplorer, use **Start** to pause and **Back** or tilt for Star Power.

### Supported guitars

Start the PlayStation RIFFMASTER, SG or Kramer in **PS5 mode**. The app also recognizes their PS4 modes. Use **P3**, **dial 1** for the multi-platform Les Paul.

| Guitar | Connection | Recognized USB IDs |
| --- | --- | --- |
| CRKD Gibson Les Paul Blueberry Burst Pro (multi-platform, P3 test) | Wired / 2.4 GHz USB receiver | `12ba:0100` |
| Xbox 360 wireless five-fret guitars, including Logitech (experimental) | Xbox 360 USB wireless receiver | `045e:0719` / `045e:0291` |
| RedOctane Xplorer (Xbox 360 test) | Wired USB | `1430:4748` |
| PS3 Guitar Hero Les Paul, World Tour, GH5 and Warriors of Rock (test candidates) | Matching USB receiver | `12ba:0100` |
| Guitar Hero PC/Mac, including World Tour (experimental) | USB receiver | `1430:474c` |
| PDP / Turtle Beach RIFFMASTER | USB receiver | `0e6f:0249` |
| CRKD Gibson SG | Wired / USB receiver | `3651:1600` / `3651:5600` |
| CRKD Gibson SG 2026 | Wired / USB receiver | `3651:8600` / `3651:8610` |
| RedOctane Games Gibson Kramer | USB | `3958:5600` |

**Gibson SG 20th Anniversary** — Check the PlayStation version against the SG IDs above. The port recognizes both generations of SG reports. The anniversary edition still needs a physical test.

**Hardware reports.** The wired multi-platform Les Paul passed registration through USB FS and reached gameplay on v1.1.1-rc2. A player reported success with Xplorer Test 2. The exact Xplorer reader remains unconfirmed. The older PS3 models share a USB ID and can differ in tilt behaviour. Try Select for Star Power and report your result. Please share results for your exact guitar and connection.

**Connection limits.** The PS4 Mad Catz Stratocaster and PDP Jaguar have report decoders only. This app cannot pair Bluetooth guitars. Xbox RIFFMASTER, keyboard mode and six-fret guitars remain unsupported.

**Optional Fret Test** — Hold **Triangle** during the opening screen to check inputs before installing a disc. Hold **Options** for two seconds to return. Use **Connect a guitar** after Disc Setup to save settings and create the registration report. See [Fret Test](diagnostic.md), [guitar IDs and mappings](guitars.md) and [USB troubleshooting](usb.md).

### Graphics and smooth scrolling

**Start with Rhythm.** Hold **Options** on your DualSense when your profile appears after Disc Setup. Use the **D-pad** to select a mode. Press **Cross** to save and play or **Circle** to keep your previous choice. The app starts automatically if you leave the pad alone. Your choice is saved in `graphics.txt` inside your user profile.

| Mode | Output from 720p | Notes and HUD | Stage and band |
| --- | --- | --- | --- |
| **Rhythm** (default) | 1440p using FSR 1 at 2× | 60 FPS | 30 FPS |
| Stage 60 | 1440p using FSR 1 at 2× | 60 FPS | 60 FPS |
| Performance | 1080p using FSR 1 at 1.5× | 60 FPS | 30 FPS |
| Original | 1080p using bilinear scaling | 60 FPS | 30 FPS |

These are targets. Stage 60 draws the whole scene more often and can be more demanding. All FSR modes default to disabling grain, motion blur and ambient occlusion. Original restores the old image settings. The PS5 can scale the output again to suit your TV. If the driver cannot open a 1440p surface or swapchain, the game retries at 1080p. If the FSR setup fails it uses bilinear scaling.

To compare performance, play the same song twice in Quickplay+ with the same venue and difficulty. Keep `userdata/cache/` in place. A new effect can still cause a brief hitch on its first appearance. If scrolling is uneven in Rhythm, try Performance next.

### Saves for each PS5 user

Launch from the tile with your own PS5 user. After Disc Setup, the game displays who will own the session. The launch user keeps the progress, scores, in-game achievements and player settings. Other local players join as guests. To switch save owners, close the game completely, switch PS5 users and start the game again. Changing controllers or resuming an open session keeps the original owner.

Each user gets a folder under `/data/ghwor/userdata/profiles/`. Its name is the eight-digit hexadecimal local PS5 user ID, so changing a display name keeps the same saves. If the app cannot identify the launch user, it reports an error before starting gameplay. The guitar registration, song library, game files and caches are shared.

**Moving a shared save from the original pre-v1.0.0 RC3** — When **Existing save found** appears, hold **Square** for one second on the launch user's DualSense to copy the shared save into that user's new profile. Wait eight seconds to start fresh and leave the import available to another new profile. The prompt appears only when creating a profile and stops after the first successful import. The copy includes the default RC3 user's settings, save headers and achievements. Original files stay in place.

**Backups** — Close the game and copy the entire user ID folder, including hidden files. The full path is recorded in `/data/ghwor/logs/boot.log`. Restore it under the same user ID with the game closed. These are local homebrew saves. PS5 Settings, PS Plus cloud storage and the desktop launcher's automatic backup manager do not manage them.

### Storage and troubleshooting

- Allow about 6 GiB of free space on internal storage beyond the original ISO for the base installation and more for additional tracklists. The app reads and writes `/data/ghwor/` directly, even when launched from M.2. You can close the file manager after copying the files.
- Under `/data/ghwor/`, the base game goes in `assets/`, the original six tracklists in `userdata/0000000000000000/`, shader caches in `userdata/cache/` and temporary installs in `.install/`. The top-level `ghwor.toml` holds common defaults. Each player's `ghwor_options.toml` and `ghwor.toml` live in their profile folder.
- GH II, GH III and Aerosmith use `userdata/legacy/gh2/`, `userdata/legacy/gh3/` and `userdata/legacy/gha/`. Each user keeps scores for these songs in `userdata/profiles/<user ID>/clonehero/scores.txt`.
- The app adds each character pack to `userdata/Mods/imported-<game>/` and enables it in `userdata/Mods/enabled.txt`. It preserves your existing entries. If you disabled a pack, scanning its disc again leaves it disabled.
- For missing content, check `logs/boot.log` for the disc name and the separate song and character results. If setup reports an incomplete pack, close the game and move only the affected pack to a backup location before retrying with the original ISO.
- If the tile never appears, check folder nesting and refresh the homebrew app list. Do not launch the individual `eboot.bin` file.
- If the disc is rejected, the required Xbox 360 base executable is 10,006,528 bytes with CRC32 `62201F03` and media ID `664C4807`. Setup checks the version automatically.
- Check `/data/ghwor/logs/boot.log` after launch. If it is missing, look for `[GHWoR]` in klog. The first three messages should show `v1.1.2-rc2 native app entry`, `v1.1.2-rc2 CPU initialization complete` and `v1.1.2-rc2 native main reached` in that order. The boot log records the data folder check, the ISO count and each disc checked. Look for `Filesystem detail` if a file operation fails. See the [display notes](video.md). A failed optional import leaves the base game available.
- If the game stops after profile loading, check the newest `/data/ghwor/logs/ghwor_*.log`. The line `PS5 guest memory: registered all views in the reserved range` confirms the address lookup and view registration succeeded. Look for `PS5 Vulkan pipeline workers started` to check graphics startup. A failed thread request now records its error number and requested stack size. Keep the installation and saves in place.

- If a song plays while the screen stays on loading, check the newest game log for `[song sync]`, `[PS5 chart]` and `[CRASH]`. The `PS5 clock resolution` line in `boot.log` gives the console clock values. The usual tick ratio is 1/20. A recovered note means an old note left the buffer before the player update. The game resumes at the earliest note still available.

- For audio problems, check the latest `ghwor_*.log` for `[PS5 stereo]`. After a Guitar Hero II song closes, `[PS5 Vorbis]` reports initial buffering separately from waits during playback and gives the song position of the longest wait. These counters contain no audio.

- For graphics, check the latest `ghwor_*.log` for `[PS5 pacing]` and `[PS5 FSR1]`. After a song, `[frames]` counts late game frames. `[PS5 frames]` measures intervals between pictures queued to Vulkan and reports shader work. These figures cannot measure the TV's scanout or input latency.

### Credits

Based on GHWoR: Ultimate Edition 2.2.0 by Gustavo Garcia (ElGuslml) and the GHWoR contributors. GXNova Launcher provides song and character conversion and indexing. Thanks to the Onyx and ArkTool, vgmstream and FFmpeg contributors for the archive and audio tools. See the included AUTHORS.md, NOTICES.md, LICENSE, ADDITIONAL-TERMS.md and THIRD_PARTY_NOTICES.md for the original credits and licenses.

PS5 port and source code — https://github.com/gangouskhan/GHWoR-PS5

Original recompilation — https://github.com/ElGuslml/GHWoR-Ultimate-Edition
