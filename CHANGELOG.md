# Changelog

## 0.9.2

### Added

- Games List on the top to show all patched games neoenabler has in the repo
- Option to hide recent patches showing on top of the manager
- Patch downloading has been sped up even when there is no cache file such as a first time install or after using the Sync Patches option.

### Changed

- Position of the advanced options and logs switched.
- Logs section reworked to look better.
- Update Patch changed to Sync Patches. It rebuilds your cache file by redownloading all the patches.
- Games tab changed to Home

### Fixed

- Update Patches / Sync Patches no longer say checking for updates at the top of the manager even after it has finished. 

## 0.9.1

Restart the console before you switch to this version, and do not load an older NeoEnabler first.

### Added

- **Patch updates** at the top of the panel: the last 5 games that were added to NeoEnabler or got new patches. The arrows
  scroll to older updates and back. Select a game you have installed to open its patches. The list comes with the patch update.
- **GPU Boost and CPU Boost in the status**, with their state, their clock and a button to turn each one on or off. The
  clock is the current one while a game runs, and the one that will be used when no game is open. State and clock update
  by themselves every two seconds. The panel for older browsers now has these controls too.

### Changed

- **GPU Boost and CPU Boost are now on by default** on firmware 13.20 and 13.60, the versions they work on. The first
  time you open this version it turns both on, also if you had them off, and shows a notice on the screen. If you turn
  one off after that, it stays off.
- The GPU clock and CPU clock tabs are now called GPU Boost and CPU Boost, and show whether each one is on.
- **GPU Boost uses 2350 MHz by default on the PS5 Pro.** The standard PS5 stays at 2200 MHz. If you have a PS5 Pro, 2200 MHz
  saved by an older version changes to 2350 MHz once; you can pick another value in the GPU Boost tab.
- Boost choices are saved right away, so the Save Settings button is gone.

### Fixed

- **The panel opens right away without internet.** At startup, the panel did not answer until the patch update finished,
  which took up to 30 seconds on a network without internet. The update now runs in the background, at startup and with
  Update Patches, and the panel shows the result when it is done.
- Games started while the patches are being updated are now handled as usual, with Pro mode and 8GB Mode.

## 0.9.0

Restart the console before you switch to this version, and do not load an older NeoEnabler first.

Most of the firmware work in this version comes from [drakmor](https://github.com/drakmor), in
[pull request #62](https://github.com/gasb07/NeoEnabler/pull/62).

### Added

- **Pro mode on more firmware versions**, contributed by [drakmor](https://github.com/drakmor). It now has data for 63
  firmware versions from 1.00 to 13.60. Before, Pro mode started at 4.00.
- **8GB Mode on more firmware versions**, contributed by [drakmor](https://github.com/drakmor), with data for the same
  63 versions. Versions that nobody has tested on a console yet are experimental.
- **More safety checks before changing the system**, contributed by [drakmor](https://github.com/drakmor). NeoEnabler
  checks the place it changes first, and undoes the change if a step fails.
- Pro mode can be turned on right after a console restart.

### Fixed

- **8GB Mode when NeoEnabler loads first.** If NeoEnabler started before ps-patch-system had finished loading, 8GB Mode
  stayed unavailable until NeoEnabler was sent again. NeoEnabler now waits and turns 8GB Mode on by itself.
- In that situation, game patches that need 8GB Mode and "Keep 8GB Mode on" are no longer turned off.
- 8GB Mode keeps working when other payloads use the same area of the system, and Quit cleans up the part it used.
- The GPU clock can be read on firmware 8.60 and earlier, contributed by [drakmor](https://github.com/drakmor).

## 0.9.0-experimental.2

This is a test version. For everyday use, stay on 0.8.1. It includes everything from 0.8.1 and from 0.9.0-experimental,
which is mostly the work of [drakmor](https://github.com/drakmor), from
[pull request #62](https://github.com/gasb07/NeoEnabler/pull/62).

Restart the console before you switch to it, and do not load an older NeoEnabler first. To report a result, open an
issue with your firmware, your console model, whether the game started in Pro mode and with 8GB Mode, and the log from
`http://<PS5 IP>:8765/logs`. Save the log before you turn the console off.

### Fixed

- **8GB Mode when NeoEnabler loads first.** If NeoEnabler started before ps-patch-system had finished loading, 8GB Mode
  stayed unavailable until NeoEnabler was sent again. NeoEnabler now waits and turns 8GB Mode on by itself.
- In that situation, game patches that need 8GB Mode and "Keep 8GB Mode on" are no longer turned off.
- Resident Evil 6 (CUSA03840) has its own patches, because the ones for the other versions did not work on it.

### Added since 0.9.0-experimental

- Pro mode and 8GB Mode on firmware 14.42, from 0.8.1, contributed by [kildahldev](https://github.com/kildahldev). It
  worked on a console with 0.8.1, but has not been tested with this version yet.
- NieR Replicant patches (CUSA18742), from 0.8.1, contributed by [hanabiratachi](https://github.com/hanabiratachi)

## 0.9.0-experimental

This is a test version. It was tested on a console with firmware 13.20 only. For everyday use, stay on 0.8.0.

Restart the console before you switch to it, and do not load an older NeoEnabler first. To report a result, open an
issue with your firmware, your console model, whether the game started in Pro mode and with 8GB Mode, and the log from
`http://<PS5 IP>:8765/logs`. Save the log before you turn the console off.

### Contributed by drakmor

Most of this version is the work of [drakmor](https://github.com/drakmor), from
[pull request #62](https://github.com/gasb07/NeoEnabler/pull/62):

- **Pro mode on more firmware versions.** Added data for 63 firmware versions, from 1.00 to 13.60. Before, Pro mode
  started at 4.00. Each version now has its own exact values, and NeoEnabler checks the code around the place it
  changes before it changes anything.
- **8GB Mode on more firmware versions.** Added data for the same 63 firmware versions. Before, 8GB Mode covered only
  10.01, 12.02, 12.20, 12.70, 13.00, 13.20 and 13.60.
- **8GB Mode memory check on firmware 9.00 and later.** The console can give a game one of two memory sizes there.
  NeoEnabler now accepts both, and makes sure there is room for the larger one before the game starts.
- **More safety checks.** NeoEnabler confirms that the system process is really paused before it changes it, checks
  again that nothing changed in the meantime, and undoes the change if a step fails.
- **GPU clock on firmware 8.60 and earlier.** These versions need a different request to read the GPU clock, and
  NeoEnabler now uses it.
- **Pro mode setting on firmware 13.00.** Corrected the value that NeoEnabler uses when it cannot find it by itself.

Firmware versions that nobody has tested on a console yet are experimental.

### Added on top of that work

- Pro mode can be turned on right after a console restart, when the memory it uses still holds the original system data.
- If the Pro mode data for a firmware version does not match the console, NeoEnabler searches for the right place, as
  0.8.0 did (firmware 4.00 and later).
- NeoEnabler still finds the Pro mode setting by itself when a game starts, as 0.8.0 did.
- 8GB Mode keeps working when other payloads use the same area of the system, and Quit cleans up the part it used.
- NeoEnabler recognizes and replaces what another NeoEnabler version left in memory for Pro mode.

## 0.8.1

- Pro mode and 8GB Mode on firmware 14.42 contributed by [kildahldev](https://github.com/kildahldev). It needs a
  [version of ps-patch-system that supports 14.42](https://github.com/TheaCriminal/ps-patch-system/releases/tag/14.42v2).
- NieR Replicant patches (CUSA18742) contributed by [hanabiratachi](https://github.com/hanabiratachi)

## 0.8.0

- Experimental 8GB Mode for firmware 13.00 contributed by [arthurprogramming](https://github.com/arthurprogramming)
- Experimental 8GB Mode for firmware 12.02 contributed by [boykopovar](https://github.com/boykopovar)
- Implemented a cache to speed up patch sync drastically. Cache will be created after running this version for the first time. 

## 0.7.0

- Experimental 8 GB support for 12.20 contributed by [Serotoniner](https://github.com/Serotoniner)
- Experimental 8 GB support for 9.00 contributed by [nirajvenkat](https://github.com/nirajvenkat)

## 0.6.2

- 8GB Mode on firmware 10.01 (PS5 Pro), experimental. (Contributed by squallsama, who tested it with Bloodborne
  and other games.)
- 8GB Mode now works on firmware 10.01 and 12.70 together with ShadowMount+ and kstuff (12.70 confirmed with
  Bloodborne by jinxcase000). Before, it refused to start when another payload already used part of the memory
  area it needs; it now takes a free part of that area and leaves the other payload's part untouched.
- The Play button no longer refuses to start a game because a payload running under a system app (for example
  NPXS45093) was taken for an open game.

## 0.6.0

- Games installed on an external drive now appear in the Games page. Before, only games on the internal drive were
  listed, so with every game on a USB drive the page was empty.
- New patch entry flag `NeoRequires="120hz"`, alone or with the others (`pro,120hz`). Starting a game that has such an
  entry enabled turns on the 120 Hz video output, and closing the game turns it off again, as 8GB Mode does. If the
  output was already on, it stays on. Entries named "120 FPS" or "120 Hz" are recognised without the flag, and the
  panel shows a "120 Hz" tag on them.
- The Status card, the status page and the logs report now show the 120 Hz mode.
- A module patch Line can carry a Module attribute (for example Module="materialsystem_ps4.prx") to write into another
  module of the game from the same entry. The entry waits until every module it names is loaded.
- Only one frame rate entry ("60 FPS", "120 FPS" and similar) can be on per game and executable. Enabling one turns
  off the other.
- New CPU clock page: CPU boost holds every CPU core at its fastest state (3200 MHz) while a PS4 game runs and puts
  back any core the system lowers. Disable and Quit restore the clock captured for the game. The choice can be saved
  with the other settings. (Contributed by TheaCriminal.)
- Each patch entry now shows its author in the panel, and the patch search also matches the author.
- The Advanced card is always open, and 120 Hz video output is its first option.
- Disabling GPU boost when it was not applied now shows "GPU boost disabled" instead of the old status.
- Removed the firmware 13.60 community note from the 8GB Mode status; 8GB Mode is confirmed on 13.60.
- Experimental 8GB Mode on firmware 12.70. It is not tested on a console yet: if you are on 12.70, please report
  whether it works with the Test result form. (Contributed by jinxcase000.)

## 0.5.3

- New Advanced option: 120 Hz video output. It turns the ps-patch-system 120 Hz setting on or off from the panel.
  It lowers input lag, mainly with VRR, and some games can reach 120 fps. Contributed by TheaCriminal.
- GPU boost now detects a PS5 Pro and allows targets up to 2350 MHz on it. Other consoles keep the 2200 MHz limit.
  Contributed by TheaCriminal.
- GPU boost now re-applies the clock up to 10 times when the system resets it, instead of 3. After the boost holds
  for a while the count starts again, so leaving to the home screen several times no longer stops it.

## 0.5.2

- System dialogs, such as the save data window, open again while a game runs with 8GB Mode. Before, the game
  stopped responding when it opened one.
- Quit now restores ShellCore to its state before NeoEnabler, so 8GB Mode stays available when NeoEnabler starts
  again, including after an update. Before, it could ask for a reboot.
- Quit while a game runs with 8GB Mode no longer fails: NeoEnabler stops by itself once the game closes and its
  memory is restored.

## 0.5.1

- The web panel comes back after rest mode also when NeoEnabler kept running through it. NeoEnabler now checks
  every 10 seconds that the panel port accepts connections and opens it again when it does not.

## 0.5.0

- Patch entries for a module the game loads itself (AppElf ending in .prx or .sprx) are now applied. The patch
  system only patches the executable a game starts with.

## 0.4.1

- The web panel works again after rest mode without restarting NeoEnabler.
- NeoEnabler now shows as neo-manager.elf in the process list instead of payload.elf.
- 8GB Mode is available again when NeoEnabler starts after rest mode or after being closed without Quit. Before, the
  launch hook left by the previous run made it report "BeginAppMount2 call differs" until a reboot.
- Quitting and starting NeoEnabler again no longer runs out of launch hook space; before, 8GB Mode needed a reboot
  after a few restarts (four on 13.60).

## 0.4.0

- The 8 GiB memory feature is now called 8GB Mode in the panel and notifications.
- The games page now shows one card per game with Play, which starts the game, and Patches, which opens a window in
  the page with the game and update versions, the number of patches, a patch search and the patch checkboxes.
- Consoles whose browser cannot show the new page get a simpler panel with the same games, Play and patch pages.
- In a collection, enabling a patch that needs 8GB Mode for a game started from the collection menu now also
  switches the menu game to its 8GB Mode patch, since the memory is set when the collection starts. Patches without
  8GB Mode keep selecting the menu game patch without it.
- Patches that need 8GB Mode and were enabled in the ps-patch-system Patch Manager are now turned off when 8GB Mode
  is not available, and also when a game launch could not get 8GB Mode, before the game reads its patches.

## 0.3.5

- The 8 GiB memory mode now works without an HV unlock on firmware 13.20 and 13.60. It turns on automatically
  for enabled patches that need it. Bloodborne has reached Native 4K gameplay on both firmwares.
- Fixes an issue that could prevent 8 GiB from becoming available on 13.60.
- The memory status now shows "ready" when 8 GiB is available with no game running, "enabled" while active,
  and "unavailable" when it cannot be activated.
- GPU boost is now available on other firmwares when the console supports clock control. It is confirmed
  working on 13.20 and 13.60 and is off by default.

## 0.3.5-experimental

Historical experimental builds; the firmware query cache below was withdrawn before the final release.

- Cache the first successful actual firmware query for the manager lifetime; a failed or short sysctl response
  cannot replace a recognized 13.60 with zero while idle. A query that has never succeeded is shown as
  "firmware unavailable", rather than declaring the firmware unsupported.

- Distinguish 8 GiB availability from activity: supported and available while idle is "ready", an unavailable
  hook is "unavailable", and "not supported" is reserved for firmwares without a profile. Active 8 GiB remains
  "enabled". The memory transaction and launch hook are unchanged.
- Record the first 13.60 community report: Bloodborne reached Native 4K gameplay with 8 GiB enabled in the panel.

- Integrates the existing 13.20 no-HV DATA transaction into the manager and ports the launch profile to 13.60.
  Kernel TEXT is not read or patched by this path. The controller confirms POST/CLAIM/HELD before applying the
  extension and retains launch serialization until the global is restored after game teardown.
- Bloodborne on 13.20 reached gameplay with a reported 8192 MiB DMEM budget; the constructor value and automatic
  restoration were verified; the maintainer also confirmed Bloodborne gameplay at native 4K. 13.60 is checked against its ShellCore/libkernel dumps and now has one community report of Bloodborne
  Native 4K gameplay with 8 GiB enabled in the panel. These checks do not establish stability for every game or full backing coverage.
- Adds transaction, native shim, hook lifecycle and controller failure tests, and exposes DATA ownership,
  constructor and gate state in `/status`. Quit refuses while an owned DATA transaction is active.

- GPU boost is no longer limited to firmware 13.20. It is offered on every firmware where the `/dev/mp1` driver
  answers a clock read. Only 13.20 is tested: on other firmwares the clock request may fail or behave differently.

## 0.3.4

- The launch hook now finds the `ATTRIBUTE` offset in the app info at each launch instead of trusting the
  per-firmware table, which was never measured on 13.00. On 13.00 the hook read the wrong field, so every game
  started in base mode and resolution patches crashed it (Bloodborne at the splash screen, The Order at boot). The
  manager compares the app info with the game's `param.sfo` and tells the hook which offset to use. The table
  offset is still the fallback.
- The hook now asks the manager about every PS4 launch, not only when the table offset held the expected value.
- When NeoEnabler starts before ps-patch-system has set up its hook (both payloads sent together, or sent again),
  it now installs its hook as soon as ps-patch-system is ready, checking every 2 seconds. Before, the hook stayed
  off until NeoEnabler was sent again, so games started in base mode and Pro mode patches crashed them.
- The log shows the offset used for each launch (`launch: <title>: ATTRIBUTE ...`), and the app info around the known
  offsets when it differs from the table. The status page shows the last offset found (`attr_detected`).

## 0.3.3

**Collection games, such as Uncharted: The Nathan Drake Collection, require this version or newer.**

- Collections: the Games page allows one resolution entry for each game of a collection, told apart by the
  executable it patches (AppElf). Before, ticking a resolution of one game turned off the resolution of the other
  games of the same title ID. An entry without AppElf counts as `eboot.bin`.
- A collection starts in `eboot.bin`, which sets PS4 Pro mode for the other games it starts, so a resolution of
  another game crashed without a resolution of the `eboot.bin` game. Ticking one now also ticks the `eboot.bin`
  resolution with the same resolution in its name ("Game - 1440p (PS4 Pro mode)" matches "1440p (PS4 Pro mode)"),
  or the first one listed, when none is on. Unticking the last `eboot.bin` resolution also unticks the other games'
  ones. The panel says what else changed, and those entries are tagged with the game they need.
- The patch sync matches entries by Name, AppVer and AppElf, so two games of a collection with an entry of the
  same name keep their own entry. Before, the entry of one game replaced the other's.

## 0.3.2

- The patch sync now also uses the title IDs listed in each repository file (regions and special editions): the file
  of every listed title ID gets the patches, even when it names the game differently, and is created when missing.
  Before, a game whose file had another Title, or that had no file, only got a file under the repository file's own
  title ID, so the patch loader did not find the patches for other regions.
- A patch that needs 8 GiB is turned off when 8 GiB is not available (no hypervisor exploit, or an unsupported
  firmware): at start, when the 8 GiB state changes and at the launch of its game, with a notification. Before, the
  game started in Pro mode with the original memory.
- **Keep 8 GiB on** is cleared and saved when 8 GiB is not available, at start and when the state changes, so it
  does not stay on without effect. Turning it on is refused in that state, and launches no longer try to switch
  8 GiB on.
- The kernel log keeps only the last 128 KiB and the system overwrites it within seconds, so reports lost the
  NeoEnabler lines. NeoEnabler now also writes its own log to `/data/neo-enabler/neo.log` (rotated at 256 KiB to
  `neo.log.old`), with the console time, and copies the hook's `[NEO <title ID>]` launch lines and the crash report
  of a game from the kernel log into it. Every line has the console time to the millisecond and the seconds since
  the manager started, because the console clock is often wrong. The patch sync logs how long it took.
- The report also lists the size and a fingerprint (fnv64) of the `eboot.bin` of every game seen mounted, so two
  title IDs can be compared, and the ps-patch-system patch database version.
- NeoEnabler reads the kernel log four times a second and keeps every new line in `/data/neo-enabler/kernel.log`,
  so a report covers far more than the last 128 KiB the system keeps. The log is split in three files of at most
  30 minutes or 4 MiB (`kernel.log`, `kernel.log.1`, `kernel.log.2`), which keeps at least an hour unless a file
  reaches its size first. Repeated lines and the system's memory tables, authentication errors, mount and metadata
  dumps, resource dumps and service warnings are left out (a note once a minute counts them). IP and MAC addresses,
  e-mail addresses and account, user and device ids are removed. This is rule based, so check a log before posting it.
- **Show Logs**, the new **Download Logs** and **Save Logs** give one text: a report (version, firmware, hook
  state, 8 GiB, GPU, games and enabled patches), NeoEnabler's own log and the kernel log. Download Logs sends it as
  a file from `/logs/download`.
- The log text is cut at the newest 1 MiB, from a full line. Before, a kernel log above 1 MiB made the read fail.

## 0.3.1

- When the panel reports "unknown code in the hook area", the log now also records where the hook call points
  and what the hook area holds (addresses, read result, first differing byte, older NeoEnabler markers and the
  first bytes). Save Logs includes it, so the cause can be found from a report.

## 0.3.0

### Games page with automatic PS4 Pro mode and 8 GiB

- New **Games** page: every installed PS4 game that has a NeoEnabler patch for its installed version, with its
  icon, name, title ID, version (and whether an update is installed) and all of its patches with their
  descriptions. Tick a patch to enable it: it is written to the ps-patch-system settings at once, with no Patch
  Manager and nothing to save. A search bar finds games by name or title ID.
- **PS4 Pro mode and 8 GiB now follow the enabled patches of each game.** When a PS4 game starts, NeoEnabler checks
  its enabled patches: the game starts in Pro mode only when one of them needs it, and 8 GiB is switched on before
  the game starts only when one of them needs it. After the game closes, memory returns to the original 5.25 GiB.
  Every other game starts as usual. There is no limit on the number of games.
- Only one NeoEnabler resolution entry per game can be on: ticking one turns the others off.
- Patches that need 8 GiB are greyed out unless the console is on firmware 13.20 or 13.60 (pending testing) with
  the hypervisor exploit enabled.
- The NEO and 8 GiB on/off buttons are replaced by a collapsed **Advanced** section: Pro mode for every PS4 game,
  and keep 8 GiB on. Both are saved at once. A `memory_8gib=1` saved by an older version is ignored.
- The status shows the PS4 Pro mode of the running game, the 8 GiB state and the running game.
- The hook of an older NeoEnabler is replaced automatically. Quitting the manager stops the automatic Pro mode and
  8 GiB until it runs again.

### Automatic patch install

- At startup and with **Update Patches**, NeoEnabler downloads the patches from this repository and adds them to
  every ps-patch-system file of the same game (all regions, matched by the game title). Entries already there are
  updated and other patches are kept. An entry with the same patch lines under another name gets the repository
  name and description and stays enabled if it was. A game without a file gets a new one.
- Changed files are backed up first to `/data/neo-enabler/xml-backup/<date-time>/`; the last 5 backups are kept.
- Every step of the download and install is written to the system log.
- Every NeoEnabler patch entry now says what it needs (`NeoRequires="pro"` or `"pro,8gib"`). ps-patch-system
  ignores it.

### Game patches

- The 1080p entries were removed from every game.
- Driveclub: new **4K, 1620p render** entry (needs 8 GiB). 1440p: no more black flashes in the pause menu, and the
  frame rate no longer drops to 30 when a frame is late. Known issues: 4K with 1620p or 1800p render may show
  blocky artifacts in the clouds and on other surfaces; in native 4K, snow can show inside the car.
- The Order: 1886: the Native 4K 60fps entry runs with the original memory (no 8 GiB needed).

### GPU clock tab

- New **GPU clock** tab with a 1800–2200 MHz target slider, a live SMU clock reading, Apply boost and Disable.
  Uses the original MP1 driver on firmware **13.20 only**. Default is off, with a 2200 MHz target.
  Requests above 2200 MHz are rejected, including saved settings.
- GPU clock enable state and target are included in **Save Settings** (`/data/neo-settings`). Old settings files
  remain compatible. Settings writes use a flushed temporary file followed by rename.
- A saved GPU target is requested for a running/new PS4 game, independently of NEO and 8 GiB. The manager sends
  no repeated SET requests for ordinary SMU variation. Sustained resets to exactly 1800 MHz trigger bounded
  recovery after two policy polls, at most three times per game/manual Enable. Actual frequency can be below the target.
- Disable and Quit request the clock captured before applying boost to the running game. On game exit/transition,
  the system resumes its power policy; the next PS4 launch captures a new baseline. Restoration errors remain
  visible and block further boost requests until Disable succeeds.
- Added `GET /gpu/status` and GPU fields in `/status` and system logs. Form requests are bounded and read fully
  before applying settings; invalid GPU frequencies are rejected.
- The GPU clock tab is only shown on firmware 13.20 when the MP1 driver answers; elsewhere its page is not served.

## 0.2.1

- The manager writes every action and its result to the system log: startup, loaded settings, NEO on/off, 8 GiB
  requests and changes, Save Settings, errors and Quit, each followed by a `state:` line with the NEO hook and the
  8 GiB state. Lines start with `[NeoEnabler]` and are included when you use Save Logs (`/data/neo-logs.txt`).
- 8 GiB can only be turned on from firmware 13.20 (tested) or 13.60 (pending testing). On other firmwares the
  controls stay greyed out, the panel refuses the request and a saved 8 GiB setting is ignored. On 13.60 the panel
  shows that the firmware is pending testing.
- Notifications say "memory" instead of "budget" and "8 GiB enabled for PS4 games" instead of "for new NEO launches";
  the "no budget write needed" and "readback verified" notes are gone. Disabling 8 GiB says "original 5.25 GiB memory
  restored".

## 0.2.0

### 8 GiB PS4 Pro memory budget

Selects an 8 GiB PS4 Pro memory budget when the required kernel access is available. Detection uses
page permissions and verified kernel bytes, without depending on Byepervisor markers or a specific
hypervisor exploit. Without that access, the normal NEO feature remains available.

**The 8 GiB budget is disabled by default.** Enable it from the web panel and use Save Settings to
keep it across restarts. It is currently compatible with and tested on **firmware 13.20 only**.
Firmware 13.60 has verified offsets from kernel analysis but the application memory areas offset is
unverified and needs a hardware test. **If you are on 13.20 or 13.60, please test and report your
results.**

- Separate NEO and 8 GiB status indicators and controls. Disabling one keeps the other setting unchanged.
- Memory changes requested while a game is open wait until games are closed.
- Kernel layout checks, readback verification and rollback protect memory-budget changes. Unknown layouts are
  refused; normal NEO functionality remains available when the 8 GiB adjustment is unavailable.
- Shows each running PS4 game's reported DMEM budget.

### Persistent settings

Save Settings saves both NEO hook and 8 GiB state to `/data/neo-settings` on the PS5. Settings are
restored on the next manager startup. Without a settings file, NEO is enabled and 8 GiB is disabled.

### Firmware diagnostic

Save Diagnostic writes a JSONL metadata capture to `/data/neo-diagnostic.jsonl` on the PS5, for
extraction via FTP. The web panel also serves `GET /diagnostic` for direct access. This collects
firmware version, running games, driver presence and DMEM/FMEM queries without applying patches or
reading kernel code. Used to port the 8 GiB budget to other firmwares.

### System logs

Save Logs saves the last 1 MB of the kernel message buffer to `/data/neo-logs.txt` on the PS5, for
extraction via FTP. Show Logs opens the log in the browser.

### Web panel

- Renamed to NeoEnabler. New icon (black background, green text).
- Two-column grid layout with sticky header, inspired by PS4Mount.
- Save Settings and Quit moved to the header bar.
- Firmware version displayed in the header.
- 8 GiB controls are greyed out on unsupported firmwares.
- A second manager cannot change settings if the web-panel port is already occupied.

### Game patches

- New game: Driveclub (01.28), 1080p and 1440p in PS4 Pro mode, plus 4K with 1800p render and native 4K.
  **Driveclub 4K entries need the 8 GiB memory budget and are tested on firmware 13.20 only.**
- Bloodborne: native 4K in PS4 Pro mode (needs the 8 GiB memory budget, tested on firmware 13.20 only).
- The Order: 1886: new Native 4K 60fps entry with triple buffering. Vsync stays on (no tearing) and the frame rate goes
  up to 60 instead of dropping to 30. Uses the 60 FPS Unlock patch by illusion.
- The Order: 1886, Native 4K: fixed faint vertical stripes on characters under strong light.
- The Order: 1886, Native 4K: on-screen text, objectives and button prompts are no longer cut in the middle of the
  screen.
- The Order: 1886, Native 4K: fixed small black and grey blocks flickering on trees, bushes and other foliage, also
  visible as dark outlines on clothing edges.
- Bloodborne patches renamed to the same pattern as the other games ("1440p (PS4 Pro mode)" and so on). If you
  had one enabled, enable it again after updating the file.
- Patch descriptions in Bloodborne, Just Cause 3 and Resident Evil 6 rewritten in plain language.
- The game patch files only carry patches made in this project. Community patches (60 FPS, debug camera and
  others) were removed and stay available from their original authors.

### Build and CI

- The payload file is now named `neo-manager.elf`.
- Host unit tests cover page access, memory changes, automatic/manual controls and rollback.
- CI runs unit tests, firmware diagnostic toolkit tests, cppcheck, shellcheck, secret scan and CodeQL.
- README: explains how to add the patches to a patch file the game already has, and that every game needs its
  patch to work in PS4 Pro mode.

## 0.1.1

- The control panel shows whether a game runs in PS4 Pro mode in the same way as before on firmwares where that
  already worked. The new check from 0.1.0 is only used for games where the old one finds nothing.
- New README written as a user guide. Technical details moved to `docs/TECHNICAL.md`.

## 0.1.0

First public release.

- Makes PS4 games without PS4 Pro support start in PS4 Pro mode. Games with Pro support are not changed.
- Control panel at `http://<PS5 IP>:8765` and a "NEO Enabler" shortcut in the Media tab: turn PS4 Pro mode on or
  off and see the open PS4 game, its name and whether it runs in Pro mode.
- Fixed: the panel showed "No PS4 game running" on games that use the PS4 compatibility graphics driver.
- Turning it off also removes the hook of older NEO Enabler builds (v4).
- Game patches in `xml/` for Need for Speed Rivals, Resident Evil 6, Bloodborne, Just Cause 3, Battlefield 4,
  Killzone Shadow Fall and The Order: 1886.
- Firmwares 4.00 to 13.60 (tested on 13.20). Needs ps-patch-system loaded first.
