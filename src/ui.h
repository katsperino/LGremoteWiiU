// Layout and drawing of the remote. No Wii U headers, so it can be rendered on a PC.
#pragma once
#include <cstdint>
#include <cstring>

namespace ui {
    constexpr float VW = 1280.0f, VH = 720.0f;

    struct Rgb {
        uint8_t r, g, b;
    };
    constexpr Rgb BG{18, 19, 22}, BTN{48, 50, 57}, LIT{0, 150, 210}, WHITE{240, 240, 240}, RED{215, 45, 45},
            GREEN{30, 165, 110}, YELLOW{220, 180, 20}, BLUE{50, 110, 200}, GREY{140, 142, 150};

    constexpr int CLOSE = -1, NEXT_MODE = -3;

    // cmd = LG NEC command byte (address 0x04), or CLOSE
    struct Key {
        int x, y, w, h;
        const char *label;
        int cmd;
        Rgb color;
    };

    constexpr Key KEYS[] = {
            // left: power and number pad
            {40, 30, 110, 70, "POWER", 0x08, RED},
            {270, 30, 110, 70, "INPUT", 0x0B, BTN},
            {40, 130, 105, 80, "1", 0x11, BTN}, {157, 130, 105, 80, "2", 0x12, BTN}, {275, 130, 105, 80, "3", 0x13, BTN},
            {40, 222, 105, 80, "4", 0x14, BTN}, {157, 222, 105, 80, "5", 0x15, BTN}, {275, 222, 105, 80, "6", 0x16, BTN},
            {40, 314, 105, 80, "7", 0x17, BTN}, {157, 314, 105, 80, "8", 0x18, BTN}, {275, 314, 105, 80, "9", 0x19, BTN},
            {40, 406, 105, 80, "LIST", 0x53, BTN}, {157, 406, 105, 80, "0", 0x10, BTN}, {275, 406, 105, 80, "...", 0x45, BTN},
            // middle: navigation
            {440, 30, 120, 80, "HOME", 0x7C, BTN},
            {720, 30, 120, 80, "SETUP", 0x43, BTN},
            {590, 135, 100, 100, "UP", 0x40, BTN},
            {475, 250, 100, 100, "LEFT", 0x07, BTN},
            {590, 250, 100, 100, "OK", 0x44, LIT},
            {705, 250, 100, 100, "RIGHT", 0x06, BTN},
            {590, 365, 100, 100, "DOWN", 0x41, BTN},
            {440, 450, 120, 80, "BACK", 0x28, BTN},
            {720, 450, 120, 80, "GUIDE", 0xAB, BTN},
            // right: volume and channel
            {900, 130, 110, 120, "VOL +", 0x02, BTN},
            {900, 262, 110, 90, "MUTE", 0x09, BTN},
            {900, 364, 110, 120, "VOL -", 0x03, BTN},
            {1130, 130, 110, 120, "CH +", 0x00, BTN},
            {1130, 364, 110, 120, "CH -", 0x01, BTN},
            {1130, 30, 110, 70, "CLOSE", CLOSE, GREY},
            {900, 30, 110, 70, "MODE", NEXT_MODE, GREY},
            // bottom: apps, colours, playback
            {40, 540, 190, 70, "NETFLIX", 0x56, WHITE},
            {242, 540, 190, 70, "PRIME", 0x5C, WHITE},
            {480, 540, 110, 70, "PLAY", 0xB0, BTN},
            {602, 540, 110, 70, "PAUSE", 0xBA, BTN},
            {724, 540, 110, 70, "EXIT", 0x5B, BTN},
            {40, 635, 285, 60, ".", 0x72, RED},
            {345, 635, 285, 60, "..", 0x71, GREEN},
            {650, 635, 285, 60, "...", 0x63, YELLOW},
            {955, 635, 285, 60, "....", 0x61, BLUE},
    };
    constexpr int NUM_KEYS = sizeof(KEYS) / sizeof(KEYS[0]);

    inline int hit(int x, int y) {
        for (int i = 0; i < NUM_KEYS; i++) {
            const Key &k = KEYS[i];
            if (x >= k.x && x < k.x + k.w && y >= k.y && y < k.y + k.h) return i;
        }
        return -2;
    }

    // 5x7 font, one byte per row, bit 4 = leftmost pixel
    struct Glyph {
        char c;
        uint8_t rows[7];
    };
    constexpr Glyph FONT[] = {
            {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}}, {'2', {14, 17, 1, 2, 4, 8, 31}},
            {'3', {30, 1, 1, 14, 1, 1, 30}}, {'4', {2, 6, 10, 18, 31, 2, 2}}, {'5', {31, 16, 30, 1, 1, 17, 14}},
            {'6', {6, 8, 16, 30, 17, 17, 14}}, {'7', {31, 1, 2, 4, 8, 8, 8}}, {'8', {14, 17, 17, 14, 17, 17, 14}},
            {'9', {14, 17, 17, 15, 1, 2, 12}},
            {'A', {14, 17, 17, 31, 17, 17, 17}}, {'B', {30, 17, 17, 30, 17, 17, 30}}, {'C', {14, 17, 16, 16, 16, 17, 14}},
            {'D', {30, 17, 17, 17, 17, 17, 30}}, {'E', {31, 16, 16, 30, 16, 16, 31}}, {'F', {31, 16, 16, 30, 16, 16, 16}},
            {'G', {14, 17, 16, 23, 17, 17, 15}}, {'H', {17, 17, 17, 31, 17, 17, 17}}, {'I', {14, 4, 4, 4, 4, 4, 14}},
            {'K', {17, 18, 20, 24, 20, 18, 17}}, {'L', {16, 16, 16, 16, 16, 16, 31}}, {'M', {17, 27, 21, 21, 17, 17, 17}},
            {'N', {17, 25, 21, 19, 17, 17, 17}}, {'O', {14, 17, 17, 17, 17, 17, 14}}, {'P', {30, 17, 17, 30, 16, 16, 16}},
            {'R', {30, 17, 17, 30, 20, 18, 17}}, {'S', {15, 16, 16, 14, 1, 1, 30}}, {'T', {31, 4, 4, 4, 4, 4, 4}},
            {'U', {17, 17, 17, 17, 17, 17, 14}}, {'V', {17, 17, 17, 17, 17, 10, 4}}, {'W', {17, 17, 17, 21, 21, 21, 10}},
            {'X', {17, 17, 10, 4, 10, 17, 17}}, {'Y', {17, 17, 10, 4, 4, 4, 4}},
            {'+', {0, 4, 4, 31, 4, 4, 0}}, {'-', {0, 0, 0, 31, 0, 0, 0}}, {'.', {0, 0, 0, 0, 0, 12, 12}},
    };

    // R is a callable rect(x, y, w, h, color)
    template<typename R>
    void text(R rect, float cx, float cy, const char *s, float px, Rgb col) {
        float x = cx - (std::strlen(s) * 6 - 1) * px * 0.5f, y = cy - 3.5f * px;
        for (; *s; s++, x += 6 * px) {
            for (const Glyph &g : FONT) {
                if (g.c != *s) continue;
                for (int row = 0; row < 7; row++)
                    for (int bit = 0; bit < 5; bit++)
                        if (g.rows[row] & (16 >> bit)) rect(x + bit * px, y + row * px, px, px, col);
                break;
            }
        }
    }

    template<typename R>
    void draw(R rect, int lit, const char *status = "") {
        rect(0, 0, VW, VH, BG);
        for (int i = 0; i < NUM_KEYS; i++) {
            const Key &k = KEYS[i];
            Rgb bg = i == lit ? LIT : k.color;
            if (i == lit) rect(k.x - 5, k.y - 5, k.w + 10, k.h + 10, WHITE);
            rect(k.x, k.y, k.w, k.h, bg);
            Rgb fg = k.color.r == WHITE.r && i != lit ? RED : WHITE;
            float px = std::strlen(k.label) == 1 ? 6.0f : 3.0f;
            text(rect, k.x + k.w * 0.5f, k.y + k.h * 0.5f, k.label, px, fg);
        }
        text(rect, 210, 510, "TV BUTTON CLOSES", 2.0f, GREY);
        text(rect, 1063, 565, status, 3.0f, WHITE);
    }
} // namespace ui
