/* Host unit test of the decision logic in src/module.c (no camera, no emulator).
 *
 *   cc -std=c11 -w -I src -I /path/to/Fenestra/include -o test_logic tests/test_logic.c && ./test_logic
 *
 * Checks: aligned machine reads, which release-mode words count as H+, the RawAdBits value the module asks for (H+ / other modes, option on / off,
 * while stopping), the .sel name and parser (h=0 / h=1, older m= e= files ignored), the status row text, and that every text the
 * module shows uses only characters the camera font draws in every UI language and fits a menu row (27 characters).
 */
#include <stdio.h>
#include <string.h>
#include "module.c"

static int fails;
static void ok(int c, const char *what) { if (!c) ++fails; printf("%-4s %s\n", c ? "ok" : "FAIL", what); }

static uint32_t want(uint32_t a, uint32_t b, uint32_t o, uint32_t st) {
    rel_a = a; rel_b = b; on = o; stopping = st;
    const uint32_t w = want_bits();
    stopping = 0u;
    return w;
}
static void parse(const char *t) { sel_parse((const uint8_t *)t, (uint32_t)strlen(t)); }
static int drawable(const char *s) {          /* the Chinese, Japanese and Korean fonts lack these */
    static const char bad[] = "$&'<=?@\\^_`jq{|}~";
    if (strlen(s) > 27u) return 0;
    for (; *s; ++s) if (strchr(bad, *s) || (unsigned char)*s >= 0x80u) return 0;
    return 1;
}

int main(void) {
    /* H+ = continuous (key 0x2000 = 1) and extended (key 0x1F26 = 2) */
    ok(want(1, 2, 1, 0) == 0u, "H+ option on -> 12-bit (0)");
    ok(want(1, 2, 0, 0) == 1u, "H+ option off -> 14-bit (1)");
    ok(want(1, 2, 1, 1) == 1u, "H+ while stopping -> 14-bit");
    ok(want(1, 1, 1, 0) == 1u, "CH -> 14-bit");
    ok(want(1, 0, 1, 0) == 1u, "CL -> 14-bit");
    ok(want(0, 2, 1, 0) == 1u, "S (sub 2) -> 14-bit");
    ok(want(2, 2, 1, 0) == 1u, "other mode -> 14-bit");
    ok(want(1, 3, 1, 0) == 1u, "C30 sub value -> 14-bit");
    ok(want(1, 6, 1, 0) == 1u, "C15 sub value -> 14-bit");
    ok(want(0xffffffffu, 0xffffffffu, 1, 0) == 1u, "unread mode -> 14-bit");

    /* core.machine only accepts naturally aligned reads */
    int aligned = 1;
    for (unsigned i = 0u; i < NPRE; ++i) aligned &= (k_pre_va[i] & 3u) == 0u;
    ok(aligned, "preflight reads 4-byte aligned");
    ok((REL_A_VA & 7u) == 0u && (REL_B_VA & 7u) == 0u, "release-mode reads 8-byte aligned");
    ok(REL_B_VA + 4u == UINT64_C(0x0a03cd9194), "continuous-mode word is the high half of the second read");

    char n[16];
    sel_name(n, 0u); ok(strcmp(n, "zfbs0000.sel") == 0, "sel name 0");
    sel_name(n, 0x00abu); ok(strcmp(n, "zfbs00ab.sel") == 0, "sel name 0xab");
    on = 1u; parse("zf-burst h=0\n"); ok(on == 0u, "parse h=0");
    parse("zf-burst h=1\n"); ok(on == 1u, "parse h=1");
    on = 1u; parse("zf-burst m=1 e=0\n"); ok(on == 1u, "older m= e= file ignored");
    on = 0u; parse("zf-burst h=7\n"); ok(on == 0u, "h=7 ignored");
    on = 1u; parse("xh=0\n"); ok(on == 1u, "h= must start a word");

    /* H+ speed: table words */
    stopping = 0u;
    sp = 0u; ok(want_word(0) == w64(71u, 89u) && want_word(2) == w64(66u, 120u), "speed 14: stock words");
    sp = 1u; ok(want_word(0) == w64(66u, 89u) && want_word(1) == w64(66u, 89u) && want_word(2) == w64(66u, 120u), "speed 15: 12-bit 66 ms");
    sp = 2u; ok(want_word(0) == w64(62u, 89u) && want_word(1) == w64(62u, 89u) && want_word(2) == w64(62u, 120u), "speed 16: 12-bit 62 ms");
    stopping = 1u; ok(want_word(0) == w64(71u, 89u), "stopping: stock words"); stopping = 0u;
    ok(word_ok(0, w64(71u, 89u)) && word_ok(0, w64(66u, 89u)) && word_ok(0, w64(62u, 89u)), "accepted words");
    ok(!word_ok(0, w64(71u, 71u)) && !word_ok(0, w64(49u, 89u)) && !word_ok(0, w64(60u, 89u)) && !word_ok(2, w64(66u, 89u)), "foreign words rejected");
    on = 1u; sp = 0u; parse("zf-burst h=0 s=2\n"); ok(on == 0u && sp == 2u, "parse h=0 s=2");
    parse("zf-burst h=1 s=7\n"); ok(on == 1u && sp == 2u, "s=7 ignored");
    parse("zf-burst h=1 s=6\n"); ok(sp == 2u, "s=6 from a test build -> 16 fps");
    parse("zf-burst h=1 s=1\n"); ok(sp == 1u, "parse s=1");
    ok(NSPEED == 3u && k_speed_ms[1] == 66u && k_speed_ms[2] == 62u, "options 14 / 15 / 16 fps");
    ok(word_ok(0, w64(50u, 89u)) && word_ok(2, w64(58u, 120u)), "test-build values accepted (then rewritten)");
    sp = 2u; ok(want_word(1) == w64(62u, 89u), "16 fps replaces a left-over 50 ms"); sp = 0u;
    { char t[24]; sp = 1u; on = 1u; sel_format(t, sizeof(t)); ok(strcmp(t, "zf-burst h=1 s=1\n") == 0, "sel format"); }
    sp = 0u;

    /* one zfbs.sel: paths for the firmware remove, migration from numbered files */
    { char t[32]; uint32_t n = sel_path(t, sizeof(t), SEL_FILE);
      ok(strcmp(t, "A:\\FENESTRA\\zfbs.sel") == 0 && n == 21u, "main path");
      char nm[16]; sel_name(nm, 0x1fu); n = sel_path(t, sizeof(t), nm);
      ok(strcmp(t, "A:\\FENESTRA\\zfbs001f.sel") == 0 && n == 25u && n <= MEM_BYTES - LEG_OFF, "numbered path fits"); }
    ok(NPRE == 8u && k_pre_va[6] == RM_ADDR && k_pre_val[6] == 0xf81e0ff4u, "remove wrapper in preflight");
    save_pending = 0u; have_main = 0u; sel_last1 = 33u; rm_h = 7u; load_done();
    ok(save_pending == 1u && leg_n == 33u, "numbered only: save zfbs.sel, then delete 33");
    save_pending = 0u; have_main = 1u; sel_last1 = 4u; load_done();
    ok(save_pending == 0u && leg_n == 4u, "zfbs.sel + numbered: keep zfbs.sel, delete numbered");
    save_pending = 0u; have_main = 1u; sel_last1 = 0u; load_done();
    ok(save_pending == 0u && leg_n == 0u, "zfbs.sel only: nothing to do");
    save_pending = 0u; have_main = 0u; sel_last1 = 3u; rm_h = 0u; load_done();
    ok(save_pending == 1u && leg_n == 0u, "no remove: first zfbs.sel only, numbered kept");
    save_pending = 0u; have_main = 0u; sel_last1 = 0u; leg_n = 0u; rm_h = 0u; stage = 0u;

    char s[64];
    err = 0; rel_a = 1u; rel_b = 2u; bits = 0u; status_text(s, sizeof(s));
    ok(strcmp(s, "H+, 12-bit") == 0, s);
    rel_a = 1u; rel_b = 1u; bits = 1u; status_text(s, sizeof(s));
    ok(strcmp(s, "not H+, 14-bit") == 0, s);
    bits = 0xffffffffu; status_text(s, sizeof(s));
    ok(strcmp(s, "not H+, --") == 0, s);
    tab_ok = 1u; cur[0] = w64(62u, 89u); rel_b = 2u; bits = 0u; status_text(s, sizeof(s));
    ok(strcmp(s, "H+, 12-bit, 62 ms") == 0, s);
    tab_ok = 0u; tab_err = "x"; status_text(s, sizeof(s)); ok(strcmp(s, "H+, 12-bit, table --") == 0, s); tab_err = 0;

    static const char *texts[] = {
        "Burst speed", "RAW in H+ at 14 fps", "H+ RAW 12-bit", "12-bit RAW only in H+", "Off (14-bit, 11 fps)",
        "On (12-bit, 14 fps)", "Now", 
        "no DS get", "no DS set", "no core.machine", "Wrong firmware, inactive", "mode read failed", "DS set failed", "RawAdBits does not stick",
        "4294967295/4294967295", "RAW in H+ at 14-16 fps", "H+ speed", "12-bit H+, above Nikon spec", "14 fps (stock)",
        "15 fps (66 ms)", "16 fps (62 ms)", "RAW in H+ at 14-16 fps", "H+, 12-bit, 62 ms", "not H+, 14-bit, 71 ms", "not H+, 14-bit, table --",
        "table foreign", "table write failed", "table clean failed", "table not writable", "table translate", "no core.translation",
    };
    for (unsigned i = 0u; i < sizeof(texts) / sizeof(texts[0]); ++i) ok(drawable(texts[i]), texts[i]);

    printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
