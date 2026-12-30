/* Host-only: the "New patches" list. Usage: recent_test <recent-patches.txt> */
#include <assert.h>
#include <stdlib.h>
#include "../src/recent.h"

int main(int argc, char **argv) {
    recent_game g[12]; char day[16];
    assert(recent_parse("", g, 12) == 0);
    assert(recent_parse("2026-12-29\tgame\tCUSA02636,CUSA00194\tUntil Dawn\t1440p, Native 4K\r\n"
                        "2026-12-07\tpatch\tCUSA08519\tRed Dead\t120 FPS", g, 12) == 2);
    assert(g[0].new_game && !g[1].new_game && !strcmp(g[0].entries, "1440p, Native 4K") && !strcmp(g[1].entries, "120 FPS"));
    assert(recent_has(&g[0], "CUSA00194") && !recent_has(&g[0], "CUSA08519") && !recent_has(&g[0], "") && !recent_has(&g[0], "CUSA"));
    assert(!recent_day(g[1].date, day, sizeof day) && !strcmp(day, "7 Dec"));
    /* Damaged lines are skipped, the others stay */
    const char *bad[] = {"<html>not found</html>", "2026-13-01\tgame\tCUSA00001\tA\tB", "2026-12-01\tother\tCUSA00001\tA\tB",
                         "2026-12-01\tgame\tCUSA0001\tA\tB", "2026-12-01\tgame\tCUSA00001'\tA\tB", "2026-12-01\tgame\tCUSA00001,\tA\tB",
                         "2026-12-01\tgame\tCUSA00001\t\tB", "2026-12-01\tgame\tCUSA00001\tA", "\t\t\t\t"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        char text[256]; snprintf(text, sizeof text, "%s\n2026-12-01\tgame\tCUSA00002\tGood\tB\n", bad[i]);
        assert(recent_parse(text, g, 12) == 1 && !strcmp(g[0].title, "Good"));
    }
    /* Long fields are cut at a whole character */
    char longer[700] = "2026-12-01\tgame\tCUSA00001\tT\ta"; for (int i = 0; i < 300; i++) strcat(longer, "\xC3\xA9");
    assert(recent_parse(longer, g, 1) == 1 && strlen(g[0].entries) == 255 && !(strlen(g[0].entries + 1) % 2));
    /* The file of the repository */
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb"); assert(f);
    static char text[65536]; size_t n = fread(text, 1, sizeof text - 1, f); fclose(f);
    int lines = 0; for (size_t i = 0; i < n; i++) lines += text[i] == '\n';
    assert(lines > 0 && lines <= 12 && recent_parse(text, g, 12) == lines);
    puts("PASS New patches list");
    return 0;
}
