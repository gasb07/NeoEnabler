/* GPL-3.0-only. Game patch sync: downloads the XMLs in xml/ of the NeoEnabler repository and merges their entries
   into every ps-patch-system file (/data/user/patches/xml_orbis/<TITLE ID>.xml) of the same game: the files whose
   entry Title matches, and the file of every title ID listed in the repository file's <TitleID> (regions and
   editions), which is created when missing. Files are backed up before the first change of each run. Needs log_line() and write_file() from the manager. With PS_NO_HTTP
   (host tests) the includer provides ps_get().

   Change detection: the GitHub contents listing carries the git blob SHA of every file in xml/. A cache file
   (PS_CACHE_DIR/PS_CACHE_NAME, one "<sha> <file name> <title IDs>" line per repository file) remembers the SHA each
   file had when it was last merged without errors, and the title IDs it feeds. A file is not downloaded or merged
   again only when its listed SHA equals the cached one AND every title ID file it feeds still exists in PS_DIR; a
   deleted file is downloaded again and recreated. Cache lines without title IDs (older cache files) are never trusted.
   Delete the cache file to force a full sync; the panel's Sync Patches button does this (ps_full_sync). */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include "xml_merge.h"
#include "game_patches.h"
#include "recent.h"

#ifndef PS_DIR
#define PS_DIR "/data/user/patches/xml_orbis"
#endif
#ifndef PS_BACKUP_ROOT
#define PS_BACKUP_ROOT "/data/neo-enabler/xml-backup"
#endif
#define PS_LIST_URL "https://api.github.com/repos/gasb07/NeoEnabler/contents/xml?ref=main"
#define PS_RAW_PREFIX "https://raw.githubusercontent.com/gasb07/NeoEnabler/"
#define PS_RECENT_NAME "recent-patches.txt"   /* list of the panel's "Patch updates" bar, kept in PS_CACHE_DIR */
#define PS_ICON_URL PS_RAW_PREFIX "main/recent-icons/%.9s.jpg"
#define RECENT_ICON_MAX (64u << 10)
#define PS_RECENT_URL PS_RAW_PREFIX "main/" PS_RECENT_NAME
#define PS_MAX_FILE (16u << 20)
#define PS_MAX_FILES 1024
#define PS_MAX_BACKUPS 5
#ifndef PS_CACHE_DIR
#define PS_CACHE_DIR "/data/neo-enabler"
#endif
#define PS_CACHE_NAME "patch-sync-cache.txt"
#ifndef PS_WORKERS           /* patch files downloaded at the same time */
#ifdef PS_NO_HTTP
#define PS_WORKERS 1         /* the tests' ps_get is not thread safe */
#else
#define PS_WORKERS 4
#endif
#endif
#define PS_CACHE_MAX (1u << 20)
#define PS_CACHE_IDS 16   /* most title IDs stored per cache line; a repository file listing more is never cached */

typedef struct {
    int games, files_updated, files_created, files_unchanged, renamed, settings_moved, errors;
    int skipped;   /* repository files not downloaded because their SHA matches the cache */
    char backup_dir[192];
    char message[256];
} ps_result;

/* AAAA00000.xml */
static int ps_title_file(const char *s) {
    if (strlen(s) != 13 || strcmp(s + 9, ".xml")) return 0;
    for (int i = 0; i < 4; i++) if (s[i] < 'A' || s[i] > 'Z') return 0;
    for (int i = 4; i < 9; i++) if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

/* Reads at most `cap` bytes of a file; returns a malloc'd, NUL-terminated buffer. */
static char *ps_read(const char *path, size_t cap, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = malloc(cap + 1);
    size_t n = buf ? fread(buf, 1, cap, f) : 0;
    int bad = !buf || ferror(f);
    fclose(f);
    if (bad) { free(buf); return NULL; }
    buf[n] = 0; *len = n;
    return buf;
}

static int ps_mkdirs(const char *path) {
    char tmp[192]; snprintf(tmp, sizeof(tmp), "%.191s", path);
    for (char *p = tmp + 1; *p; p++)
        if (*p == '/') { *p = 0; if (mkdir(tmp, 0777) && errno != EEXIST) return -1; *p = '/'; }
    return mkdir(tmp, 0777) && errno != EEXIST ? -1 : 0;
}

static int ps_write(const char *dir, const char *name, const char *data, size_t len) {
    char path[192], tmp[208];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    snprintf(tmp, sizeof(tmp), "%s.neo-tmp", path);
    if (write_file(tmp, data, len)) { remove(tmp); return -1; }
    return rename(tmp, path);
}

/* Backup folder names are timestamps (YYYYMMDD-HHMMSS), so their names sort by age. */
static int ps_stamp_dir(const char *s) {
    if (strlen(s) != 15 || s[8] != '-') return 0;
    for (int i = 0; i < 15; i++) if (i != 8 && (s[i] < '0' || s[i] > '9')) return 0;
    return 1;
}

static int ps_cmp_name(const void *a, const void *b) { return strcmp(a, b); }

/* Deletes the oldest backup folders in root until at most `keep` remain. Other folders are left alone. */
static void ps_prune_backups(const char *root, int keep) {
    static char names[256][16];
    int n = 0; struct dirent *e;
    DIR *d = opendir(root);
    if (!d) return;
    while ((e = readdir(d)) && n < 256)
        if (ps_stamp_dir(e->d_name)) snprintf(names[n++], sizeof(names[0]), "%.15s", e->d_name);
    closedir(d);
    qsort(names, (size_t)n, sizeof(names[0]), ps_cmp_name);
    for (int i = 0; i < n - keep; i++) {
        char dir[192], path[224];
        snprintf(dir, sizeof(dir), "%.160s/%.15s", root, names[i]);
        if ((d = opendir(dir))) {
            while ((e = readdir(d)))
                if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
                    snprintf(path, sizeof(path), "%s/%.30s", dir, e->d_name);
                    remove(path);
                }
            closedir(d);
        }
        if (rmdir(dir)) log_line("patches: cannot delete old backup %s (errno %d)", dir, errno);
        else log_line("patches: old backup %s deleted", dir);
    }
}

/* Copies the current file to this run's backup folder (created on first use, keeping at most PS_MAX_BACKUPS). */
static int ps_backup(ps_result *r, const char *dir, const char *name, const char *data, size_t len) {
    if (!r->backup_dir[0]) {
        time_t now = time(NULL); struct tm tm; char stamp[32];
        localtime_r(&now, &tm);
        strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
        snprintf(r->backup_dir, sizeof(r->backup_dir), "%.160s/%.20s", PS_BACKUP_ROOT, stamp);
        ps_prune_backups(PS_BACKUP_ROOT, PS_MAX_BACKUPS - 1);
        if (ps_mkdirs(r->backup_dir)) { log_line("patches: cannot create %s (errno %d)", r->backup_dir, errno); r->backup_dir[0] = 0; return -1; }
    }
    char path[224]; snprintf(path, sizeof(path), "%s/%.15s", r->backup_dir, name);
    (void)dir;
    if (write_file(path, data, len)) return -1;
    log_line("patches: %s backed up to %s", name, r->backup_dir);
    return 0;
}

typedef struct { char name[16]; char title[96]; } ps_file;

/* Title ID files in dir and the Title of their first entry (read from the first 64 KiB). */
static int ps_scan(const char *dir, ps_file *files, int cap) {
    DIR *d = opendir(dir);
    if (!d) return -1;
    int n = 0; struct dirent *e;
    while ((e = readdir(d)) && n < cap) {
        if (!ps_title_file(e->d_name)) continue;
        char path[160]; size_t len; xm_block b;
        snprintf(path, sizeof(path), "%s/%.13s", dir, e->d_name);
        char *buf = ps_read(path, 64 << 10, &len);
        if (!buf) continue;
        if (xm_next(buf, len, 0, &b) && b.title && b.title_len < sizeof(files[n].title)) {
            snprintf(files[n].name, sizeof(files[n].name), "%.13s", e->d_name);
            memcpy(files[n].title, b.title, b.title_len); files[n].title[b.title_len] = 0;
            n++;
        }
        free(buf);
    }
    closedir(d);
    return n;
}

/* Merges one repository XML (repo_name like "Bloodborne_CUSA00900.xml") into every file of the same game. */
/* Entries renamed by a merge: their hash changes, so an enabled setting moves to the new hash. */
#define PS_MAX_RENAMES 512
typedef struct { char old_hash[9], new_hash[9], file[16]; } ps_rename;
static ps_rename ps_renames[PS_MAX_RENAMES];
static int ps_rename_count;

static void ps_tag_attr(const char *tag, size_t len, const char *attr, char *out, size_t cap) {
    size_t n; const char *v = xm_attr(tag, tag + len, attr, &n);
    if (v) gp_decode(v, n, out, cap); else out[0] = 0;
}

static uint32_t ps_tag_hash(const char *file, const char *tag, size_t len, const char *ver) {
    char name[160], title[160], elf[64];
    ps_tag_attr(tag, len, "Name", name, sizeof name);
    ps_tag_attr(tag, len, "Title", title, sizeof title);
    ps_tag_attr(tag, len, "AppElf", elf, sizeof elf);
    return gp_sid(GP_FOLDER) ^ gp_sid(file) ^ gp_sid(name) ^ gp_sid(title) ^ gp_sid(elf) ^ gp_sid(ver);
}

/* xm_rename_fn: logs the rename and records the old and new hash of every AppVer value. */
static void ps_on_rename(void *ctx, const char *old_tag, size_t old_len, const char *new_tag, size_t new_len) {
    const char *file = ctx;
    char old_name[160], new_name[160], vers[160];
    ps_tag_attr(old_tag, old_len, "Name", old_name, sizeof old_name);
    ps_tag_attr(new_tag, new_len, "Name", new_name, sizeof new_name);
    ps_tag_attr(new_tag, new_len, "AppVer", vers, sizeof vers);
    log_line("patches: %s: \"%.80s\" has the same patch lines as \"%.80s\", renamed", file, old_name, new_name);
    for (char *tok = vers, *next; tok; tok = next) {
        next = strchr(tok, ','); if (next) *next++ = 0;
        while (*tok == ' ' || *tok == '\t') tok++;
        char *e = tok + strlen(tok);
        while (e > tok && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
        if (!*tok || ps_rename_count >= PS_MAX_RENAMES) continue;
        ps_rename *m = &ps_renames[ps_rename_count++];
        snprintf(m->old_hash, sizeof m->old_hash, "%08x", ps_tag_hash(file, old_tag, old_len, tok));
        snprintf(m->new_hash, sizeof m->new_hash, "%08x", ps_tag_hash(file, new_tag, new_len, tok));
        snprintf(m->file, sizeof m->file, "%.15s", file);
    }
}

/* Turns on the new hash of every renamed entry that was enabled; the settings file is backed up first. */
static void ps_move_settings(ps_result *r, const char *dir) {
    if (!ps_rename_count) return;
    char path[192]; size_t len;
    snprintf(path, sizeof path, "%s/!_settings.xml", dir);
    char *cur = ps_read(path, PS_MAX_FILE, &len), *now = NULL;
    if (!cur) { log_line("patches: no settings file to update for renamed entries"); return; }
    size_t now_len = len;
    now = malloc(len + 1); if (!now) { free(cur); r->errors++; return; }
    memcpy(now, cur, len + 1);
    for (int i = 0; i < ps_rename_count; i++) {
        if (gp_setting(now, now_len, ps_renames[i].old_hash) != 1 || gp_setting(now, now_len, ps_renames[i].new_hash) == 1) continue;
        char *next; size_t next_len;
        if (gp_setting_set(now, now_len, ps_renames[i].new_hash, 1, &next, &next_len)) { log_line("patches: settings file malformed, not changed"); r->errors++; break; }
        free(now); now = next; now_len = next_len;
        log_line("patches: %s: enabled %s moved to %s", ps_renames[i].file, ps_renames[i].old_hash, ps_renames[i].new_hash);
        r->settings_moved++;
    }
    if (r->settings_moved) {
        if (ps_backup(r, dir, "!_settings.xml", cur, len)) { log_line("patches: backup of !_settings.xml failed, not changed"); r->errors++; r->settings_moved = 0; }
        else if (ps_write(dir, "!_settings.xml", now, now_len)) { log_line("patches: writing !_settings.xml failed (errno %d)", errno); r->errors++; r->settings_moved = 0; }
    }
    free(now); free(cur);
}

/* Title IDs in the <TitleID> block of a repository file; without one, the title ID in the file name. */
static int ps_listed_ids(const char *xml, size_t len, const char *repo_name, char ids[][16], int cap) {
    int n = 0;
    const char *a = xm_find(xml, len, "<TitleID>"), *m = xm_find(xml, len, "<Metadata");
    const char *b = a ? xm_find(a, len - (size_t)(a - xml), "</TitleID>") : NULL;
    if (a && b && (!m || b < m)) {
        for (const char *p = a; n < cap && (p = xm_find(p, (size_t)(b - p), "<ID>")); p += 4) {
            const char *v = p + 4, *e = xm_find(v, (size_t)(b - v), "</ID>");
            if (!e) break;
            while (v < e && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n')) v++;
            while (e > v && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
            snprintf(ids[n], 16, "%.*s.xml", (int)(e - v), v);
            if ((size_t)(e - v) == 9 && ps_title_file(ids[n])) {
                int dup = 0;
                for (int k = 0; k < n; k++) dup |= !strcmp(ids[k], ids[n]);
                if (!dup) n++;
            }
        }
    }
    const char *us = strrchr(repo_name, '_');
    if (!n && us && ps_title_file(us + 1)) snprintf(ids[n++], 16, "%s", us + 1);
    return n;
}

/* Merges a repository file into one title ID file, with a backup before the first change. */
static void ps_merge_into(ps_result *r, const char *dir, const char *name, const char *repo_name,
                          const char *xml, size_t xml_len) {
    char path[160]; size_t len, out_len; char *out = NULL; int added, replaced, renamed;
    snprintf(path, sizeof(path), "%s/%.15s", dir, name);
    char *cur = ps_read(path, PS_MAX_FILE, &len);
    if (!cur || xm_merge_ex(cur, len, xml, xml_len, &out, &out_len, &added, &replaced, &renamed, ps_on_rename, (void *)name)) {
        log_line("patches: %s unreadable or malformed, skipped", name); r->errors++; free(cur); return;
    }
    r->renamed += renamed;
    if (!added && !replaced && !renamed) { log_line("patches: %s already up to date with %s", name, repo_name); r->files_unchanged++; }
    else if (ps_backup(r, dir, name, cur, len)) {
        log_line("patches: backup of %s failed, file not changed", name); r->errors++;
    } else if (ps_write(dir, name, out, out_len)) {
        log_line("patches: writing %s failed (errno %d)", name, errno); r->errors++;
    } else {
        log_line("patches: %s <- %s: %d added, %d replaced, %d renamed", name, repo_name, added, replaced, renamed);
        r->files_updated++;
    }
    free(out); free(cur);
}

static void ps_apply(ps_result *r, const char *dir, const ps_file *files, int count,
                     const char *repo_name, const char *xml, size_t xml_len) {
    xm_block first;
    if (!xm_next(xml, xml_len, 0, &first) || !first.title || !xm_find(xml, xml_len, "</Patch>")) {
        log_line("patches: %s has no entries, skipped", repo_name); r->errors++; return;
    }
    r->games++;
    char ids[64][16];
    int nids = ps_listed_ids(xml, xml_len, repo_name, ids, 64), done[64] = {0};
    /* Files of the same game by Title, under any title ID. */
    for (int i = 0; i < count; i++) {
        if (!xm_title_is(xml, xml_len, files[i].title, strlen(files[i].title))) continue;
        for (int k = 0; k < nids; k++) done[k] |= !strcmp(ids[k], files[i].name);
        ps_merge_into(r, dir, files[i].name, repo_name, xml, xml_len);
    }
    /* Every listed title ID: merged when its file exists with another Title, created when missing. */
    for (int k = 0; k < nids; k++) {
        if (done[k]) continue;
        char path[160]; struct stat st;
        snprintf(path, sizeof(path), "%s/%.15s", dir, ids[k]);
        if (!stat(path, &st)) { ps_merge_into(r, dir, ids[k], repo_name, xml, xml_len); continue; }
        if (ps_write(dir, ids[k], xml, xml_len)) { log_line("patches: creating %s failed (errno %d)", ids[k], errno); r->errors++; continue; }
        log_line("patches: %s created from %s", ids[k], repo_name);
        r->files_created++;
    }
    if (!nids) { log_line("patches: %s has no title ID, skipped", repo_name); r->errors++; }
}

/* ---- SHA cache: repository file name -> git blob SHA it had when it was last merged without errors, and the
   title IDs ("CUSA00001,CUSA00002") of the patch files it feeds ---- */
typedef struct { char name[96]; char sha[41]; char ids[PS_CACHE_IDS * 10]; int seen; } ps_cache_ent;
static ps_cache_ent ps_cache[PS_MAX_FILES];
static int ps_cache_count, ps_cache_dirty;

static int ps_sha_ok(const char *s, size_t n) {
    if (n != 40) return 0;
    for (size_t i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

static ps_cache_ent *ps_cache_find(const char *name) {
    for (int i = 0; i < ps_cache_count; i++) if (!strcmp(ps_cache[i].name, name)) return &ps_cache[i];
    return NULL;
}

/* Title IDs a repository file feeds, as "CUSA00001,CUSA00002". 0 when there are none or too many to cache. */
static int ps_ids_csv(const char *xml, size_t len, const char *repo_name, char *csv, size_t cap) {
    char ids[64][16]; size_t o = 0;
    int n = ps_listed_ids(xml, len, repo_name, ids, 64);
    csv[0] = 0;
    if (n < 1) return 0;
    if (n > PS_CACHE_IDS || cap < (size_t)n * 10) { log_line("patches: %s lists %d title IDs, not cached", repo_name, n); return 0; }
    for (int i = 0; i < n; i++) o += (size_t)snprintf(csv + o, cap - o, "%s%.9s", i ? "," : "", ids[i]);
    return 1;
}

/* 1 when the cached title IDs are known and every one of those patch files exists in dir. Otherwise 0, with the
   reason in why. This is the failsafe against a deleted file being skipped because its SHA is cached. */
static int ps_cache_files_exist(const ps_cache_ent *c, const char *dir, char *why, size_t cap) {
    if (!c->ids[0]) { snprintf(why, cap, "its title IDs are not cached yet"); return 0; }
    for (const char *p = c->ids; *p;) {
        const char *comma = strchr(p, ',');
        size_t n = comma ? (size_t)(comma - p) : strlen(p);
        char id[16], path[192]; struct stat st;
        if (n != 9) { snprintf(why, cap, "its cached title IDs are invalid"); return 0; }
        snprintf(id, sizeof id, "%.9s.xml", p);
        if (!ps_title_file(id)) { snprintf(why, cap, "its cached title IDs are invalid"); return 0; }
        snprintf(path, sizeof path, "%s/%s", dir, id);
        if (stat(path, &st)) { snprintf(why, cap, "%s is missing", id); return 0; }
        p = comma ? comma + 1 : p + n;
    }
    return 1;
}

/* Records the SHA and title IDs of a file that was merged without errors. */
static void ps_cache_set(const char *name, const char *sha, const char *ids) {
    ps_cache_ent *c = ps_cache_find(name);
    if (!c) {
        if (ps_cache_count >= PS_MAX_FILES) return;
        c = &ps_cache[ps_cache_count++];
        snprintf(c->name, sizeof c->name, "%.95s", name);
        c->sha[0] = 0; c->ids[0] = 0;
    }
    if (strncmp(c->sha, sha, 40) || strcmp(c->ids, ids)) {
        memcpy(c->sha, sha, 40); c->sha[40] = 0;
        snprintf(c->ids, sizeof c->ids, "%s", ids);
        ps_cache_dirty = 1;
    }
    c->seen = 1;
}

/* Loads the cache file; a missing or damaged file just means everything is checked again. */
static void ps_cache_load(void) {
    char path[192]; size_t len;
    ps_cache_count = 0; ps_cache_dirty = 0;
    snprintf(path, sizeof path, "%s/%s", PS_CACHE_DIR, PS_CACHE_NAME);
    char *buf = ps_read(path, PS_CACHE_MAX, &len);
    if (!buf) { log_line("patches: no cache file %s, every repository file will be checked", path); return; }
    for (char *line = buf, *next; *line && ps_cache_count < PS_MAX_FILES; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0; else next = line + strlen(line);
        size_t ll = strlen(line);
        if (ll && line[ll - 1] == '\r') line[--ll] = 0;
        if (ll < 42 || line[40] != ' ' || !ps_sha_ok(line, 40)) continue;
        char *nm = line + 41, *ids = strchr(nm, ' ');
        if (ids) *ids++ = 0;
        if (!*nm || strlen(nm) >= sizeof ps_cache[0].name) continue;
        ps_cache_ent *c = &ps_cache[ps_cache_count++];
        memcpy(c->sha, line, 40); c->sha[40] = 0;
        snprintf(c->name, sizeof c->name, "%s", nm);
        c->ids[0] = 0;                                 /* a line without title IDs (older cache file) is never trusted */
        if (ids && strlen(ids) < sizeof c->ids) snprintf(c->ids, sizeof c->ids, "%s", ids);
        c->seen = 0;
    }
    free(buf);
    log_line("patches: cache %s has %d entries", path, ps_cache_count);
}

/* Set before ps_fetch to delete the cache file first, so every repository file is downloaded and merged again and
   the cache is written from scratch. */
static int ps_full_sync;

static void ps_cache_delete(void) {
    char path[192];
    ps_cache_count = 0; ps_cache_dirty = 0;
    snprintf(path, sizeof path, "%s/%s", PS_CACHE_DIR, PS_CACHE_NAME);
    if (remove(path) && errno != ENOENT) log_line("patches: cannot delete %s (errno %d), ignoring it", path, errno);
    else log_line("patches: full sync, cache deleted");
}

/* Writes the cache with the files that are still listed on GitHub (others are dropped), only when it changed. */
static void ps_cache_save(void) {
    int keep = 0;
    for (int i = 0; i < ps_cache_count; i++) keep += ps_cache[i].seen;
    if (keep != ps_cache_count) ps_cache_dirty = 1;
    if (!ps_cache_dirty) { log_line("patches: cache unchanged"); return; }
    size_t cap = (size_t)keep * (41 + sizeof ps_cache[0].name + 1 + sizeof ps_cache[0].ids + 2) + 1, n = 0;
    char *buf = malloc(cap);
    if (!buf) { log_line("patches: out of memory saving the cache"); return; }
    for (int i = 0; i < ps_cache_count; i++) {
        if (!ps_cache[i].seen) continue;
        if (ps_cache[i].ids[0]) n += (size_t)snprintf(buf + n, cap - n, "%s %s %s\n", ps_cache[i].sha, ps_cache[i].name, ps_cache[i].ids);
        else n += (size_t)snprintf(buf + n, cap - n, "%s %s\n", ps_cache[i].sha, ps_cache[i].name);
    }
    if (ps_mkdirs(PS_CACHE_DIR) || ps_write(PS_CACHE_DIR, PS_CACHE_NAME, buf, n))
        log_line("patches: cannot write cache in %s (errno %d)", PS_CACHE_DIR, errno);
    else log_line("patches: cache saved, %d entries", keep);
    free(buf);
}

/* ---- Minimal JSON helpers for the GitHub contents listing ---- */

/* Pointer just past the '}' closing the object that starts at p, or NULL. Braces inside strings are ignored. */
static const char *ps_json_obj_end(const char *p) {
    int depth = 0, str = 0;
    for (; *p; p++) {
        if (str) { if (*p == '\\' && p[1]) p++; else if (*p == '"') str = 0; }
        else if (*p == '"') str = 1;
        else if (*p == '{') depth++;
        else if (*p == '}' && --depth == 0) return p + 1;
    }
    return NULL;
}

/* Value of the string field "key" in [obj, end): its start and length (still escaped), NULL when the field is
   missing or not a string (for example "download_url": null on folders). */
static const char *ps_json_str(const char *obj, const char *end, const char *key, size_t *n) {
    char pat[32]; snprintf(pat, sizeof pat, "\"%s\"", key);
    size_t pl = strlen(pat);
    for (const char *p = obj; p + pl < end; p++) {
        if (*p != '"' || strncmp(p, pat, pl)) continue;
        const char *v = p + pl;
        while (v < end && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n')) v++;
        if (v >= end || *v != ':') continue;          /* the text was a value, not a key */
        v++;
        while (v < end && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n')) v++;
        if (v >= end || *v != '"') return NULL;
        const char *e = ++v;
        while (e < end && *e != '"') { if (*e == '\\' && e + 1 < end) e++; e++; }
        if (e >= end) return NULL;
        *n = (size_t)(e - v);
        return v;
    }
    return NULL;
}

#ifndef PS_NO_HTTP
int sceNetInit(void);
int sceNetPoolCreate(const char *, int, int);
int sceSslInit(size_t);
int sceHttpInit(int, int, size_t);
int sceHttpCreateTemplate(int, const char *, int, int);
int sceHttpsSetSslCallback(int, void *, void *);
int sceHttpSetResponseHeaderMaxSize(int, size_t);
int sceHttpSetConnectTimeOut(int, uint32_t);
int sceHttpSetRecvTimeOut(int, uint32_t);
int sceHttpSetResolveTimeOut(int, uint32_t);
int sceHttpCreateConnectionWithURL(int, const char *, int);
int sceHttpDeleteConnection(int);
int sceHttpCreateRequestWithURL(int, int, const char *, uint64_t);
int sceHttpDeleteRequest(int);
int sceHttpSendRequest(int, const void *, size_t);
int sceHttpGetStatusCode(int, int *);
int sceHttpReadData(int, void *, size_t);

/* The payload process has no CA store: certificate verification fails (0x8095f00c), so the callback accepts the
   server certificate, as the ELF loader does for https payload URLs. */
static int ps_ssl_cb(void) { return 0; }

static void ps_disconnect(int *conn) {
    if (*conn >= 0) sceHttpDeleteConnection(*conn);
    *conn = -1;
}

/* GET over HTTPS; returns a malloc'd NUL-terminated body, NULL on failure (reason in log).
   *conn is -1 or a connection kept from an earlier GET to the same host: reusing it saves a TCP and TLS handshake per
   file. The caller owns it (one per thread) and ends with ps_disconnect(). */
static char *ps_get_on(int *conn, const char *url, size_t *len) {
    static int tmpl = -1;
    if (tmpl < 0) {
        int pool, ssl, ctx;
        sceNetInit();
        if ((pool = sceNetPoolCreate("neo-patches", 256 * 1024, 0)) < 0 || (ssl = sceSslInit(1024 * 1024)) < 0 ||
            (ctx = sceHttpInit(pool, ssl, 1024 * 1024)) < 0 || (tmpl = sceHttpCreateTemplate(ctx, VERSION, 2, 1)) < 0 ||
            sceHttpSetResponseHeaderMaxSize(tmpl, 0x4000) < 0 || sceHttpsSetSslCallback(tmpl, ps_ssl_cb, NULL)) {
            log_line("patches: HTTP init failed"); tmpl = -1; return NULL;
        }
        /* DNS lookups default to 30 s: with a router that has no internet the sync would stall that long.
           The console tries a DNS lookup twice, so a server that never answers takes 10 s to fail. */
        sceHttpSetResolveTimeOut(tmpl, 5 * 1000 * 1000);
        sceHttpSetConnectTimeOut(tmpl, 5 * 1000 * 1000);
        sceHttpSetRecvTimeOut(tmpl, 5 * 1000 * 1000);
    }
    int req, status, rc, reused;
    for (;;) {
        req = -1; status = 0; rc = -1;
        reused = *conn >= 0;
        if (!reused) *conn = sceHttpCreateConnectionWithURL(tmpl, url, 1);
        if (*conn >= 0) req = sceHttpCreateRequestWithURL(*conn, 0, url, 0);
        if (req >= 0) rc = sceHttpSendRequest(req, NULL, 0);
        if (!rc && !sceHttpGetStatusCode(req, &status) && status == 200) break;
        if (req >= 0) sceHttpDeleteRequest(req);
        int failed = *conn;
        ps_disconnect(conn);
        if (reused && !status) continue;   /* the server closed the kept connection: once more on a new one */
        log_line("patches: GET %s failed (conn %x, req %x, rc %x, HTTP %d)", url, failed, req, rc, status);
        return NULL;
    }
    size_t cap = 64 * 1024, n = 0; char *buf = malloc(cap + 1);
    for (;;) {
        if (!buf) break;
        if (n == cap) {
            if (cap >= PS_MAX_FILE) { free(buf); buf = NULL; break; }
            char *bigger = realloc(buf, cap * 2 + 1);
            if (!bigger) { free(buf); buf = NULL; break; }
            buf = bigger; cap *= 2;
        }
        int got = sceHttpReadData(req, buf + n, cap - n);
        if (got < 0) { free(buf); buf = NULL; break; }
        if (!got) break;
        n += (size_t)got;
    }
    sceHttpDeleteRequest(req);
    if (!buf) { ps_disconnect(conn); log_line("patches: reading %s failed", url); return NULL; }
    log_line("patches: GET %s: %zu bytes", url, n);
    buf[n] = 0; *len = n;
    return buf;
}

/* One GET on its own connection. */
static char *ps_get(const char *url, size_t *len) {
    int conn = -1;
    char *body = ps_get_on(&conn, url, len);
    ps_disconnect(&conn);
    return body;
}
#else
#define ps_get_on(conn, url, len) ((void)(conn), ps_get(url, len))
#define ps_disconnect(conn) ((void)(conn))
#endif

/* ---- One sync, in two parts: ps_fetch does all the network work and changes no file, so it can run in its own
   thread; ps_merge_step then changes the patch system files, one repository file per call, so the caller can answer
   other requests in between. The cache belongs to ps_fetch until it returns and to ps_merge_step after that. ---- */
typedef struct { char name[256]; char url[256]; char sha[41]; char *xml; size_t len; } ps_item;   /* sha "" = not cacheable */
typedef struct {
    ps_item *items; int count, cap, next;
    int listed, ignored, failed, scanned, files;
    ps_result r;
} ps_job;

static ps_item *ps_job_add(ps_job *j) {
    if (j->count == j->cap) {
        int cap = j->cap ? j->cap * 2 : 64;
        ps_item *bigger = realloc(j->items, (size_t)cap * sizeof *bigger);
        if (!bigger) return NULL;
        j->items = bigger; j->cap = cap;
    }
    ps_item *it = &j->items[j->count++];
    memset(it, 0, sizeof *it);
    return it;
}

static void ps_job_free(ps_job *j) {
    for (int i = 0; i < j->count; i++) free(j->items[i].xml);
    free(j->items);
    j->items = NULL; j->count = j->cap = j->next = 0;
}

typedef struct { ps_item *items; int count, next; } ps_queue;

/* Takes the next file until none is left, on a connection of its own. */
static void *ps_worker(void *arg) {
    ps_queue *q = arg;
    int conn = -1, i;
    while ((i = __atomic_fetch_add(&q->next, 1, __ATOMIC_RELAXED)) < q->count)
        q->items[i].xml = ps_get_on(&conn, q->items[i].url, &q->items[i].len);
    ps_disconnect(&conn);
    return NULL;
}

/* Downloads the queued files, PS_WORKERS at a time (this thread is one of them, so a thread that cannot start only
   makes it slower). Failed files get one more try, one at a time, until one fails again. The order is kept. */
static void ps_download(ps_job *j) {
    ps_queue q = {j->items, j->count, 0};
    pthread_t th[PS_WORKERS];
    pthread_attr_t attr;
    int n = 0, keep = 0, retry = 1, conn = -1;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);      /* HTTPS runs on this stack */
    /* With PS_WORKERS 1 (host tests) the loop never runs, so th[n] is never indexed with -1. */
    /* cppcheck-suppress negativeIndex */
    while (n < PS_WORKERS - 1 && n < j->count - 1 && !pthread_create(&th[n], &attr, ps_worker, &q)) n++;
    pthread_attr_destroy(&attr);
    ps_worker(&q);
    for (int i = 0; i < n; i++) pthread_join(th[i], NULL);
    for (int i = 0; i < j->count; i++) {
        ps_item *it = &j->items[i];
        if (!it->xml && retry) retry = (it->xml = ps_get_on(&conn, it->url, &it->len)) != NULL;
        if (!it->xml) { j->r.errors++; continue; }
        j->items[keep++] = *it;
    }
    ps_disconnect(&conn);
    j->count = keep;
}

/* Downloads the listing of the repository's xml/ folder and every file in it that the cache does not cover. */
static void ps_fetch(ps_job *j) {
    memset(j, 0, sizeof *j);
    log_line("patches: sync started, listing %s", PS_LIST_URL);
    size_t list_len;
    char *list = ps_get(PS_LIST_URL, &list_len);
    if (!list) { j->failed = 1; return; }
    if (ps_full_sync) ps_cache_delete(); else ps_cache_load();   /* only once GitHub answered: offline keeps the cache */
    for (const char *p = list; (p = strchr(p, '{'));) {
        const char *obj = p, *oe = ps_json_obj_end(p);
        if (!oe) break;
        p = oe;                                        /* skips nested objects such as _links */
        size_t ul, sl = 0;
        const char *url = ps_json_str(obj, oe, "download_url", &ul), *sha = ps_json_str(obj, oe, "sha", &sl);
        if (!url) { j->ignored++; continue; }          /* folders have "download_url": null */
        char u[256];
        if (ul >= sizeof(u) || strncmp(url, PS_RAW_PREFIX, strlen(PS_RAW_PREFIX)) || ul < 4 || memcmp(url + ul - 4, ".xml", 4)) {
            log_line("patches: listing entry %.*s skipped (not a repository XML)", (int)(ul < 200 ? ul : 200), url); j->ignored++; continue;
        }
        memcpy(u, url, ul); u[ul] = 0;
        const char *repo_name = strrchr(u, '/') + 1;
        j->listed++;
        /* Files without a usable SHA (or a name the cache cannot hold) are always downloaded. */
        int cacheable = sha && ps_sha_ok(sha, sl) && strlen(repo_name) < sizeof ps_cache[0].name &&
                        !strpbrk(repo_name, " \t\r\n");
        ps_cache_ent *ce = cacheable ? ps_cache_find(repo_name) : NULL;
        if (ce) ce->seen = 1;                          /* still listed, so it stays in the cache */
        if (ce && !strncmp(ce->sha, sha, 40)) {
            /* Same SHA is not enough: a deleted patch file must be downloaded and created again. */
            char why[48];
            if (ps_cache_files_exist(ce, PS_DIR, why, sizeof why)) {
                log_line("patches: %s unchanged on GitHub (SHA %.7s), skipped", repo_name, sha);
                j->r.skipped++; continue;
            }
            log_line("patches: %s unchanged on GitHub but %s, downloading again", repo_name, why);
        }
        ps_item *it = ps_job_add(j);
        if (!it) { j->r.errors++; continue; }
        snprintf(it->name, sizeof it->name, "%s", repo_name);
        snprintf(it->url, sizeof it->url, "%s", u);
        if (cacheable) snprintf(it->sha, sizeof it->sha, "%.40s", sha);
    }
    free(list);
    ps_download(j);
}

/* Merges the next downloaded file into the patch system files. Returns 1 while there is more to do; at 0 the job is
   finished and freed, and the caller logs the summary in j->r.message. */
static int ps_merge_step(ps_job *j) {
    static ps_file files[PS_MAX_FILES];
    ps_result *r = &j->r;
    if (j->failed) { snprintf(r->message, sizeof(r->message), "Game patches: download failed, files not changed"); return 0; }
    if (!j->scanned) {
        j->scanned = 1;
        ps_rename_count = 0;
        j->files = ps_scan(PS_DIR, files, PS_MAX_FILES);
        if (j->files < 0) {
            if (ps_mkdirs(PS_DIR)) { ps_job_free(j); snprintf(r->message, sizeof(r->message), "Game patches: %s unavailable", PS_DIR); return 0; }
            log_line("patches: %s did not exist, created", PS_DIR);
            j->files = 0;
        }
        log_line("patches: %d title ID files in %s", j->files, PS_DIR);
        return 1;
    }
    if (j->next < j->count) {
        ps_item *it = &j->items[j->next++];
        int errors_before = r->errors;
        ps_apply(r, PS_DIR, files, j->files, it->name, it->xml, it->len);
        char csv[sizeof ps_cache[0].ids];
        if (it->sha[0] && ps_ids_csv(it->xml, it->len, it->name, csv, sizeof csv) && r->errors == errors_before)
            ps_cache_set(it->name, it->sha, csv);
        free(it->xml); it->xml = NULL;
        return 1;
    }
    ps_job_free(j);
    ps_cache_save();
    ps_move_settings(r, PS_DIR);
    log_line("patches: listing had %d repository XMLs, %d other entries skipped", j->listed, j->ignored);
    int changed = r->files_updated + r->files_created;
    if (!r->games && !r->skipped) snprintf(r->message, sizeof(r->message), "Game patches: no patch files found in the repository");
    else if (!r->games) snprintf(r->message, sizeof(r->message), "Game patches: up to date, %d file%s unchanged%s",
                                 r->skipped, r->skipped == 1 ? "" : "s", r->errors ? ", errors in log" : "");
    else snprintf(r->message, sizeof(r->message), "Game patches: %d game%s, %d file%s updated, %d created, %d file%s unchanged%s%s%s%.120s",
                  r->games, r->games == 1 ? "" : "s", r->files_updated, r->files_updated == 1 ? "" : "s", r->files_created,
                  r->files_unchanged + r->skipped, r->files_unchanged + r->skipped == 1 ? "" : "s", r->renamed ? ", same patches renamed" : "", r->errors ? ", errors in log" : "", changed && r->backup_dir[0] ? "\nBackup: " : "",
                  changed && r->backup_dir[0] ? r->backup_dir : "");
    return 0;
}

/* ---- "Patch updates" bar: its list and the icons of the listed games, apart from the patch sync so that they never
   delay it. Same two parts: ps_recent_fetch in its own thread, ps_recent_save in the caller's. Whatever is missing
   keeps the saved list, or the first letter of the game in place of its icon. ---- */
#define PS_RECENT_SECONDS 15
typedef struct {
    char *list; size_t len;
    struct { char tid[10]; char *jpg; size_t len; } icons[RECENT_MAX];
} ps_recent_job;

/* Icons for the games that are not installed: <first title ID>.jpg */
static void ps_icon_path(char *out, size_t cap, const char *tid) { snprintf(out, cap, "%.190s/icons/%.9s.jpg", PS_CACHE_DIR, tid); }

/* Starts no request once the given seconds have passed. */
static void ps_recent_fetch(ps_recent_job *j, int seconds) {
    struct timespec t0, t;
    memset(j, 0, sizeof *j);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (seconds <= 0) return;
    int conn = -1;
    if (!(j->list = ps_get_on(&conn, PS_RECENT_URL, &j->len))) return;
    recent_game games[RECENT_MAX];
    int n = recent_parse(j->list, games, RECENT_MAX);
    for (int i = 0; i < n; i++) {
        char path[224], url[160];
        ps_icon_path(path, sizeof path, games[i].ids);
        if (!access(path, F_OK)) continue;
        clock_gettime(CLOCK_MONOTONIC, &t);
        if (t.tv_sec - t0.tv_sec >= seconds) { log_line("patches: icons not finished in %d s, the rest at the next update", seconds); break; }
        snprintf(j->icons[i].tid, sizeof j->icons[i].tid, "%.9s", games[i].ids);
        snprintf(url, sizeof url, PS_ICON_URL, games[i].ids);
        j->icons[i].jpg = ps_get_on(&conn, url, &j->icons[i].len);
    }
    ps_disconnect(&conn);
}

/* Saves a valid list that differs from the saved one, and the icons. Returns 1 when something was saved. */
static int ps_recent_save(ps_recent_job *j) {
    recent_game first; size_t n = 0; int saved = 0;
    if (j->list && recent_parse(j->list, &first, 1)) {
        char path[224]; snprintf(path, sizeof path, "%.190s/%s", PS_CACHE_DIR, PS_RECENT_NAME);
        char *old = ps_read(path, PS_MAX_FILE, &n);
        if (!old || n != j->len || memcmp(old, j->list, n)) {
            if (ps_mkdirs(PS_CACHE_DIR) || ps_write(PS_CACHE_DIR, PS_RECENT_NAME, j->list, j->len))
                log_line("patches: saving %s failed (errno %d)", path, errno);
            else saved = 1;
        }
        free(old);
    }
    for (int i = 0; i < RECENT_MAX; i++) {
        const unsigned char *p = (const unsigned char *)j->icons[i].jpg; n = j->icons[i].len;
        if (p && n >= 4 && n <= RECENT_ICON_MAX && p[0] == 0xFF && p[1] == 0xD8 && p[2] == 0xFF) {
            char dir[200], name[16];
            snprintf(dir, sizeof dir, "%.190s/icons", PS_CACHE_DIR); snprintf(name, sizeof name, "%.9s.jpg", j->icons[i].tid);
            if (ps_mkdirs(dir) || ps_write(dir, name, j->icons[i].jpg, n)) log_line("patches: saving icon %s failed (errno %d)", name, errno);
            else saved = 1;
        }
        free(j->icons[i].jpg);
    }
    free(j->list);
    memset(j, 0, sizeof *j);
    return saved;
}
