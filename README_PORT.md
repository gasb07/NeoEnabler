# NeoEnabler-550 — PS5 FW 5.50 port (8 GiB + boost + locked 60 FPS)

This is `gasb07/NeoEnabler` (GPL-3) ported to PS5 firmware 5.50, plus the NPT
restore payload that makes the hypervisor defeat fast enough for gameplay.

## What works on retail 5.50 (r190173)

- PS4 Pro / NEO mode (attr `0x26c`), resolution and 60 FPS patch application.
- **8 GiB** for PS4 games (DMEM 8864 MiB on Ratchet & Clank CUSA01047).
- **GPU boost** (26-word SMU table `0x4068ae01`, clock index 21) and **CPU boost**.
- **Locked 60 FPS with all of the above on.** The trick is restoring nested
  paging properly instead of leaving the game on shadow page tables.

## The two pieces

### 1. The manager (`src/`)

5.50's PS4 pool size is a `movabs` immediate in kernel **.text**
(`0x128000000` stock 4736 MiB → `0x200000000` 8 GiB) at `TEXT+0x9A14A0`,
not the 9.00+ DATA structure. `src/neo_budget.h` adds `mv_layout` for it and the
read guards (`49 b8..bf` two bytes earlier). The DATA (`mbd`) route does not
exist on 5.50 (verified by an on-console full scan).

Kernel .text is XOM, so you need an HV defeat before the manager can touch it.
`mv_hv_defeated()` is gated on `/data/neo-enabler/hv` — create that file only
when a defeat actually ran this boot; the flag is cached for the process life.

GPU metrics on this old MP1 driver is the **26-word** ioctl `0x4068ae01`
(the 27-word `0x406cae01` returns `EINVAL`). `src/gpu_control.h` falls back to
it and keeps clock index 21. Boost off is silent after the first probe.

### 2. `payload/nptw_final.c` (the restore)

Bypervisor disables NPT on all 16 VMCBs, which makes the hypervisor use shadow
page tables — a streaming PS4 title then judders. This payload runs **after**
bypervisor, with NPT off, using only `kernel_copyin/out`:

1. Reads `pm_pml4`/`pm_cr3` from the pmap store (`KERNEL_DATA_BASE + 0x3394A88`)
   and `ncr3` from `VMCB+0xB0`.
2. Walks guest pmap + nested tables for all 3136 kernel-text pages, setting RW
   and clearing XO/NX, deduped by leaf GPA.
3. Writes `VMCB+0x90 = 0x9` **and `VMCB_CLEAN (0xC0) = 0`** on all 16 cores.
4. Forces a per-core `vmmcall` with `SIGILL` caught via `signal` + `setjmp`
   (same as OSM-Made `hv_defeat.cpp:561-583`). Cores that can't be pinned
   (0–8, 10, 12 on this chain) reload on the next VMRUN when the game runs there.

After that, NPT is back on with the text leaf fixed, so the game runs at native
speed and the pool patch still works. A text read probe succeeds either way, so
it is **not** a correctness test — measure with the TV counter.

## Build / use

- Manager: `PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk bash build.sh`
  (clang 19 SDK works for the manager).
- Restore payload: build with the **v0.41** SDK (last one with `_start`, not
  `__crt_start`):
  ```
  export PATH=/tmp/sdk041/ps5-payload-sdk/bin:/usr/lib/llvm-18/bin:$PATH
  LLVM_CONFIG=/usr/bin/llvm-config-18 \
    prospero-clang -O1 -Wall -o nptw_final.elf payload/nptw_final.c
  ```
  `nptw_final.elf` is stored in Payload Manager as `local/nptw-restore`.

Boot chain (PLK autoload, delay 5):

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

Always quit the game before pushing payloads; wait ~10 s after kstuff-NG.

Do **not** rebuild bypervisor from source for production — its ROP is sensitive
to the crt/runtime; use the committed `bypervisor5XX.elf`. The restore payload is
the only new code needed on top of it.

## Docs

- `docs/HANDOFF_FULL.md` — full research log, geometry, failures and the fix.
- `docs/autoload.full.txt` — the autoload list.
