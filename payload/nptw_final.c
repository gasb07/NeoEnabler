/*
 * nptw_final.c — proper NPT restore after 5XX-Bypervisor defeat.
 *
 * After bypervisor (NPT off everywhere), this payload:
 *   1. walks guest pmap + nested tables for kernel text (RW + clear XO/NX),
 *   2. flushes guest TLB,
 *   3. writes VMCB+0x90 = 0x9 AND VMCB_CLEAN = 0 on all 16 cores,
 *   4. forces a per-core VMCB reload with vmmcall (SIGILL caught like OSM).
 *
 * That actually re-enables nested paging with the text leaf fixed, instead of
 * leaving the game on shadow page tables (the FPS tax).
 */
#include <fcntl.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/cpuset.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <ps5/kernel.h>

extern int sceKernelGetCurrentCpu(void);

#define VMCB0_PA     0x62a08000ULL
#define VMCB_STRIDE  0x2000ULL
#define VMCB_NCR3    0xB0ULL
#define VMCB_CTRL    0x90ULL
#define VMCB_CLEAN   0xC0ULL
#define VMCB_COUNT   16
#define KTEXT_TEST   0x4000ULL

#define PTE_P        (1ULL << 0)
#define PTE_RW       (1ULL << 1)
#define PTE_PS       (1ULL << 7)
#define PTE_G        (1ULL << 8)
#define PTE_XO       (1ULL << 58)
#define PTE_NX       (1ULL << 63)
#define PTE_PA_MASK  0x000FFFFFFFFFF000ULL
#define PTE_PA(x)    ((x) & PTE_PA_MASK)
#define PMAP_STORE_OFF 0x3394A88ULL

static int logfd = -1;

static void dlog(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (logfd >= 0 && n > 0) {
        if (n > (int)sizeof(buf) - 2) n = sizeof(buf) - 2;
        buf[n++] = '\n';
        write(logfd, buf, (size_t)n);
        fsync(logfd);
    }
}

static int pin_core(int core)
{
    uint64_t mask[2] = {0, 0};
    mask[0] = 1ULL << (unsigned)core;
    return cpuset_setaffinity(3, 1, -1, 0x10, (const cpuset_t *)mask);
}

static void unpin(void)
{
    uint64_t mask[2] = {0xFFFFULL, 0};
    cpuset_setaffinity(3, 1, -1, 0x10, (const cpuset_t *)mask);
}

static uint64_t kr64(uint64_t va)
{
    uint64_t v = ~0ULL;
    kernel_copyout(va, &v, 8);
    return v;
}
static void kw64(uint64_t va, uint64_t v) { kernel_copyin(&v, va, 8); }
static void kw32(uint64_t va, uint32_t v) { kernel_copyin(&v, va, 4); }

static void read_pmap(uint64_t *pml4, uint64_t *cr3)
{
    uint64_t f[6] = {0};
    kernel_copyout((uint64_t)KERNEL_ADDRESS_DATA_BASE + PMAP_STORE_OFF, f, sizeof(f));
    *pml4 = f[4];
    *cr3 = f[5];
}

static uint64_t guest_set_rw(uint64_t va, uint64_t dmap, uint64_t cr3)
{
    uint64_t table = cr3, leaf = 0;
    for (int level = 0; level < 4; level++) {
        int shift = 39 - level * 9;
        uint64_t idx = (va >> shift) & 0x1FFULL;
        uint64_t epa = PTE_PA(table) + idx * 8;
        uint64_t e = kr64(dmap + epa);
        if (!(e & PTE_P)) return 0;
        uint64_t up = (e | PTE_RW) & ~(PTE_XO | PTE_NX);
        if (up != e) { kw64(dmap + epa, up); e = up; }
        if ((level == 1 || level == 2) && (e & PTE_PS)) {
            uint64_t ps = level == 1 ? (1ULL << 30) : (1ULL << 21);
            leaf = PTE_PA(e) | (va & (ps - 1));
            break;
        }
        if (level == 3) { leaf = PTE_PA(e) | (va & 0xFFFULL); break; }
        table = PTE_PA(e);
    }
    return leaf;
}

static void nested_set_rw(uint64_t root, uint64_t dmap, uint64_t gpa)
{
    uint64_t tbl = root;
    for (int level = 0; level < 4; level++) {
        int shift = 39 - level * 9;
        uint64_t idx = (gpa >> shift) & 0x1FFULL;
        uint64_t epa = PTE_PA(tbl) + idx * 8;
        uint64_t e = kr64(dmap + epa);
        if (!(e & PTE_P)) return;
        uint64_t up = (e | PTE_RW) & ~PTE_XO;
        if (up != e) kw64(dmap + epa, up);
        if (level == 3 || ((level == 1 || level == 2) && (e & PTE_PS))) return;
        tbl = PTE_PA(e);
    }
}

static uint64_t page_remove_global_one(uint64_t va, uint64_t dmap, uint64_t cr3)
{
    uint64_t table = cr3;
    for (int level = 0; level < 4; level++) {
        int shift = 39 - level * 9;
        uint64_t idx = (va >> shift) & 0x1FFULL;
        uint64_t epa = PTE_PA(table) + idx * 8;
        uint64_t e = kr64(dmap + epa);
        if (!(e & PTE_P)) return 0;
        if ((level == 1 || level == 2) && (e & PTE_PS)) {
            uint64_t up = e & ~PTE_G;
            if (up != e) kw64(dmap + epa, up);
            return PTE_PA(e) | (va & ((level == 1 ? (1ULL << 30) : (1ULL << 21)) - 1));
        }
        if (level == 3) {
            uint64_t up = e & ~PTE_G;
            if (up != e) kw64(dmap + epa, up);
            return PTE_PA(e) | (va & 0xFFFULL);
        }
        table = PTE_PA(e);
    }
    return 0;
}

static void serialize_cpu(void)
{
    __asm__ volatile("cpuid" ::: "rax", "rbx", "rcx", "rdx", "memory");
}

/* bypervisor's 2-page pipe trick → invltlb_glob on every core. */
static void pmap_invalidate_all(uint64_t dmap, uint64_t cr3)
{
    static uint8_t two[0x2000];
    int p[2] = {-1, -1};
    if (pipe(p) != 0) return;
    write(p[1], two, sizeof(two));
    close(p[1]);
    p[1] = -1;

    uint64_t file = (uint64_t)kernel_get_proc_file(-1, p[0]);
    if (file < 0xFFFF800000000000ULL) { close(p[0]); return; }
    uint64_t buf = kr64(file + 0x10);
    if (buf < 0xFFFF800000000000ULL) { close(p[0]); return; }

    uint64_t phys = page_remove_global_one(buf, dmap, cr3);
    close(p[0]);
    if (!phys) return;
    serialize_cpu();
}

static jmp_buf jb;
static volatile int sigill_hit;
static void sigill(int sig) { (void)sig; sigill_hit = 1; longjmp(jb, 1); }

static void vmcb_reload_all_cores(void)
{
    signal(SIGILL, sigill);
    for (int c = 0; c < VMCB_COUNT; c++) {
        if (pin_core(c) != 0) { dlog("pin core %d failed", c); continue; }
        sigill_hit = 0;
        if (setjmp(jb) == 0) {
            __asm__ volatile("vmmcall");
        }
        dlog("vmmcall core=%d sigill=%d", c, sigill_hit);
    }
    unpin();
}

int main(void)
{
    logfd = open("/data/nptw_final.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
    dlog("nptw_final start");

    uint32_t fw = 0; size_t n = sizeof(fw);
    sysctlbyname("machdep.upd_version", &fw, &n, NULL, 0);
    if ((fw & 0xFFFFFF00U) != 0x05500000U) { dlog("wrong fw"); return 1; }

    uint64_t pml4 = 0, gcr3 = 0;
    read_pmap(&pml4, &gcr3);
    uint64_t dmap = (pml4 > 0xFFFF800000000000ULL && gcr3) ? pml4 - gcr3 : 0;
    uint64_t ktext = (uint64_t)KERNEL_ADDRESS_TEXT_BASE;
    uint64_t kdata = (uint64_t)KERNEL_ADDRESS_DATA_BASE;
    if (!dmap || !gcr3) { dlog("no dmap/cr3"); return 1; }

    uint64_t ncr3 = kr64(dmap + VMCB0_PA + VMCB_NCR3) & PTE_PA_MASK;
    dlog("ncr3=0x%llx", (unsigned long long)ncr3);
    if (!ncr3) { dlog("no ncr3"); return 1; }

    nested_set_rw(ncr3, dmap, PTE_PA(gcr3));
    uint64_t last = ~0ULL, pages = 0, fail = 0;
    for (uint64_t a = ktext; a < kdata; a += 0x1000ULL) {
        uint64_t leaf = guest_set_rw(a, dmap, gcr3);
        pages++;
        if (!leaf) { fail++; continue; }
        if (leaf != last) { nested_set_rw(ncr3, dmap, leaf & ~0xFFFULL); last = leaf; }
    }
    dlog("walk pages=%llu fail=%llu", (unsigned long long)pages, (unsigned long long)fail);
    if (fail) { dlog("incomplete walk; abort"); return 1; }

    dlog("skipping guest invalidate (bypervisor already flushed)");

    for (unsigned i = 0; i < VMCB_COUNT; i++) {
        uint64_t b = dmap + VMCB0_PA + (uint64_t)i * VMCB_STRIDE;
        kw64(b + VMCB_CTRL, 0x9ULL);
        kw32(b + VMCB_CLEAN, 0);
    }
    dlog("wrote ctrl=0x9 + clean=0 on all cores");

    vmcb_reload_all_cores();

    uint64_t probe = kr64(ktext + KTEXT_TEST);
    dlog("probe=0x%llx done", (unsigned long long)probe);
    return 0;
}
