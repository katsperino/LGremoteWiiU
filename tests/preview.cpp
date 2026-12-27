// g++ -std=c++20 -Isrc -Isrc/ir tests/preview.cpp -o preview && ./preview out.ppm
#include <cstdio>
#include <vector>
#include "ui.h"
int main(int, char **argv) {
    std::vector<ui::Rgb> img(1280 * 720);
    int rects = 0;
    ui::draw([&](float x, float y, float w, float h, ui::Rgb c) {
        rects++;
        for (int j = (int) y; j < (int) (y + h); j++)
            for (int i = (int) x; i < (int) (x + w); i++)
                if (i >= 0 && i < 1280 && j >= 0 && j < 720) img[j * 1280 + i] = c;
    }, -2);
    FILE *f = std::fopen(argv[1], "wb");
    std::fprintf(f, "P6 1280 720 255\n");
    std::fwrite(img.data(), 3, img.size(), f);
    std::fclose(f);
    std::printf("vertices %d\n", rects * 6);
}
