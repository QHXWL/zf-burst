/* zf-burst.wlm (H+ 12-bit): RAW in continuous H (extended) is read out at 12 bit, so H+ RAW runs at the JPEG rate (14 fps).
 * Nikon Zf C3.01, regular Fenestra (link81).  No hooks, no cave, no firmware bytes, no table edits.
 *
 * Why: the CH / CH* interval table (.data 0x0A02B71FD0) only feeds the shot record and the status values; editing it did not
 * change the camera's rate (hardware, 2026-12-05).  JPEG-only H+ is 14 fps; RAW H+ is 11 fps because RAW is read out at 14 bit.
 *
 * What it does: while the release mode is H+ it sets eDSID_Setting_RawAdBits (DS 0x0600040A, default 1 = 14-bit, no stock menu)
 * to 0 = 12-bit; in every other release mode, and on STOP, it sets it back to 1.  Setting access: the Data Store get/set the
 * photo-tools module uses (prop_get 0x403F6118, prop_set 0x403F611C), declared as native function bindings.
 * Release mode: the status task's cache words (V, 0x40FA09D8..0x40FA0A38 -> interval lookup 0x40F07EE0):
 *   [0x0A03CD9188] = derived key 0x2000 (1 = continuous H),  [0x0A03CD9194] = derived key 0x1F26 (2 = extended)  -> H+ = 1 / 2.
 * Choice saved in create-only /FENESTRA/zfbsNNNN.sel (newest wins, text `zf-burst h=N`).
 * Flow (one request per entry call): core.machine -> preflight (3 code words) -> decl/open get, decl/open set -> card.files -> .sel
 *   -> UI -> idle;
 * idle: page events, every POLL_EVERY polls: read mode words -> get RawAdBits -> set if it differs -> status row. */
#include "fenestra_sdk.h"
#include "fenestra_machine.h"
#include "fenestra_resources.h"

#define PROP_GET_ADDR  UINT64_C(0x403f6118)
#define PROP_SET_ADDR  UINT64_C(0x403f611c)
#define DS_RAW_AD_BITS UINT32_C(0x0600040a)     /* 1 = 14-bit (stock), 0 = 12-bit */
#define REL_A_VA       UINT64_C(0x0a03cd9188)   /* u32 key 0x2000, + u32 0x918C */
#define REL_B_VA       UINT64_C(0x0a03cd9190)   /* u32 0x9190, + u32 key 0x1F26 at 0x9194 */
#define SEL_MAX        0xffffu
#define NPRE           6u
#define POLL_EVERY     4u

enum { UI_PAGE = 1u, UI_MODE, UI_STATUS };

/* Preflight: the module calls two firmware functions and reads two RAM words, so before it declares anything it checks that the
 * code there is the C 3.01 code it was written for (stock EG and the link81 cores are identical at these addresses).
 *   0x403F6118  b 0x410A1D54 ; b 0x410A205C          (prop_get / prop_set)
 *   0x40FA2AF8  mov x8,#0x9188 ; movk x8,#0x3cd,lsl 16  (writer of the release-mode word)
 *   0x40FA30EC  mov x21,#0x9194 ; ldr w8,[x19]          (writer of the continuous-mode word)
   (core.machine reads must be naturally aligned, so the six instruction words are read 4 bytes at a time.) */
static const uint64_t k_pre_va[NPRE] = { UINT64_C(0x403f6118), UINT64_C(0x403f611c), UINT64_C(0x40fa2af8), UINT64_C(0x40fa2afc),
                                         UINT64_C(0x40fa30ec), UINT64_C(0x40fa30f0) };
static const uint32_t k_pre_val[NPRE] = { 0x1432af0fu, 0x1432afd0u, 0xd2923108u, 0xf2a079a8u, 0xd2923295u, 0xb9400268u };

enum {
    ST_OPEN_MACH = 0, ST_PRE, ST_DECL_GET, ST_OPEN_GET, ST_DECL_SET, ST_OPEN_SET, ST_OPEN_FILES, ST_PROBE_OPEN, ST_PROBE_CLOSE,
    ST_SEL_OPEN, ST_SEL_READ, ST_SEL_CLOSE, ST_UI_QUERY, ST_UI_ITEM, ST_IDLE, ST_REL_A, ST_REL_B, ST_GET_BITS, ST_SET_BITS,
    ST_SAVE_OPEN, ST_SAVE_WRITE, ST_SAVE_CLOSE, ST_STOP_SET, ST_DONE
};

static FxSdkClient client;
static uint32_t stage, stopping, pre_i, ui_caps, ui_i, idle, refresh_status, save_pending, save_tries;
static uint64_t get_h, set_h, mach_h, files_h, file_h;
static uint32_t on = 1u;                       /* setting: 1 = 12-bit RAW in H+ (default) */
static uint32_t rel_a = 0xffffffffu, rel_b = 0xffffffffu, bits = 0xffffffffu, set_count;
static const char *err;
static uint32_t selk, selphase, sel_last1, sel_first_missing, sel_next;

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
static FxResult mach_read(const FxServiceModule *api, uint64_t va, uint32_t bytes) {
    FxMachineRequest r = { .address = va, .value = 0u, .bytes = bytes, .reserved = 0u };
    return fx_sdk_platform(&client, api, FX_BIND_CALL, mach_h, FX_MACHINE_READ, 0u, &r, sizeof(r));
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

/* ---- .sel files (exponential then binary probe for the newest existing sequence) */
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
static void sel_parse(const uint8_t *b, uint32_t n) {   /* `h=0|1`; older `m= e=` files are ignored (default on) */
    for (uint32_t i = 0u; i + 2u < n; ++i)
        if ((i == 0u || b[i - 1u] == ' ' || b[i - 1u] == '\n') && b[i] == 'h' && b[i + 1u] == '=' && (b[i + 2u] == '0' || b[i + 2u] == '1'))
            on = (uint32_t)(b[i + 2u] - '0');
}

/* ---- UI */
static void status_text(char *s, uint32_t cap) {
    if (err) { copy_str(s, cap, err); return; }
    uint32_t p = put_str(s, 0u, cap, in_hplus() ? "H+" : "not H+");
    p = put_str(s, p, cap, bits == 0u ? ", RAW 12-bit" : bits == 1u ? ", RAW 14-bit" : ", RAW --");
    p = put_str(s, p, cap, " (");
    p = put_u32(s, p, cap, rel_a);
    p = put_str(s, p, cap, "/");
    p = put_u32(s, p, cap, rel_b);
    put_str(s, p, cap, ")");
}
static FxResult ui_item(const FxServiceModule *api, uint32_t id) {
    FxUiControl c = { .abi = FX_PLATFORM_ABI, .bytes = (uint32_t)sizeof(c), .id = id, .flags = FX_UI_VISIBLE | FX_UI_ENABLED };
    if (id == UI_PAGE) {
        c.kind = FX_UI_PAGE;
        if (ui_caps & FX_UI_CAP_ROOT) c.flags |= FX_UI_ROOT;
        copy_str(c.label, (uint32_t)sizeof(c.label), "Burst speed");
        copy_str(c.text, (uint32_t)sizeof(c.text), "RAW in H+ at 14 fps");
    } else if (id == UI_MODE) {
        c.parent = UI_PAGE; c.kind = FX_UI_CHOICE; c.option_count = 2u; c.value = on;
        copy_str(c.label, (uint32_t)sizeof(c.label), "H+ RAW 12-bit");
        copy_str(c.text, (uint32_t)sizeof(c.text), "12-bit RAW only in H+");
        copy_str(c.options[0], (uint32_t)sizeof(c.options[0]), "Off (14-bit, 11 fps)");
        copy_str(c.options[1], (uint32_t)sizeof(c.options[1]), "On (12-bit, 14 fps)");
    } else {
        c.parent = UI_PAGE; c.kind = FX_UI_ACTION;
        copy_str(c.label, (uint32_t)sizeof(c.label), "Now");
        status_text(c.text, (uint32_t)sizeof(c.text));
    }
    return fx_sdk_ui(&client, api, &c);
}

/* ---- stage transitions */
static uint32_t shown_sig = 0xffffffffu;
static void after_bits(void) {           /* end of a poll pass: status row only when something shown changed */
    const uint32_t sig = (rel_a & 0xffu) | ((rel_b & 0xffu) << 8) | ((bits & 0xffu) << 16) | (err ? 1u << 24 : 0u);
    if (ui_i == 0u) { shown_sig = sig; stage = ST_UI_QUERY; return; }
    if (sig != shown_sig) { shown_sig = sig; refresh_status = 1u; }
    stage = ST_IDLE;
}
static void to_poll(void) { idle = 0u; stage = (mach_h && get_h) ? ST_REL_A : ST_IDLE; if (stage == ST_IDLE && ui_i == 0u) stage = ST_UI_QUERY; }

static void advance(const FxServiceReply *rp) {
    const FxResult res = rp->result;
    switch (stage) {
    case ST_OPEN_MACH:
        if (res == FX_OK && rp->value[0]) { mach_h = rp->value[0]; pre_i = 0u; stage = ST_PRE; }
        else { err = "no core.machine"; stage = ST_OPEN_FILES; }
        break;
    case ST_PRE:
        if (res != FX_OK || (uint32_t)rp->value[0] != k_pre_val[pre_i]) { err = "Wrong firmware, inactive"; stage = ST_OPEN_FILES; break; }
        stage = ++pre_i < NPRE ? ST_PRE : ST_DECL_GET;
        break;
    case ST_DECL_GET: stage = ST_OPEN_GET; break;
    case ST_OPEN_GET:
        if (res == FX_OK && rp->value[0]) get_h = rp->value[0]; else err = "no DS get";
        stage = ST_DECL_SET;
        break;
    case ST_DECL_SET: stage = ST_OPEN_SET; break;
    case ST_OPEN_SET:
        if (res == FX_OK && rp->value[0]) set_h = rp->value[0]; else err = "no DS set";
        stage = ST_OPEN_FILES;
        break;
    case ST_OPEN_FILES:
        if (res == FX_OK && rp->value[0]) { files_h = rp->value[0]; selk = 0u; stage = ST_PROBE_OPEN; }
        else to_poll();
        break;
    case ST_PROBE_OPEN:
        if (res == FX_OK && rp->value[0]) { file_h = rp->value[0]; stage = ST_PROBE_CLOSE; }
        else if (sel_probe_result(0)) stage = ST_PROBE_OPEN;
        else { sel_next = sel_last1; if (sel_last1) stage = ST_SEL_OPEN; else to_poll(); }
        break;
    case ST_PROBE_CLOSE:
        file_h = 0u;
        if (sel_probe_result(1)) stage = ST_PROBE_OPEN;
        else { sel_next = sel_last1; if (sel_last1) stage = ST_SEL_OPEN; else to_poll(); }
        break;
    case ST_SEL_OPEN:
        if (res == FX_OK && rp->value[0]) { file_h = rp->value[0]; stage = ST_SEL_READ; } else to_poll();
        break;
    case ST_SEL_READ:
        if (res == FX_OK && rp->bytes > 0u) sel_parse(rp->data, rp->bytes);
        stage = ST_SEL_CLOSE;
        break;
    case ST_SEL_CLOSE: file_h = 0u; to_poll(); break;
    case ST_REL_A:
        if (res == FX_OK) rel_a = (uint32_t)rp->value[0]; else err = "mode read failed";
        stage = res == FX_OK ? ST_REL_B : (get_h ? ST_GET_BITS : ST_IDLE);
        break;
    case ST_REL_B:
        if (res == FX_OK) rel_b = (uint32_t)(rp->value[0] >> 32); else err = "mode read failed";
        if (get_h) stage = ST_GET_BITS; else after_bits();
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
        }
        if (++idle >= POLL_EVERY) to_poll();
        break;
    case ST_SAVE_OPEN:
        if (res == FX_OK && rp->value[0]) { file_h = rp->value[0]; stage = ST_SAVE_WRITE; }
        else if (++sel_next, ++save_tries < 8u && sel_next <= SEL_MAX) stage = ST_SAVE_OPEN;
        else { save_pending = 0u; stage = ST_IDLE; }
        break;
    case ST_SAVE_WRITE: stage = ST_SAVE_CLOSE; break;
    case ST_SAVE_CLOSE: file_h = 0u; ++sel_next; save_pending = 0u; stage = ST_IDLE; break;
    case ST_STOP_SET: stage = ST_DONE; break;
    default: stage = ST_DONE; break;
    }
}

static void submit(const FxServiceModule *api) {
    char nm[16];
    switch (stage) {
    case ST_PRE: (void)mach_read(api, k_pre_va[pre_i], 4u); break;
    case ST_DECL_GET: (void)declare_fn(api, "zf.burst.dsget", PROP_GET_ADDR); break;
    case ST_OPEN_GET: (void)fx_sdk_open(&client, api, "zf.burst.dsget", 1u); break;
    case ST_DECL_SET: (void)declare_fn(api, "zf.burst.dsset", PROP_SET_ADDR); break;
    case ST_OPEN_SET: (void)fx_sdk_open(&client, api, "zf.burst.dsset", 1u); break;
    case ST_OPEN_MACH: (void)fx_sdk_open(&client, api, "core.machine", 1u); break;
    case ST_OPEN_FILES: (void)fx_sdk_open(&client, api, "card.files", 1u); break;
    case ST_PROBE_OPEN: case ST_SEL_OPEN: case ST_SAVE_OPEN:
        sel_name(nm, stage == ST_PROBE_OPEN ? selk : stage == ST_SEL_OPEN ? sel_last1 - 1u : sel_next);
        (void)file_op(api, FX_FILE_OPEN, stage == ST_SAVE_OPEN ? FX_FILE_CREATE_EXCLUSIVE : FX_FILE_READ_ONLY, nm, 0u, 0u, 0, 0u);
        break;
    case ST_SEL_READ: (void)file_op(api, FX_FILE_READ, 0u, 0, file_h, 32u, 0, 0u); break;
    case ST_PROBE_CLOSE: case ST_SEL_CLOSE: case ST_SAVE_CLOSE: (void)file_op(api, FX_FILE_CLOSE, 0u, 0, file_h, 0u, 0, 0u); break;
    case ST_SAVE_WRITE: {
        char t[16];
        const uint32_t n = put_str(t, put_u32(t, put_str(t, 0u, sizeof(t), "zf-burst h="), sizeof(t), on), sizeof(t), "\n");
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
        if (refresh_status) { refresh_status = 0u; ui_i = UI_STATUS; (void)ui_item(api, UI_STATUS); stage = ST_UI_ITEM; break; }
        if (save_pending && files_h) { save_tries = 0u; stage = ST_SAVE_OPEN; submit(api); break; }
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
        stopping = 1u;                       /* always leave RawAdBits at the stock 14-bit */
        if (!client.pending) { stage = set_h ? ST_STOP_SET : ST_DONE; if (stage == ST_DONE) return 0; }
    }
    if (client.pending) {
        FxServiceReply reply;
        const FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) { stage = ST_DONE; return 0; }
        if (reply.result == FX_BUSY) return 0;
        advance(&reply);
        if (stopping && stage != ST_STOP_SET && stage != ST_DONE) stage = set_h ? ST_STOP_SET : ST_DONE;
    }
    if (stage == ST_DONE || client.pending) return 0;
    submit(api);
    return 0;
}
