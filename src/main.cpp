/*
 * LGremoteWiiU - an LG TV remote for the Wii U GamePad (Aroma / WUPS).
 * The TV button opens and closes it.
 *
 * GX2 overlay code from DrawiiU, which follows the NotificationModule by Maschell/Dimok (GPL-3.0).
 * Infrared code in src/ir is libwiiuir by quatric (Apache-2.0).
 *
 * License: GPL-3.0-or-later
 */
#include <wups.h>

#include <coreinit/cache.h>
#include <coreinit/messagequeue.h>
#include <coreinit/thread.h>
#include <gx2/context.h>
#include <gx2/display.h>
#include <gx2/draw.h>
#include <gx2/enum.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/swap.h>
#include <memory/mappedmemory.h>
#include <vpad/input.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ir_wiiu.h"
#include "shaders/ColorShader.h"
#include "ui.h"

WUPS_PLUGIN_NAME("LGremoteWiiU");
WUPS_PLUGIN_DESCRIPTION("LG TV remote on the GamePad. Opens with the TV button.");
WUPS_PLUGIN_VERSION("v0.1.2");
WUPS_PLUGIN_AUTHOR("katsperino");
WUPS_PLUGIN_LICENSE("GPL-3.0-or-later");

extern "C" volatile int ir_last_result;
extern "C" volatile int ir_last_reply;
extern "C" volatile uint32_t ir_forced_rate;

namespace {

    std::atomic<bool> gOpen{false};
    std::atomic<int> gLit{-2}; // key being pressed

    // result of the last infrared send, shown on the GamePad
    char gStatus[32] = "PRESS A KEY";
    std::atomic<int> gStatusSeq{0};

    // test modes: different ways of putting the same code on the infrared LED
    constexpr int NUM_MODES = 5;
    std::atomic<int> gMode{1};

    // ---- infrared runs on its own thread so the game never waits for it ----
    constexpr uint32_t STACK_SIZE = 0x4000;
    constexpr int QUIT = -100;
    OSThread *gThread = nullptr;
    uint8_t *gStack = nullptr;
    OSMessageQueue gQueue;
    OSMessage gMessages[4];

    int irThread(int, const char **) {
        static uint32_t timings[IR_MAX_TIMINGS];
        static uint32_t delayed[IR_MAX_TIMINGS + 2];
        for (;;) {
            OSMessage m;
            OSReceiveMessage(&gQueue, &m, OS_MESSAGE_FLAGS_BLOCKING);
            int cmd = (int) m.args[0];
            if (cmd == QUIT) return 0;
            ir_signal s{};
            s.protocol = IR_PROTO_NEC;
            s.address = 0x04; // LG
            s.command = (uint32_t) cmd;
            uint32_t freq = 38000;
            float duty = 0.33f;
            size_t n = IR_Encode(&s, timings, IR_MAX_TIMINGS, &freq, &duty);
            int mode = gMode.load();
            // 1: as is, 2: 30 ms quiet first (the GamePad sends its own header burst),
            // 3: quiet + 36 kbit/s, 4: quiet + three times, 5: quiet + 36 kbit/s + three times
            ir_forced_rate = (mode == 3 || mode == 5) ? 36000 : 0;
            int times = (mode >= 4) ? 3 : 1;
            delayed[0] = 0;
            delayed[1] = 30000;
            memcpy(delayed + 2, timings, n * sizeof(uint32_t));
            int r = n ? 0 : -9;
            for (int i = 0; i < times && r == 0; i++)
                r = mode == 1 ? IR_SendTimings(freq, duty, timings, n) : IR_SendTimings(freq, duty, delayed, n + 2);
            const char *step = r == -2 ? "CONNECT" : r == -3 ? "SEND" : "SETUP";
            if (r == 0) snprintf(gStatus, sizeof gStatus, "MODE %d SENT OK", mode);
            else
                snprintf(gStatus, sizeof gStatus, "%s ERR %d %d %d", step, -r, ir_last_result, ir_last_reply);
            gStatusSeq++;
        }
    }

    bool post(int cmd, OSMessageFlags flags = (OSMessageFlags) 0) {
        if (!gThread) return false;
        OSMessage m{};
        m.args[0] = (uint32_t) cmd;
        return OSSendMessage(&gQueue, &m, flags); // drops the press when the queue is full
    }

    void startThread() {
        gThread = (OSThread *) MEMAllocFromMappedMemoryEx(sizeof(OSThread), 16);
        gStack = (uint8_t *) MEMAllocFromMappedMemoryEx(STACK_SIZE, 16);
        OSInitMessageQueue(&gQueue, gMessages, 4);
        if (gThread && gStack &&
            OSCreateThread(gThread, irThread, 0, nullptr, gStack + STACK_SIZE, STACK_SIZE, 16, OS_THREAD_ATTRIB_AFFINITY_ANY)) {
            OSResumeThread(gThread);
        } else {
            if (gThread) MEMFreeToMappedMemory(gThread);
            gThread = nullptr;
        }
    }

    void stopThread() {
        if (gThread) {
            post(QUIT, OS_MESSAGE_FLAGS_BLOCKING);
            OSJoinThread(gThread, nullptr);
            MEMFreeToMappedMemory(gThread);
            gThread = nullptr;
        }
        if (gStack) MEMFreeToMappedMemory(gStack);
        gStack = nullptr;
    }

    // ---- input ----
    uint32_t sPrevHold = 0;
    bool sTouching = false;
    bool sSwallow = false; // hide input from the game until everything is let go after closing
    int sRepeat = 0;

    bool repeats(int cmd) {
        return cmd == 0x02 || cmd == 0x03 || cmd == 0x40 || cmd == 0x41 || cmd == 0x06 || cmd == 0x07;
    }

    int keyFor(int cmd) {
        for (int i = 0; i < ui::NUM_KEYS; i++)
            if (ui::KEYS[i].cmd == cmd) return i;
        return -2;
    }

    struct Map {
        uint32_t button;
        int cmd;
    };
    constexpr Map MAP[] = {
            {VPAD_BUTTON_UP, 0x40}, {VPAD_BUTTON_DOWN, 0x41}, {VPAD_BUTTON_LEFT, 0x07}, {VPAD_BUTTON_RIGHT, 0x06},
            {VPAD_BUTTON_A, 0x44}, {VPAD_BUTTON_B, 0x28}, {VPAD_BUTTON_X, 0x7C}, {VPAD_BUTTON_Y, 0x43},
            {VPAD_BUTTON_R, 0x02}, {VPAD_BUTTON_L, 0x03}, {VPAD_BUTTON_ZR, 0x00}, {VPAD_BUTTON_ZL, 0x01},
    };

    void close() {
        gOpen.store(false);
        gLit.store(-2);
        sSwallow = true;
    }

    // newest sample only; called for every successful read
    void handleInput(VPADChan chan, const VPADStatus &s) {
        uint32_t hold = s.hold;
        uint32_t down = hold & ~sPrevHold;
        sPrevHold = hold;
        bool touched = s.tpNormal.touched != 0 && s.tpNormal.validity == 0;

        if (down & VPAD_BUTTON_TV) {
            if (gOpen.load()) close();
            else {
                gOpen.store(true);
                sTouching = touched;
            }
            return;
        }
        if (!gOpen.load()) return;

        int key = -2;
        if (touched) {
            VPADTouchData cal;
            VPADGetTPCalibratedPointEx(chan, VPAD_TP_1280X720, &cal, &s.tpNormal);
            key = ui::hit(cal.x, cal.y);
        }
        bool newPress = touched && !sTouching;
        sTouching = touched;
        for (const Map &m : MAP) {
            if (hold & m.button) key = keyFor(m.cmd);
            if (down & m.button) newPress = true;
        }
        gLit.store(key);
        if (key < 0) {
            sRepeat = 0;
            return;
        }
        int cmd = ui::KEYS[key].cmd;
        if (newPress) {
            if (cmd == ui::CLOSE) close();
            else if (cmd == ui::NEXT_MODE) {
                int mode = gMode.load() % NUM_MODES + 1;
                gMode.store(mode);
                snprintf(gStatus, sizeof gStatus, "MODE %d", mode);
                gStatusSeq++;
            }
            else post(cmd);
            sRepeat = 0;
        } else if (repeats(cmd) && ++sRepeat > 30) {
            sRepeat = 18; // about 5 per second while held
            post(cmd);
        }
    }

    void blankSample(VPADStatus &s, uint32_t keep) {
        s.hold &= keep;
        s.trigger &= keep;
        s.release &= keep;
        s.leftStick.x = s.leftStick.y = 0.0f;
        s.rightStick.x = s.rightStick.y = 0.0f;
        VPADTouchData *tps[3] = {&s.tpNormal, &s.tpFiltered1, &s.tpFiltered2};
        for (auto *tp : tps) {
            tp->touched = 0;
            tp->x = 0;
            tp->y = 0;
            tp->validity = 0;
        }
    }

    // ---- geometry: coloured triangles, rebuilt when the pressed key changes ----
    constexpr uint32_t CAP = 24000;
    constexpr int NUM_GEO = 4;
    struct GeoBuf {
        float *pos = nullptr;
        uint8_t *col = nullptr;
        uint8_t *colS = nullptr;
    };
    GeoBuf gGeo[NUM_GEO];
    int gCur = 0;
    int gBuiltLit = -100;
    int gBuiltSeq = -1;
    uint32_t gCount = 0;

    uint8_t linear(uint8_t v) {
        float c = v / 255.0f;
        float l = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        return (uint8_t) (l * 255.0f + 0.5f);
    }

    bool allocGeo() {
        for (auto &g : gGeo) {
            if (!g.pos) g.pos = (float *) MEMAllocFromMappedMemoryForGX2Ex(CAP * 12, GX2_VERTEX_BUFFER_ALIGNMENT);
            if (!g.col) g.col = (uint8_t *) MEMAllocFromMappedMemoryForGX2Ex(CAP * 4, GX2_VERTEX_BUFFER_ALIGNMENT);
            if (!g.colS) g.colS = (uint8_t *) MEMAllocFromMappedMemoryForGX2Ex(CAP * 4, GX2_VERTEX_BUFFER_ALIGNMENT);
            if (!g.pos || !g.col || !g.colS) return false;
        }
        return true;
    }

    void freeGeo() {
        for (auto &g : gGeo) {
            if (g.pos) MEMFreeToMappedMemory(g.pos);
            if (g.col) MEMFreeToMappedMemory(g.col);
            if (g.colS) MEMFreeToMappedMemory(g.colS);
            g = GeoBuf();
        }
        gBuiltLit = -100;
    }

    void rebuild(int lit) {
        gCur = (gCur + 1) % NUM_GEO;
        GeoBuf &g = gGeo[gCur];
        uint32_t n = 0;
        ui::draw(
                [&](float x, float y, float w, float h, ui::Rgb c) {
                    if (n + 6 > CAP) return;
                    const float xs[6] = {x, x + w, x + w, x, x + w, x};
                    const float ys[6] = {y, y, y + h, y, y + h, y + h};
                    for (int i = 0; i < 6; i++, n++) {
                        g.pos[n * 3 + 0] = xs[i] * (2.0f / ui::VW) - 1.0f;
                        g.pos[n * 3 + 1] = 1.0f - ys[i] * (2.0f / ui::VH);
                        g.pos[n * 3 + 2] = 0.0f;
                        g.col[n * 4 + 0] = c.r;
                        g.col[n * 4 + 1] = c.g;
                        g.col[n * 4 + 2] = c.b;
                        g.col[n * 4 + 3] = 255;
                        g.colS[n * 4 + 0] = linear(c.r);
                        g.colS[n * 4 + 1] = linear(c.g);
                        g.colS[n * 4 + 2] = linear(c.b);
                        g.colS[n * 4 + 3] = 255;
                    }
                },
                lit, gStatus);
        gCount = n;
        gBuiltLit = lit;
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g.pos, n * 12);
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g.col, n * 4);
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g.colS, n * 4);
    }

    GX2ContextState *gCtx = nullptr;
    GX2ContextState *gOrigCtx = nullptr;
    GX2ColorBuffer gLastDRC;
    bool gHaveDRC = false;
    GX2SurfaceFormat gDRCFormat = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    bool gGfxReady = false;
    bool gDrawn = false;

    bool isDRC(GX2ScanTarget t) {
        return (t & (GX2_SCAN_TARGET_DRC0 | GX2_SCAN_TARGET_DRC1)) != 0;
    }

    bool prepareFrame() {
        if (!gOpen.load() || !gGfxReady || !gCtx || !gOrigCtx) return false;
        if (!allocGeo()) {
            gOpen.store(false);
            return false;
        }
        int lit = gLit.load();
        int seq = gStatusSeq.load();
        if (lit != gBuiltLit || seq != gBuiltSeq) {
            gBuiltSeq = seq;
            rebuild(lit);
        }
        return true;
    }

} // namespace

DECL_FUNCTION(void, GX2GetCurrentScanBuffer, GX2ScanTarget scanTarget, GX2ColorBuffer *cb) {
    real_GX2GetCurrentScanBuffer(scanTarget, cb);
    if (cb && isDRC(scanTarget)) {
        memcpy(&gLastDRC, cb, sizeof(GX2ColorBuffer));
        gHaveDRC = true;
    }
}

DECL_FUNCTION(void, GX2SetContextState, GX2ContextState *state) {
    real_GX2SetContextState(state);
    gOrigCtx = state;
}

DECL_FUNCTION(void, GX2SetupContextStateEx, GX2ContextState *state, BOOL unk1) {
    real_GX2SetupContextStateEx(state, unk1);
    gOrigCtx = state;
}

DECL_FUNCTION(void, GX2SetDRCBuffer, void *buffer, uint32_t size, uint32_t mode, GX2SurfaceFormat format, GX2BufferingMode buffering) {
    gDRCFormat = format;
    real_GX2SetDRCBuffer(buffer, size, mode, format, buffering);
}

static void drawOverlayInto(GX2ColorBuffer *cb) {
    const GeoBuf &g = gGeo[gCur];
    bool srgb = (gDRCFormat & 0x400) != 0;

    real_GX2SetContextState(gCtx);
    GX2SetDefaultState();
    GX2SetColorBuffer(cb, GX2_RENDER_TARGET_0);
    GX2SetViewport(0.0f, 0.0f, (float) cb->surface.width, (float) cb->surface.height, 0.0f, 1.0f);
    GX2SetScissor(0, 0, cb->surface.width, cb->surface.height);
    GX2SetDepthOnlyControl(FALSE, FALSE, GX2_COMPARE_FUNC_NEVER);
    GX2SetAlphaTest(TRUE, GX2_COMPARE_FUNC_GREATER, 0.0f);
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 1, FALSE, TRUE);
    GX2SetCullOnlyControl(GX2_FRONT_FACE_CCW, FALSE, FALSE);

    ColorShader *shader = ColorShader::instance();
    shader->setShaders();
    shader->setAttributeBuffer(srgb ? g.colS : g.col, g.pos, gCount);
    static const float zero4[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    static const float scale4[4] = {1.0f, 1.0f, 1.0f, 0.0f};
    static const float white4[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    shader->setAngle(0.0f);
    shader->setOffset(zero4);
    shader->setScale(scale4);
    shader->setColorIntensity(white4);
    GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, gCount, 0, 1);
    GX2Flush();

    real_GX2SetContextState(gOrigCtx);
}

DECL_FUNCTION(void, GX2CopyColorBufferToScanBuffer, const GX2ColorBuffer *colorBuffer, GX2ScanTarget scanTarget) {
    if (colorBuffer && isDRC(scanTarget) && prepareFrame()) {
        GX2ColorBuffer copy = *colorBuffer;
        drawOverlayInto(&copy);
        gDrawn = true;
        real_GX2CopyColorBufferToScanBuffer(&copy, scanTarget);
        return;
    }
    real_GX2CopyColorBufferToScanBuffer(colorBuffer, scanTarget);
}

DECL_FUNCTION(void, GX2MarkScanBufferCopied, GX2ScanTarget scanTarget) {
    if (isDRC(scanTarget) && !gDrawn && gHaveDRC && prepareFrame()) {
        GX2ColorBuffer copy = gLastDRC;
        if (copy.surface.image) {
            drawOverlayInto(&copy);
            gDrawn = true;
        }
    }
    real_GX2MarkScanBufferCopied(scanTarget);
}

DECL_FUNCTION(void, GX2SwapScanBuffers, void) {
    gDrawn = false;
    real_GX2SwapScanBuffers();
}

DECL_FUNCTION(void, GX2Init, uint32_t *attributes) {
    real_GX2Init(attributes);
    gGfxReady = false;
    if (!gCtx) {
        gCtx = (GX2ContextState *) MEMAllocFromMappedMemoryForGX2Ex(sizeof(GX2ContextState), GX2_CONTEXT_STATE_ALIGNMENT);
    }
    if (gCtx) {
        real_GX2SetupContextStateEx(gCtx, TRUE);
        DCInvalidateRange(gCtx, sizeof(GX2ContextState));
        if (ColorShader::instance()) gGfxReady = true;
    }
}

DECL_FUNCTION(int32_t, VPADRead, VPADChan chan, VPADStatus *buffers, uint32_t count, VPADReadError *outError) {
    int32_t result = real_VPADRead(chan, buffers, count, outError);
    if (result <= 0 || chan != VPAD_CHAN_0 || !buffers) return result;
    if (outError && *outError != VPAD_READ_SUCCESS) return result;

    VPADSetTVMenuInvalid(chan, TRUE); // keep Nintendo's TV Remote from opening

    bool wasOpen = gOpen.load();
    handleInput(chan, buffers[0]);
    bool open = gOpen.load();

    if (sSwallow && buffers[0].hold == 0 && !buffers[0].tpNormal.touched) sSwallow = false;
    // HOME stays available unless the remote is open
    uint32_t keep = (open || wasOpen || sSwallow) ? 0 : ~(uint32_t) VPAD_BUTTON_TV;
    for (int32_t i = 0; i < result; i++) {
        if (open || wasOpen || sSwallow) blankSample(buffers[i], keep);
        else {
            buffers[i].hold &= keep;
            buffers[i].trigger &= keep;
            buffers[i].release &= keep;
        }
    }
    return result;
}

WUPS_MUST_REPLACE(VPADRead, WUPS_LOADER_LIBRARY_VPAD, VPADRead);
WUPS_MUST_REPLACE(GX2GetCurrentScanBuffer, WUPS_LOADER_LIBRARY_GX2, GX2GetCurrentScanBuffer);
WUPS_MUST_REPLACE(GX2SetContextState, WUPS_LOADER_LIBRARY_GX2, GX2SetContextState);
WUPS_MUST_REPLACE(GX2SetupContextStateEx, WUPS_LOADER_LIBRARY_GX2, GX2SetupContextStateEx);
WUPS_MUST_REPLACE(GX2SetDRCBuffer, WUPS_LOADER_LIBRARY_GX2, GX2SetDRCBuffer);
WUPS_MUST_REPLACE(GX2CopyColorBufferToScanBuffer, WUPS_LOADER_LIBRARY_GX2, GX2CopyColorBufferToScanBuffer);
WUPS_MUST_REPLACE(GX2MarkScanBufferCopied, WUPS_LOADER_LIBRARY_GX2, GX2MarkScanBufferCopied);
WUPS_MUST_REPLACE(GX2SwapScanBuffers, WUPS_LOADER_LIBRARY_GX2, GX2SwapScanBuffers);
WUPS_MUST_REPLACE(GX2Init, WUPS_LOADER_LIBRARY_GX2, GX2Init);


INITIALIZE_PLUGIN() {
}

DEINITIALIZE_PLUGIN() {
    gOpen.store(false);
    freeGeo();
    if (gCtx) {
        MEMFreeToMappedMemory(gCtx);
        gCtx = nullptr;
    }
}

ON_APPLICATION_START() {
    startThread();
}

ON_APPLICATION_ENDS() {
    gOpen.store(false);
    gLit.store(-2);
    sPrevHold = 0;
    sTouching = false;
    sSwallow = false;
    stopThread();
    gHaveDRC = false;
    gGfxReady = false;
    gOrigCtx = nullptr;
    ColorShader::destroyInstance();
}
