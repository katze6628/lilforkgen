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
