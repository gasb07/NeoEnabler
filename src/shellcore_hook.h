/* GPL-3.0-only. Finds, installs and removes the NEO launch hook (shim.S) in SceShellCore.
   The call site is the getAppInfo call that ps-patch-system redirects to its own hook, selected from
   verified retail profiles derived from the exact ShellCore ELF. The shim goes to
   a cave at the end of the ShellCore eh_frame (ps-patch-system places its own code at the start of it and
   makes the whole module RWX) and calls the ps-patch-system hook before changing the attribute. */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#ifndef NEO_SHELLCORE_TEST
#include <sys/sysctl.h>
#include <sys/user.h>
#include <ps5/kernel.h>
#include "dynlib.h"
#endif
#include "shim_data.h"
#include "firmware_version.h"
#include "pro_firmware.h"
#include "shellcore_suspend.h"

#define CAVE_SIZE 512
/* Shim of NeoEnabler 0.1.x-0.2.x (Pro mode for every PS4 game), same cave: replaced on install. */
#define V2_PREV 137
#define V2_MAGIC 158
#define CAVE_MIN_OFFSET 0x10000 /* ps-patch-system shellcode at the start of eh_frame is far smaller */
#define PAGE 0x4000

enum {
    HOOK_OLD = 2,              /* shim of an older NeoEnabler build in the cave; install replaces it */
    HOOK_ON = 1,
    HOOK_OFF = 0,
    HOOK_NO_PATCH_SYSTEM = -1, /* call target outside eh_frame or memory not RWX */
    HOOK_BAD_CAVE = -2,        /* cave holds something other than this shim */
    HOOK_UNSUPPORTED_FW = -3,
    HOOK_NO_SITE = -4,         /* profiled call context differs */
    HOOK_FATAL = -5,
};

typedef struct {
    pid_t pid;
    uintptr_t site, cave, frame, frame_end, target;
    int four_args;
    uint32_t attr_off;
} shell_t;
static int hook_fatal;

static unsigned fw_major(void) { return fw_raw_version() >> 16; }

static pid_t find_proc(const char *comm) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t n = 0;
    if (sysctl(mib, 4, NULL, &n, NULL, 0) || !n || n > 32 * 1024 * 1024) return -1;
    unsigned char *buf = malloc(n);
    if (!buf) return -1;
    if (sysctl(mib, 4, buf, &n, NULL, 0)) { free(buf); return -1; }
    pid_t pid = -1;
    for (size_t off = 0; off + sizeof(struct kinfo_proc) <= n;) {
        struct kinfo_proc *ki = (struct kinfo_proc *)(buf + off);
        if (ki->ki_structsize < (int)sizeof(*ki) || (size_t)ki->ki_structsize > n - off) break;
        if (!strcmp(ki->ki_comm, comm)) { pid = ki->ki_pid; break; }
        off += (size_t)ki->ki_structsize;
    }
    free(buf); return pid;
}

static int read_call(pid_t pid, uintptr_t site, uintptr_t *target) {
    unsigned char b[5];
    if (kernel_proc_copyout(pid, site, b, 5) || b[0] != 0xe8) return -1;
    int32_t rel; memcpy(&rel, b + 1, 4);
    *target = site + 5 + (intptr_t)rel;
    return 0;
}

static int write_call(pid_t pid, uintptr_t site, uintptr_t target) {
    intptr_t rel = (intptr_t)target - (intptr_t)(site + 5);
    if (rel != (int32_t)rel) return -1;
    unsigned char b[5] = {0xe8}; int32_t r = (int32_t)rel; memcpy(b + 1, &r, 4);
    uintptr_t back;
    return kernel_proc_copyin(pid, b, site, 5) || read_call(pid, site, &back) || back != target ? -1 : 0;
}

/* Code part of the shim in the cave matches this build (data fields from prev to magic and from req_info to the
   end excluded). */
static int cave_has_shim(pid_t pid, uintptr_t cave, uint32_t attribute, int four_args) {
    unsigned char a[sizeof(shim_code)];
    if (kernel_proc_copyout(pid, cave, a, sizeof(a))) return 0;
    uint32_t offset; memcpy(&offset, a + SHIM_ATTR_OFF, sizeof offset);
    return offset == attribute && a[SHIM_FOUR_ARGS] == four_args &&
        !memcmp(a, shim_code, SHIM_PREV) && !memcmp(a + SHIM_MAGIC, shim_code + SHIM_MAGIC, SHIM_REQ_INFO - SHIM_MAGIC);
}
static int cave_available(pid_t pid, uintptr_t cave) {
    unsigned char bytes[sizeof(shim_code)];
    if (kernel_proc_copyout(pid, cave, bytes, sizeof bytes)) return 0;
    size_t i = 0;
    while (i < sizeof bytes && !bytes[i]) i++;
    return i == sizeof bytes ||
        (!memcmp(bytes, shim_code, SHIM_PREV) &&
         !memcmp(bytes + SHIM_MAGIC, shim_code + SHIM_MAGIC, SHIM_REQ_INFO - SHIM_MAGIC));
}

/* Address of the ps-patch-system hook saved in a v2 shim or a same-code v3 shim, 0 if none. */
static uintptr_t old_shim_prev(const shell_t *s, uintptr_t at) {
    unsigned char a[CAVE_SIZE]; uint64_t prev = 0;
    size_t n = s->frame_end - at < sizeof(a) ? s->frame_end - at : sizeof(a);
    if (kernel_proc_copyout(s->pid, at, a, n)) return 0;
    if (n >= V2_MAGIC + 8 && !memcmp(a + V2_MAGIC, "NEOENBL2", 8)) memcpy(&prev, a + V2_PREV, 8);
    if (!prev && n >= SHIM_REQ_INFO && !memcmp(a, shim_code, SHIM_PREV) &&
        !memcmp(a + SHIM_MAGIC, shim_code + SHIM_MAGIC, SHIM_REQ_INFO - SHIM_MAGIC))
        memcpy(&prev, a + SHIM_PREV, 8);
    return prev >= s->frame && prev < s->frame_end - CAVE_SIZE ? (uintptr_t)prev : 0;
}

/* Exact retail profile and nearby instructions replace a module-wide pattern scan. */
static int hook_state(shell_t *s) {
    memset(s, 0, sizeof(*s));
    if (hook_fatal) return HOOK_FATAL;
    const pro_profile *profile = pro_find(fw_major());
    if (!profile) return HOOK_UNSUPPORTED_FW;
    s->attr_off = profile->attribute;
    s->four_args = profile->four_args;
    dynlib_obj_t obj = {0};
    s->pid = find_proc("SceShellCore");
    if (s->pid < 0 || kernel_dynlib_obj(s->pid, 0, &obj) ||
        obj.mapbase < 0x10000 || obj.mapbase >= 0x800000000000ULL ||
        obj.mapsize > 0x800000000000ULL - obj.mapbase ||
        profile->site < 16 || profile->site > obj.mapsize || obj.mapsize - profile->site < 8 ||
        obj.eh_frame < obj.mapbase || obj.eh_frame - obj.mapbase > obj.mapsize ||
        obj.eh_frame_size > obj.mapsize - (obj.eh_frame - obj.mapbase) ||
        obj.eh_frame_size < CAVE_MIN_OFFSET + CAVE_SIZE)
        return HOOK_UNSUPPORTED_FW;
    s->site = obj.mapbase + profile->site;
    s->frame = obj.eh_frame; s->frame_end = obj.eh_frame + obj.eh_frame_size;
    s->cave = (s->frame_end - CAVE_SIZE) & ~(uintptr_t)15;
    unsigned char context[24]; int32_t rel;
    if (kernel_proc_copyout(s->pid, s->site - 16, context, sizeof context) || context[16] != 0xe8 ||
        memcmp(context, profile->before, 16) || memcmp(context + 21, profile->after, 3))
        return HOOK_NO_SITE;
    memcpy(&rel, context + 17, sizeof rel); s->target = s->site + 5 + (intptr_t)rel;
    if (kernel_get_vmem_protection(s->pid, s->site & ~(uintptr_t)(PAGE - 1), PAGE) != 7 ||
        kernel_get_vmem_protection(s->pid, s->cave & ~(uintptr_t)(PAGE - 1), PAGE) != 7 ||
        kernel_get_vmem_protection(s->pid, (s->cave + sizeof(shim_code) - 1) & ~(uintptr_t)(PAGE - 1), PAGE) != 7)
        return HOOK_NO_PATCH_SYSTEM;
    if (s->target == s->cave && cave_has_shim(s->pid, s->cave, s->attr_off, s->four_args)) return HOOK_ON;
    if (s->target == s->cave)
        return old_shim_prev(s, s->cave) ? HOOK_OLD : HOOK_BAD_CAVE;
    if (s->target >= s->frame && s->target < s->cave)
        return cave_available(s->pid, s->cave) ? HOOK_OFF : HOOK_BAD_CAVE;
    return HOOK_NO_PATCH_SYSTEM;
}

/* One line for HOOK_BAD_CAVE: where the call points and what the cave holds, so a report shows whether the cave
   was unreadable, held another NeoEnabler build or other code. */
static void bad_cave_text(const shell_t *s, char *out, size_t cap) {
    unsigned char a[CAVE_SIZE]; char head[3 * 16 + 1] = "";
    size_t n = s->frame_end - s->cave < sizeof(a) ? s->frame_end - s->cave : sizeof(a);
    int rc = kernel_proc_copyout(s->pid, s->cave, a, n);
    int diff = -1, v2 = 0, v3 = 0;
    if (!rc) {
        for (size_t i = 0; i < 16 && i < n; i++) snprintf(head + 3 * i, 4, "%02x ", a[i]);
        for (size_t i = 0; i < sizeof(shim_code) && i < n; i++) {
            if ((i >= SHIM_PREV && i < SHIM_MAGIC) || i >= SHIM_REQ_INFO) continue;
            if (a[i] != shim_code[i]) { diff = (int)i; break; }
        }
        for (size_t i = 0; i + 8 <= n; i++) {
            if (!memcmp(a + i, "NEOENBL2", 8)) v2 = 1;
            if (!memcmp(a + i, "NEOENBL3", 8)) v3 = 1;
        }
    }
    snprintf(out, cap, "hook area: fw %x.%02x site %lx target %lx cave %lx frame %lx-%lx copyout rc %d "
             "first diff offset %d magic v2 %d v3 %d head %s",
             fw_major() >> 8, fw_major() & 0xff, (unsigned long)s->site, (unsigned long)s->target,
             (unsigned long)s->cave, (unsigned long)s->frame, (unsigned long)s->frame_end, rc, diff, v2, v3, head);
}

static const char *state_text(int st) {
    switch (st) {
    case HOOK_ON: return "enabled";
    case HOOK_OLD: return "older NeoEnabler hook";
    case HOOK_OFF: return "disabled";
    case HOOK_NO_PATCH_SYSTEM: return "ps-patch-system not loaded";
    case HOOK_BAD_CAVE: return "unknown code in the hook area";
    case HOOK_FATAL: return "hook state uncertain; reboot required";
    case HOOK_UNSUPPORTED_FW: return "unsupported firmware or ShellCore";
    default: return "getAppInfo call context differs from firmware profile";
    }
}

/* Enables (shim in the cave, call redirected to it) or disables (call back to the ps-patch-system hook)
   with ShellCore stopped; every write is read back and the call is restored on failure. An older shim is
   replaced: the call goes back to the ps-patch-system hook it saved, then the new shim is installed. */
static int hook_set(int enable) {
    if (hook_fatal) return 10;
    shell_t s;
    int st = hook_state(&s);
    if (st == enable) return 0;
    if (st != !enable && st != HOOK_OLD) return 3;
    int stopped = 0;
    if (shellcore_stop(s.pid, &stopped)) { if (stopped) hook_fatal = 1; return 5; }
    int rc = 0;
    uintptr_t target = s.target, old_prev = 0;
    shell_t again;
    if (hook_state(&again) != st || again.pid != s.pid || again.site != s.site ||
        again.cave != s.cave || again.frame != s.frame || again.target != target ||
        (st == HOOK_OLD && !(old_prev = old_shim_prev(&again, target)))) rc = 6;
    else if (old_prev && write_call(s.pid, s.site, old_prev)) {
        if (write_call(s.pid, s.site, target)) hook_fatal = 1;
        rc = 7;
    }
    else if (old_prev && !enable) rc = 0;
    else if (enable) {
        if (old_prev) target = old_prev;
        unsigned char code[sizeof(shim_code)], back[sizeof(shim_code)];
        memcpy(code, shim_code, sizeof(code));
        uint32_t handle;
        uint64_t prev = target, printf_ptr = 0;
        if (!kernel_dynlib_handle(s.pid, "libkernel_sys.sprx", &handle))
            printf_ptr = (uint64_t)kernel_dynlib_dlsym(s.pid, handle, "printf");
        if ((int64_t)printf_ptr <= 0) printf_ptr = 0;
        memcpy(code + SHIM_PREV, &prev, 8);
        memcpy(code + SHIM_PRINTF_PTR, &printf_ptr, 8);
        memcpy(code + SHIM_ATTR_OFF, &s.attr_off, 4);
        code[SHIM_FOUR_ARGS] = (unsigned char)s.four_args;
        if (kernel_proc_copyin(s.pid, code, s.cave, sizeof(code)) || kernel_proc_copyout(s.pid, s.cave, back, sizeof(back)) ||
            memcmp(code, back, sizeof(code))) rc = 7;
        else if (write_call(s.pid, s.site, s.cave)) {
            if (write_call(s.pid, s.site, target)) hook_fatal = 1;
            rc = 7;
        }
    } else {
        uint64_t prev = 0;
        if (kernel_proc_copyout(s.pid, s.cave + SHIM_PREV, &prev, 8) || prev < s.frame || prev >= s.cave) rc = 6;
        else if (write_call(s.pid, s.site, prev)) {
            if (write_call(s.pid, s.site, target)) hook_fatal = 1;
            rc = 7;
        }
    }
    if (shellcore_resume(s.pid, &stopped)) { hook_fatal = 1; rc = rc ? rc : 8; }
    return rc;
}

static int shim_live(shell_t *s) { return hook_state(s) == HOOK_ON; }

/* Launch questions from the installed shim. The shim posts a title ID and waits for answer and ack_seq. */
static int shim_write(const shell_t *s, size_t off, const void *data, size_t n) {
    unsigned char back[CAVE_SIZE];
    if (off + n > CAVE_SIZE || kernel_proc_copyin(s->pid, (void *)data, s->cave + off, n) ||
        kernel_proc_copyout(s->pid, s->cave + off, back, n) || memcmp(back, data, n)) return -1;
    return 0;
}

/* Pro mode for every PS4 game when the manager does not answer, and how long a launch waits for the answer in
   TSC cycles (0: never ask, as after Quit). */
static int shim_configure(const shell_t *s, int force_all, uint64_t wait) {
    unsigned char all = (unsigned char)!!force_all;
    return shim_write(s, SHIM_FORCE_ALL, &all, 1) || shim_write(s, SHIM_WAIT_CYCLES, &wait, 8) ? -1 : 0;
}

/* Latest question: sequence number, title ID and the address of the app info in ShellCore. */
static int shim_question(const shell_t *s, uint32_t *seq, char title[10], uint64_t *info) {
    unsigned char b[SHIM_ANSWER - SHIM_REQ_SEQ];
    if (kernel_proc_copyout(s->pid, s->cave + SHIM_REQ_SEQ, b, sizeof(b)) ||
        kernel_proc_copyout(s->pid, s->cave + SHIM_REQ_INFO, info, 8)) return -1;
    memcpy(seq, b, 4);
    memcpy(title, b + (SHIM_REQ_TITLE - SHIM_REQ_SEQ), 9); title[9] = 0;
    return 0;
}

/* Answer (bit 0: launch in Pro mode) and the profile ATTRIBUTE offset (0: use the installed offset), then the
   acknowledgement the shim waits for. */
static int shim_answer(const shell_t *s, uint32_t seq, unsigned char answer, uint32_t attr_off) {
    return shim_write(s, SHIM_ANSWER_OFF, &attr_off, 4) || shim_write(s, SHIM_ANSWER, &answer, 1) ||
           shim_write(s, SHIM_ACK_SEQ, &seq, 4) ? -1 : 0;
}
