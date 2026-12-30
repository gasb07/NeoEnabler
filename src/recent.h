/* GPL-3.0-only. The "New patches" list of the panel: recent-patches.txt of the repository, one line per game with tab
   separated fields: date (YYYY-MM-DD), "game" or "patch", title IDs, title, new entries. Text only, no device access. */
#pragma once
#include <stdio.h>
#include <string.h>

#define RECENT_SHOWN 6
typedef struct { char date[12]; int new_game; char ids[256]; char title[96]; char entries[256]; } recent_game;

/* "AAAA00000,BBBB00000": only title IDs, because they are used in links. */
static int recent_ids_ok(const char *s) {
    for (;;) {
        for (int i = 0; i < 9; i++) if (i < 4 ? s[i] < 'A' || s[i] > 'Z' : s[i] < '0' || s[i] > '9') return 0;
        if (!s[9]) return 1;
        if (s[9] != ',') return 0;
        s += 10;
    }
}

/* "2026-12-29" -> "29 Dec"; -1 when it is not a date. */
static int recent_day(const char *date, char *out, size_t cap) {
    static const char months[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (strlen(date) != 10 || date[4] != '-' || date[7] != '-') return -1;
    for (int i = 0; i < 10; i++) if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9')) return -1;
    int m = (date[5] - '0') * 10 + date[6] - '0', d = (date[8] - '0') * 10 + date[9] - '0';
    if (m < 1 || m > 12 || d < 1 || d > 31) return -1;
    snprintf(out, cap, "%d %s", d, months[m - 1]);
    return 0;
}

/* Copies one field; a longer one is cut at a UTF-8 character. */
static void recent_copy(char *out, size_t cap, const char *s, size_t n) {
    if (n >= cap) { n = cap - 1; while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--; }
    memcpy(out, s, n); out[n] = 0;
}

/* Reads up to cap games; lines that do not have the expected fields are skipped. Returns how many were read. */
static int recent_parse(const char *text, recent_game *out, int cap) {
    int n = 0;
    for (const char *p = text; p && *p && n < cap;) {
        const char *end = p + strcspn(p, "\r\n"), *field[5]; size_t len[5]; int f = 0;
        for (const char *q = p; f < 5; f++) {
            const char *tab = memchr(q, '\t', (size_t)(end - q));
            field[f] = q; len[f] = (size_t)((tab ? tab : end) - q);
            if (!tab) { f++; break; }
            q = tab + 1;
        }
        char day[16]; recent_game *g = &out[n];
        if (f == 5 && len[0] == 10 && len[2] < sizeof g->ids && len[3] && len[4]) {
            recent_copy(g->date, sizeof g->date, field[0], len[0]);
            recent_copy(g->ids, sizeof g->ids, field[2], len[2]);
            recent_copy(g->title, sizeof g->title, field[3], len[3]);
            recent_copy(g->entries, sizeof g->entries, field[4], len[4]);
            g->new_game = len[1] == 4 && !memcmp(field[1], "game", 4);
            if ((g->new_game || (len[1] == 5 && !memcmp(field[1], "patch", 5))) && !recent_day(g->date, day, sizeof day) && recent_ids_ok(g->ids)) n++;
        }
        p = end + strspn(end, "\r\n");
    }
    return n;
}

static int recent_has(const recent_game *g, const char *tid) { return strlen(tid) == 9 && strstr(g->ids, tid) != NULL; }
