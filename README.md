# LILFORKgen

## Warning

**This fork is vibe-coded. Use it entirely at your own risk.**

The changes in LILFORKgen were developed with the assistance of an AI coding assistant (Claude). This is experimental research code. Changes are not necessarily tested on a PS5 before being pushed. See **Test status** for specific commits and configurations that have been tested.

Untested changes may freeze the game, crash or kernel-panic the console, corrupt saves or break your jailbreak setup.

Back up your saves, test offline only, and do not use it if you are not prepared to recover your console yourself.

There is **no warranty** of any kind (GPL-3.0, sections 15 and 16).

**No official releases.** LILFORKgen is experimental research code. Builds are available through GitHub Actions for technically experienced users. No pre-release or stable release is provided.

LILFORKgen keeps the game at its own locked 30 FPS and inserts one generated frame between every two real ones, so the TV gets a steady **60 frames per second**. The goal of this fork is not the highest frame rate but the most even one: as little GPU work per frame as possible, the same cost every frame, and nothing that depends on the network.

It is a fork of [LPZ Framegen](https://github.com/Lilpez/LPZ-Framegen) by Lilpez (GPL-3.0-or-later), modified since December 2026. Research code.
### Why the name LILFORKgen?

The name has a couple of meanings:

LIL – A small nod to Lilpez, the original creator of LPZ Framegen.

LIL – Also stands for little, reflecting the project's lightweight and minimalistic philosophy.

FORK – Because this project is a fork of LPZ Framegen.

gen – Short for frame generation.

So no, it's not some wannabe rapper name xD
A little fork with a deliberately simple purpose.

Simple by design.

### Why so little?

LILFORKgen follows its own variant of **KISS** ("keep it simple, stupid") and the **Unix philosophy** ("do one thing and do it well"). It is not the full principle, but the idea is the same:

- **One job:** a steady 30 → 60 FPS. Anything that is not needed for that is left out or removed (other generators, 4K, HDR, network features, weather and vignette patches).
- **Few choices:** one generator, one preset, two output resolutions. Fixed values that are known to work replace switches that could be set wrong; what LILFORKgen always does is listed here in the README instead of in the menu.
- **Leave the rest alone:** what is not about frame generation stays as the game (or another patch such as VI-Patch) has it.

## Test status

**Recommended version: [`daf3d1b`](https://github.com/katze6628/lilforkgen/commit/daf3d1b9ab9edac74561a84e2d02678152cd836d)** ([Actions build](https://github.com/katze6628/lilforkgen/actions/runs/48161963091)). It is the final version: tested on a PS5, it works, and no new optimisations are planned. Later commits only change documentation or fix problems found in tests.

| Build | Status |
| --- | --- |
| Up to [`c8125a2`](https://github.com/katze6628/lilforkgen/commit/c8125a247113de8de24d98be33f17825cc720cda) ([Actions build](https://github.com/katze6628/lilforkgen/actions/runs/48090215031)) | **The in-game menu is tested on a base PS5 (firmware 13.60) and works.** |
| [`0cc9b4d`](https://github.com/katze6628/lilforkgen/commit/0cc9b4d36a55c58441561be54ef49048d3506387) ([Actions build](https://github.com/katze6628/lilforkgen/actions/runs/48097931585)) | **Tested on a base PS5 (firmware 13.60, 1440p) and works:** frame generation with practically no artifacts. |
| [`4bd2d2b`](https://github.com/katze6628/lilforkgen/commit/4bd2d2b3ebcad525c733236f656b8a1e33b66116) ([Actions build](https://github.com/katze6628/lilforkgen/actions/runs/48099214380)) | **Tested on a base PS5 (firmware 13.60, 1440p) and works.** One test showed dark specks at the edges of characters (with a "60 FPS game patch is on" notification that was most likely a false alarm, see below); a new test did not show them. |
| [`f159072`](https://github.com/katze6628/lilforkgen/commit/f159072b22c99604d2b10a40b8dc72d47b513663) | **Do not use: the game crashed while loading.** This build had an in-game routine (blob) rebuilt with a newer compiler; `ce056e7` went back to LPZ Framegen's proven one. |
| [`daf3d1b`](https://github.com/katze6628/lilforkgen/commit/daf3d1b9ab9edac74561a84e2d02678152cd836d) ([Actions build](https://github.com/katze6628/lilforkgen/actions/runs/48161963091)) | **Tested on a base PS5 (firmware 13.60, 1440p) and works.** About 100 s of play: the menu opened and closed five times and looked normal, ~8% less GPU time per frame than `4bd2d2b` (2.07 ms against 2.23 ms on average, max 2.38 ms). Tested again at the place where `08375a5` showed white specks, turning the camera: looked normal. **Final version.** |
| [`5c241a6`](https://github.com/katze6628/lilforkgen/commit/5c241a67525839c13e851edbda6c796e33641340) ([Actions build](https://github.com/katze6628/lilforkgen/actions/runs/48164900921)) | **Do not use.** White specks were visible and GPU time went up (2.99 ms on average against 2.07 ms in `daf3d1b`; the Guard pass took ~1.2 ms instead of 0.17 ms). This build had a new block mask shader (`vg_maska4`, from `cad67c8`), which is reverted. Later tests showed the same specks once with `08375a5` (the old block mask), so the new shader is not proven to be the cause; part of the extra GPU time comes from the scene (fast camera turns make Guard check more). |
| [`08375a5`](https://github.com/katze6628/lilforkgen/commit/08375a5e1b4a2720830c90cd5391a75ae7e58f4a) ([Actions build](https://github.com/katze6628/lilforkgen/actions/runs/48166334972)) | **Same code as `daf3d1b`** (only the version text differs). Tested on a base PS5 (firmware 13.60, 1440p): runs, but at one place in the game white specks were clearly visible, mostly while turning the camera (they go away with frame generation off). A new test of `daf3d1b` at the same place looked normal, so the specks come and go and are not caused by a code change; cause unknown. If you see them, keep that `LFG_LOG.txt`. |
| Later commits | Not tested yet. Use `daf3d1b`. |

## What is different from LPZ Framegen

*Kept up to date with every change. Last updated: 8 December 2026.*

**Generator**
- **LFG Builder:** the builder in this repository (`builder/index.html`) is now the LFG Builder. It is black and white (the LPZ builder is blue), so you can see which one you have open. It says LILFORKgen supports only 1440p and 1080p, and it refuses to hand out a pack without the 1440p and 1080p parts. Don't use the LPZ Framegen builder: its packs can have only a 4K part, which LILFORKgen can't use.
- **Clear message for an old pack:** a `lossless.pack` from an old builder (4K part only) now gives *"your lossless.pack has no 1440p part (old builder)…"* instead of saying the pack is missing.
- **Lossless only, MihawkGen removed.** LILFORKgen runs only *Lossless + Guard*, built from your own copy of Lossless Scaling (Steam), because MihawkGen does not give good enough results. The MihawkGen network weights (1.7 MB) are gone from the file. **Without a valid `/data/lfg/lossless.pack` LILFORKgen writes nothing into the game**: it shows a notification and the game keeps running at 30 FPS. See [Lossless](#lossless-required).
- **Menu only for frame generation:** *More settings* keeps only Render resolution, Output resolution, Input lag, FPS counter and Menu shortcut. *Sharpness* (it only worked with MihawkGen, so it did nothing any more), *Report a problem*, *Image fixes*, *Motion blur*, the HDR row, *Lighter graphics*, *Vignette* and *Built-in weather fix* are gone. Lighter shadows and fog are now always applied; the weather fix and the vignette removal are gone completely, so weather and vignette stay as the game (or VI-Patch) has them. Problems go to the [issues of this fork](https://github.com/katze6628/lilforkgen/issues) with `LFG_LOG.txt`.
- **Only the Performance preset:** *Balanced* and *Custom* are gone, and so is *Image fixes* in *More settings*. Performance (generator plus character and subtitle fixes) is the lightest and steadiest. An old config with Balanced or Custom becomes Performance.
- **After a crash** the next start shows a notification and points to `LFG_LOG_prev.txt`.

**Display**
- **Public-domain menu font, no font license:** the menu text uses the Hershey fonts (drawn in 1967 by Dr. A. V. Hershey for the U.S. National Bureau of Standards; public domain) instead of Inter, and the old text menu font (a copy of Windows' Consolas) is gone. The glyph data is in `source/menu/hershey.txt` and `source/menu/mkfont.py` builds the menu fonts from it, so no font file or font license is needed.
- **Short version badge:** the menu badge shows only the build (for example `7c6f864`); the full `lilfork-…` name ran into the *More settings* title.
- **Black and white menu:** the in-game menu is black with white text and white switches (only warnings stay amber), so it can't be mistaken for the blue LPZ Framegen menu.
- **Only 1440p and 1080p output** (default 1440p). No 4K: a smaller output means less work per frame and steadier pacing. Old settings with 4K or Auto become 1440p. If the game still ends up at 4K (the 1440p/1080p patch could not be applied), frame generation does not start and the notification says so.
- **No HDR.** In HDR the PS5 always outputs 4K, so frame generation does not start in HDR; the game keeps running at 30 FPS and a notification asks you to turn HDR off.

**Stability**
- **Pack check before the game:** when LILFORKgen loads, it checks `/data/lfg/lossless.pack` (missing, damaged, or from an old builder without the 1440p/1080p parts) and tells you right away in a notification, instead of after the game has loaded.
- **Settings reset:** put an empty file named `reset` in `/data/lfg/` and load LILFORKgen: `config.txt` is written again with the defaults, the `reset` file is removed and a notification confirms it.
- **No false "stopped early":** closing the game (or a refused start) within 15 s no longer counts as a crash when the previous log ended normally.
- **Other 60 FPS patches found in seconds, without false alarms:** the check now looks at how long LILFORKgen has to hold the game per frame. A real 60 FPS patch makes the game want ~16.7 ms frames (about 15 ms held per frame); a light scene where the game only wants a little over 30 FPS (about 3 ms) no longer counts. The notification comes after about 10 s instead of minutes and says to expect image errors until the patch is off.
- **Never together with LPZ Framegen:** if the original `lpz_framegen.elf` is also running, LILFORKgen stops and changes nothing in the game, with a notification to remove it from autoload. Running both left the game half patched (1440p picture with a 4K video mode, 60 FPS refused). If something else already changed the game's resolution, the notification now says so (LPZ Framegen or another patch such as VI-Patch) and the log shows the bytes it found.
- **Runs once:** LILFORKgen handles one game session and then exits when you close the game. Nothing keeps running in the background. Load it again before you start the game the next time (or restart the PS5 with autoload on).
- **Steadier default:** *Input lag* starts on *Smoother* (frame queue of 3) for more even frame pacing, at the cost of a little more input delay.
- **Stutter meter:** with *FPS counter* on, the large number is still the frame rate on screen; the small number below now shows **late frames in the last second** (0.0 = perfectly smooth) instead of the game's own frame rate, which is always 30. Each game frame that did not turn into exactly two screen refreshes counts as late.
- **Fixes:** a memory leak and a possible endless loop in the game detection (the launcher, the game patch and the frame generation now share one fixed copy of it, before the launcher still had the old one); uploads to the GPU stop at once when the game closes instead of waiting 2 seconds; the launcher no longer waits 10 seconds for a network address when the network is off.

**Privacy and security**
- **Offline, one build:** the network code is **not in the file at all**: no browser menu on port 7979, no GitHub version check, no *Report a problem*. There is only one build (the old `PROFILE=upstream` variant with the browser menu is gone). The only connection left is the local one to elfldr on the console itself (127.0.0.1:9021), used to start the frame generation part. Everything is set from the in-game menu.
- **No player ID:** the random ID (`id.txt`) is gone and an old one is deleted. Logs no longer contain an ID or an IP address; they keep only the firmware version (needed to find compatibility problems) and never leave the PS5.
- **Smaller logs:** `LFG_LOG.txt` rolls over at 512 KB (was 2 MB), with one previous log kept.
- **All-or-nothing game check:** before writing anything, the game patch (`source/patch`) checks that every place it and the frame generation will change still has the exact bytes of the supported game version. If one does not match (other game version, another patch), nothing at all is written and the game runs at 30 FPS. Before, a few changes could already be written before a later check failed.

**Lighter**
- **1.5 MB instead of 8.6 MB:** the MihawkGen weights were stored four times in the file; they are removed, and so is all the rest of MihawkGen (its pipeline, about 140 shader files and the code that built it).
- **7 MB less memory for the menu:** the menu is drawn straight into its own buffer instead of through a second 7 MB copy.
- **Log compare page:** `builder/logcompare.html` (open it in a browser, nothing is uploaded) puts two `LFG_LOG.txt` files side by side and marks which one is better: GPU time per frame, late frames, stutters, frames per second and problems such as texture searches.
- **GPU time summary in the log:** every minute and when the game closes, `LFG_LOG.txt` gets a line `GPU summary (...)` with the version, the output and the GPU time of the frame gen's work per frame (average, p50, p95, p99, max). The last seconds while the game closes are left out (slow frames that say nothing about the frame gen). Play the same scene with two versions and compare those lines.
- **Readable log:** the launcher, the game patch and the frame gen write `LFG_LOG.txt` one whole line at a time, so their lines no longer get mixed up letter by letter when two of them write at the same moment.
- **Less GPU work per frame (tested on a PS5 in `daf3d1b`: ~8% less GPU time than `4bd2d2b`):** LPZ Framegen makes the whole GPU wait after every one of its ~118 passes; LILFORKgen only waits where a pass needs what an earlier one wrote (81 waits instead of 118, so independent passes run side by side). Motion blur (always off), the unused capture passes and two copies of the pixels under the menu and the FPS counter that nothing read any more no longer run. With the menu closed, two of its three passes per frame are skipped too (they used to start ~0.8 million GPU threads each just to return). Together: 35% fewer GPU threads per frame at 1440p (31% at 1080p) with the menu closed, and 19% fewer commands copied into the game. `tests/gpu_work.c` measures this on the real pass list and checks that no passes that run together share memory.
- **Unused code removed:** `ptwalk.c`; all code for *Report a problem* and the player ID; the GitHub version check; the frame capture and 60 s recording debug tools (the `capturar` and `gravar` trigger files do nothing any more); the old debug tools `rescue.c` and `le3.c`; leftover build files; the two comparison GIFs (11 MB) that nothing used; the "snapshot" test mode, switching between generators while playing, the "extra frame" for a 4th display buffer, the HDR test switches and the debug switch files `sem_vsync`, `sem_piso`, `diag_texturas`, `quadro_extra`, `hdr_sem_guard` and `hdr_com_vetores` (they do nothing any more and are deleted on the first start); the unused game patch test builds (4th buffer, skip intro, wait forever); the 4K copies of Guard and the FPS counter (4K output is refused anyway); the unused TV resolution detection (`tv_res.txt` is deleted on the first start); six shaders that nothing used any more (`vg_pers`, `vg_hybrid`, `vg_compose`, `vg_splat1/2`, `vg_fill`) and the old test modes in `mklsfg.py` (vg, MihawkGen, capture, quality, no LSFG, text menu; it now builds exactly the same pack in about two thirds of the lines) with its helper `cache2bin.py`; the old text menu font (96 KB, sent to the GPU at every start but read by no shader); the rest mode trace for test builds and an unused 3-buffer game patch. `config.txt` now only holds the settings LILFORKgen still uses; older keys are ignored and dropped.

**Project**
- **Shorter credits:** LILFORKgen is presented as *based on LPZ Framegen*, and the credits list only people whose code is actually included (plus the builder's bundled libraries). Thanks for ideas or tools without included code are gone.
- **Design rule:** a variant of KISS and the Unix philosophy (do one thing well, keep it simple); see [Why so little?](#why-so-little).
- **New name:** LILFORKgen. In-game notifications, and the menu title say LILFORKgen; the payload file is now `lilforkgen.elf`. Settings, logs and `lossless.pack` live in LILFORKgen's own folder **`/data/lfg/`** (was `/data/lpz/`). Nothing is taken over from `/data/lpz/`: on the first start LILFORKgen creates a fresh `config.txt` with its own defaults, and you copy `lossless.pack` to `/data/lfg/` yourself. The log is now **`/data/lfg/LFG_LOG.txt`** (`LFG_LOG_prev.txt` for the previous load), and in-game messages say LILFORKgen instead of LPZ. **The log is in English** (it was Portuguese). **Switching from LPZ Framegen?** Remove `lpz_framegen.elf` from PS5 Payload Manager first, so only one of the two loads.
- **Vibe-coded, untested on a PS5:** the startup notification ends with "Untested build, own risk".
- **Linux only:** the build, the tests and the helper scripts are for Linux (no Windows paths, WSL steps or Windows line endings any more); the README gives the Linux Steam path of `Lossless.dll`.
- **Build:** `build.sh` and a GitHub Actions build that compiles every push (compiling is not testing).
- **PC tests for the menu and settings:** `tests/run.sh` checks on a PC that old settings land inside LILFORKgen's scope (1440p/1080p, Lossless only, no network key), that saving and loading keeps your choices, that no ID is written, that the menu only toggles 1440p/1080p, and that the builder script `mklsfg.py` still makes byte for byte the same `lossless.pack` as the LFG Builder. They run in GitHub Actions on every push. They test the logic, not the game or the PS5.
- **No LPZ Framegen binary in the repository:** the old `install/payload/lpz_framegen.elf` (the original LPZ Framegen, which uses `/data/lpz/`) is removed, so it can't be installed by mistake. Only use `lilforkgen.elf` from the Actions tab.
- **Repository:** [github.com/katze6628/lilforkgen](https://github.com/katze6628/lilforkgen).
- **Problem reports** go to the issues of this fork, not to Lilpez.

### For the steadiest 60 FPS

- *Performance* preset, *Render resolution* 60%, *Output resolution* 1440p (or 1080p on a 1080p screen).
- HDR off (required), a 60 Hz TV or monitor with 120 Hz off.
- No other FPS, resolution or motion blur patch running at the same time.

## Requirements

| | |
| --- | --- |
| Console | Base PS5 (Fat or Slim), jailbroken. Target firmware: 13.60. Other firmware versions are outside the project's support scope and **not supported.** + **PS5 Pro is not supported.** |
| Homebrew | **kstuff** (kernel patches), **elfldr** listening on port **9021**, and **PS5 Payload Manager** to load payloads automatically. |
| Game | **PPSA38500**, version **01.002.001** (tested). Other regions or versions are untested. |
| Display | A 60 Hz TV or monitor, **HDR off** (see [HDR](#hdr)), 1440p or 1080p output. |

## Installation
### THERE ARE NO "STABLE" RELEASES OF ANY KIND ONLY TESTING/UNSTABLE VERSIONS
LILFORKgen is a single file: `lilforkgen.elf`. Download it from the latest run in the [Actions tab](https://github.com/katze6628/lilforkgen/actions) , or build it yourself (see [Building from source](#building-from-source)).

0. **Coming from LPZ Framegen?** Remove `lpz_framegen.elf` from PS5 Payload Manager (and its autoload), so the two never run together.
1. **Build `lossless.pack` with the LFG Builder from this repository** (not the LPZ Framegen builder, see [Lossless](#lossless-required)) and copy it to `/data/lfg/`.
2. **Add `lilforkgen.elf` to PS5 Payload Manager** as a local payload and enable it for autoload. Put it **after** kstuff and elfldr in the autoload order.
3. **Restart the console** (or load it once by hand), **then start the game.** Always start the game *after* LILFORKgen is loaded.
4. **One game session per load.** When you close the game, LILFORKgen stops itself (notification: *"game closed, LILFORKgen stopped"*). Load it again, or restart the PS5 with autoload, before the next game start.

When frame generation starts you will see *"LILFORKgen: 60 FPS ON. Menu: hold L1+R1+Right"* (or the shortcut you picked).

**Updating?** Just replace the elf. Your settings are kept; values that break the game (65/67% resolution, leftover test files) are fixed automatically.

### What LILFORKgen changes in the game

LILFORKgen does not need any other FPS unlocker. When the game starts, it applies only what frame generation needs:

- **1440p or 1080p output** instead of 4K, and a lower internal resolution to match (see *Output resolution*);
- **motion blur off** (the game's own blur smears the generated frames);
- a fix for the **error when closing the game** (CE-108255-1);
- **lighter shadows and fog**, always, for GPU headroom (this is not in the menu).

LILFORKgen does not change the weather or the vignette (the dark screen edges): those stay as the game, or VI-Patch, has them.

Each change is written only if the game code matches the expected bytes, so a different game version is left untouched. **Do not run another FPS unlocker or another patch that changes resolution, FPS or motion blur together with LILFORKgen**: LILFORKgen puts its values back while you play and tells you once.

## Using it

![The LILFORKgen in-game menu](assets/menu.png)

| Shortcut (hold) | Action |
| --- | --- |
| **L1 + R1 + Right** or **L3 + R3 + Right** | Open / close the menu |
| **L1 + R1 + Left** | Turn frame generation on / off |

Frame generation keeps running while the menu is open.

**No menu in the browser:** LILFORKgen has no network code. Use the in-game menu.

### Generator and preset

- **Generator:** Lossless (Lossless + Guard, from your own Lossless Scaling). Needs `lossless.pack` (see [Lossless](#lossless-required)); without it frame generation does not start.
- **Preset:** Performance: the generator plus the character and subtitle fixes. Lightest and steadiest.

### More settings

| Option | Notes |
| --- | --- |
| Render resolution | **60%** (recommended) or **50%**. 50% is unstable and shows visual glitches. Applies the next time the game starts. |
| Output resolution | **1440p** (default) or **1080p**. LILFORKgen has no 4K output: a smaller output means less work per frame for the generator. Old settings with 4K or Auto become 1440p. At 1440p the game renders at 2304x1296; at 1080p, at 1920x1080. Applies the next time the game starts. |
| Input lag | *Smoother* (default, frame queue of 3: steadier pacing, a little more delay) or *Lower lag* (2: faster controls). |
| FPS counter | Shows the frame rate on screen in large type and, below it, the late frames in the last second (0.0 = smooth). |
| Menu shortcut | Change the button combination. |

## Lossless (required)

LILFORKgen needs Lossless Scaling, a paid app by THS on Steam. **LILFORKgen does not include any of it.** You build a small file from your own copy that LILFORKgen loads on the PS5. Without it, LILFORKgen does nothing and the game stays at 30 FPS.

> [!IMPORTANT]
> **Do not use the LPZ Framegen builder (lilpez.github.io) or a builder you downloaded earlier.** Build `lossless.pack` only with the **LFG Builder** (`builder/index.html` in this repository). Other builders can make a pack with only a 4K part (about 120 KB); LILFORKgen runs only at 1440p and 1080p and cannot use it, so the game stays at 30 FPS. A good pack is about 400 KB.

1. Open the **LFG Builder** from this repository: download the repository (green *Code* button > *Download ZIP*), unzip it and open `builder/index.html` in Firefox or Chrome on Linux. Nothing to install. LILFORKgen needs the 1440p and 1080p parts, and a pack from an old builder only has a 4K part (about 120 KB instead of about 400 KB). LILFORKgen then says *"your lossless.pack has no 1440p part (old builder)"*.
2. Update Lossless Scaling on Steam (**3.2.2 or newer** is needed), then find `Lossless.dll` in its folder, usually
   `~/.local/share/Steam/steamapps/common/Lossless Scaling/Lossless.dll`
   (in Steam: right click Lossless Scaling > Manage > Browse local files; on Linux, Steam only downloads it with
   *Properties > Compatibility > Force the use of a Steam Play compatibility tool* turned on).
3. Drop `Lossless.dll` on the page. It extracts the shaders and compiles them for the PS5 GPU, **all inside your browser**: the file is not uploaded anywhere. It takes about 20 seconds.
4. Click **Download lossless.pack**.
5. With the game closed, copy it to the PS5 by FTP: **`/data/lfg/lossless.pack`**.
6. Load LILFORKgen and start the game. Lossless is used automatically.

The pack is made from your copy. **Do not share it:** it contains Lossless Scaling's shaders. If LILFORKgen says the pack is missing or has no part for your resolution, build it again with the LFG Builder. The page needs an internet connection the first time it opens (to load its Python runtime); your file still stays on your computer.

## HDR

**HDR is not supported.** In HDR the PS5 always sends 4K to the screen, and LILFORKgen only supports 1440p and 1080p output, for stability. When the game starts in HDR, frame generation does not start, the game keeps running at 30 FPS, and a notification asks you to turn HDR off (PS5 settings > Screen and video > Video output > HDR: Off) and restart the game.

## Known issues

- **The menu does not open** for some players (remapped controller buttons, some firmwares). Try **L3 + R3 + Right**. There is no browser menu to fall back on.
- **Other game patches:** since v1.3.2 LILFORKgen works together with VI-Patch and the translation patches. Patches that change resolution, FPS or motion blur can still conflict: turn those options off in the other patch (VI-Patch keeps its settings in `/data/vi-patch/vipatch.txt`, even when it is not running). If a VI-Patch option needs the same memory, LILFORKgen stays off and tells you which option to turn off.
- **50% resolution** shows visual glitches.
- **Hair** can still look a little soft in motion; the game gives no motion vectors for it.
- Firmware 9.60: generated frames may never reach the screen (not fixed yet).
- **The 1440p and 1080p outputs still have display bugs from the original project:** the in-game phone screen fills only part of the phone, 3D prompts are out of place, and the map pointer is off center. These are not fixed yet.

## Reporting a problem

Open an [issue on this fork](https://github.com/katze6628/lilforkgen/issues) and attach `/data/lfg/LFG_LOG.txt` (and `LFG_LOG_prev.txt` after a crash). For stutter, `/data/lfg/tropecos.txt` shows every frame that did not land on time. Please do not send LILFORKgen problems to the original LPZ Framegen project.

Settings are saved in `/data/lfg/config.txt`. Logs are in `/data/lfg/*.txt`. To go back to the default settings, create an empty file `/data/lfg/reset` (for example by FTP) and load LILFORKgen again.

## Uninstall

Remove LILFORKgen from PS5 Payload Manager and delete the `/data/lfg/` folder (and `/data/lpz/` if you no longer use LPZ Framegen).

## Building from source

**Quick build:** install the [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) and clang/lld 18, then run `PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk ./build.sh`. The payload lands in `out/lilforkgen.elf` (one build, no variants). Every push is also compiled by GitHub Actions (*Actions* tab), with the `.elf` attached to each run. A green build only means the code compiles: **it is not tested on a PS5.**


`source/` has everything needed to rebuild the payloads and the builder (no Lossless Scaling code or data):

- `source/menu`: the menu font data (`hershey.txt`, public domain) and `mkfont.py`, which writes `source/gen/menu_font.h` from them (`python3 mkfont.py`, needs Pillow).
- `source/gen`: the frame generation injector (`main.c`, menu, GPU command lists) and the in-game blob (`blob.c`; the build uses LPZ Framegen's prebuilt copy in `blob_bin.h`, so `state.h` must keep its layout, which a compile-time check enforces).
- `source/vg`: Guard, the block mask, the motion blur and the game-vector shaders (`*.comp`; compiled binaries in `vg/out`).
- `source/lsfg`: builds the GPU sequence. The Lossless pack: `LSFG_PSBC=1 LSFG_GUARD=1 LSFG_PACK=1` (what the builder runs).
- `source/patch`: prepares the game at launch (third display buffer and memory, resolution, lighter graphics, motion blur off, close fix).
- `source/launcher`: the resident launcher. It embeds the other two payloads: build `patch` and `gen` first, then the launcher with `-DPATCH_ELF=<path> -DGEN_ELF=<path>` (`build.sh` does all three).
- `source/packer`: the Lossless Builder. `opengnm-psbc` (SPIR-V to PS5 shader compiler) is compiled to WebAssembly with Emscripten (`build_wasm.sh`, with the OS-only adjustments in `patch_psbc_wasm.py`); `make_bundle.py` packs the scripts and LILFORKgen's own shaders for the page.

Shaders are compiled for gfx1030 with Mesa RADV. The payloads build with the [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk): set `PS5_PAYLOAD_SDK` and run `./build.sh`.

## Credits and license

LILFORKgen is **based on LPZ Framegen** by **Lilpez** ([github.com/Lilpez/LPZ-Framegen](https://github.com/Lilpez/LPZ-Framegen), GPL-3.0-or-later). The injector, Guard, game patches and most of the code come from that project.

Code from these people is included and stays credited:
- **LPZ Framegen contributors:** **Kuri** ([LPZ-kuri](https://github.com/kuribox/LPZ-kuri): code at the end of the game's `.eh_frame`, VI-Patch checks), **[thegl0w](https://github.com/thegl0w)** (1440p output, texture scan fix), **[Doru](https://github.com/dorupopacaliman)** (firmware 10.20 notifications, rest mode loop fix) and **[melon0918](https://github.com/melon0918)** (rest mode signal).
- **The builder** (`builder/`) bundles **[opengnm-psbc](https://github.com/PS4-OpenGNM/opengnm-psbc)** (MIT), built on **Mesa** (MIT) with the PS5 patch from **ps5-opengl** (GPL-3.0), and **[Pyodide](https://pyodide.org)** (MPL-2.0).

**Lossless Scaling** is a product of THS and is not part of this project; you build the pack from your own copy.

LILFORKgen, like LPZ Framegen, is free software, released under the **GNU General Public License v3.0 or later** (see `LICENSE`). It comes with no warranty. Use at your own risk.

For the history of the original project (releases v1.0 to v1.3.6), see the [LPZ Framegen changelog](https://github.com/Lilpez/LPZ-Framegen#changelog).
