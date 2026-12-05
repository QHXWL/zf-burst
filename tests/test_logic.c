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

    char s[64];
    err = 0; rel_a = 1u; rel_b = 2u; bits = 0u; status_text(s, sizeof(s));
    ok(strcmp(s, "H+, RAW 12-bit (1/2)") == 0, s);
    rel_a = 1u; rel_b = 1u; bits = 1u; status_text(s, sizeof(s));
    ok(strcmp(s, "not H+, RAW 14-bit (1/1)") == 0, s);
    bits = 0xffffffffu; status_text(s, sizeof(s));
    ok(strcmp(s, "not H+, RAW -- (1/1)") == 0, s);

    static const char *texts[] = {
        "Burst speed", "RAW in H+ at 14 fps", "H+ RAW 12-bit", "12-bit RAW only in H+", "Off (14-bit, 11 fps)",
        "On (12-bit, 14 fps)", "Now", "H+, RAW 12-bit (1/2)", "not H+, RAW 14-bit (1/1)", "not H+, RAW -- (1/1)",
        "no DS get", "no DS set", "no core.machine", "Wrong firmware, inactive", "mode read failed", "DS set failed", "RawAdBits does not stick",
        "4294967295/4294967295",
    };
    for (unsigned i = 0u; i < sizeof(texts) / sizeof(texts[0]); ++i) ok(drawable(texts[i]), texts[i]);

    printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
