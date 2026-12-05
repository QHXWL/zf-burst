/* zf-burst.wlm: RAW in continuous H (extended) (H+) is read out at 12 bit, so H+ RAW runs at the JPEG rate (14 fps); optional
 * 15 / 16 fps in H+ by shortening the 12-bit H+ frame interval.  Nikon Zf C3.01, regular Fenestra (link81).  No hooks, no cave,
 * no firmware code bytes.
 *
 * 12-bit: RAW H+ is 11 fps because RAW is read out at 14 bit.  While the release mode is H+ the module sets
 * eDSID_Setting_RawAdBits (DS 0x0600040A, default 1 = 14-bit, no stock menu) to 0 = 12-bit; in every other release mode, and on
 * STOP, it sets it back to 1.  Real camera: RAW H+ 14 fps (2026-12-05).  Setting access: the Data Store get/set the photo-tools
 * module uses (prop_get 0x403F6118, prop_set 0x403F611C), declared as native function bindings.
 * Release mode: the status task's cache words (V, 0x40FA09D8..0x40FA0A38 -> interval lookup 0x40F07EE0):
 *   [0x0A03CD9188] = derived key 0x2000 (1 = continuous H),  [0x0A03CD9194] = derived key 0x1F26 (2 = extended)  -> H+ = 1 / 2.
 *
 * H+ speed (opt-in, default stock): the CH / CH* frame-interval table, RW .data 0x0A02B71FD0, 3 rows (mechanical, EFCS,
 * electronic) x {CH, CH*} x {12-bit, 14-bit}, u32 ms; stock CH* {71,89} {71,89} {66,120} (= Nikon's manual rates).  The module
 * sets the 12-bit CH* entries of all three rows to 66 ms (15 fps) or 62 ms (16 fps); the 14-bit entries and CH stay
 * stock (camera, 1/500 s: 66 ms -> 15.0 fps, 62 ms -> 16.1 fps; a
 * faster 14-bit entry did not raise the 14-bit rate on hardware: that rate is readout-bound).  Every word is checked first
 * (14-bit half stock, 12-bit half stock or a module value), else "table foreign" and the table is never written.  STOP writes the
 * stock words back; the table is RAM, so a boot without the module is stock.
 *
 * Choice saved in one file, /FENESTRA/zfbs.sel (text `zf-burst h=N s=N`).  card.files can only create a new file, so a save
 * first deletes the old one with the firmware's own card remove (0x402E6B78, the serialized wrapper next to the rename Fenestra
 * uses; path in a core.memory buffer).  Earlier versions wrote zfbsNNNN.sel per change: if zfbs.sel is missing the newest of those
 * is applied and saved as zfbs.sel, and once zfbs.sel exists the numbered files are deleted.
 * Flow (one request per entry call): core.machine -> preflight (8 code words) -> decl/open get, decl/open set ->
 *   core.translation -> table page PA (read, write-checked) -> 3 table reads -> card.files -> core.memory + remove -> zfbs.sel ->
 *   numbered .sel probe -> UI -> idle;
 * idle: page events; every POLL_EVERY polls: read mode words -> get RawAdBits -> set if it differs -> read the 3 table words ->
 *   write the ones that differ from the chosen speed -> status row (only when its text changed). */
#include "fenestra_sdk.h"
#include "fenestra_machine.h"
#include "fenestra_translation.h"
#include "fenestra_resources.h"

#define PROP_GET_ADDR  UINT64_C(0x403f6118)
#define PROP_SET_ADDR  UINT64_C(0x403f611c)
#define DS_RAW_AD_BITS UINT32_C(0x0600040a)     /* 1 = 14-bit (stock), 0 = 12-bit */
#define REL_A_VA       UINT64_C(0x0a03cd9188)   /* u32 key 0x2000, + u32 0x918C */
#define REL_B_VA       UINT64_C(0x0a03cd9190)   /* u32 0x9190, + u32 key 0x1F26 at 0x9194 */
#define TABLE_VA       UINT64_C(0x0a02b71fd0)
#define CHX_VA(i)      (TABLE_VA + 8u + 16u * (uint64_t)(i))   /* CH* word of row i: 12-bit ms (low), 14-bit ms (high) */
#define NROWS          3u
#define DRAM_MIN       UINT64_C(0x0a00000000)
#define DRAM_MAX       UINT64_C(0x0a40000000)
#define PA_MASK        UINT64_C(0x0000fffffffff000)
#define SEL_MAX        0xffffu
#define NPRE           8u
#define RM_ADDR        UINT64_C(0x402e6b78)     /* card remove(path) -> 0 ok, serialized like open/rename */
#define SEL_FILE       "zfbs.sel"
#define SEL_DIR        "A:\\FENESTRA\\"
#define MEM_BYTES      64u                      /* [0] main path, [32] numbered path */
#define LEG_OFF        32u
#define POLL_EVERY     4u

enum { UI_PAGE = 1u, UI_MODE, UI_SPEED, UI_STATUS };

static const uint32_t k_stock[NROWS][2] = { { 71u, 89u }, { 71u, 89u }, { 66u, 120u } };
#define NSPEED 3u
/* H+ speed option -> 12-bit CH* ms (0 = stock 71 / 71 / 66).  Camera, mechanical shutter, 12-bit: 66 ms -> 15.0-15.2 fps,
 * 62 ms -> 16.0-16.1 fps; shorter entries (58..50 ms) all gave ~59 ms + exposure (16.4 fps at 1/500, 16.8 at 1/2000), the shutter /
 * readout limit, so they are not offered. */
static const uint32_t k_speed_ms[NSPEED] = { 0u, 66u, 62u };
static const char *const k_speed_label[NSPEED] = { "14 fps (stock)", "15 fps (66 ms)", "16 fps (62 ms)" };
/* values an earlier test build may have left in the table (module restart without power-off): accepted, then rewritten */
static const uint32_t k_legacy_ms[4] = { 58u, 55u, 52u, 50u };

/* Preflight: the module calls two firmware functions and reads two RAM words, so before it declares anything it checks that the
 * code there is the C 3.01 code it was written for (stock EG and the link81 cores are identical at these addresses).
 *   0x403F6118  b 0x410A1D54 ; b 0x410A205C          (prop_get / prop_set)
 *   0x40FA2AF8  mov x8,#0x9188 ; movk x8,#0x3cd,lsl 16  (writer of the release-mode word)
 *   0x40FA30EC  mov x21,#0x9194 ; ldr w8,[x19]          (writer of the continuous-mode word)
 *   0x402E6B78  str x20,[sp,#-32]! ... 0x402E6BA0 bl 0x408CD280   (card remove wrapper)
 * core.machine reads must be naturally aligned, so the instruction words are read 4 bytes at a time. */
static const uint64_t k_pre_va[NPRE] = { UINT64_C(0x403f6118), UINT64_C(0x403f611c), UINT64_C(0x40fa2af8), UINT64_C(0x40fa2afc),
                                         UINT64_C(0x40fa30ec), UINT64_C(0x40fa30f0), UINT64_C(0x402e6b78), UINT64_C(0x402e6ba0) };
static const uint32_t k_pre_val[NPRE] = { 0x1432af0fu, 0x1432afd0u, 0xd2923108u, 0xf2a079a8u, 0xd2923295u, 0xb9400268u,
                                          0xf81e0ff4u, 0x941799b8u };

enum {
    ST_OPEN_MACH = 0, ST_PRE, ST_DECL_GET, ST_OPEN_GET, ST_DECL_SET, ST_OPEN_SET, ST_OPEN_TRANS, ST_XL, ST_XLW, ST_TAB_CHECK,
    ST_OPEN_FILES, ST_OPEN_MEM, ST_ALLOC, ST_PATH_MAIN, ST_DECL_RM, ST_OPEN_RM, ST_MAIN_OPEN, ST_MAIN_READ, ST_MAIN_CLOSE,
    ST_PROBE_OPEN, ST_PROBE_CLOSE, ST_SEL_OPEN, ST_SEL_READ, ST_SEL_CLOSE, ST_UI_QUERY, ST_UI_ITEM, ST_IDLE,
    ST_REL_A, ST_REL_B, ST_GET_BITS, ST_SET_BITS, ST_TAB_R, ST_TAB_W, ST_TAB_C, ST_SAVE_RM, ST_SAVE_OPEN, ST_SAVE_WRITE,
    ST_SAVE_CLOSE, ST_LEG_PATH, ST_LEG_RM, ST_STOP_SET, ST_STOP_TW, ST_STOP_TC, ST_DONE
};

static FxSdkClient client;
static uint32_t stage, stopping, pre_i, ui_caps, ui_i, idle, refresh_status, save_pending, save_tries;
static uint64_t get_h, set_h, mach_h, trans_h, files_h, file_h, page_pa;
static uint32_t on = 1u;                       /* setting: 1 = 12-bit RAW in H+ (default) */
static uint32_t sp;                            /* setting: H+ speed 0 = 14 fps (stock table, default), 1 = 15 fps, 2 = 16 fps */
static uint32_t rel_a = 0xffffffffu, rel_b = 0xffffffffu, bits = 0xffffffffu, set_count;
static uint64_t cur[NROWS];
static uint32_t tab_ok, row;                   /* tab_ok: table page writable and all three words accepted */
static const char *err, *tab_err;
static uint32_t selk, selphase, sel_last1, sel_first_missing;
static uint32_t pre_ok, have_main, leg_n;      /* leg_n: numbered .sel files still to delete (zfbs0000 .. leg_n - 1) */
static uint64_t mem_h, mem_buf, mem_addr, rm_h;

/* ---- helpers */
static void zero(void *p, uint32_t n) { for (uint32_t i = 0u; i < n; ++i) ((uint8_t *)p)[i] = 0u; }
static void copy_str(char *d, uint32_t cap, const char *s) {
    uint32_t i = 0u;
    if (!cap) return;
    while (s && s[i] && i + 1u < cap) { d[i] = s[i]; ++i; }
    d[i] = '\0';
}
static uint32_t put_str(char *d, uint32_t p, uint32_t cap, const char *s) {
    while (s && *s && p + 1u < cap) d[p++] = *s++;
    if (p < cap) d[p] = '\0';
    return p;
}
static uint32_t put_u32(char *d, uint32_t p, uint32_t cap, uint32_t v) {
    char t[10]; uint32_t n = 0u;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < sizeof(t));
    while (n && p + 1u < cap) d[p++] = t[--n];
    if (p < cap) d[p] = '\0';
    return p;
}
static int in_hplus(void) { return rel_a == 1u && rel_b == 2u; }
static uint32_t want_bits(void) { return (on && !stopping && in_hplus()) ? 0u : 1u; }
static uint64_t w64(uint32_t lo, uint32_t hi) { return (uint64_t)lo | ((uint64_t)hi << 32); }
static uint64_t stock_word(uint32_t i) { return w64(k_stock[i][0], k_stock[i][1]); }
static uint64_t want_word(uint32_t i) {
    const uint32_t ms = (stopping || sp >= NSPEED) ? 0u : k_speed_ms[sp];
    return w64(ms ? ms : k_stock[i][0], k_stock[i][1]);
}
static int word_ok(uint32_t i, uint64_t v) {
    const uint32_t lo = (uint32_t)v, hi = (uint32_t)(v >> 32);
    if (hi != k_stock[i][1]) return 0;
    if (lo == k_stock[i][0]) return 1;
    for (uint32_t k = 1u; k < NSPEED; ++k) if (lo == k_speed_ms[k]) return 1;
    for (uint32_t k = 0u; k < 4u; ++k) if (lo == k_legacy_ms[k]) return 1;
    return 0;
}
static uint64_t row_pa(uint32_t i) { return page_pa | (CHX_VA(i) & UINT64_C(0xfff)); }
static int pa_of(const FxServiceReply *r, uint64_t va, uint64_t *out) {
    if (!r || r->result != FX_OK) return 0;
    const uint64_t par = r->value[0];
    if (par == UINT64_MAX || (par & 1u)) return 0;
    const uint64_t pa = (par & PA_MASK) | (va & UINT64_C(0xfff));
    if (pa < DRAM_MIN || pa >= DRAM_MAX - 0x1000u) return 0;
    *out = pa;
    return 1;
}

/* ---- requests */
static FxResult call2(const FxServiceModule *api, uint64_t h, uint64_t a0, uint64_t a1) {
    const uint64_t q[8] = { a0, a1, 0u, 0u, 0u, 0u, 0u, 0u };
    return fx_sdk_platform(&client, api, FX_BIND_CALL, h, 0u, 0u, q, sizeof(q));
}
static FxResult declare_fn(const FxServiceModule *api, const char *name, uint64_t addr) {
    FxBindingInfo b;
    zero(&b, sizeof(b));
    b.kind = FX_BIND_FUNCTION; b.abi = FX_CALL_U64_8; b.version = 1u; b.capabilities = FX_SDK_NATIVE; b.address = addr;
    copy_str(b.name, (uint32_t)sizeof(b.name), name);
    return fx_sdk_declare(&client, api, &b);
}
static FxResult mach(const FxServiceModule *api, uint32_t op, uint64_t addr, uint64_t value, uint32_t bytes) {
    FxMachineRequest r = { .address = addr, .value = value, .bytes = bytes, .reserved = 0u };
    return fx_sdk_platform(&client, api, FX_BIND_CALL, mach_h, op, 0u, &r, sizeof(r));
}
static FxResult mach_read(const FxServiceModule *api, uint64_t va, uint32_t bytes) { return mach(api, FX_MACHINE_READ, va, 0u, bytes); }
static FxResult translate(const FxServiceModule *api, uint64_t a, uint32_t kind) {
    const uint64_t q[8] = { a, kind, 0u, 0u, 0u, 0u, 0u, 0u };
    return fx_sdk_platform(&client, api, FX_BIND_CALL, trans_h, 0u, 0u, q, sizeof(q));
}
static FxResult file_op(const FxServiceModule *api, uint32_t op, uint32_t mode, const char *name, uint64_t handle,
                        uint32_t bytes, const void *tail, uint32_t tail_n) {
    uint8_t pkt[sizeof(FxFileRequest) + 32u];
    FxFileRequest fr;
    zero(&fr, sizeof(fr));
    fr.mode = mode; fr.handle = handle; fr.bytes = bytes;
    if (name) copy_str(fr.name, (uint32_t)sizeof(fr.name), name);
    for (uint32_t i = 0u; i < sizeof(fr); ++i) pkt[i] = ((const uint8_t *)&fr)[i];
    for (uint32_t i = 0u; i < tail_n && i < 32u; ++i) pkt[sizeof(fr) + i] = ((const uint8_t *)tail)[i];
    return fx_sdk_platform(&client, api, FX_BIND_CALL, files_h, op, 0u, pkt, (uint32_t)sizeof(fr) + tail_n);
}

static FxResult mem_write(const FxServiceModule *api, uint32_t off, const char *t, uint32_t n) {
    uint8_t pkt[sizeof(FxMemoryRequest) + 32u];
    const FxMemoryRequest r = { .handle = mem_buf, .bytes = n, .offset = off };
    for (uint32_t i = 0u; i < sizeof(r); ++i) pkt[i] = ((const uint8_t *)&r)[i];
    for (uint32_t i = 0u; i < n && i < 32u; ++i) pkt[sizeof(r) + i] = (uint8_t)t[i];
    return fx_sdk_platform(&client, api, FX_BIND_CALL, mem_h, FX_MEMORY_WRITE, 0u, pkt, (uint32_t)sizeof(r) + n);
}
static uint32_t sel_path(char *d, uint32_t cap, const char *name) {   /* "A:\FENESTRA\name" + NUL; returns bytes incl. NUL */
    return put_str(d, put_str(d, 0u, cap, SEL_DIR), cap, name) + 1u;
}

/* ---- .sel files: zfbs.sel, and the numbered zfbsNNNN.sel of earlier versions (exponential then binary probe for the newest) */
static void sel_name(char *n, uint32_t seq) {
    static const char hex[] = "0123456789abcdef";
    n[0] = 'z'; n[1] = 'f'; n[2] = 'b'; n[3] = 's';
    for (uint32_t i = 0u; i < 4u; ++i) n[4u + i] = hex[(seq >> (12u - 4u * i)) & 0xfu];
    n[8] = '.'; n[9] = 's'; n[10] = 'e'; n[11] = 'l'; n[12] = '\0';
}
static int sel_probe_result(int exists) {          /* 1 = probe selk next */
    if (exists) sel_last1 = selk + 1u; else sel_first_missing = selk;
    if (selphase == 0u) {
        if (exists) {
            const uint32_t nk = selk ? selk * 2u : 1u;
            if (nk <= SEL_MAX) { selk = nk; return 1; }
            sel_first_missing = SEL_MAX + 1u;
        }
        selphase = 1u;
    }
    if (sel_last1 == 0u) return 0;
    if (sel_first_missing - (sel_last1 - 1u) > 1u) { selk = ((sel_last1 - 1u) + sel_first_missing) / 2u; return 1; }
    return 0;
}
static void sel_parse(const uint8_t *b, uint32_t n) {   /* `h=0|1 s=0|1|2` (s=3..6 from a test build -> 2); `m= e=` ignored */
    for (uint32_t i = 0u; i + 2u < n; ++i) {
        if (!(i == 0u || b[i - 1u] == ' ' || b[i - 1u] == '\n') || b[i + 1u] != '=') continue;
        const uint8_t c = b[i + 2u];
        if (b[i] == 'h' && (c == '0' || c == '1')) on = (uint32_t)(c - '0');
        else if (b[i] == 's' && c >= '0' && c <= '6') sp = c - '0' < (int)NSPEED ? (uint32_t)(c - '0') : NSPEED - 1u;
    }
}
static uint32_t sel_format(char *t, uint32_t cap) {
    uint32_t p = put_str(t, 0u, cap, "zf-burst h=");
    p = put_u32(t, p, cap, on);
    p = put_str(t, p, cap, " s=");
    p = put_u32(t, p, cap, sp);
    return put_str(t, p, cap, "\n");
}

/* ---- UI */
static void status_text(char *s, uint32_t cap) {
    if (err) { copy_str(s, cap, err); return; }
    uint32_t p = put_str(s, 0u, cap, in_hplus() ? "H+" : "not H+");
    p = put_str(s, p, cap, bits == 0u ? ", 12-bit" : bits == 1u ? ", 14-bit" : ", --");
    if (tab_err) { put_str(s, p, cap, ", table --"); return; }
    if (!tab_ok) return;
    p = put_str(s, p, cap, ", ");                   /* 12-bit H+ interval of the mechanical row */
    p = put_u32(s, p, cap, (uint32_t)cur[0]);
    put_str(s, p, cap, " ms");
}
static FxResult ui_item(const FxServiceModule *api, uint32_t id) {
    FxUiControl c = { .abi = FX_PLATFORM_ABI, .bytes = (uint32_t)sizeof(c), .id = id, .flags = FX_UI_VISIBLE | FX_UI_ENABLED };
    if (id == UI_PAGE) {
        c.kind = FX_UI_PAGE;
        if (ui_caps & FX_UI_CAP_ROOT) c.flags |= FX_UI_ROOT;
        copy_str(c.label, (uint32_t)sizeof(c.label), "Burst speed");
        copy_str(c.text, (uint32_t)sizeof(c.text), "RAW in H+ at 14-16 fps");
    } else if (id == UI_MODE) {
        c.parent = UI_PAGE; c.kind = FX_UI_CHOICE; c.option_count = 2u; c.value = on;
        copy_str(c.label, (uint32_t)sizeof(c.label), "H+ RAW 12-bit");
        copy_str(c.text, (uint32_t)sizeof(c.text), "12-bit RAW only in H+");
        copy_str(c.options[0], (uint32_t)sizeof(c.options[0]), "Off (14-bit, 11 fps)");
        copy_str(c.options[1], (uint32_t)sizeof(c.options[1]), "On (12-bit, 14 fps)");
    } else if (id == UI_SPEED) {
        c.parent = UI_PAGE; c.kind = FX_UI_CHOICE; c.option_count = NSPEED; c.value = sp;
        if (!tab_ok) c.flags &= ~(uint32_t)FX_UI_ENABLED;
        copy_str(c.label, (uint32_t)sizeof(c.label), "H+ speed");
        copy_str(c.text, (uint32_t)sizeof(c.text), "12-bit H+, above Nikon spec");
        for (uint32_t k = 0u; k < NSPEED; ++k) copy_str(c.options[k], (uint32_t)sizeof(c.options[k]), k_speed_label[k]);
    } else {
        c.parent = UI_PAGE; c.kind = FX_UI_ACTION;
        copy_str(c.label, (uint32_t)sizeof(c.label), "Now");
        status_text(c.text, (uint32_t)sizeof(c.text));
    }
    return fx_sdk_ui(&client, api, &c);
}

/* ---- stage transitions */
static uint32_t shown_sig = 0xffffffffu;
static void end_pass(void) {             /* end of a poll pass: status row only when something shown changed */
    const uint32_t sig = (rel_a & 0xffu) | ((rel_b & 0xffu) << 8) | ((bits & 0xfu) << 16) | (((uint32_t)cur[0] & 0x7fu) << 20) |
                         (err ? 1u << 27 : 0u) | (tab_err ? 1u << 28 : 0u) | (tab_ok ? 1u << 29 : 0u);
    if (ui_i == 0u) { shown_sig = sig; stage = ST_UI_QUERY; return; }
    if (sig != shown_sig) { shown_sig = sig; refresh_status = 1u; }
    stage = ST_IDLE;
}
static void tab_next(void) {             /* write the next row (from row on) that differs from the chosen speed */
    while (row < NROWS && cur[row] == want_word(row)) ++row;
    if (row < NROWS) stage = ST_TAB_W; else end_pass();
}
static void tab_fail(const char *why) { tab_ok = 0u; tab_err = why; }
static void after_bits(void) { if (tab_ok) { row = 0u; stage = ST_TAB_R; } else end_pass(); }
static void to_poll(void) {
    idle = 0u;
    if (mach_h && get_h) { stage = ST_REL_A; return; }
    if (tab_ok) { row = 0u; stage = ST_TAB_R; return; }
    stage = ui_i == 0u ? ST_UI_QUERY : ST_IDLE;
}
static void load_done(void) {           /* choice loaded: save zfbs.sel if it came from a numbered file, then delete those */
    if (!have_main && sel_last1) save_pending = 1u;
    leg_n = rm_h ? sel_last1 : 0u;
    to_poll();
}
static void after_probe(void) { if (sel_last1 && !have_main) stage = ST_SEL_OPEN; else load_done(); }
static void stop_next(void) {            /* STOP: put back every table word the module changed */
    while (row < NROWS && (!tab_ok || cur[row] == stock_word(row))) ++row;
    stage = row < NROWS ? ST_STOP_TW : ST_DONE;
}
static void to_stop(void) {
    if (set_h) { stage = ST_STOP_SET; return; }
    row = 0u; stop_next();
}

static void advance(const FxServiceReply *rp) {
    const FxResult res = rp->result;
    uint64_t pa = 0u;
    switch (stage) {
    case ST_OPEN_MACH:
        if (res == FX_OK && rp->value[0]) { mach_h = rp->value[0]; pre_i = 0u; stage = ST_PRE; }
        else { err = "no core.machine"; stage = ST_OPEN_FILES; }
        break;
    case ST_PRE:
        if (res != FX_OK || (uint32_t)rp->value[0] != k_pre_val[pre_i]) { err = "Wrong firmware, inactive"; stage = ST_OPEN_FILES; break; }
        if (++pre_i < NPRE) break;
        pre_ok = 1u; stage = ST_DECL_GET;
        break;
    case ST_DECL_GET: stage = ST_OPEN_GET; break;
    case ST_OPEN_GET:
        if (res == FX_OK && rp->value[0]) get_h = rp->value[0]; else err = "no DS get";
        stage = ST_DECL_SET;
        break;
    case ST_DECL_SET: stage = ST_OPEN_SET; break;
    case ST_OPEN_SET:
        if (res == FX_OK && rp->value[0]) set_h = rp->value[0]; else err = "no DS set";
        stage = ST_OPEN_TRANS;
        break;
    case ST_OPEN_TRANS:
        if (res == FX_OK && rp->value[0]) { trans_h = rp->value[0]; stage = ST_XL; }
        else { tab_err = "no core.translation"; stage = ST_OPEN_FILES; }
        break;
    case ST_XL:
        if (!pa_of(rp, TABLE_VA, &pa)) { tab_err = "table translate"; stage = ST_OPEN_FILES; break; }
        page_pa = pa & ~UINT64_C(0xfff);
        stage = ST_XLW;
        break;
    case ST_XLW:
        if (!pa_of(rp, page_pa, &pa) || pa != page_pa) { tab_err = "table not writable"; page_pa = 0u; stage = ST_OPEN_FILES; break; }
        row = 0u; stage = ST_TAB_CHECK;
        break;
    case ST_TAB_CHECK:                   /* start-up: all three words must be stock or module values */
        if (res != FX_OK || !word_ok(row, rp->value[0])) { tab_err = "table foreign"; stage = ST_OPEN_FILES; break; }
        cur[row] = rp->value[0];
        if (++row >= NROWS) { tab_ok = 1u; stage = ST_OPEN_FILES; }
        break;
    case ST_OPEN_FILES:
        if (res == FX_OK && rp->value[0]) { files_h = rp->value[0]; stage = pre_ok ? ST_OPEN_MEM : ST_MAIN_OPEN; }
        else to_poll();
        break;
    case ST_OPEN_MEM:
        if (res == FX_OK && rp->value[0]) { mem_h = rp->value[0]; stage = ST_ALLOC; } else stage = ST_MAIN_OPEN;
        break;
    case ST_ALLOC:
        if (res == FX_OK && rp->value[0] && rp->value[1]) { mem_buf = rp->value[0]; mem_addr = rp->value[1]; stage = ST_PATH_MAIN; }
        else stage = ST_MAIN_OPEN;
        break;
    case ST_PATH_MAIN: stage = res == FX_OK ? ST_DECL_RM : ST_MAIN_OPEN; break;
    case ST_DECL_RM: stage = ST_OPEN_RM; break;
    case ST_OPEN_RM:
        if (res == FX_OK && rp->value[0]) rm_h = rp->value[0];
        stage = ST_MAIN_OPEN;
        break;
    case ST_MAIN_OPEN:
        if (res == FX_OK && rp->value[0]) { file_h = rp->value[0]; stage = ST_MAIN_READ; }
        else { selk = 0u; stage = ST_PROBE_OPEN; }
        break;
    case ST_MAIN_READ:
        if (res == FX_OK && rp->bytes > 0u) sel_parse(rp->data, rp->bytes);
        stage = ST_MAIN_CLOSE;
        break;
    case ST_MAIN_CLOSE: file_h = 0u; have_main = 1u; selk = 0u; stage = ST_PROBE_OPEN; break;
    case ST_PROBE_OPEN:
        if (res == FX_OK && rp->value[0]) { file_h = rp->value[0]; stage = ST_PROBE_CLOSE; }
        else if (sel_probe_result(0)) stage = ST_PROBE_OPEN;
        else after_probe();
        break;
    case ST_PROBE_CLOSE:
        file_h = 0u;
        if (sel_probe_result(1)) stage = ST_PROBE_OPEN; else after_probe();
        break;
    case ST_SEL_OPEN:
        if (res == FX_OK && rp->value[0]) { file_h = rp->value[0]; stage = ST_SEL_READ; } else load_done();
        break;
    case ST_SEL_READ:
        if (res == FX_OK && rp->bytes > 0u) sel_parse(rp->data, rp->bytes);
        stage = ST_SEL_CLOSE;
        break;
    case ST_SEL_CLOSE: file_h = 0u; load_done(); break;
    case ST_REL_A:
        if (res == FX_OK) { rel_a = (uint32_t)rp->value[0]; stage = ST_REL_B; }
        else { err = "mode read failed"; stage = ST_GET_BITS; }
        break;
    case ST_REL_B:
        if (res == FX_OK) rel_b = (uint32_t)(rp->value[0] >> 32); else err = "mode read failed";
        stage = ST_GET_BITS;
        break;
    case ST_GET_BITS:
        if (res == FX_OK) bits = (uint32_t)rp->value[0];
        if (res == FX_OK && set_h && bits != want_bits()) stage = ST_SET_BITS; else after_bits();
        break;
    case ST_SET_BITS:
        if (res != FX_OK) { err = "DS set failed"; after_bits(); break; }
        ++set_count;
        stage = ST_GET_BITS;              /* read back */
        if (set_count > 64u) { err = "RawAdBits does not stick"; after_bits(); }
        break;
    case ST_TAB_R:
        if (res != FX_OK || !word_ok(row, rp->value[0])) { tab_fail("table foreign"); end_pass(); break; }
        cur[row] = rp->value[0];
        if (++row >= NROWS) { row = 0u; tab_next(); }
        break;
    case ST_TAB_W:
        if (res != FX_OK) { tab_fail("table write failed"); end_pass(); break; }
        stage = ST_TAB_C;
        break;
    case ST_TAB_C:
        if (res != FX_OK) { tab_fail("table clean failed"); end_pass(); break; }
        cur[row] = want_word(row); ++row;
        tab_next();
        break;
    case ST_UI_QUERY:
        if (res == FX_OK && rp->bytes == sizeof(FxUiInfo)) {
            FxUiInfo info;
            for (uint32_t i = 0u; i < sizeof(info); ++i) ((uint8_t *)&info)[i] = rp->data[i];
            if (info.abi == 1u && info.bytes == sizeof(info)) ui_caps = info.capabilities;
        }
        ui_i = UI_PAGE; stage = ST_UI_ITEM;
        break;
    case ST_UI_ITEM:
        if (ui_i < UI_STATUS) ++ui_i; else stage = ST_IDLE;
        break;
    case ST_IDLE:
        if (res == FX_OK && rp->bytes == sizeof(FxUiEvent)) {
            FxUiEvent ev;
            for (uint32_t i = 0u; i < sizeof(ev); ++i) ((uint8_t *)&ev)[i] = rp->data[i];
            if (ev.event == FX_INPUT_CHANGE && ev.control == UI_MODE && ev.value <= 1u && ev.value != on) {
                on = ev.value; save_pending = files_h != 0u; to_poll(); break;
            }
            if (ev.event == FX_INPUT_CHANGE && ev.control == UI_SPEED && ev.value < NSPEED && ev.value != sp && tab_ok) {
                sp = ev.value; save_pending = files_h != 0u; to_poll(); break;
            }
        }
        if (++idle >= POLL_EVERY) to_poll();
        break;
    case ST_SAVE_RM: stage = ST_SAVE_OPEN; break;      /* any result: a missing file is fine, the create below checks */
    case ST_SAVE_OPEN:
        if (res == FX_OK && rp->value[0]) { file_h = rp->value[0]; stage = ST_SAVE_WRITE; }
        else if (rm_h && ++save_tries < 3u) stage = ST_SAVE_RM;
        else { save_pending = 0u; stage = ST_IDLE; }
        break;
    case ST_SAVE_WRITE: stage = ST_SAVE_CLOSE; break;
    case ST_SAVE_CLOSE: file_h = 0u; have_main = 1u; save_pending = 0u; stage = ST_IDLE; break;
    case ST_LEG_PATH:
        if (res == FX_OK) stage = ST_LEG_RM; else { leg_n = 0u; stage = ST_IDLE; }
        break;
    case ST_LEG_RM: --leg_n; stage = ST_IDLE; break;
    case ST_STOP_SET: row = 0u; stop_next(); break;
    case ST_STOP_TW:
        if (res != FX_OK) { stage = ST_DONE; break; }
        stage = ST_STOP_TC;
        break;
    case ST_STOP_TC: cur[row] = stock_word(row); ++row; stop_next(); break;
    default: stage = ST_DONE; break;
    }
}

static void submit(const FxServiceModule *api) {
    char nm[16];
    switch (stage) {
    case ST_OPEN_MACH: (void)fx_sdk_open(&client, api, "core.machine", 1u); break;
    case ST_PRE: (void)mach_read(api, k_pre_va[pre_i], 4u); break;
    case ST_DECL_GET: (void)declare_fn(api, "zf.burst.dsget", PROP_GET_ADDR); break;
    case ST_OPEN_GET: (void)fx_sdk_open(&client, api, "zf.burst.dsget", 1u); break;
    case ST_DECL_SET: (void)declare_fn(api, "zf.burst.dsset", PROP_SET_ADDR); break;
    case ST_OPEN_SET: (void)fx_sdk_open(&client, api, "zf.burst.dsset", 1u); break;
    case ST_OPEN_TRANS: (void)fx_sdk_open(&client, api, "core.translation", 1u); break;
    case ST_XL: (void)translate(api, TABLE_VA, 0u); break;
    case ST_XLW: (void)translate(api, page_pa, 1u); break;
    case ST_TAB_CHECK: case ST_TAB_R: (void)mach_read(api, CHX_VA(row), 8u); break;
    case ST_TAB_W: (void)mach(api, FX_MACHINE_WRITE, row_pa(row), want_word(row), 8u); break;
    case ST_TAB_C: case ST_STOP_TC: (void)mach(api, FX_MACHINE_CLEAN, row_pa(row), 0u, 8u); break;
    case ST_STOP_TW: (void)mach(api, FX_MACHINE_WRITE, row_pa(row), stock_word(row), 8u); break;
    case ST_OPEN_FILES: (void)fx_sdk_open(&client, api, "card.files", 1u); break;
    case ST_OPEN_MEM: (void)fx_sdk_open(&client, api, "core.memory", 1u); break;
    case ST_ALLOC: (void)fx_sdk_memory_allocate(&client, api, mem_h, MEM_BYTES, 1u); break;
    case ST_PATH_MAIN: { char t[32]; (void)mem_write(api, 0u, t, sel_path(t, sizeof(t), SEL_FILE)); break; }
    case ST_LEG_PATH: { char t[32]; sel_name(nm, leg_n - 1u); (void)mem_write(api, LEG_OFF, t, sel_path(t, sizeof(t), nm)); break; }
    case ST_DECL_RM: (void)declare_fn(api, "zf.burst.rm", RM_ADDR); break;
    case ST_OPEN_RM: (void)fx_sdk_open(&client, api, "zf.burst.rm", 1u); break;
    case ST_SAVE_RM: (void)call2(api, rm_h, mem_addr, 0u); break;
    case ST_LEG_RM: (void)call2(api, rm_h, mem_addr + LEG_OFF, 0u); break;
    case ST_MAIN_OPEN: (void)file_op(api, FX_FILE_OPEN, FX_FILE_READ_ONLY, SEL_FILE, 0u, 0u, 0, 0u); break;
    case ST_SAVE_OPEN: (void)file_op(api, FX_FILE_OPEN, FX_FILE_CREATE_EXCLUSIVE, SEL_FILE, 0u, 0u, 0, 0u); break;
    case ST_PROBE_OPEN: case ST_SEL_OPEN:
        sel_name(nm, stage == ST_PROBE_OPEN ? selk : sel_last1 - 1u);
        (void)file_op(api, FX_FILE_OPEN, FX_FILE_READ_ONLY, nm, 0u, 0u, 0, 0u);
        break;
    case ST_SEL_READ: case ST_MAIN_READ: (void)file_op(api, FX_FILE_READ, 0u, 0, file_h, 32u, 0, 0u); break;
    case ST_PROBE_CLOSE: case ST_SEL_CLOSE: case ST_SAVE_CLOSE: case ST_MAIN_CLOSE:
        (void)file_op(api, FX_FILE_CLOSE, 0u, 0, file_h, 0u, 0, 0u); break;
    case ST_SAVE_WRITE: {
        char t[24];
        const uint32_t n = sel_format(t, sizeof(t));
        (void)file_op(api, FX_FILE_WRITE, 0u, 0, file_h, n, t, n);
        break;
    }
    case ST_REL_A: (void)mach_read(api, REL_A_VA, 8u); break;
    case ST_REL_B: (void)mach_read(api, REL_B_VA, 8u); break;
    case ST_GET_BITS: (void)call2(api, get_h, DS_RAW_AD_BITS, 0u); break;
    case ST_SET_BITS: (void)call2(api, set_h, DS_RAW_AD_BITS, want_bits()); break;
    case ST_STOP_SET: (void)call2(api, set_h, DS_RAW_AD_BITS, 1u); break;
    case ST_UI_QUERY: (void)fx_sdk_ui_query(&client, api, 0u); break;
    case ST_UI_ITEM: (void)ui_item(api, ui_i); break;
    case ST_IDLE:
        if (refresh_status) {            /* the speed row's enabled state can change with tab_ok: redraw it with the status */
            refresh_status = 0u; ui_i = UI_SPEED; (void)ui_item(api, UI_SPEED); stage = ST_UI_ITEM; break;
        }
        if (save_pending && files_h && (rm_h || !have_main)) {   /* without remove only a first zfbs.sel can be written */
            save_tries = 0u; stage = rm_h ? ST_SAVE_RM : ST_SAVE_OPEN; submit(api); break;
        }
        save_pending = 0u;
        if (leg_n && have_main && rm_h) { stage = ST_LEG_PATH; submit(api); break; }
        (void)fx_sdk_events(&client, api);
        break;
    default: break;
    }
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI) return 2;
    const uint32_t req = FX_SDK_MENU | FX_SDK_BINDING | FX_SDK_NATIVE;
    if ((api->capabilities & req) != req) return 0;
    if (api->event == FX_EVENT_STOP && !stopping) {
        stopping = 1u;                       /* leave RawAdBits at the stock 14-bit and the table stock */
        if (!client.pending) { to_stop(); if (stage == ST_DONE) return 0; }
    }
    if (client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) { stage = ST_DONE; return 0; }
        if (reply.result == FX_BUSY) return 0;
        advance(&reply);
        if (stopping && stage != ST_STOP_SET && stage != ST_STOP_TW && stage != ST_STOP_TC && stage != ST_DONE) to_stop();
    }
    if (stage == ST_DONE || client.pending) return 0;
    submit(api);
    return 0;
}
