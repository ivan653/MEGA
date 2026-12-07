#include "render/TextureAtlas.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace mega {

TextureAtlas::~TextureAtlas() {
    if (texArray_) glDeleteTextures(1, &texArray_);
}

static inline void setPx(std::vector<uint8_t>& buf, int x, int y,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    size_t idx = static_cast<size_t>((y * TextureAtlas::TEX_SIZE + x) * 4);
    buf[idx + 0] = r;
    buf[idx + 1] = g;
    buf[idx + 2] = b;
    buf[idx + 3] = a;
}

bool TextureAtlas::init() {
    glGenTextures(1, &texArray_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texArray_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, TEX_SIZE, TEX_SIZE, LAYER_COUNT,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    std::vector<uint8_t> pixels(TEX_SIZE * TEX_SIZE * 4, 255);
    Rng rng(0xDEADBEEF12345678ULL);

    auto uploadLayer = [&](int layer) {
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, TEX_SIZE, TEX_SIZE, 1,
                        GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    };

    // Layer 0: Fallback
    for (int y = 0; y < TEX_SIZE; ++y)
        for (int x = 0; x < TEX_SIZE; ++x)
            setPx(pixels, x, y, 120, 120, 120);
    uploadLayer(0);

    // Layer 1: Concrete / Liminal Plaster Wall (32x32 crisp pixel art)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int fine = rng.rangeInt(-8, 8);
            int base = 138 + fine;
            if (x == 0 || x == 16) base -= 16;
            if (y == 0 || y == 16) base -= 12;
            if (y >= 27) base -= 26; // Dark baseboard strip
            uint8_t r = static_cast<uint8_t>(std::clamp(base - 4, 28, 215));
            uint8_t g = static_cast<uint8_t>(std::clamp(base - 2, 28, 215));
            uint8_t b = static_cast<uint8_t>(std::clamp(base, 28, 220));
            setPx(pixels, x, y, r, g, b);
        }
    }
    uploadLayer(1);

    // Layer 2: MetalCabinet / Locker Body (seamless brushed dark blue-grey steel, no repeating door pattern)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-4, 4);
            int streak = static_cast<int>(std::sin(y * 0.45f) * 2.0f);
            int r = 74 + n + streak;
            int g = 84 + n + streak;
            int b = 94 + n + streak;
            if (x == 0 || x == 31) { r -= 14; g -= 14; b -= 14; }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 20, 160)),
                  static_cast<uint8_t>(std::clamp(g, 20, 165)),
                  static_cast<uint8_t>(std::clamp(b, 20, 175)));
        }
    }
    uploadLayer(2);

    // Layer 3: WoodCrate (32x32 wooden planks & cross brace)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-7, 7);
            int r = 138 + n;
            int g = 102 + n;
            int b = 66 + n;

            bool frame = (x < 3 || x > 28 || y < 3 || y > 28 || std::abs(x - y) <= 1);
            if (frame) {
                r += 10; g += 8; b += 5;
                if (x == 3 || x == 28 || y == 3 || y == 28) {
                    r -= 30; g -= 24; b -= 18;
                }
            } else if (y % 6 == 0) {
                r -= 32; g -= 26; b -= 18;
            }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 25, 220)),
                  static_cast<uint8_t>(std::clamp(g, 20, 190)),
                  static_cast<uint8_t>(std::clamp(b, 15, 150)));
        }
    }
    uploadLayer(3);

    // Layer 4: ShelfMetal (32x32 dark steel rack frame)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-6, 6);
            int base = 72 + n;
            if (x == 0 || x == 31 || y == 0 || y == 31) base -= 20;
            if ((x % 4 == 2) && (y % 4 == 2)) base -= 22;
            uint8_t v = static_cast<uint8_t>(std::clamp(base, 20, 150));
            setPx(pixels, x, y, v, v + 3, v + 7);
        }
    }
    uploadLayer(4);

    // Layer 5: FloorTile (32x32 worn utility floor tiles)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-7, 7);
            int base = 96 + n;
            bool grout = (x % 16 == 0 || y % 16 == 0);
            if (grout) base -= 28;
            else if (x % 16 == 1 || y % 16 == 1) base += 8;
            uint8_t v = static_cast<uint8_t>(std::clamp(base, 25, 185));
            setPx(pixels, x, y, v, v + 2, v + 5);
        }
    }
    uploadLayer(5);

    // Layer 6: WallLampTube (32x32 blue-white fluorescent fixture)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool bezel = (x < 2 || x > 29 || y < 3 || y > 28);
            if (bezel) {
                setPx(pixels, x, y, 52, 58, 66);
            } else {
                float cy = std::abs(y - 15.5f) / 13.0f;
                float glow = std::clamp(1.1f - cy * 0.45f, 0.65f, 1.0f);
                setPx(pixels, x, y,
                      static_cast<uint8_t>(200 * glow),
                      static_cast<uint8_t>(232 * glow),
                      static_cast<uint8_t>(255 * glow));
            }
        }
    }
    uploadLayer(6);

    // Layer 7: CeilingSlab (32x32 dark concrete ceiling panels)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-6, 6);
            int base = 74 + n;
            if (x % 8 == 0 || y % 16 == 0) base -= 18;
            uint8_t v = static_cast<uint8_t>(std::clamp(base, 20, 145));
            setPx(pixels, x, y, v, v + 1, v + 4);
        }
    }
    uploadLayer(7);

    // Layer 8: Trim fallback
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-7, 7);
            setPx(pixels, x, y, 88 + n, 76 + n, 68 + n);
        }
    }
    uploadLayer(8);

    // Layer 9: ChippedBlueArmor (peeling/chipped light-blue paint over dark steel)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-8, 8);
            bool borderWear = (x <= 1 || x >= 30 || y <= 1 || y >= 30) && rng.chance(0.7f);
            float patch = std::sin(x * 0.45f) * std::cos(y * 0.4f) + rng.nextFloat() * 0.8f;
            if (borderWear || patch > 0.95f) {
                // Exposed dark metal underneath
                uint8_t v = static_cast<uint8_t>(std::clamp(44 + n, 20, 75));
                setPx(pixels, x, y, v, v + 2, v + 5);
            } else {
                // Chipped pale-cyan/blue paint
                setPx(pixels, x, y,
                      static_cast<uint8_t>(std::clamp(74 + n, 40, 115)),
                      static_cast<uint8_t>(std::clamp(146 + n, 105, 185)),
                      static_cast<uint8_t>(std::clamp(192 + n, 145, 230)));
            }
        }
    }
    uploadLayer(9);

    // Layer 10: DarkSkeleton (dark gunmetal frame)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-5, 5);
            int base = 36 + n;
            if (x == 0 || y == 0) base -= 10;
            uint8_t v = static_cast<uint8_t>(std::clamp(base, 14, 65));
            setPx(pixels, x, y, v, v + 1, v + 3);
        }
    }
    uploadLayer(10);

    // Layer 11: CabinetDoor (matches Layer 2 exact blue-grey palette, single non-repeating panel)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-4, 4);
            int r = 74 + n, g = 84 + n, b = 94 + n;
            bool rim = (x <= 1 || x >= 30 || y <= 1 || y >= 30);
            bool inset = (x == 3 || x == 28 || y == 3 || y == 28);
            if (rim) { r -= 16; g -= 16; b -= 16; }
            else if (inset) { r -= 10; g -= 10; b -= 10; }
            if (x >= 8 && x <= 23 && (y == 6 || y == 8 || y == 10)) {
                r -= 24; g -= 24; b -= 24; // Top louver vents only (once per door)
            }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 20, 160)),
                  static_cast<uint8_t>(std::clamp(g, 20, 165)),
                  static_cast<uint8_t>(std::clamp(b, 20, 175)));
        }
    }
    uploadLayer(11);

    // Layer 12: HeavyMetalDoor (2m reinforced industrial steel exit door)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-5, 5);
            int r = 68 + n, g = 74 + n, b = 82 + n;
            bool frame = (x < 3 || x > 28 || y < 3 || y > 28);
            bool midBrace = (y >= 15 && y <= 17);
            if (frame || midBrace) { r -= 16; g -= 16; b -= 16; }
            bool rivet = ((x == 4 || x == 27) && (y == 4 || y == 14 || y == 18 || y == 27));
            if (rivet) { r += 34; g += 34; b += 34; }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 18, 175)),
                  static_cast<uint8_t>(std::clamp(g, 18, 180)),
                  static_cast<uint8_t>(std::clamp(b, 18, 190)));
        }
    }
    uploadLayer(12);

    // Layer 13: SewerBrick (damp mossy dark masonry/concrete sewer wall with waterline grime)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-7, 7);
            int row = y / 8;
            int bx = (x + (row % 2) * 8) % 16;
            int by = y % 8;
            bool mortar = (bx == 0 || by == 0);
            int r = 72 + n;
            int g = 80 + n;
            int b = 64 + n;
            if (mortar) { r -= 22; g -= 22; b -= 18; }
            // Damp mossy staining near lower waterline & vertical seepage streaks
            float streak = std::sin(x * 0.55f + 1.1f) * 0.5f + 0.5f;
            if (y > 20 || (streak > 0.72f && y > 10)) {
                r -= 14;
                g -= 4;
                b -= 12;
            }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 18, 145)),
                  static_cast<uint8_t>(std::clamp(g, 22, 155)),
                  static_cast<uint8_t>(std::clamp(b, 16, 130)));
        }
    }
    uploadLayer(13);

    // Layer 14: SewerFloor (wet cracked dark concrete walkway & drainage curb)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-8, 8);
            int base = 66 + n;
            bool seam = (x == 0 || y == 0 || x == 16 || y == 16);
            if (seam) base -= 18;
            // Damp puddle patches
            float puddle = std::sin(x * 0.35f) * std::cos(y * 0.35f);
            int r = base - 2;
            int g = base + 4;
            int b = base - 4;
            if (puddle > 0.35f) { r -= 10; g -= 4; b -= 6; }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 18, 130)),
                  static_cast<uint8_t>(std::clamp(g, 20, 140)),
                  static_cast<uint8_t>(std::clamp(b, 16, 125)));
        }
    }
    uploadLayer(14);

    // Layer 15: SewerWater (murky olive-teal wastewater with subtle foam/ripple streaks)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-5, 5);
            float wave = std::sin(x * 0.42f + std::sin(y * 0.3f) * 1.4f);
            float foam = std::sin((x + y * 2) * 0.38f);
            int r = 34 + n + static_cast<int>(wave * 8.0f);
            int g = 68 + n + static_cast<int>(wave * 12.0f);
            int b = 48 + n + static_cast<int>(wave * 8.0f);
            if (foam > 0.86f) { r += 22; g += 28; b += 18; }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 14, 120)),
                  static_cast<uint8_t>(std::clamp(g, 26, 150)),
                  static_cast<uint8_t>(std::clamp(b, 20, 115)));
        }
    }
    uploadLayer(15);

    // Layer 16: SewerLamp (caged industrial amber-green sewer bulb fixture)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool bezel = (x < 3 || x > 28 || y < 3 || y > 28 || x == 15 || x == 16 || y == 15 || y == 16);
            if (bezel) {
                setPx(pixels, x, y, 42, 46, 36);
            } else {
                float dx = (x - 15.5f) / 13.0f;
                float dy = (y - 15.5f) / 13.0f;
                float glow = std::clamp(1.12f - std::sqrt(dx * dx + dy * dy) * 0.45f, 0.55f, 1.0f);
                setPx(pixels, x, y,
                      static_cast<uint8_t>(215 * glow),
                      static_cast<uint8_t>(232 * glow),
                      static_cast<uint8_t>(118 * glow));
            }
        }
    }
    uploadLayer(16);

    // Layer 17: Translucent architectural window glass (cool blue-grey pane + crisp frame + sheen)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool frame = (x == 0 || x == TEX_SIZE - 1 || y == 0 || y == TEX_SIZE - 1);
            bool mullion = (x == 1 || x == TEX_SIZE - 2 || y == 1 || y == TEX_SIZE - 2);
            if (frame) {
                setPx(pixels, x, y, 48, 56, 66, 225);
            } else if (mullion) {
                setPx(pixels, x, y, 68, 82, 96, 175);
            } else {
                int diag = (x + y);
                bool streak = (diag == 14 || diag == 15 || diag == 24 || diag == 42);
                uint8_t r = streak ? 190 : 128;
                uint8_t g = streak ? 225 : 172;
                uint8_t b = streak ? 245 : 206;
                uint8_t a = streak ? 132 : 88;
                setPx(pixels, x, y, r, g, b, a);
            }
        }
    }
    uploadLayer(17);

    // Layer 18: GreyTile (square grey floor tiles, 4x4 grid per 32x32)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool grout = (x % 8 == 0 || y % 8 == 0);
            int tileTint = (((x / 8) + (y / 8)) % 2 == 0) ? 4 : -4;
            int n = rng.rangeInt(-5, 5);
            int base = grout ? 74 : (128 + tileTint + n);
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(base, 40, 190)),
                  static_cast<uint8_t>(std::clamp(base + 1, 40, 192)),
                  static_cast<uint8_t>(std::clamp(base + 3, 42, 196)));
        }
    }
    uploadLayer(18);

    // Layer 19: WhiteTile (glossy white square ceramic wall tile)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool grout = (x % 8 == 0 || y % 8 == 0);
            bool hi = (x % 8 == 1 || y % 8 == 1);
            int n = rng.rangeInt(-3, 3);
            int base = grout ? 156 : (hi ? 236 : 222 + n);
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(base - 2, 120, 245)),
                  static_cast<uint8_t>(std::clamp(base, 120, 248)),
                  static_cast<uint8_t>(std::clamp(base + 2, 124, 250)));
        }
    }
    uploadLayer(19);

    // Layer 20: GreenPaint (Soviet pastel institutional green wall paint)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-6, 6);
            int r = 104 + n;
            int g = 152 + n;
            int b = 114 + n;
            if (y == 31) { r -= 18; g -= 22; b -= 18; } // Subtle trim seam
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 60, 165)),
                  static_cast<uint8_t>(std::clamp(g, 95, 205)),
                  static_cast<uint8_t>(std::clamp(b, 65, 175)));
        }
    }
    uploadLayer(20);

    // Layer 21: WhitePaint (matte off-white plaster / ceiling)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-4, 4);
            int base = 218 + n;
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(base, 185, 240)),
                  static_cast<uint8_t>(std::clamp(base - 1, 185, 240)),
                  static_cast<uint8_t>(std::clamp(base - 5, 180, 236)));
        }
    }
    uploadLayer(21);

    // Layer 22: BlackWhiteMosaic (black-and-white checkered geometric mosaic tiles)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool grout = (x % 4 == 0 || y % 4 == 0);
            bool dark = (((x / 4) + (y / 4)) % 2 == 0);
            int n = rng.rangeInt(-4, 4);
            int base = grout ? 112 : (dark ? (34 + n) : (216 + n));
            uint8_t v = static_cast<uint8_t>(std::clamp(base, 18, 235));
            setPx(pixels, x, y, v, v, v);
        }
    }
    uploadLayer(22);

    // Layer 23: RedLeather (red leatherette / дермантин with subtle grain & sheen)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int n = rng.rangeInt(-8, 8);
            bool stitch = (x == 2 || x == 29 || y == 2 || y == 29) && ((x + y) % 2 == 0);
            int r = stitch ? 105 : (164 + n);
            int g = stitch ? 24 : (32 + n / 2);
            int b = stitch ? 24 : (30 + n / 2);
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 70, 205)),
                  static_cast<uint8_t>(std::clamp(g, 14, 70)),
                  static_cast<uint8_t>(std::clamp(b, 14, 65)));
        }
    }
    uploadLayer(23);

    // Layer 24: Granite (polished speckled grey-rose granite counter surface)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int roll = rng.rangeInt(0, 10);
            int r = 92, g = 88, b = 90;
            if (roll <= 1) { r = 46; g = 44; b = 48; }
            else if (roll == 2) { r = 148; g = 136; b = 132; }
            else if (roll == 3) { r = 126; g = 108; b = 106; }
            else {
                int n = rng.rangeInt(-10, 10);
                r += n; g += n; b += n;
            }
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 28, 185)),
                  static_cast<uint8_t>(std::clamp(g, 28, 180)),
                  static_cast<uint8_t>(std::clamp(b, 30, 182)));
        }
    }
    uploadLayer(24);

    // Layer 25: WoodWarm (warm varnished Soviet wood counter & shelving)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            int grain = static_cast<int>(std::sin(y * 0.65f + std::sin(x * 0.25f) * 2.0f) * 10.0f);
            int n = rng.rangeInt(-5, 5);
            bool plank = (y % 8 == 0);
            int r = (plank ? 92 : 142) + grain + n;
            int g = (plank ? 58 : 94) + grain / 2 + n;
            int b = (plank ? 32 : 52) + n;
            setPx(pixels, x, y,
                  static_cast<uint8_t>(std::clamp(r, 55, 195)),
                  static_cast<uint8_t>(std::clamp(g, 35, 138)),
                  static_cast<uint8_t>(std::clamp(b, 20, 88)));
        }
    }
    uploadLayer(25);

    // Layer 26: WallClock (square framed wall clock with dial & hands)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool frame = (x < 3 || x > 28 || y < 3 || y > 28);
            if (frame) {
                setPx(pixels, x, y, 78, 52, 32);
                continue;
            }
            setPx(pixels, x, y, 232, 230, 220);
            // 12, 3, 6, 9 tick marks
            bool tick = ((x == 15 || x == 16) && (y == 5 || y == 6 || y == 25 || y == 26)) ||
                        ((y == 15 || y == 16) && (x == 5 || x == 6 || x == 25 || x == 26));
            // Hour & minute hands (pointing ~10:10)
            bool hourHand = (x >= 10 && x <= 16 && std::abs((16 - y) - (16 - x) / 2) <= 0);
            bool minHand = (x >= 15 && x <= 23 && std::abs((16 - y) - (x - 15)) <= 0);
            bool center = (x >= 15 && x <= 16 && y >= 15 && y <= 16);
            if (tick || hourHand || minHand || center) {
                setPx(pixels, x, y, 26, 26, 28);
            }
        }
    }
    uploadLayer(26);

    // Layer 27: PortraitLenin (framed stylized pixel-art portrait)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool outerFrame = (x < 2 || x > 29 || y < 2 || y > 29);
            bool innerGold = (!outerFrame && (x == 2 || x == 29 || y == 2 || y == 29));
            if (outerFrame) { setPx(pixels, x, y, 74, 44, 24); continue; }
            if (innerGold) { setPx(pixels, x, y, 178, 146, 68); continue; }
            // Warm red-ochre portrait backdrop
            setPx(pixels, x, y, 138, 42, 36);
            // Dark suit shoulders (y = 21..28)
            if (y >= 21 && x >= 8 && x <= 23) {
                bool collar = (y <= 25 && x >= 14 && x <= 17);
                bool tie = (y >= 23 && (x == 15 || x == 16));
                if (tie) setPx(pixels, x, y, 92, 22, 22);
                else if (collar) setPx(pixels, x, y, 224, 220, 212);
                else setPx(pixels, x, y, 36, 36, 40);
            }
            // Head oval (x = 12..19, y = 8..19)
            float dx = (x - 15.5f) / 4.2f;
            float dy = (y - 13.5f) / 5.8f;
            if (dx * dx + dy * dy <= 1.0f) {
                setPx(pixels, x, y, 218, 184, 152);
                // Side hair fringe
                if (y >= 11 && y <= 15 && (x <= 12 || x >= 19)) setPx(pixels, x, y, 112, 78, 54);
                // Eyes & brow
                if (y == 13 && (x == 14 || x == 17)) setPx(pixels, x, y, 52, 42, 36);
                // Mustache & goatee beard
                if ((y == 17 && x >= 14 && x <= 17) || (y >= 18 && y <= 20 && x >= 14 && x <= 17)) {
                    setPx(pixels, x, y, 108, 72, 46);
                }
            }
        }
    }
    uploadLayer(27);

    // Layer 28: CafeMenuBoard (dark menu board with header + 5 item/price rows)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool frame = (x < 2 || x > 29 || y < 2 || y > 29);
            if (frame) { setPx(pixels, x, y, 118, 82, 46); continue; }
            setPx(pixels, x, y, 42, 28, 26);
            // Header bar "МЕНЮ" (y = 4..6)
            if (y >= 4 && y <= 6 && x >= 9 && x <= 22 && ((x + y) % 2 == 0 || y == 5)) {
                setPx(pixels, x, y, 232, 206, 128);
            }
            if (y == 8 && x >= 4 && x <= 27) {
                setPx(pixels, x, y, 168, 134, 82);
            }
            // 5 menu rows: пельмені 30, чай 5, кава 6, булка 8, бутерброди 6
            static constexpr int rowY[5] = {11, 15, 19, 23, 27};
            static constexpr int rowLen[5] = {15, 9, 10, 16, 17};
            for (int r = 0; r < 5; ++r) {
                if (y == rowY[r] || y == rowY[r] + 1) {
                    if (x >= 4 && x < 4 + rowLen[r] && ((x * 3 + r) % 4 != 0)) {
                        setPx(pixels, x, y, 224, 220, 206); // Item name pixels
                    } else if (x >= 23 && x <= 27 && ((x + r) % 2 == 0 || y == rowY[r])) {
                        setPx(pixels, x, y, 240, 212, 118); // Price digits (30, 5, 6, 8, 6 коп)
                    }
                }
            }
        }
    }
    uploadLayer(28);

    // Layer 29: GroceryGoods (cans, grain packs, blue-white sugar & salt boxes)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool shelfBar = (y == 10 || y == 11 || y == 21 || y == 22 || y == 31);
            if (shelfBar) { setPx(pixels, x, y, 128, 86, 48); continue; }
            setPx(pixels, x, y, 54, 46, 40);
            if (y < 10) {
                // Top row: tin cans (red/yellow/green labels)
                int col = x % 6;
                if (col >= 1 && col <= 4 && y >= 3) {
                    int idx = (x / 6) % 3;
                    if (y == 3 || y == 9) setPx(pixels, x, y, 175, 180, 185);
                    else if (idx == 0) setPx(pixels, x, y, 186, 58, 48);
                    else if (idx == 1) setPx(pixels, x, y, 204, 168, 56);
                    else setPx(pixels, x, y, 74, 148, 84);
                }
            } else if (y < 21) {
                // Middle row: grain & flour packs (kraft paper & ochre)
                int col = x % 8;
                if (col >= 1 && col <= 6 && y >= 13) {
                    setPx(pixels, x, y, (y == 16) ? 168 : 196, (y == 16) ? 112 : 168, (y == 16) ? 64 : 118);
                }
            } else {
                // Bottom row: blue-and-white sugar & salt boxes
                int col = x % 8;
                if (col >= 1 && col <= 6 && y >= 24) {
                    bool stripe = (y == 26 || y == 27);
                    setPx(pixels, x, y, stripe ? 56 : 226, stripe ? 112 : 228, stripe ? 186 : 232);
                }
            }
        }
    }
    uploadLayer(29);

    // Layer 30: BakeryGoods (golden batons, dark rye bread, cheese buns)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            bool tray = (y == 10 || y == 21 || y == 31);
            if (tray) { setPx(pixels, x, y, 134, 92, 52); continue; }
            setPx(pixels, x, y, 72, 54, 38);
            if (y < 10) {
                // Golden batons
                if (y >= 4 && (x % 10) >= 1 && (x % 10) <= 8) {
                    bool score = ((x + y) % 4 == 0);
                    setPx(pixels, x, y, score ? 228 : 204, score ? 176 : 144, score ? 98 : 66);
                }
            } else if (y < 21) {
                // Dark rye bread loaves
                if (y >= 14 && (x % 8) >= 1 && (x % 8) <= 6) {
                    setPx(pixels, x, y, (y == 14) ? 74 : 96, (y == 14) ? 46 : 62, (y == 14) ? 28 : 38);
                }
            } else {
                // Cheese buns (булочки із сиром)
                int col = x % 8;
                if (y >= 25 && col >= 1 && col <= 6) {
                    bool cheeseCenter = (col >= 3 && col <= 4 && y >= 26 && y <= 28);
                    setPx(pixels, x, y, cheeseCenter ? 242 : 208, cheeseCenter ? 236 : 154, cheeseCenter ? 196 : 82);
                }
            }
        }
    }
    uploadLayer(30);

    // Layer 31: WarmBulb (emissive warm incandescent bulb / frosted globe)
    for (int y = 0; y < TEX_SIZE; ++y) {
        for (int x = 0; x < TEX_SIZE; ++x) {
            float dx = (x - 15.5f) / 14.0f;
            float dy = (y - 15.5f) / 14.0f;
            float d = std::sqrt(dx * dx + dy * dy);
            float glow = std::clamp(1.15f - d * 0.42f, 0.62f, 1.0f);
            setPx(pixels, x, y,
                  static_cast<uint8_t>(255 * glow),
                  static_cast<uint8_t>(224 * glow),
                  static_cast<uint8_t>(142 * glow));
        }
    }
    uploadLayer(31);

    // Crisp pixel-art filtering (no blur!)
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);

    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    return true;
}

void TextureAtlas::bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texArray_);
}

} // namespace mega
