# LILFORKgen: working rules for Claude

LILFORKgen is a vibe-coded fork of LPZ Framegen (Lilpez, GPL-3.0-or-later): 30 -> 60 FPS frame generation
injected into PPSA38500 on a jailbroken base PS5. Goal: as light, stable, private and secure as possible.

- Push straight to `main` (the owner asked for this). One clear commit per change.
- **Every change that a player would notice must update the "What is different from LPZ Framegen" section
  of README.md in the same commit**, including its "Last updated" date. Remove lines that are no longer true.
- Keep the vibe-coded / use at your own risk warning at the top of README.md.
- When the owner says a PS5 test went well, add that commit to the **Test status** table in README.md (commit link, Actions
  run link, what was tested and what the log showed), and drop "not tested" from the lines that test covered. A build that
  failed on the PS5 gets a "Do not use" row.
- Nothing is tested on a PS5 unless the Test status table says so. Run `./build.sh` (one build, no profiles) and `tests/run.sh` before pushing
  when the ps5-payload-sdk is available, and check the GitHub Actions run after pushing.
- Scope: Lossless + Guard is the only generator (MihawkGen removed), only 1440p and 1080p output, SDR only (no 4K, no HDR). One build: offline (no network code), one game session, stable defaults.
- LILFORKgen's own folder on the PS5 is `/data/lfg/` (the owner asked for this). Nothing is copied from the old `/data/lpz/`:
  the launcher creates a fresh `config.txt`, the player copies `lossless.pack`. Never write to `/data/lpz/` (only an old `id.txt` there is deleted). The payload file is `lilforkgen.elf`.
- GPL-3.0: keep all copyright notices and credits; LILFORKgen stays GPL-3.0-or-later.

## How to choose and propose changes (the owner's rule)

Improving for the sake of improving is not the goal; every change must be useful. Look for changes that demonstrably help
performance and frame pacing, GPU and memory use, file size, stability and reliability, or remove needless complexity.
Do not remove or change anything only to have less code. Keep existing behaviour unless there is a demonstrable reason.
If something already works well and no meaningful improvement is possible, leave it alone.

**Discuss every proposed change with the owner before making it**, and explain:
1. Which problem it solves.
2. What it concretely brings.
3. Which risks it carries.
4. How we prove the result is at least as good as before.
5. How we go back to the old situation if it goes wrong.

The aim is not the smallest codebase but the most purposeful, efficient and reliable implementation.
