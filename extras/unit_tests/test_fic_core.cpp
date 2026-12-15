#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "math/fic_matrix_math.h"
#include "fusion/fic_ahrs_9dof.h"
#include "storage/fic_ring_buf.h"
#include "ble/fic_ble_protocol.h"
#include "diag/fic_stat_agg.h"
#include "diag/fic_log_format.h"
#include "diag/fic_ui_sim.h"
#include "net/fic_ota_tag.h"
#include "power/fic_axp2101.h"
#include "power/fic_battery_adc.h"

namespace {

constexpr float kPi = 3.14159265358979323846f;

int mat3_det_i8(const int8_t m[3][3])
{
    return (int)m[0][0] * ((int)m[1][1] * (int)m[2][2] - (int)m[2][1] * (int)m[1][2]) -
           (int)m[0][1] * ((int)m[1][0] * (int)m[2][2] - (int)m[1][2] * (int)m[2][0]) +
           (int)m[0][2] * ((int)m[1][0] * (int)m[2][1] - (int)m[1][1] * (int)m[2][0]);
}

void test_matrix_solver_and_ellipsoid(void)
{
    double m[9][10] = {};
    m[0][0] = 3.0; m[0][1] = 1.0; m[0][2] = -1.0;
    m[1][0] = 2.0; m[1][1] = 4.0; m[1][2] =  1.0;
    m[2][0] = -1.0; m[2][1] = 2.0; m[2][2] =  5.0;
    double b[9] = {4.0, 1.0, 1.0};
    double x[9] = {};
    assert(matrix_solve_nxn(3, m, b, x));
    assert(std::fabs(x[0] - 2.0) < 1e-6);
    assert(std::fabs(x[1] + 1.0) < 1e-6);
    assert(std::fabs(x[2] - 1.0) < 1e-6);

    // Synthetic shifted & scaled 3D magnetic ellipsoid: center=(15, -22, 8), scale=(1.2, 0.85, 1.05), R=50uT
    const int kN = 120;
    float xs[kN], ys[kN], zs[kN];
    for (int i = 0; i < kN; i++) {
        float theta = ((float)(i % 20) / 20.0f) * 2.0f * kPi;
        float phi   = (((float)(i / 20) + 0.5f) / 6.0f) * kPi;
        float ux = std::sin(phi) * std::cos(theta);
        float uy = std::sin(phi) * std::sin(theta);
        float uz = std::cos(phi);
        xs[i] = 15.0f + 50.0f * 1.20f * ux;
        ys[i] = -22.0f + 50.0f * 0.85f * uy;
        zs[i] = 8.0f + 50.0f * 1.05f * uz;
    }

    float center[3] = {};
    float soft[3][3] = {};
    float rms_pct = 100.0f;
    assert(fit_ellipsoid_3d_f32(xs, ys, zs, kN, center, soft, &rms_pct));
    assert(std::fabs(center[0] - 15.0f) < 0.25f);
    assert(std::fabs(center[1] + 22.0f) < 0.25f);
    assert(std::fabs(center[2] - 8.0f) < 0.25f);
    assert(rms_pct < 1.0f);

    // Tier 2: Constrained pole-tilt 3D sphere test (Maine 68-deg dip, |B|=52uT, hard-iron (+12,-8,+16)uT, +/-28 deg cones)
    const float dip_rad = 68.0f * (kPi / 180.0f);
    const float bx_e = 52.0f * std::cos(dip_rad);
    const float bz_e = -52.0f * std::sin(dip_rad);
    float pole_x[kN], pole_y[kN], pole_z[kN];
    for (int i = 0; i < kN; i++) {
        float yaw = ((float)(i % 60) / 60.0f) * 2.0f * kPi;
        float tilt = 28.0f * (kPi / 180.0f) * ((i < 60) ? 1.0f : -1.0f);
        float c_y = std::cos(yaw), s_y = std::sin(yaw);
        float c_t = std::cos(tilt), s_t = std::sin(tilt);
        float mx_h = bx_e * c_y;
        float my_h = bx_e * s_y;
        pole_x[i] = 12.0f + mx_h * c_t - bz_e * s_t;
        pole_y[i] = -8.0f + my_h;
        pole_z[i] = 16.0f + mx_h * s_t + bz_e * c_t;
    }
    assert(fit_ellipsoid_3d_f32(pole_x, pole_y, pole_z, kN, center, soft, &rms_pct));
    assert(std::fabs(center[0] - 12.0f) < 0.5f);
    assert(std::fabs(center[1] + 8.0f) < 0.5f);
    assert(std::fabs(center[2] - 16.0f) < 0.5f);
    assert(std::fabs(soft[0][0] - 1.0f) < 1e-4f && std::fabs(soft[0][1]) < 1e-4f);
    assert(rms_pct < 1.0f);

    // Tier 3: Flat-spin 2D-XY fallback test (sz < 1.0 uT, hard-iron (+10,-14,+18)uT)
    float flat_x[kN], flat_y[kN], flat_z[kN];
    for (int i = 0; i < kN; i++) {
        float yaw = ((float)i / (float)kN) * 2.0f * kPi;
        flat_x[i] = 10.0f + bx_e * std::cos(yaw);
        flat_y[i] = -14.0f + bx_e * std::sin(yaw);
        flat_z[i] = 18.0f + bz_e;
    }
    assert(fit_ellipsoid_3d_f32(flat_x, flat_y, flat_z, kN, center, soft, &rms_pct));
    assert(std::fabs(center[0] - 10.0f) < 0.5f);
    assert(std::fabs(center[1] + 14.0f) < 0.5f);
    assert(center[2] == 0.0f);

    // Synthetic Kabsch 90-deg CCW rotation around Z: q = R * p => R = [[0,-1,0],[1,0,0],[0,0,1]]
    const float rx[4] = {1.0f, 0.0f, -1.0f, 0.0f};
    const float ry[4] = {0.0f, 1.0f, 0.0f, -1.0f};
    const float rz[4] = {0.2f, -0.3f, 0.4f, -0.1f};
    const float tx[4] = {0.0f, -1.0f, 0.0f, 1.0f};
    const float ty[4] = {1.0f, 0.0f, -1.0f, 0.0f};
    const float tz[4] = {0.2f, -0.3f, 0.4f, -0.1f};
    const float zero_c[3] = {0.0f, 0.0f, 0.0f};
    const float ident[3][3] = {{1,0,0},{0,1,0},{0,0,1}};
    float R_out[3][3] = {};
    assert(kabsch_align_3x3_f32(rx, ry, rz, tx, ty, tz, 4, zero_c, ident, zero_c, ident, 1.0, R_out));
    assert(std::fabs(R_out[0][1] + 1.0f) < 1e-4f || std::fabs(R_out[0][1] - 1.0f) < 1e-4f);
}

void test_ahrs_9dof(void)
{
    for (uint8_t m = 0; m < AHRS_ORIENT_COUNT; m++) {
        int8_t om[3][3] = {};
        ahrs_9dof_get_orient_matrix(m, om);
        assert(mat3_det_i8(om) == 1);
    }

    Ahrs9DofConfig_t cfg = {};
    ahrs_9dof_default_config(&cfg, AHRS_ORIENT_UP_0);
    Ahrs9DofState_t st = {};
    ahrs_9dof_init(&st, &cfg);

    const float acc[3] = {0.0f, 0.0f, 1.0f};
    const float gyr[3] = {0.3f, -0.2f, 0.4f};
    const float mag[3] = {20.0f, 0.0f, -45.0f};
    Ahrs9DofOutput_t out = {};

    for (int i = 0; i < 120; i++) {
        ahrs_9dof_update(&st, acc, gyr, mag, true, true, 0.02f, &out);
    }
    assert(out.gyro_foc_locked);
    assert(std::fabs(st.gyro_bias_dps[0] - 0.3f) < 0.05f);
    assert(std::fabs(st.gyro_bias_dps[1] + 0.2f) < 0.05f);
    assert(std::fabs(st.gyro_bias_dps[2] - 0.4f) < 0.05f);
    assert(!out.accel_gated);
    assert(std::fabs(out.roll_deg) < 2.0f);
    assert(std::fabs(out.pitch_deg) < 2.0f);
    assert(std::fabs(out.tilt_comp_mag_heading_deg) < 5.0f || out.tilt_comp_mag_heading_deg > 355.0f);

    // High acceleration shock should trigger accel gating
    const float shock_acc[3] = {0.0f, 0.0f, 1.8f};
    ahrs_9dof_update(&st, shock_acc, gyr, mag, true, true, 0.02f, &out);
    assert(out.accel_gated);
}

void test_ring_buffer(void)
{
    uint8_t storage[8] = {};
    FicByteRing_t ring = {};
    fic_ring_buf_init(&ring, storage, sizeof(storage));
    assert(fic_ring_buf_is_empty(&ring));
    assert(fic_ring_buf_free(&ring) == 7U);

    const uint8_t msg1[5] = {'A', 'B', 'C', 'D', 'E'};
    assert(fic_ring_buf_push(&ring, msg1, 5U, false) == 5U);
    assert(fic_ring_buf_available(&ring) == 5U);

    // Drop-newest overflow check (only 2 slots remain)
    const uint8_t msg2[4] = {'1', '2', '3', '4'};
    assert(fic_ring_buf_push(&ring, msg2, 4U, false) == 2U);
    assert(ring.drop_count == 2U);

    uint8_t out[16] = {};
    assert(fic_ring_buf_pop(&ring, out, sizeof(out)) == 7U);
    assert(std::memcmp(out, "ABCDE12", 7U) == 0);
    assert(fic_ring_buf_is_empty(&ring));

    // Drop-oldest wraparound check
    const uint8_t msg3[10] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9'};
    assert(fic_ring_buf_push(&ring, msg3, 10U, true) == 10U);
    assert(fic_ring_buf_pop(&ring, out, sizeof(out)) == 7U);
    assert(std::memcmp(out, "3456789", 7U) == 0);
}

struct ParserCapture {
    uint32_t count;
    uint32_t bad_crc_cb;
    uint8_t  last_msg_id;
    uint16_t last_seq;
    uint16_t last_len;
    char     last_payload[64];
};

void on_parsed_frame(const FicpFrameView_t *frame, void *ctx)
{
    auto *cap = static_cast<ParserCapture *>(ctx);
    cap->count++;
    cap->last_msg_id = frame->msg_id;
    cap->last_seq    = frame->seq;
    cap->last_len    = frame->payload_len;
    std::memset(cap->last_payload, 0, sizeof(cap->last_payload));
    if (frame->payload && frame->payload_len > 0U && frame->payload_len < sizeof(cap->last_payload)) {
        std::memcpy(cap->last_payload, frame->payload, frame->payload_len);
    }
}

void on_parsed_bad_crc(uint16_t seq, uint8_t flags, uint8_t msg_id, void *ctx)
{
    (void)seq;
    (void)flags;
    (void)msg_id;
    auto *cap = static_cast<ParserCapture *>(ctx);
    cap->bad_crc_cb++;
}

void test_ficp_crc_and_codec(void)
{
    const uint8_t vec[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    assert(ficp_crc16_ccitt(vec, sizeof(vec)) == 0x29B1U);

    uint32_t crc32 = ficp_crc32_update(0U, vec, 4U);
    crc32 = ficp_crc32_update(crc32, &vec[4], 5U);
    assert(ficp_crc32_finish(crc32) == 0xCBF43926UL);

    const char *json = "{\"ping\":1}";
    uint8_t frame[128] = {};
    const size_t flen = ficp_encode_frame(frame, sizeof(frame),
                                          FICP_MSG_STATE_SNAPSHOT_REQ,
                                          FICP_FLAG_IS_JSON | FICP_FLAG_ACK_REQ,
                                          77U,
                                          reinterpret_cast<const uint8_t *>(json),
                                          static_cast<uint16_t>(std::strlen(json)));
    assert(flen == FICP_OVERHEAD_LEN + std::strlen(json));

    uint8_t pbuf[FICP_MAX_FRAME_LEN] = {};
    FicpParser_t parser = {};
    ficp_parser_init(&parser, pbuf, sizeof(pbuf));
    ParserCapture cap = {};

    // Inject noise bytes, then feed a fragmented valid frame
    const uint8_t noise[3] = {0x00, 0xAA, 0x13};
    ficp_parser_feed(&parser, noise, sizeof(noise), on_parsed_frame, on_parsed_bad_crc, &cap);
    ficp_parser_feed(&parser, frame, 5U, on_parsed_frame, on_parsed_bad_crc, &cap);
    assert(cap.count == 0U);
    ficp_parser_feed(&parser, &frame[5], flen - 5U, on_parsed_frame, on_parsed_bad_crc, &cap);
    assert(cap.count == 1U);
    assert(cap.last_msg_id == FICP_MSG_STATE_SNAPSHOT_REQ);
    assert(cap.last_seq == 77U);
    assert(std::strcmp(cap.last_payload, json) == 0);

    // Corrupt a payload byte -> CRC error callback + subsequent valid frame recovery
    uint8_t bad[128] = {};
    std::memcpy(bad, frame, flen);
    bad[9] ^= 0x01U;
    ficp_parser_feed(&parser, bad, flen, on_parsed_frame, on_parsed_bad_crc, &cap);
    assert(parser.crc_errors == 1U);
    assert(cap.bad_crc_cb == 1U);
    ficp_parser_feed(&parser, frame, flen, on_parsed_frame, on_parsed_bad_crc, &cap);
    assert(cap.count == 2U);

    uint8_t hb[FICP_HEARTBEAT_PAYLOAD_LEN] = {};
    assert(ficp_pack_heartbeat(hb, sizeof(hb), 123456UL, 42UL, FIC_CTRL_SLAVE_DIMMED, 0x03U) == 8U);
    uint32_t up = 0U;
    uint16_t rev16 = 0U;
    uint8_t mode = 0U, flags = 0U;
    assert(ficp_unpack_heartbeat(hb, sizeof(hb), &up, &rev16, &mode, &flags));
    assert(up == 123456UL && rev16 == 42U && mode == FIC_CTRL_SLAVE_DIMMED && flags == 0x03U);
}

void test_ficp_session_and_watchdog(void)
{
    FicpSessionState_t s = {};
    ficp_session_init(&s, 10U);
    assert(s.state_rev == 10U);
    assert(ficp_session_check_base_rev(&s, 0U));
    assert(ficp_session_check_base_rev(&s, 10U));
    assert(!ficp_session_check_base_rev(&s, 9U));

    ficp_session_on_connect(&s, 1000U);
    assert(ficp_session_apply_control_mode(&s, FIC_CTRL_SLAVE_DIMMED, 5U, FIC_AUDIO_MUTED, 1000U, 1000U));
    assert(s.backlight_pct == FICP_SLAVE_BACKLIGHT_MIN_PCT);
    assert(s.watchdog_ms == FICP_WATCHDOG_MIN_MS);
    assert(s.state_rev == 11U);

    // Watchdog should not trip before 3000 ms while connected
    assert(!ficp_session_check_watchdog(&s, 3999U));
    // Watchdog trips at 3000 ms elapsed -> restores standalone, full backlight, active audio
    assert(ficp_session_check_watchdog(&s, 4000U));
    assert(s.control_mode == FIC_CTRL_STANDALONE);
    assert(s.backlight_pct == 100U);
    assert(s.local_audio == FIC_AUDIO_ACTIVE);
    assert(s.watchdog_trips == 1U);

    FicpUtcCalendar_t cal = {};
    assert(ficp_unix_ms_to_utc_calendar(1764075000000LL, &cal));
    assert(cal.year == 2025U && cal.month == 11U && cal.day == 25U);
}

bool sim_test_handler(const char *arg, char *resp, size_t resp_sz)
{
    std::snprintf(resp, resp_sz, "act=%s", arg ? arg : "");
    return true;
}

void test_diag_format_agg_and_uisim(void)
{
    // 1. Welford FicStatAgg_t check: [10, 20, 30] -> mean=20, min=10, max=30, stddev=10
    FicStatAgg_t agg = {};
    fic_stat_agg_reset(&agg);
    fic_stat_agg_push(&agg, 10.0f);
    fic_stat_agg_push(&agg, 20.0f);
    fic_stat_agg_push(&agg, 30.0f);
    assert(agg.count == 3U);
    assert(std::fabs(agg.min_val - 10.0f) < 1e-5f);
    assert(std::fabs(agg.max_val - 30.0f) < 1e-5f);
    assert(std::fabs(fic_stat_agg_mean(&agg) - 20.0f) < 1e-5f);
    assert(std::fabs(fic_stat_agg_stddev(&agg) - 10.0f) < 1e-4f);

    // 2. FICLOG L1 early-boot UNK formatting + sanitization + redaction
    char line[512] = {};
    FicLogRecordMeta_t m1 = {};
    m1.seq = 1U;
    m1.ts_utc = "BOOT+00001.250s";
    m1.utc_off_valid = false;
    m1.app = "DPM";
    m1.fw = "0.2.0";
    m1.rec_type = FIC_REC_CMD;
    m1.level = FIC_LVL_INFO;
    m1.cat = FIC_CAT_CMD;
    size_t n1 = fic_log_format_l1(line, sizeof(line), &m1,
                                  "src=HTTP|x;wifi_" "password=secret123;remote_" "cmd_token=abc;hotkey=1");
    assert(n1 > 0U);
    assert(std::strcmp(
        line,
        "L1|1|BOOT+00001.250s|UNK|DPM|0.2.0|CMD|INFO|CMD|src=HTTP/x;wifi_password=***;remote_cmd_token=***;hotkey=1\n") == 0);

    // 3. FICLOG L1 UTC timestamp + signed utcOff
    FicLogRecordMeta_t m2 = {};
    m2.seq = 42U;
    m2.ts_utc = "2026-12-08T13:20:02.012Z";
    m2.utc_off_valid = true;
    m2.utc_off_min = -300;
    m2.app = "RTK";
    m2.fw = "0.9.0";
    m2.rec_type = FIC_REC_LIFE;
    m2.level = FIC_LVL_INFO;
    m2.cat = FIC_CAT_APP0;
    m2.cat_override = "GNSS";
    size_t n2 = fic_log_format_l1(line, sizeof(line), &m2, "ev=BOOT;boot_n=5");
    assert(n2 > 0U);
    assert(std::strcmp(line, "L1|42|2026-12-08T13:20:02.012Z|-300|RTK|0.9.0|LIFE|INFO|GNSS|ev=BOOT;boot_n=5\n") == 0);

    size_t n3 = fic_log_format_l1(line, sizeof(line), &m2,
                                  "pass=abc|def;token=xyz\n;hotkey=F1;msg=a\tb");
    assert(n3 > 0U);
    assert(std::strcmp(line,
        "L1|42|2026-12-08T13:20:02.012Z|-300|RTK|0.9.0|LIFE|INFO|GNSS|pass=***;token=***;hotkey=F1;msg=a b\n") == 0);

    // 4. UI Sim action + virtual tap + interpolated swipe
    static const FicUiActionDef_t kActs[] = {
        { "ZERO", "Zero sensor", sim_test_handler }
    };
    fic_ui_sim_register_actions(kActs, 1U);
    char resp[64] = {};
    assert(fic_ui_sim_exec_action("zero", "ok", resp, sizeof(resp)));
    assert(std::strcmp(resp, "act=ok") == 0);

    assert(fic_ui_sim_inject_swipe(100, 200, 300, 200, 200U, 1000U));
    int16_t tx = 0, ty = 0;
    bool pressed = false;
    assert(fic_ui_sim_poll_touch(1100U, &tx, &ty, &pressed));
    assert(pressed && tx == 200 && ty == 200);
    assert(fic_ui_sim_poll_touch(1250U, &tx, &ty, &pressed));
    assert(pressed && tx == 300 && ty == 200);
    assert(fic_ui_sim_poll_touch(1260U, &tx, &ty, &pressed));
    assert(!pressed);
    assert(!fic_ui_sim_poll_touch(1270U, &tx, &ty, &pressed));
}

void test_ota_tag_scanner(void)
{
    // 1. 1-byte split match
    FicOtaTagScanner_t sc = {};
    fic_ota_tag_scanner_init(&sc, "MFS", "ws349v3");
    const char *s1 = "xxxFIC_APP_TAG:APP=MFS;BOARD=ws349v3;FW=6.2.0\nyyy";
    for (size_t i = 0U; s1[i] != '\0'; i++) {
        const uint8_t b = static_cast<uint8_t>(s1[i]);
        fic_ota_tag_scanner_feed(&sc, &b, 1U);
    }
    assert(fic_ota_tag_scanner_matched(&sc));
    assert(std::strcmp(fic_ota_tag_scanner_found_tag(&sc), "FIC_APP_TAG:APP=MFS;BOARD=ws349v3;FW=6.2.0") == 0);

    // 2. Multi-chunk split with printf format decoy and wrong-target tag before real tag
    fic_ota_tag_scanner_init(&sc, "MFS", "ws349v3");
    const char *chunks[] = {
        "noise_FIC_APP_TAG:APP=%s;BOARD=%s;FW=%s\n",
        "FIC_APP_TAG:APP=RTK;BOARD=ws35b;FW=0.16.0\n",
        "middle_pad_FIC_APP_TA",
        "G:APP=MFS;BOA",
        "RD=ws349v3;FW=6.",
        "2.0\ntrailer"
    };
    for (size_t c = 0U; c < sizeof(chunks) / sizeof(chunks[0]); c++) {
        fic_ota_tag_scanner_feed(&sc, reinterpret_cast<const uint8_t *>(chunks[c]), std::strlen(chunks[c]));
    }
    assert(fic_ota_tag_scanner_matched(&sc));
    assert(std::strcmp(fic_ota_tag_scanner_found_tag(&sc), "FIC_APP_TAG:APP=MFS;BOARD=ws349v3;FW=6.2.0") == 0);

    // 3. Mismatched target captures detected tag and stays unmatched
    fic_ota_tag_scanner_init(&sc, "MFS", "ws349v3");
    const char *wrong = "abcFIC_APP_TAG:APP=RTK;BOARD=ws35b;FW=0.16.0\nxyz";
    fic_ota_tag_scanner_feed(&sc, reinterpret_cast<const uint8_t *>(wrong), std::strlen(wrong));
    assert(!fic_ota_tag_scanner_matched(&sc));
    assert(std::strcmp(fic_ota_tag_scanner_found_tag(&sc), "FIC_APP_TAG:APP=RTK;BOARD=ws35b;FW=0.16.0") == 0);

    // 4. Missing tag
    fic_ota_tag_scanner_init(&sc, "DPM", "ws28b");
    const char *none = "FIC_APP_TAG:APP=DPM;BAD=1\nrandom_bytes";
    fic_ota_tag_scanner_feed(&sc, reinterpret_cast<const uint8_t *>(none), std::strlen(none));
    assert(!fic_ota_tag_scanner_matched(&sc));
    assert(fic_ota_tag_scanner_found_tag(&sc)[0] == '\0');
}

void test_axp2101_icc_encoding(void)
{
    struct Vec { uint16_t req; uint8_t reg; uint16_t act; };
    const Vec vecs[] = {
        {    0U, 0x04U,  100U },
        {   99U, 0x04U,  100U },
        {  100U, 0x04U,  100U },
        {  124U, 0x04U,  100U },
        {  125U, 0x05U,  125U },
        {  175U, 0x07U,  175U },
        {  200U, 0x08U,  200U },
        {  250U, 0x08U,  200U },
        {  299U, 0x08U,  200U },
        {  300U, 0x09U,  300U },
        {  450U, 0x0AU,  400U },
        {  500U, 0x0BU,  500U },
        {  800U, 0x0EU,  800U },
        { 1000U, 0x10U, 1000U },
        { 1500U, 0x10U, 1000U },
        { 2000U, 0x10U, 1000U }
    };
    for (size_t i = 0U; i < sizeof(vecs) / sizeof(vecs[0]); i++) {
        uint16_t act = 0U;
        uint8_t reg = fic_axp2101_encode_icc_ma(vecs[i].req, &act);
        assert(reg == vecs[i].reg);
        assert(act == vecs[i].act);
    }

    uint8_t prev_reg = 0U;
    uint16_t prev_act = 0U;
    for (uint16_t ma = 0U; ma <= 2000U; ma++) {
        uint16_t act = 0U;
        uint8_t reg = fic_axp2101_encode_icc_ma(ma, &act);
        assert(reg >= 0x04U && reg <= 0x10U);
        assert(act >= 100U && act <= 1000U);
        assert(reg >= prev_reg && act >= prev_act);
        prev_reg = reg;
        prev_act = act;
    }
}

void test_battery_adc_model(void)
{
    uint8_t prev_pct = 0U;
    for (int mv = 2500; mv <= 4500; mv += 10) {
        uint8_t p = fic_battery_adc_voltage_to_pct((float)mv / 1000.0f);
        assert(p <= 100U);
        assert(p >= prev_pct);
        prev_pct = p;
    }
    assert(fic_battery_adc_voltage_to_pct(3.20f) == 0U);
    assert(fic_battery_adc_voltage_to_pct(4.20f) == 100U);

    FicBatteryAdcCfg_t cfg = {};
    fic_battery_adc_default_cfg(&cfg, 4, 3.0f);
    FicBatteryAdcState_t st = {};
    fic_battery_adc_state_reset(&st);
    FicBatteryAdcReading_t r = {};

    // 9-sample median spike rejection (3.75 V nominal, 200 mV and 1900 mV spikes)
    const int32_t s1[9] = { 1250, 200, 1250, 1900, 1250, 1250, 1250, 1250, 1250 };
    fic_battery_adc_update_from_mv(&st, &cfg, s1, &r);
    assert(r.median_mv == 1250);
    assert(std::fabs(r.raw_v - 3.75f) < 1e-4f);
    assert(std::fabs(r.voltage_v - 3.75f) < 1e-4f);
    assert(!r.usb_likely && !r.low_warn && !r.crit_warn);

    // EMA smoothing (0.85 * 3.75 + 0.15 * 4.05 = 3.795 V)
    const int32_t s2[9] = { 1350, 1350, 1350, 1350, 1350, 1350, 1350, 1350, 1350 };
    fic_battery_adc_update_from_mv(&st, &cfg, s2, &r);
    assert(std::fabs(r.voltage_v - 3.795f) < 1e-3f);

    // Hysteresis checks (alpha=1.0 for step tests)
    cfg.ema_alpha = 1.0f;
    fic_battery_adc_state_reset(&st);
    const int32_t v354[9] = { 1180, 1180, 1180, 1180, 1180, 1180, 1180, 1180, 1180 }; // 3.54 V
    fic_battery_adc_update_from_mv(&st, &cfg, v354, &r);
    assert(r.low_warn && !r.crit_warn && !r.usb_likely);

    const int32_t v357[9] = { 1190, 1190, 1190, 1190, 1190, 1190, 1190, 1190, 1190 }; // 3.57 V (< 3.60 V)
    fic_battery_adc_update_from_mv(&st, &cfg, v357, &r);
    assert(r.low_warn);

    const int32_t v361[9] = { 1203, 1204, 1203, 1203, 1204, 1203, 1204, 1203, 1203 }; // 3.609 V (>= 3.60 V)
    fic_battery_adc_update_from_mv(&st, &cfg, v361, &r);
    assert(!r.low_warn && !r.crit_warn);

    const int32_t v339[9] = { 1130, 1130, 1130, 1130, 1130, 1130, 1130, 1130, 1130 }; // 3.39 V
    fic_battery_adc_update_from_mv(&st, &cfg, v339, &r);
    assert(r.low_warn && r.crit_warn);

    const int32_t v426[9] = { 1420, 1420, 1420, 1420, 1420, 1420, 1420, 1420, 1420 }; // 4.26 V (USB)
    fic_battery_adc_update_from_mv(&st, &cfg, v426, &r);
    assert(r.usb_likely && !r.low_warn && !r.crit_warn);

    const int32_t v420[9] = { 1400, 1400, 1400, 1400, 1400, 1400, 1400, 1400, 1400 }; // 4.20 V (>= 4.17 V)
    fic_battery_adc_update_from_mv(&st, &cfg, v420, &r);
    assert(r.usb_likely);

    const int32_t v411[9] = { 1370, 1370, 1370, 1370, 1370, 1370, 1370, 1370, 1370 }; // 4.11 V (< 4.17 V)
    fic_battery_adc_update_from_mv(&st, &cfg, v411, &r);
    assert(!r.usb_likely);
}

} // namespace

int main(void)
{
    test_matrix_solver_and_ellipsoid();
    test_ahrs_9dof();
    test_ring_buffer();
    test_ficp_crc_and_codec();
    test_ficp_session_and_watchdog();
    test_diag_format_agg_and_uisim();
    test_ota_tag_scanner();
    test_axp2101_icc_encoding();
    test_battery_adc_model();
    std::printf("[PASS] test_fic_core: matrix_math, ahrs_9dof, ring_buf, ficp, diag, ota_tag, power passed\n");
    return 0;
}
