#include <cstring>
#include <vector>

#include "../testing.h"
#include "gpu.h"
#include "texkey.h"

namespace {
// Texture page 1 (x 64, y 0) at 4 bits, palette at (0, 480) or (0, 481).
const uint16_t kPage4 = 1 | (0u << 7);
const uint16_t kClutA = (0 & 63) | (480u << 6);
const uint16_t kClutB = (0 & 63) | (481u << 6);

void fill(int x, int y, int w, int h, uint16_t base) {
    std::vector<uint16_t> px((size_t)w * h);
    for (size_t i = 0; i < px.size(); ++i) px[i] = (uint16_t)(base + i);
    gpu_put(x, y, w, h, px.data());
}

void setup() {
    gpu_reset();
    texkey_reset();
    fill(64, 0, 64, 256, 0x100);
    fill(0, 480, 16, 1, 0x7000);
    fill(0, 481, 16, 1, 0x1000);
}
}  // namespace

TEST(hash_is_fnv1a_over_low_then_high_bytes) {
    const uint16_t v[2] = {0x1234, 0xABCD};
    CHECK(texkey_hash(v, 2) == 0x462038d925b18c13ull);
    CHECK(texkey_hash(nullptr, 0) == 0xcbf29ce484222325ull);
}

TEST(names_have_page_and_palette) {
    char name[40];
    TexKey a{0x1, 0x2, 0};
    texkey_name(&a, name);
    CHECK(std::strcmp(name, "0000000000000001-0000000000000002.png") == 0);
    TexKey b{0x1, 0, 2};
    texkey_name(&b, name);
    CHECK(std::strcmp(name, "0000000000000001.png") == 0);
}

TEST(another_palette_keeps_the_page_name) {
    setup();
    TexKey a{}, b{};
    CHECK(texkey_of(kPage4, kClutA, &a));
    CHECK(texkey_of(kPage4, kClutB, &b));
    CHECK_EQ(a.depth, 0);
    CHECK(a.page == b.page);
    CHECK(a.palette != b.palette);
}

TEST(writing_into_the_page_changes_its_name) {
    setup();
    TexKey before{}, after{};
    CHECK(texkey_of(kPage4, kClutA, &before));
    fill(300, 300, 8, 8, 0x55);  // outside the page and its palette
    CHECK(texkey_of(kPage4, kClutA, &after));
    CHECK(before.page == after.page && before.palette == after.palette);
    fill(100, 10, 2, 1, 0x4242);  // inside the page
    CHECK(texkey_of(kPage4, kClutA, &after));
    CHECK(before.page != after.page);
    CHECK(before.palette == after.palette);
}

TEST(a_page_past_the_right_edge_wraps) {
    setup();
    const uint16_t page13_15bit = 13 | (2u << 7);
    TexKey before{}, after{};
    CHECK(texkey_of(page13_15bit, 0, &before));
    CHECK_EQ(before.depth, 2);
    CHECK(before.palette == 0);
    fill(10, 20, 1, 1, 0x7777);  // column 10 is the page's wrapped column 202
    CHECK(texkey_of(page13_15bit, 0, &after));
    CHECK(before.page != after.page);
}

int main() { return run_all_tests(); }
