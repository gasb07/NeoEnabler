# HANDOFF (full scope) — PS5 5.50 NeoEnabler + 8 GiB without the NPT tax

Date: 2026-12-02 late. Machine: CT119 `hermes-opencode` (LXC). Console: PS5 Fat,
FW 5.50 (r190173), jailbroken, **192.168.1.139**. Engine: ps5upload systemd
`http://127.0.0.1:19113`; helper `/root/workspace/neo-port/ps5upload-13.0.16.elf`,
push with `nc -w45 -q1 192.168.1.139 9021 < file`.

Read this whole file before touching the console. The user is the only one who can
power-cycle it, and it has crashed many times.

---

## 0. Hard rules (learned by crashing the console repeatedly)

1. **Quit the game BEFORE pushing any payload.** Pushing bypervisor, the NPT
   restore payload, or the state payload while a game runs drops/panics the
   console. User has stated this twice. `games_stop <title>` then wait for
   "No PS4 game running".
2. Never hot-swap the manager while a game runs.
3. Wait **~10 s after kstuff-NG** before the next payload. kstuff needs ~6 s to
   install its PPR package.
4. `.text` access without HV defeat panics; kstuff is not HV defeat.
5. Load order that works: elfldr (9021) → **shipped bypervisor** → wait → kstuff →
   wait → shadowmountplus → ps-patch-system. Autoload often does NOT fire after a
   reboot; load manually and verify with `ps` each time.
6. The manager must be down when a bypervisor variant is pushed (it polls text
   every 2 s). Relaunch the manager only after the defeat/restore is done, and
   only with no game running.
7. `/tmp` on CT119 can be wiped; keep artifacts under `/root/workspace/neo-port/`.
8. `0x55` geometry is KASLR-slid per boot (data_base varies); always read
   `KERNEL_ADDRESS_DATA_BASE` at runtime, never hardcode the text pointer.

---

## 1. What the project is

Upstream `gasb07/NeoEnabler` (GPL-3) gives PS4 Pro/NEO mode, GPU/CPU boost, and
8 GiB on other firmwares. On 5.50 the 8 GiB pool is an immediate in kernel
**.text** (`movabs $0x128000000` → `0x200000000`) and text is XOM, so an XOM
defeat is required. The defeat payload is `jordyidk/5XX-Bypervisor`.

Fork/port: `/root/workspace/neo-port/NeoEnabler/`; 5XX source under
`/root/workspace/neo-port/5XX-Bypervisor/` (git remote jordyidk).

**Verified 5.50 geometry:** `data_base` per boot; `text = data − 0xC40000`;
pool immediate site `TEXT+0x9A14A0`, opcode `49 bc` 2 bytes before. Kernel text
range is `[text, data)` ≈ 12.25 MiB = 3136 pages.

**Manager memory backend on 5.50** is `mv_layouts` in `src/neo_budget.h`, guarded
by `mv_hv_defeated()` = `access("/data/neo-enabler/hv", F_OK)` **cached once per
process**. Without that file the manager reports "unavailable on this firmware"
and never reads text. Create it (`touch /data/neo-enabler/hv`) only when a
defeat really ran this boot.

---

## 2. What is PROVEN WORKING tonight

- Shipped `bypervisor5XX.elf` (112,048 B, the committed binary) defeats the HV on
  this chain. Text becomes readable/writable; manager 550.1 then reads/writes the
  pool.
- Manager `/media/NeoEnabler_v0.7.0-550.1.elf` (324,464 B, md5
  `1d0978b53eacc414313d9ca3ca802e85`) is stable resident on the defeat. This is
  now the deployed slot file `local/neoenabler/NeoEnabler_v0.7.0-550.1.elf`.
- 8 GiB enable works: `/status` showed `Ratchet & Clank (CUSA01047): PS4 Pro
  (NEO); DMEM: 8864 MiB`, GPU 2200, CPU 3200.
- A **standalone post-defeat payload** (`/root/workspace/neo-port/nptw_restore.c`,
  built `/tmp/nptw_all.elf`, `/tmp/nptw_noasid.elf`, `/tmp/nptw_watch.elf`)
  successfully walks guest pmap + nested tables for all 3136 text pages
  (`fail=0`), fixes the nested leaf (verified `P=1 RW=1 XO=0`), restores NPT on
  all 16 VMCBs with **`0x9`** (`bad=0`), and a live `kr64(text+0x4000)` probe
  returns (log `probe=0xcccccccccccccccc`). Console stays up after that idle.

---

## 3. Key technical findings (do not relearn)

### 3.1 Restore value must be `0x9`, not `0x1`
VMCB+0x90 before defeat = `0x1`; bypervisor sets `0x8` (NP_ENABLE=bit0 cleared,
bit3 set). Restoring `0x1` (dropping bit3) makes the first text access after
NPT-on panic. Restoring `0x9` (RMW |= 1 on the `0x8`) works. Evidence: watch log
`old ctrl[cur]=0x8` → `restored ... ctrl=0x9` → `probe=... done`.

### 3.2 Do NOT rebuild bypervisor; run a separate payload after it
Rebuilding `bypervisor5XX.c` (even with the shipped flag set) crashes in the ROP
on a fresh boot. The committed 112,048 B ELF works. Rebuilds differ in runtime
(`__crt_start`, `kernel_iommu_*`, +1.4 KiB). Even the last pre-`__crt_start` SDK
(v0.41) gives `main` 0x889 vs shipped 0x88a and still crashes. So: keep the
shipped binary for the defeat, and do the NPT restore in a second small payload
that runs **with NPT already off** (plain `kernel_copyin/out`, no KROP). This
works.

- Old SDKs for reference: v0.41 is the last with `_start` (v0.42 added
  `__crt_start`). SDK v0.41 zip is at `/tmp/sdk041/` (from the GitHub release).
- Our rebuild attempts are `5XX-Bypervisor/bypervisor5XX.elf` (rebuilt, broken in
  ROP) and `/tmp/byp-nptw-diag*.elf`, `/tmp/nptw041-diag.elf`, `/tmp/head041.elf`.

### 3.3 NPT restore walk details
- `ncr3` is the same on all 16 VMCBs (`same across vmcbs=1`), read from
  `VMCB0_PA+0xB0` through the DMAP.
- Walk is by **guest physical** GPA: guest pmap walk returns the GPA; nested
  walk indexes that GPA. Nested leaf for the probe page checked good.
- `VMCB0_PA = 0x62a08000`, stride `0x2000`, 16 VMCBs, fw 5.50 only.
- Kernel pmap root (`gcr3`) comes from the flat_pmap at
  `KERNEL_DATA_BASE + 0x3394A88` (`[4]=pm_pml4`, `[5]=pm_cr3`; dmap = pml4−cr3).

### 3.4 VMCB host pages are NOT mapped in the nested tables
After NPT-on and a VMRUN, a later payload that reads `DMAP+VMCB0_PA+...` faults
(state payload logged `dmap=` then died). Inside the restoring payload the
immediate post-write readback works, and the text probe works, but the 3 s watch
loop that reads `VMCB+0x90` each 100 ms crashes. **Fix (not yet done):** add
`0x62a08000..+16*0x2000` (and probably HV_SHM `0x62a01000`) to the nested tables
via `nested_set_rw` before enabling NPT. Needed for any post-restore state read.

### 3.5 Negative results
- Changing ASID to `0x1FF` on every VMCB did not change FPS. Reverted.
- `TLB_CONTROL` (0x58) = 1 byte: original byte was already `1`, ASID 0; setting
  it + byte write did not change the crash at probe with `0x1`; must re-check
  with `0x9` (the run with `0x9` also set it, and probe succeeded).
- `vmmcall` is **SIGILL** on this HV (OSM catches SIGILL + longjmp). Do not use
  it blindly; our restore doesn't.
- Mid-game restore/state reads crash (see rule 1).

### 3.6 The `/media` builds
- `/media/NeoEnabler_v0.7.0-550.1.elf` (324,464 B) = the stable build; no
  `/data/neo-enabler/hv` string and no marker gate, but otherwise same source.
- `/media/NeoEnabler_v0.7.0-550.2.elf` (324,584 B) = identical (md5
  `8e2a3f63dee09ed1e9dcd1b95062638e`) to `build/neo-manager.elf` and to the old
  deployed `NeoEnabler_v0.7.0-550.1.elf`. It adds the cached-marker gate; text
  poll remains every 2 s in both.
- Slot `/data/pldmgr/payloads/local/neoenabler/` now holds the **324,464 B**
  build. Autoload still references `local/neoenabler`.

### 3.7 `/data/neo-enabler/hv`
Persists across boots. Manager caches its existence once. Stale flag on a boot
with no defeat makes the manager start text polling before the HV is down →
panic. Remove it on a no-defeat boot; add it only after the defeat.

---

## 4. SOLVED — NPT restored properly, 8 GiB + boosts + locked 60 FPS

**2026-12-02 ~22:24 — WORKING ON 5.50.** `nptw_final.c` (built
`/root/workspace/neo-port/nptw_final.elf`, stored as PLK slot
`local/nptw-restore`) completes the OSM npt-walk properly and the game is
**locked 60 with 8 GiB (DMEM 8864), NEO, GPU ~2080–2200, CPU 3200** on Ratchet &
Clank CUSA01047.

Why earlier attempts still lagged: they only wrote `VMCB+0x90 = 0x9` and never
cleared `VMCB_CLEAN` nor forced a reload, so the game cores kept running with
NPT off (shadow paging). The `kr64(text)` probe succeeds with NPT off too, so it
was a false positive. The two things that matter are:

- `VMCB_CLEAN (0xC0) = 0` on all 16 cores (forces VMCB reload on next VMRUN).
- A per-core `vmmcall` sweep with `SIGILL` caught via `signal` + `setjmp`
  (exactly OSM-Made `hv_defeat.cpp:561-583`). Only cores that can't be pinned
  (0–8, 10, 12 on this chain) still need the reload, and they get it on the next
  VMRUN when the game runs on them.

Final order inside `nptw_final.c`:
1. `read_pmap` → dmap/cr3, `ncr3` from `VMCB0_PA + 0xB0`.
2. guest + nested walk for all 3136 text pages (RW + clear XO/NX), deduped by
   leaf GPA. Logged `walk pages=3136 fail=0`.
3. `kw64(VMCB_CTRL, 0x9)` and `kw32(VMCB_CLEAN, 0)` on all 16 VMCBs.
4. per-core `pin + vmmcall` with SIGILL caught; `unpin`.
5. `kr64(ktext+0x4000)` probe (log `probe=... done`), console stays up.

Notes:
- Guest TLB invalidate was dropped (bypervisor already did the 2-page
  `invltlb_glob`). My first helper missed the global-bit clear and hung; the
  skip is fine here.
- ASID field 0x58 is left untouched (`1`, as bypervisor had it). The older
  `kw32(b+0x5C, 0x1FF)` variants are gone — `0x5C` is TLB_CONTROL, not ASID.
- `kw8(b+0x58, 0x1)` (ASID = 1) was dropped too.

### Boot chain (autoload, enabled, delay 5)
```
local/kstuff-ng
repo/shadowmountplus@e8cce5d1
repo/ps-patch-system@e8cce5d1
local/bypervisor5xx
local/nptw-restore
local/neoenabler
repo/ps5-60fps@e8cce5d1
repo/hush@e8cce5d1
```
Same as `autoload.full.txt`. Set via `POST /api/ps5/pldmgr/autoload`.

### Still to check
- Reboot + PLK autoload end-to-end (user flow). If autoload doesn't fire on boot,
  push the same sequence manually with the waits above (bypervisor only after
  kstuff/shadow/pps are running).
- Rest mode/resume (bypervisor and the restore may need re-push after resume).
- Quit/relaunch cycle to confirm NPT stays on and the game stays locked 60.

---

## 5. Current console state at handoff

- Crashed at the end of a watch run; user power-cycled. Fresh boot: helper up,
  pldmgr up, **chain not loaded**, **no game**, bypervisor **not** loaded this
  boot.
- `/data/byp_diag.log`, `/data/nptw.log`, `/data/npt_state.log` hold the last runs.
- `/data/neo-enabler/hv` may exist from earlier; check before use.

## 6. Artifacts

- `/root/workspace/neo-port/nptw_restore.c` — working restore (0x9, no ASID);
  builds with
  `PATH=/tmp/sdk041/ps5-payload-sdk/bin:$PATH LLVM_CONFIG=/usr/bin/llvm-config-18 prospero-clang -O1 -o out.elf nptw_restore.c`.
- `/root/workspace/neo-port/npt_state.c` — VMCB reader (needs VMCB pages in
  nested before it can survive; currently crashes post-VMRUN).
- `/media/NeoEnabler_v0.7.0-550.1.elf` (stable), `550.2` (poll/marker build).
- `/root/workspace/neo-port/bypervisor5XX.elf` (112,048 B, shipped, use this).
- `/tmp/sdk041/` (SDK v0.41), `/tmp/nptw_all.elf`, `/tmp/nptw_noasid.elf`,
  `/tmp/nptw_watch.elf`, `/tmp/npt_state.elf`, `/tmp/pldmgr_v0.6.3.elf`.
- OSM reference: `osm_hv_defeat.cpp`, `osm_PageTables.cpp` (npt-walk branch).
- Research: `hypershift_feasibility.{md,json}`, `ps5_hv_perf.md`,
  `nptwalk_spec` refs, `hv_variants.{md,json}`.

## 7. REA

`rea-agents` 6.10.1 is installed; node 26 at
`/root/.hermes/tools/node-26.12.1-linux-x64/bin`. It is **not** wired as an MCP
server (adding it to `~/.config/opencode/opencode.json` needs an opencode
restart). CLI use: `export PATH=/root/.hermes/tools/node-26.12.1-linux-x64/bin:$PATH; rea ...`.

## 8. Suggested next actions

1. Reboot + open PLK to prove the autoload chain reproduces locked 60. If it
   doesn't fire, run it manually.
2. Quit/relaunch cycle (NPT should stay on and text stays patched).
3. Rest-mode test; re-run bypervisor + restore after resume if needed.
4. Upstream notes for gasb07: 5.50 `movabs` TEXT scheme, 26-word SMU
   `0x4068ae01` fallback, and the NPT-off tax + `VMCB_CLEAN` fix.
5. Do not build bypervisor from source for production: keep the committed ELF.
   The restore payload is the only new code and it is small.
