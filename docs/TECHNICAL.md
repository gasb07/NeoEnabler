# NEO Enabler: technical notes

Details for developers. The user guide is in the [README](../README.md).

## How it works

ps-patch-system copies its code to the start of the `SceShellCore` `eh_frame`, makes the module RWX and redirects
the `getAppInfo` call to its own hook. NEO Enabler chains onto that hook:

1. The manager takes the address of the `getAppInfo` call from the exact firmware profile (`src/pro_firmware.h`) and
   checks the instructions around it. When they differ, it searches for the call with the ps-patch-system patterns
   (4.00 and later). The call must point inside `eh_frame` (the ps-patch-system hook), otherwise the panel shows
   "ps-patch-system not loaded".
2. The shim (`src/shim.S`, position independent) is copied to the last 512 bytes of `eh_frame` and the call is
   redirected to it. The shim calls the ps-patch-system hook first. For PS4 title IDs it then posts the title ID and
   the app info address to the manager and waits up to 5 s for the answer: Pro mode or not, and the `ATTRIBUTE`
   offset in the app info. When the answer is Pro mode and `ATTRIBUTE` is exactly 2, it sets bit `0x00800000`
   (`kPS4Pro`) and logs `[NEO <title>] old>new` to klog.
3. Per-firmware values are filled into the shim at install time: the previous call target, `printf`, the
   `ATTRIBUTE` offset in the app info (`0x21c` up to 1.14, `0x26c` for 2.00 to 10.60, `0x1f4` for 11.00 to 12.70, `0x214` from
   13.00) and whether the app info is the third or fourth argument (fourth from 9.00).
   The profile offset was measured on 4.50, 8.00, 11.00 and 13.20 only. At each launch the manager reads the app info
   and looks for the `ATTRIBUTE` and `ATTRIBUTE2` values of the game's `param.sfo` at consecutive offsets
   (`src/attr_detect.h`). The profile offset wins when it matches, then the offsets of the other firmwares, then a
   single match. Without a choice, or without an answer, the shim uses the profile offset. The log line
   `launch: <title>: ATTRIBUTE ...` shows the matches and the offset used, followed by the app info bytes from
   `0x1c0` to `0x2a0` when the offset differs from the profile.
4. Every write happens with `SceShellCore` stopped (SIGSTOP) and is read back. Disabling points the call back to
   the ps-patch-system hook.
5. Disabling also removes the hook of NEO Enabler v4 when it is still in `SceShellCore` (fw 13.20). v4 overwrote
   124 bytes of ps-patch-system code (`eh_frame + 0x5cf`) and redirected the call at `eh_frame + 0x6bc` to them, so
   games kept launching in Pro mode while the panel showed "disabled". The original bytes are restored only when
   the exact v4 bytes are found (`src/legacy_v4.h`).
6. On first run it installs the `NEOE00001` ("NEO Enabler") shortcut in the Media tab, which opens the panel.

The shim overwrites unwind data at the end of `eh_frame`, as ps-patch-system does at its start. Rebooting the
console restores it.

Pro mode alone does not make any game work: every game tested broke without its fixes in `xml/` (display buffer
too small, corrupted layout, GPU hangs).

## Build

Dependencies: [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) (default `/opt/ps5-payload-sdk`, or set
`PS5_PAYLOAD_SDK`), `python3`, `xxd`.

```sh
./build.sh                  # builds build/neo-manager.elf
python3 tools/make_icon.py  # optional: regenerates assets/icon0.png (needs Pillow and the DejaVu Sans Bold font)
```

| File | Contents |
| --- | --- |
| `src/manager.c` | Payload: web panel, notification, Media tab shortcut |
| `src/shellcore_hook.h` | Call site scan, cave, install and removal of the hook |
| `src/legacy_v4.h` | Detection and removal of the NEO Enabler v4 hook |
| `src/shim.S`, `src/shim.ld` | Hook code, linked at 0 and copied to the cave |
| `src/dynlib.h`, `src/proc.h` | Headers from ps-patch-system (`shared/`) |
| `tools/gen_shim.py` | Generates `build/shim_data.h` (shim bytes and data field offsets) |
| `tools/make_icon.py` | Draws `assets/icon0.png` |
| `xml/` | Game patches |

## Releases

GitHub Actions (`.github/workflows/build.yml`) builds every push and pull request with the PS5 Payload SDK
release set in `SDK_VERSION`, and keeps `neo-manager.elf` as a build artifact.

To publish a release:

1. Set the new version in `src/manager.c` (`#define VERSION "NEO Enabler manager X.Y.Z"`).
2. Rename the `## Unreleased` section of `CHANGELOG.md` to `## X.Y.Z` (plain description of the changes for users)
   and commit both.
3. Tag the commit and push the tag:
   ```sh
   git tag vX.Y.Z
   git push origin vX.Y.Z
   ```

The workflow checks that the tag matches `VERSION` and that `CHANGELOG.md` has a section for it, builds the payload
and creates the GitHub release with that section as the description and `neo-manager.elf` and its SHA-256
checksum attached.

## Web panel

| Route | Effect |
| --- | --- |
| `GET /` | Independent NEO and 8 GiB states/controls, open PS4 games and reported DMEM |
| `POST /enable`, `POST /disable` | Installs or removes the hook (disable also removes the v4 hook) and notifies on the PS5 |
| `POST /memory/enable`, `POST /memory/disable` | Selects 8 GiB or restores the original budget, independently of the hook; defers actual writes while a game is open. Refused on firmwares without a budget layout (see `src/neo_budget_data.h`) |
| `POST /quit` | Stops the panel and keeps the hook state |
| `GET /status` | Plain text: version, 8 GiB state/automatic policy/result, hook state, firmware and open games with reported DMEM |
| `GET /diagnostic` | JSONL metadata capture (same format as `diagnostics/neo_diagnostic.c`): firmware, SDK, running games, driver presence, DMEM/FMEM queries. No patches applied, no kernel TEXT reads |

- Starting the manager enables the hook. The panel shows "enabled" while the v4 hook is present.
- Changes apply to games launched afterwards. Rebooting the console removes the hook and the panel.
- The panel port is bound before changing either setting. Sending another manager while that port is occupied
  reports the conflict and exits without changing the hook or budget.
- Open games: `eboot.bin` processes that load a PS4 graphics driver, named from the `TITLE` in
  `/system_data/priv/appmeta/<title ID>/param.sfo`. `libSceGnmDriverForNeoMode` means Pro mode and `libSceGnmDriver`
  means base mode. Some games load `libSceGnmDriverCompat1` instead (The Order: 1886 on 13.20, while Battlefield 4
  loads the Pro driver on the same firmware), with the same name in both modes, and then the mode comes from the
  `kPS4Pro` bit of the launch attribute (offset 0x28 of `sceKernelGetAppInfo`, checked on 13.20).
- The panel has no authentication: any device on the local network can use it.
- Log: every action and its result go to the kernel log with the prefix `[NeoEnabler]`, followed by a `state:` line
  (NEO hook, v4 hook, actual and requested 8 GiB state). Show Logs, Download Logs and Save Logs give a report, NeoEnabler's own log (`/data/neo-enabler/neo.log`) and the kernel log it keeps (`kernel.log`, polled four times a second); Save Logs writes it to `/data/neo-logs.txt`.

## No-HV 8 GiB budget (0.3.5)

The manager selects the DATA backend of the exact firmware version (`src/neo_budget_data.h`). It reads the actual firmware from
`machdep.upd_version`, validates the ShellCore BeginAppMount2 function, exact call, import stub, GOT target and
libkernel wrapper, and installs the retained shim in a fresh padding reservation. Userland pages must already
be RWX. Installation and detach confirm ShellCore's stopped state using the bounded KERN_PROC_PROC enumeration;
partial call writes are rolled back before resumption. The last free slot is used and slots of other payloads are skipped. Quit clears the
slot unless a thread is still inside the shim.

After a successful target mount the POST/CLAIM/HELD exchange establishes the pre-constructor barrier. The DATA
transaction rechecks container identity and eligibility before changing extension byte+3 from zero to `0xc0`.
This is a 3 GiB increment for the reference stock configuration, not an 8 GiB increment. The global stays owned
for the game's lifetime, with the gate retained against another mount. The constructor must report
`field38=0x24c000000`; the running game separately reports its budget via `kern.app.dmem_size_pid`.

After confirmed teardown, no game process and no active shim callback, rollback restores the original global
before clearing dirty and releasing the gate. A deadline or changed identity does not authorize an uncertain
rollback: the controller retains ownership, blocks further mutation and reports that a reboot is required.
Quiescent teardown can still recover the global. Quit refuses while the transaction is owned or recovery is blocked.
All SDK reads/writes and mailbox polling run in the HTTP loop, without a concurrent kernel-pipe worker.

The older TEXT implementation and its tests remain as legacy code for the non-DATA selection. It is not
probed as a fallback after a supported DATA hook fails. A reboot is required before switching from an old
TEXT memory payload to this implementation, since DATA identity cannot attest to untouched protected code.

See [8GB-NO-HV-1360.md](8GB-NO-HV-1360.md) for offsets, input identities and limits and
[VALIDATION-0.3.5-experimental.md](VALIDATION-0.3.5-experimental.md) for the console regression.

## Game patches

The files in `xml/` use the ps-patch-system format. The patch system looks for `<TITLE ID>.xml`, so rename the
file when copying it to `/data/user/patches/xml_orbis/`, for example `Bloodborne_CUSA00900.xml` becomes
`CUSA00900.xml`. Enable the entries in the Patch Manager or in `!_settings.xml`. Hashes are computed by the patch system from the file
name, entry name, title, ELF and app version, so renaming an entry changes its hash.

The patch system only patches the executable a game starts with. An entry whose `AppElf` is a module the game loads
itself (a name ending in `.prx` or `.sprx`, for example `PreyDll.prx`) is applied by the manager: when the game
process appears it reads the enabled module entries, waits up to 120 s for each module to load, writes the lines at
the module base plus `Address` (an offset in the module) and reads them back. Supported line types: bytes, byte,
bytes16, bytes32, bytes64, float32, float64 and utf8. The result is logged as `modules:` lines.

| Game | File | Enable | Result |
| --- | --- | --- | --- |
| Need for Speed Rivals 01.04 | `NeedForSpeedRivals_CUSA00168.xml` | one resolution: `7f4ee42f` 4K or `fc7fe6b6` 1440p | native 4K or 1440p |
| Resident Evil 6 01.01 | `ResidentEvil6_CUSA03856.xml` | one resolution: `86499dd1` 1440p or `05789f48` 4K | 1440p or native 4K (small Capcom logo in 4K) |
| Resident Evil 6 01.01 (CUSA03840) | `ResidentEvil6_Region2_CUSA03840.xml` | one resolution: `4aaa383c` 1440p or `c99b3aa5` 4K | same patches at the addresses of the CUSA03840 executable; its own Title and a file name listed after the CUSA03856 one keep the patch sync from mixing the two |
| Bloodborne 01.09 | `Bloodborne_CUSA00900.xml` | one resolution: `e7fcd40e` native 4K, `32931f2f` 1800p, `f0e950ea` 1620p or `0e99b4ca` 1440p | up to 1620p, or 1800p and native 4K with 8GB Mode (1800p: private heap +1.5 GiB, privateB +1 GiB; native 4K: private heap +512 MiB, privateB +1 GiB) |
| Just Cause 3 01.05 | `JustCause3_CUSA01493.xml` | one resolution: `1575f9b2` 1440p or `9644fb2b` 4K, + `fd9434a8` Offline mode | 1440p or native 4K |
| Battlefield 4 01.24 | `Battlefield4_CUSA00049.xml` | one resolution: `f9ec0351` 1440p, `079ce771` 1620p, `3ad0f441` 1800p or `7add01c8` 4K | 1440p, 1620p, 1800p (stable 60 fps) or native 4K (~49 fps) |
| Battlefield Hardline 01.09 | `BattlefieldHardline_CUSA00625.xml` | one resolution: `e7de2901` 1440p, `19aecd21` 1620p, `24e2de11` 1800p or `64ef2b98` Native 4K | 1440p, 1620p, 1800p or native 4K |
| Killzone Shadow Fall 01.81 | `KillzoneShadowFall_CUSA00190.xml` | one resolution: `8c299cea` 1440p, `725978ca` 1620p, `4f156bfa` 1800p or `0f189e73` Native 4K | 1440p, 1620p, 1800p or native 4K (below 60 fps) |
| The Order: 1886 01.02 | `TheOrder1886_CUSA00785.xml` | one resolution: `6378fc73` Native 4K or `d753e8d4` Native 4K 60fps | native 4K (small one-frame edge sparkles may remain while moving). Native 4K 60fps adds triple buffering: third display buffer in the free GpuStack tail of the Native 4K entry, flip index remapped per frame, the GPU waits for a free buffer only at the display pass; vsync on, 30 to 60 fps |
| Dark Souls II: Scholar of the First Sin 01.02 | `DarkSoulsII_CUSA01760.xml` | one resolution: `545d1bc6` 1440p, `aa2dffe6` 1620p, `9761ecd6` 1800p or `d76c195f` Native 4K | base PS4 game (1080p, D3D11-like layer over Gnm, SDK 2.00): display buffers in ALT layout with the Pro size and slice, flipMode 1, color fast clear and depth HTILE off (0x12a1dd2), memory type bits removed from the buffer descriptors because they are address bits in Pro mode; the application size (0x9ee3ca, 0x9ee3e0), swapchain size and display mode list set the target and every render target scales from it; the graphics heap (0x9ee209) grows from 1536 MiB to 1792, 1920, 2176 or 2560 MiB. The game maps 3351 MiB of direct memory at 4K, against 5120 MiB in PS4 Pro mode |
| Final Fantasy XII The Zodiac Age 01.08 | `FinalFantasyXII_CUSA05532.xml` | one resolution: `dae9f06d` 1620p, `e7a5e35d` 1800p or `a7a816d4` Native 4K, plus `5795a7a3` 60 FPS (alone or with any resolution) | native PS4 Pro game: 2560x1440 scene, 3840x2160 output. The resolution entries change only the Pro scene size (0xa344a5); the video memory pool adds blocks by itself, and with native 4K the game maps about 4630 MiB of its 5120 MiB. 60 FPS is ps4-ffxii-60fps 1.1 by bigbanana23 (MIT), lines unchanged: code in the padding after the executable code (0x27a83e0) and hooks at the places that count time in 30 fps steps. |
| Final Fantasy XII The Zodiac Age 01.08 (CUSA05531, CUSA05497, CUSA08116) | `FinalFantasyXII_Region2_CUSA05531.xml` | one resolution: `adce6d63` 1620p, `90827e53` 1800p or `d08f8bda` Native 4K | same scene size patch, found by its bytes (`mask` line) because the code is at other addresses in these executables; when the bytes are missing nothing is written and the game stays at 1440p. No 60 FPS: its lines are fixed addresses of the CUSA05532 executable. Its own Title and a file name listed after the CUSA05532 one keep the patch sync from mixing the two. Hashes are for `CUSA05531.xml` |
| RAGE 2 01.10 | `Rage2_CUSA10300.xml` | one resolution: `b30adb74` 1440p, `4d7a3f54` 1620p, `70362c64` 1800p or `303bd9ed` Native 4K | native PS4 Pro game: 1080p output, dynamic resolution down to 60%. One value (0x1826cc2) sets the display buffer size, and the scene, its render targets and the light grid read their size from it. The minimum scene scale (0x183393a) goes from 0.6 to 1.0: with 4K output alone the scene stayed at 2304x1296. 1620p also sets the display pitch to 2944 (0x121712f), because 2880 is not a multiple of 128. With native 4K the direct memory in use ends at about 4315 MiB of 5376 MiB |
| RAGE 2 01.10 (CUSA10339, CUSA14826, CUSA14827) | `Rage2_Region2_CUSA10339.xml` | one resolution: `b3f6d857` 1440p, `4d863c77` 1620p, `70ca2f47` 1800p or `30c7dace` Native 4K | same patches, found by their bytes (`mask` lines) because these executables were not checked; a line whose bytes are missing is not written. Its own Title and a file name listed after the CUSA10300 one keep the patch sync from mixing the two. Hashes are for `CUSA10339.xml` |
| Dark Souls III: The Fire Fades Edition 01.03 | `DarkSoulsIII_CUSA07439.xml` | one resolution: `30827e19` 1440p, `cef29a39` 1620p, `f3be8909` 1800p or `d9e71edd` Native 4K with 8GB Mode | native PS4 Pro game: 1440p to 1800p, or native 4K with 8GB Mode (graphics private heap +2.5 GiB) |
| Driveclub 01.28 | `Driveclub_CUSA00093.xml` | one resolution: `8cdf7724` 1440p, `bbc9dc87` 4K with 1620p render or `37ba5d63` 4K with 1800p render | native 1440p, or 4K output with 1620p or 1800p render (they fit the stock budget with +384 and +448 MiB render memory and +64 MiB MagicMemory; the native 4K entry was removed on 2026-10-28 because of cloud artifacts in every 4K output and its +1 GiB render memory need). 1440p and 4K entries use an adaptive flip: vsync when the frame is on time, immediate flip when it is late (the game's own late-frame flip mode hangs the GPU in PS4 Pro mode); every entry also carries illusion and u/Charlie_Muggins' 60 FPS 2.0 deltatime lines (0x1184800, 0x1184725, 0xa6306e): above 30 fps the game logic otherwise advances a fixed 1/30 s per frame and runs at double speed (issue #27) |
| Sleeping Dogs: Definitive Edition 01.01 | `SleepingDogsDefinitiveEdition_CUSA01111.xml` | one resolution: `3e86be10` 1440p, `b5ab6c71` 1440p 60fps, `c0f65a30` 1620p, `9d79ba91` 1620p 60fps, `fdba4900` 1800p, `9cca9281` 1800p 60fps, `bdb7bc89` Native 4K or `099ca82e` Native 4K 60fps | 1440p to native 4K. The 60fps entries add triple buffering (a third swapchain target, back buffer index cycling 0-2, vsync on) and illusion's 60 FPS Unlock; video heap +512 MiB. Every entry also fixes a game race that crashed the load at random (a thread object on the stack, moved to static memory) |
| Uncharted: The Nathan Drake Collection 01.02 | `UnchartedTheNathanDrakeCollection_CUSA02320.xml` | one resolution per game: Uncharted 1 (`eboot.bin`) `d0451c04` 1440p, `5c867f88` 1620p, `c03b7ff4` 1800p `587bcd5d` Native 4K or `67b4a754` Native 4K with 8GB Mode; Uncharted 2 (`big2-ps4_Shipping.elf`) `c44dac36`, `25f016fa`, `2fad03e6` or `e493ae0f` or `78b0f5c6` (Native 4K with 8GB Mode); Uncharted 3 (`big3-ps4_Shipping.elf`) `0f645e9f`, `a18bfaf7`, `0c95d93f` or `efebe61e` or `450336ab` (Native 4K with 8GB Mode) | 1440p, 1620p, 1800p or native 4K. The collection menu runs in Uncharted 1, and Uncharted 2 and 3 inherit its PS4 Pro mode, so their entries need an Uncharted 1 entry on. The game asks for 472 MiB of extra direct memory at most (more fails); 1800p and 4K take the unused part of the Render Buffer pool, and 4K also 200 MiB (Uncharted 3: 300 MiB) of the texture pool, for the render target heap (about 1370 MiB used at 4K). The Native 4K entries with 8GB Mode keep the full texture pool and grow the render target heap (Uncharted 1 and 2: +256 MiB, Uncharted 3: +128 MiB, held below the 4 GiB Garlic window) |
| The Evil Within 01.06 | `TheEvilWithin_CUSA00203.xml` | one resolution: `c55a4799` 1440p, `0666b089` 1800p or `2c3f275d` Native 4K with 8GB Mode | 1440p, 1800p, or native 4K with 8GB Mode. Display buffers in ALT layout with their texture descriptors also marked ALT (the loading screen reads the display), fast clear and HTILE off, Pro-mode hang fixes (texture/buffer memory type bits, occlusion predication), scene targets and fixed 1920x1080/1920x768 sizes scaled. Render targets live in the Garlic video memory pool (2390 MiB): +512 MiB at 1440p, +768 MiB with the CPU map heap 256 MiB smaller at 1800p (the stock budget allows about +576 MiB), +1536 MiB at 4K (8GB Mode) |
| The Evil Within 2 01.05 | `TheEvilWithin2_CUSA06166.xml` | one resolution: `90e93e3c` 1620p, `ada52d0c` 1800p or `87fcbad8` Native 4K with 8GB Mode | native PS4 Pro game: the Pro-mode render size index (0x112d97e, table of sizes: 21 = 2880x1620, 20 = 3200x1800, 16 = 3840x2160) replaces 2240x1260. Render targets live in the shared video memory pool (2560 MiB + 512 in Pro mode): +256 MiB at 1620p and 1800p (the stock budget leaves about 300 MiB), +1000 MiB at 4K (8GB Mode, 4072 MiB) |
| Dragon's Dogma: Dark Arisen 01.01 | `DragonsDogmaDarkArisen_CUSA07340.xml` | `a5e8351f` Native 4K | native PS4 Pro game: its Pro-mode display and render size (0x148fb37, 2560x1440) becomes 3840x2160; the game's fixed memory already fits 4K |
| Mad Max 01.06 | `MadMax_CUSA00054.xml` | one resolution: `74bf2089` 1440p, `b783d799` 1800p or `f78e2210` Native 4K; optional `28908482` V-Sync off | V-Sync off: the import stub of sceGnmSubmitAndFlipCommandBuffers jumps to a small cave that sets flipMode 2. Resolution: display buffers in ALT layout (CB_COLOR_INFO bit 31 and slice) with the ALT size, flipMode 1, fast clear off, HTILE off in Gnm and in the game's own depth surface setup, which sets it again; renderer and display default sizes (1920x1080) replaced |
| Mad Max 01.06 (CUSA00103) | `MadMax_Region2_CUSA00103.xml` | one resolution: `2e713153` 1440p, `ed4dc643` 1800p or `ad4033ca` Native 4K, plus `134b04b1` 60 FPS Unlock and optional `725e9558` V-Sync off | same patches; in this executable the default size writes are 0x70 bytes further (0xe8e335 to 0xe8ef46); its own Title and a file name listed after the CUSA00054 one keep the patch sync from mixing the two |
| inFAMOUS Second Son 01.07 | `inFAMOUSSecondSon_CUSA00004.xml` | `9007b85c` 4K checkerboard | native PS4 Pro game: its Pro render size 3200x1800 (checkerboard buffer 1600x1800) becomes 3840x2160 (1920x2160), at startup and in the mode setter that runs when the settings load |
| NieR:Automata 01.06 | `NieRAutomata_CUSA04480.xml` | one resolution: `883a66da` 1440p, `764a82fa` 1620p or `4b0691ca` 1800p | native PS4 Pro game: its Pro render and display size (1920x1080) becomes the target size; the render-target heap (GRAPHIC VRAM) and its parent pool grow by 336 MiB, all the direct memory the game leaves free; a frame setup thread waits for the middleware object the slower boot creates later. Native 4K display hangs the GPU in gameplay (cause not found) |
| Watch Dogs 01.05 | `WatchDogs_CUSA00021.xml` | one resolution: `7370d094` 1440p, `8d0034b4` 1620p, `b04c2784` 1800p or `f041d20d` Native 4K, plus `ea7939f7` 60 FPS (triple buffering, needs one of them) | display buffers in ALT layout set by a command-buffer walker on both submit calls, flipMode 1, fast clear off, HTILE off; HTILE-only depth clears redirected to a real D32 clear, MSAA depth included (all samples); legacy texture memory-type bits cleared; renderer GPU pool +384 MiB (+512 MiB at 4K) and the fixed 210 MiB render-target heap grown to 448/544/600/768 MiB, which otherwise overlaps live targets above 1080p; 60 FPS sets the video flip rate to 60 Hz (0x1e3669a); 60 FPS (triple buffering) also adds a third display buffer (display object 0x98 -> 0xe0 bytes, index 0-2, RegisterBuffers with three), whose code is in each resolution entry |
| Watch Dogs 2 01.18 | `WatchDogs2_CUSA04294.xml` | one resolution: `d826731f` 1440p, `2656973f` 1620p, `1b1a840f` 1800p or `5b177186` Native 4K; `ab2ac0f1` 60 FPS or `a0529df8` 120 FPS (the same line; one of them) combines with any of them | 60 FPS: sceVideoOutSetFlipRate argument 1 -> 0 (60 Hz). Resolutions: native PS4 Pro game: the per-view half resolution flag of temporal filtering is cleared (full width scene instead of the checkerboard), launch config render size set per entry, both transient render target pools doubled; the depth of field depth downsample compute and both half resolution color pixel shaders (the normal one and the one used while aiming), which keep half size outputs but read the now full width inputs at output coordinates (a 2x ghost of the scene), are patched in GPU memory at bind time to read at 2x; the water glint clear compute fills its depth redirect map with 0 instead of -1 (at native resolution that map shares memory with two R11G11B10 textures, where -1 became Inf/NaN and tinted the near sea green or orange) and the glint pixel shader is patched at bind time to always use its own pixel, read at 2x in the full size depth |
| Thief 01.02 | `Thief_CUSA00252.xml` | one resolution: `ac310131` 1440p, `5241e511` 1620p, `6f0df621` 1800p or `2f0003a8` Native 4K | resolution set in both writers (startup setter and renderer init); display surfaces get the Pro layout and size, flipMode 1, fast clear and depth HTILE off |
| Tomb Raider: Definitive Edition 01.01 | `TombRaiderDefinitiveEdition_CUSA00107.xml` | one resolution: `ae85c23b` 1440p, `50f5261b` 1620p, `6db9352b` 1800p or `2db4c0a2` Native 4K | display surfaces in ALT layout (also in their texture descriptors), flipMode 1, 1D tiling on the other color targets, fast clear and depth HTILE off, the render target clear (which only filled the CMASK) fills the color memory instead; Pro-mode hang fixes (texture/buffer memory type bits, occlusion predication); display, depth, VideoOut and relative render target sizes set; the per-frame ring pool (render targets and TressFX per-pixel lists, 288 MiB) scales with the pixel count (530/666/818/884 MiB); Native 4K uses 5 TressFX nodes per pixel instead of 8 |
| Dragon Age: Inquisition 01.12 | `DragonAgeInquisition_CUSA00220.xml` | one resolution: `db678b5d` 1440p, `25176f7d` 1620p, `185b7c4d` 1800p or `585689c4` Native 4K, plus `a86b38b3` 60 FPS or `a31365ba` 120 FPS (one of them, alone or with any resolution) | Frostbite, same renderer as Battlefield Hardline: display textures (reached through the renderer views) in ALT layout, also in their texture descriptors, with the CMASK/FMASK moved to a tail added at allocation; display pitch rounded up to 128 pixels (1620p uses 2944, also in the VideoOut buffer attribute); flipMode 1, 1D tiling on color and depth targets, depth HTILE off; output size and ResolutionScale 1.0 set; render target region 64 -> 128 MiB. 60 FPS: flip rate 0, MaxSimFps 60 and variable sim tick time at the end of each load, SetWindowModeMargins call removed (by illusion), and TemporalLoddingFirstDeltaTime 0.02 s -> 0.0083 s (the 50 Hz cap on objects within 2 m repeated one frame in six at 60 fps) |
| Middle-earth: Shadow of Mordor - Game of the Year Edition 01.05 | `MiddleEarthShadowOfMordorGOTY_CUSA02152.xml` | one resolution: `f46857e7` 1440p, `0a18b3c7` 1620p, `3754a0f7` 1800p or `7759557e` Native 4K | native PS4 Pro game that already outputs 3840x2160; the Pro quality mode caps the dynamic render scale at 0.5 (table row 1 at 0x1bc4c60); the patch sets that cap to the target height / 2160 and makes the per-frame scale equal to the cap (no dynamic drops) |
| Alien: Isolation 01.04 | `AlienIsolation_CUSA00363.xml` | one resolution: `91cbbac1` 1440p, `6fbb5ee1` 1620p, `52f74dd1` 1800p or `12fab858` Native 4K, plus `e2c7092f` 60 FPS or `e9bf5426` 120 FPS (one of them, alone or with any resolution) | base PS4 game: engine settings sizes (0x9ede40, ints and floats) set to the target, display render target in ALT layout with 64 KiB alignment, flipMode 1, color fast clear and depth HTILE off, GPU pool 0x60000000 -> 0x7c000000 above 1440p, AA type (settings 0x1c1b660 + 0x1ea8) SMAA T1x (2) -> T2x (3) at its three writers 0x98c0de, 0x992d42, 0x996395; 60 FPS sets the flip rate to 0 at display setup (0x1022c6c, Jao) and in the runtime setter 0x9740e0 that sets 30 Hz again in gameplay, and triple buffering: display buffer count argument at 0x9711e2 2 -> 3 (the display setup, RegisterBuffers and the flip index all use it) |
| Dishonored Definitive Edition 01.03 | `Dishonored_CUSA02218.xml` | one resolution: `66ebdd3c` 1440p, `a5d72a2c` 1800p or `e5dadfa5` Native 4K, plus `ffe2345f` 60 FPS (triple buffering, alone or with any of them) | Unreal Engine 3: GScreenWidth/Height (static data) becomes the target size and feeds the engine resolution, viewport and display; display buffers in ALT layout with sizefix while they are created, flipMode 1, fast clear off, HTILE off in the Gnm depth constructor and in the engine surface setup; 1800p and Native 4K grow the video memory pool by 384 MiB; triple buffering sets 3 display buffers in the device constructor (every user of the count is generic) and flip rate 0 |
| Dishonored 2 01.07 | `Dishonored2_CUSA03642.xml` | one resolution: `5b668a51` 1620p, `662a9961` 1800p or `26276ce8` Native 4K, plus `d61add9f` 60 FPS or `dd628096` 120 FPS (the same lines; one of them) and `f03d75db` Skip intro videos (alone or with any of them) | native PS4 Pro game: the Pro output size (2560x1440 on a 4K TV) becomes the target size; Native 4K pins the dynamic resolution floor (rs_minimumResolutionScale) at 1.0; the TXAA current-frame weight goes from 0.1 to the engine cap 0.2; 60 FPS sets flip rate 0 (the game already has 3 display buffers); the intro videos are not queued |
| Prey 01.12 | `Prey_CUSA04482.xml` | one resolution: `34074c89` 1620p, `094b5fb9` 1800p or `4946aa30` Native 4K, plus `b97b1b47` 60 FPS and `9f5cb303` Skip intro videos (alone or with any of them) | native PS4 Pro game, all entries patch `PreyDll.prx` (applied by the manager, 0.5.0+): Pro output and render size set in the size function, overload scene manager minimum scale 1.0, WriteCombined heap extra x4 (x8 for Native 4K), r_Width/r_Height registered at the target size and protected from neo.cfg (flag 0x40000 plus a Set(int) guard), so in-world touch screens map the cursor correctly; 60 FPS sets flip rate 0; the logo and legal videos are not queued |
| Titanfall 2 01.13 | `Titanfall2_CUSA04027.xml` | one resolution: `8b7a58d4` 1620p, `b6364be4` 1800p or `f63bbe6d` Native 4K | native PS4 Pro game made of modules (eboot.bin is a loader), so every entry is a module entry (AppElf `engine.prx`, NeoEnabler 0.6.0). The Pro render size 2560x1440 is four immediates in `engine.prx` (`0x170408`, `0x170412`, `0x17041f`, `0x170427`). Dynamic resolution (`dvs_enable`, `dvs_scale_min`) is locked by lines with `Module="materialsystem_ps4.prx"`: the two cvar default strings (`0x5a7c8`, `0x5a820`) and the cvar values (`0x39334b0`, `0x3933540`). The render targets are not in the 750 MiB video pool, so the pool is not changed (a larger pool froze 4K) |
| Ratchet & Clank 01.09 | `RatchetAndClank_CUSA01047.xml` | one resolution: `bf94fcbb` 1728p, `23a1f67d` 1872p or `e7fe0bd9` Native 4K | native PS4 Pro game: the Pro target size pair at 0x1aee1ee (2560x1440) becomes 3072x1728, 3328x1872 or 3840x2160; widths that are not a multiple of 256 break the image |
| Yakuza 6: The Song of Life 01.05 | `Yakuza6TheSongOfLife_CUSA09660.xml` | one resolution: `0c6b85ec` 1440p, `f21b61cc` 1620p, `cf5772fc` 1800p or `e50ee528` Native 4K with 8GB Mode, plus `7f673602` 60 FPS (alone or with any of them) | output and render size set from the target; light tile grid (0x168ff3e) sized W/32 x ceil(H/32) with its buffers; the culling CS and tiled lighting PS read the tile row stride from a CPU-written constant, so a hook on a frequent call (0x10abade, cave 0x2d473d0) replaces that load with the target tile count at six fixed shader pool offsets (pool base per resolution), checking each site first; the save screenshot texture keeps its original size; Native 4K grows the direct memory pool total from 0x7c000000 to 0xac000000 (+768 MiB to the main heap) and needs 0.5.2 for system dialogs under 8GB Mode; 60 FPS sets the flip rate to 0 in the flip function (0x146bf24) |
| Shadow of the Colossus 01.01 | `ShadowOfTheColossus_CUSA08809.xml` | one resolution: `31f5ba0f` 1620p, `0cb9a93f` 1800p or `4cb45cb6` Native 4K | native PS4 Pro game: its Pro render size (0x495d5b/0x495d76, 2560x1440) becomes the target while the 3840x2160 display buffers stay; the dedicated render target pool (0x49b760, 0x23d10000) is too small above 1440p (allocation failure at 0x412820, then int 0x41), so it grows to 0x3c000000 for 1620p/1800p and 0x44800000 for 4K (measured 4K peak 0x443ce000); fits stock memory |
| Dragon Quest XI S 01.01 | `DragonQuestXIS_CUSA18600.xml` | one resolution: `81f22225` 1440p, `7f82c605` 1620p, `42ced535` 1800p or `02c320bc` Native 4K | UE4 game: Pro mode keeps a 1920x1080 output at 100% screen percentage; the r.PS4Allow4kOutput check (0x20bd279) is forced so the output becomes 3840x2160; for 1440p/1620p/1800p the game screen percentage setter (0x14c1330, called when gameplay loads) is redirected through two 16-byte padding caves (0x609dc0, 0x60b3d0) to a fixed 66.67/75/83.33% |
| Metal Gear Solid V: The Phantom Pain 01.16 | `MetalGearSolidVThePhantomPain_CUSA01154.xml` | one resolution: `68e390a1` 1440p, `0baef6c1` 1620p, `680ceb91` 1800p, `d02dcc6a` Native 4K or `4001c3c0` 4K checkerboard | native PS4 Pro game: the display config (0x982200) picks a profile table at 0x2bd15e0 (3840x2160 display, 1280x1440 checkerboard render) when the output is above 1080p in Pro mode; the render pair is raised to the target; the native entries also replace `lea r14,[rbp-0x60]; mov [rbp-0x38],ebx` at 0x9822d3 with a call to a cave (0x3990000) that stores 0 in the profile's checkerboard flag, so the scene renders full width without 2x depth MSAA and alternating sample locations |
| Spyro Reignited Trilogy 01.03 (APP_VER 01.00, VERSION 01.03) | `SpyroReignitedTrilogy_CUSA12125.xml` | one resolution: `e4ba9c70` 1620p, `d9f68f40` 1800p or `99fb7ac9` Native 4K | native PS4 Pro game (Unreal Engine 4): its `PS4_Neo` device profile sets `r.ScreenPercentage=133.33` on a 1920x1080 output (2560x1440 render). The 3840x2160 display size, which the engine only uses with `r.PS4Allow4kOutput` on, is enabled in both copies of the display size getter (0x122734a, 0x1228a2e). The screen percentage fraction getter (0x2b5dc66) returns a fixed 0.75, 0.8333333 or 1.0 of that output |
| Rayman Legends 01.01 | `RaymanLegends_CUSA00069.xml` | one resolution: `6d4d183c` 1440p, `933dfc1c` 1620p, `ae71ef2c` 1800p or `ee7c1aa5` Native 4K | UbiArt game: the display setup sets the screen size through 0xa7bf40 (0x90f4a8/0x90f4ad) and every render target scales from it; the two display buffers (RenderTarget::init calls 0x90f56a/0x90f637) get the Pro layout, slice, size and 64 KiB alignment; the scene composite reads the display buffers through textures built by the wrapper tail jump 0x914a39 to Texture::initFromRenderTarget, so the ALT bit is copied into the texture; flipMode 1, fast clear and depth HTILE off; fits stock memory |
| Mafia: Definitive Edition 01.04 | `MafiaDefinitiveEdition_CUSA18097.xml` | one resolution: `7b87f71e` 1620p, `46cbe42e` 1800p or `06c611a7` Native 4K, plus `f6fba0d0` 60 FPS (alone or with any resolution) | native PS4 Pro game, fixed 2560x1440: the render config immediates change, and 1620p and 1800p replace the 1440p row of the display mode table. 60 FPS sets the flip rate to 60 Hz and the minimum frame time of the game clock from 33 ms to 16 ms |
| Until Dawn 01.03 | `UntilDawn_CUSA02636.xml` | one resolution: `e5768526` 1440p, `1b066106` 1620p, `264a7236` 1800p or `664787bf` Native 4K | base PS4 game (Decima, same family as Killzone Shadow Fall): display surfaces in ALT layout, flipMode 1, fast clear and depth HTILE off, 1D tiling on the other render targets; the four display configurations become the target size; movie and loading screen rectangles scaled; the depth reduction for the light tile grid follows the height; 1920x1080 and 120 tiles per row literals of three compute shaders are rewritten after they load; the video and RW texture pools grow and the rest of the direct memory (RenderData) shrinks by the same amount; transparency buffers grow above 1440p |
| Mirror's Edge Catalyst 01.02 | `MirrorsEdgeCatalyst_CUSA01566.xml` | one resolution: `ad6f2255` 1440p, `531fc675` 1620p, `6e53d545` 1800p or `440a4291` Native 4K with 8GB Mode | base PS4 game (Frostbite, 900p render, 1080p output): display surfaces in ALT layout, flipMode 1, depth HTILE off; output size (0x119be8f) and ResolutionScale 1.0 (0xd77bf6, 0xd792e4, 0x10f5ffe) set from the target; the display buffer region (0x11a3d23) grows from 32 MiB to 48, 64, 80 or 96 MiB because it has no overflow check; the UI layout size comes from the view in pixels, so the view reports 1920x1080 to the UI (0xd80692) and it keeps its size on screen. Direct memory in gameplay: 3752 MiB at 1440p, 4664 MiB at 1800p and 5700 MiB at 4K, against 5120 MiB in PS4 Pro mode |
| NieR Replicant ver.1.22474487139... 01.00 (CUSA18742) | `NieRReplicant_CUSA18742.xml` | one resolution: `61d9ab13` 1440p, `9fa94f33` 1620p, `a2e55c03` 1800p or `e2e8a98a` Native 4K; optional `19ad45f4` 120 FPS, `12c6b19d` Disable Dynamic Resolution, and one LOD entry (`26fdf110` 2x, `b50654c4` 4x or `d317170a` 8x + Force LOD 0) | native PS4 Pro game (`ET_SCE_EXEC_ASLR`, addresses offset by `+0x400000`): the VideoOut resolution callback (`vaddr 0x1f60`, `0x401f60`) clamped output to 1920x1080 and the startup `(displayW, displayH, renderW, renderH)` config (`vaddr 0x1090b40`, `0x1490b40`) set 1920x1080; raising both scales the swapchain, render targets and UI cleanly within stock memory (including Native 4K). 120 FPS lowers the single-xref 1/60 s delta-time lower clamp (`vaddr 0x1090c10`, `0x1490c10`) from `0.016667f` to `0.001f` while the game's existing triple-buffered `flipRate 0` runs at 120 Hz. Disable Dynamic Resolution (`vaddr 0xdb0e7e`, `0x11b0e7e`) jumps to the scale `1.0f` branch. Draw Distance & LOD overrides `Scene::GetLodDistanceScale` (`vaddr 0xd5d8f0`, `0x115d8f0`; draw distance scales as `1 / lodScale`) to `0.5f`/`0.25f`/`0.125f`, and 8x + Force LOD 0 also overrides `Scene::GetLodEnabled` (`vaddr 0xd5d8e0`, `0x115d8e0`) to return `false` |

- Each resolution entry already includes the Pro mode fixes. Enable only one per game (in a collection, one per
  game executable, its AppElf).
- Rivals: keep the community "Resolution Patch" disabled if it is in the patch file.
- JC3: the Offline mode entry is required. Without it the game loops on the online login.
- The XMLs carry entries made in this project, plus the frame rate entries copied from ps-patch-system (credited to their authors). The Bloodborne entries build on Kyo's resolution patch.

Frame rate entries copied from ps-patch-system (60 FPS) and their 120 FPS copies (`NeoRequires="120hz"`):

| Game | Entry | Version | Hash |
|---|---|---|---|
| Batman: Arkham Knight | 60 FPS Unlock | 01.15 | `2474990d` |
| Bloodborne | 60 FPS (With Deltatime) | 01.09 | `b84930d6` |
| Dragon's Dogma: Dark Arisen | 60 FPS | 01.01 | `55d58468` |
| Driveclub | 60 FPS | 01.28 | `ffd3c4ca` |
| Just Cause 3 | 60 FPS | 01.05 | `66794a5c` |
| Mad Max | 60 FPS Unlock | 01.06 | `4985156b` |
| Middle-earth: Shadow of Mordor - Game of the Year Edition | 60 FPS | 01.05 | `8764e409` |
| Middle-earth: Shadow of Mordor - Game of the Year Edition | 120 FPS | 01.05 | `8c1cb900` |
| Ratchet and Clank | 60 FPS Unlock | 01.09 | `59f53ca2` |
| Ratchet and Clank | 120 FPS Unlock | 01.09 | `99d656c5` |
| Sleeping Dogs: Definitive Edition | 60 FPS Unlock | 01.01 | `03bc8bf2` |
| Spyro Reignited Trilogy | 60 FPS | 01.03 | `69c6cbbe` |
| The Evil Within | 60 FPS Unlock | 01.06 | `f860727b` |
| The Evil Within | 120 FPS Unlock | 01.06 | `3843181c` |
| The Order 1886 | 60 FPS Unlock | 01.02 | `dd73cb08` |
| Dishonored: Definitive Edition | 120 FPS (triple buffering) | 01.03 | `85a414c8` |
| Yakuza 6: The Song of Life | 120 FPS | 01.05 | `741f6b0b` |
