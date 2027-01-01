#include "render/HudRenderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace mega {

namespace {

constexpr uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8)  |
           static_cast<uint32_t>(r);
}

// Compact 3x5 pixel font for crisp retro HUD (ASCII 32..95)
struct Glyph3x5 { char ch; uint8_t rows[5]; };
constexpr Glyph3x5 FONT[] = {
    {' ', {0b000,0b000,0b000,0b000,0b000}},
    {'-', {0b000,0b000,0b111,0b000,0b000}},
    {'+', {0b000,0b010,0b111,0b010,0b000}},
    {'>', {0b100,0b010,0b001,0b010,0b100}},
    {'(', {0b010,0b100,0b100,0b100,0b010}},
    {')', {0b010,0b001,0b001,0b001,0b010}},
    {'%', {0b101,0b001,0b010,0b100,0b101}},
    {'.', {0b000,0b000,0b000,0b000,0b010}},
    {':', {0b000,0b010,0b000,0b010,0b000}},
    {'/', {0b001,0b001,0b010,0b100,0b100}},
    {'[', {0b110,0b100,0b100,0b100,0b110}},
    {']', {0b011,0b001,0b001,0b001,0b011}},
    {'0', {0b111,0b101,0b101,0b101,0b111}},
    {'1', {0b010,0b110,0b010,0b010,0b111}},
    {'2', {0b111,0b001,0b111,0b100,0b111}},
    {'3', {0b111,0b001,0b111,0b001,0b111}},
    {'4', {0b101,0b101,0b111,0b001,0b001}},
    {'5', {0b111,0b100,0b111,0b001,0b111}},
    {'6', {0b111,0b100,0b111,0b101,0b111}},
    {'7', {0b111,0b001,0b001,0b010,0b010}},
    {'8', {0b111,0b101,0b111,0b101,0b111}},
    {'9', {0b111,0b101,0b111,0b001,0b111}},
    {'A', {0b010,0b101,0b111,0b101,0b101}},
    {'B', {0b110,0b101,0b110,0b101,0b110}},
    {'C', {0b111,0b100,0b100,0b100,0b111}},
    {'D', {0b110,0b101,0b101,0b101,0b110}},
    {'E', {0b111,0b100,0b110,0b100,0b111}},
    {'F', {0b111,0b100,0b110,0b100,0b100}},
    {'G', {0b111,0b100,0b101,0b101,0b111}},
    {'H', {0b101,0b101,0b111,0b101,0b101}},
    {'I', {0b111,0b010,0b010,0b010,0b111}},
    {'J', {0b001,0b001,0b001,0b101,0b111}},
    {'K', {0b101,0b101,0b110,0b101,0b101}},
    {'L', {0b100,0b100,0b100,0b100,0b111}},
    {'M', {0b101,0b111,0b111,0b101,0b101}},
    {'N', {0b101,0b111,0b111,0b111,0b101}},
    {'O', {0b111,0b101,0b101,0b101,0b111}},
    {'P', {0b111,0b101,0b111,0b100,0b100}},
    {'Q', {0b111,0b101,0b101,0b111,0b001}},
    {'R', {0b111,0b101,0b110,0b101,0b101}},
    {'S', {0b111,0b100,0b111,0b001,0b111}},
    {'T', {0b111,0b010,0b010,0b010,0b010}},
    {'U', {0b101,0b101,0b101,0b101,0b111}},
    {'V', {0b101,0b101,0b101,0b101,0b010}},
    {'W', {0b101,0b101,0b111,0b111,0b101}},
    {'X', {0b101,0b101,0b010,0b101,0b101}},
    {'Y', {0b101,0b101,0b010,0b010,0b010}},
    {'Z', {0b111,0b001,0b010,0b100,0b111}},
};

const Glyph3x5* findGlyph(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    for (const auto& g : FONT) {
        if (g.ch == c) return &g;
    }
    return &FONT[0];
}

} // namespace

HudRenderer::~HudRenderer() {
    if (tex_[0] || tex_[1]) glDeleteTextures(2, tex_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (program_) glDeleteProgram(program_);
}

bool HudRenderer::init(int width, int height) {
    width_ = width;
    height_ = height;
    pixels_.assign(static_cast<size_t>(width_ * height_), 0);
    dirtyY0_ = height_;
    dirtyY1_ = -1;

    glGenTextures(2, tex_);
    for (int i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, tex_[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels_.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        prevDirtyY0_[i] = height_;
        prevDirtyY1_[i] = -1;
    }

    const float quad[] = {
        -1.0f, -1.0f, 0.0f, 1.0f,
         1.0f, -1.0f, 1.0f, 1.0f,
         1.0f,  1.0f, 1.0f, 0.0f,
        -1.0f, -1.0f, 0.0f, 1.0f,
         1.0f,  1.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f, 0.0f
    };

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);

    auto compileStage = [](GLenum type, const char* src) -> GLuint {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        return s;
    };
    const char* vs = R"(#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;
out vec2 vUV;
void main() { vUV = aUV; gl_Position = vec4(aPos, 0.0, 1.0); })";
    const char* fs = R"(#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uHud;
void main() {
    FragColor = texture(uHud, vUV);
})";

    GLuint v = compileStage(GL_VERTEX_SHADER, vs);
    GLuint f = compileStage(GL_FRAGMENT_SHADER, fs);
    program_ = glCreateProgram();
    glAttachShader(program_, v);
    glAttachShader(program_, f);
    glLinkProgram(program_);
    glDeleteShader(v);
    glDeleteShader(f);
    uHudLoc_ = glGetUniformLocation(program_, "uHud");
    return true;
}

void HudRenderer::clear() {
    if (dirtyY1_ >= dirtyY0_) {
        int y0 = std::clamp(dirtyY0_, 0, height_ - 1);
        int y1 = std::clamp(dirtyY1_, 0, height_ - 1);
        std::memset(pixels_.data() + static_cast<size_t>(y0 * width_), 0,
                    static_cast<size_t>((y1 - y0 + 1) * width_) * sizeof(uint32_t));
    }
    dirtyY0_ = height_;
    dirtyY1_ = -1;
}

void HudRenderer::putPixel(int x, int y, uint32_t col) {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
    if (y < dirtyY0_) dirtyY0_ = y;
    if (y > dirtyY1_) dirtyY1_ = y;
    pixels_[static_cast<size_t>(y * width_ + x)] = col;
}

void HudRenderer::fillRect(int x, int y, int w, int h, uint32_t col) {
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(width_, x + w);
    int y1 = std::min(height_, y + h);
    if (x0 >= x1 || y0 >= y1) return;
    if (y0 < dirtyY0_) dirtyY0_ = y0;
    if ((y1 - 1) > dirtyY1_) dirtyY1_ = y1 - 1;
    for (int py = y0; py < y1; ++py) {
        uint32_t* row = pixels_.data() + static_cast<size_t>(py * width_);
        std::fill(row + x0, row + x1, col);
    }
}

void HudRenderer::drawLine(int x0, int y0, int x1, int y1, uint32_t col, int thickness) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int r = thickness / 2;
    while (true) {
        fillRect(x0 - r, y0 - r, thickness, thickness, col);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void HudRenderer::drawChar(int x, int y, char c, uint32_t col, int scale) {
    const Glyph3x5* g = findGlyph(c);
    for (int r = 0; r < 5; ++r) {
        for (int colBit = 0; colBit < 3; ++colBit) {
            if (g->rows[r] & (1 << (2 - colBit))) {
                fillRect(x + colBit * scale, y + r * scale, scale, scale, col);
            }
        }
    }
}

void HudRenderer::drawText(int x, int y, const char* text, uint32_t col, int scale) {
    int cx = x;
    for (const char* p = text; *p; ++p) {
        drawChar(cx, y, *p, col, scale);
        cx += 4 * scale;
    }
}

void HudRenderer::drawBar(int x, int y, int w, int h, float pct, uint32_t fillCol) {
    fillRect(x, y, w, h, rgba(16, 20, 26, 210));
    int fw = static_cast<int>(std::clamp(pct, 0.0f, 1.0f) * (w - 2));
    if (fw > 0) {
        fillRect(x + 1, y + 1, fw, h - 2, fillCol);
    }
}

void HudRenderer::drawMinimap(const GameWorld& gw) {
    const int mapW = 72;
    const int mapH = 72;
    const int ox = width_ - mapW - 6;
    const int oy = 6;

    fillRect(ox - 1, oy - 1, mapW + 2, mapH + 2, rgba(20, 26, 32, 210));

    int px = static_cast<int>(std::floor(gw.player.position.x));
    int py = static_cast<int>(std::floor(gw.player.position.y + 0.5f));
    int pz = static_cast<int>(std::floor(gw.player.position.z));

    int half = mapW / 2;
    for (int dy = 0; dy < mapH; ++dy) {
        for (int dx = 0; dx < mapW; ++dx) {
            int wx = px + (dx - half);
            int wz = pz + (dy - half);
            bool wall = gw.map.world.getCell(wx, py + 1, wz).isOpaque();
            bool floor = gw.map.world.getCell(wx, py - 1, wz).isSolid();
            if (wall) {
                putPixel(ox + dx, oy + dy, rgba(85, 100, 115, 230));
            } else if (floor) {
                putPixel(ox + dx, oy + dy, rgba(28, 34, 42, 210));
            }
        }
    }

    // Enemies
    for (const auto& e : gw.enemies) {
        if (!e.alive) continue;
        int ex = static_cast<int>(std::floor(e.pos.x)) - px + half;
        int ez = static_cast<int>(std::floor(e.pos.z)) - pz + half;
        if (ex >= 0 && ex < mapW && ez >= 0 && ez < mapH) {
            fillRect(ox + ex - 1, oy + ez - 1, 2, 2, rgba(255, 65, 65, 255));
        }
    }

    // Exit Beacon
    int bx = static_cast<int>(std::floor(gw.map.exitPos.x)) - px + half;
    int bz = static_cast<int>(std::floor(gw.map.exitPos.z)) - pz + half;
    bx = std::clamp(bx, 1, mapW - 2);
    bz = std::clamp(bz, 1, mapH - 2);
    fillRect(ox + bx - 1, oy + bz - 1, 3, 3, rgba(60, 255, 235, 255));

    // Player center dot
    fillRect(ox + half - 1, oy + half - 1, 2, 2, rgba(255, 240, 80, 255));
}

void HudRenderer::render(const GameWorld& gw) {
    clear();

    // Damage vignette border
    if (gw.damageFlash > 0.01f) {
        uint8_t a = static_cast<uint8_t>(std::min(180.0f, gw.damageFlash * 220.0f));
        uint32_t red = rgba(210, 25, 25, a);
        fillRect(0, 0, width_, 8, red);
        fillRect(0, height_ - 8, width_, 8, red);
        fillRect(0, 0, 8, height_, red);
        fillRect(width_ - 8, 0, 8, height_, red);
    }

    // Center crosshair / Amnesia-style interaction reticle & diegetic 3D backpack prompts
    int cx = width_ / 2;
    int cy = height_ / 2;
    if (gw.lockpick.active) {
        drawLockpickMinigame(gw);
    } else if (gw.mossMinigame.active) {
        drawMossMinigame(gw);
    } else if (gw.draggingItem) {
        Int3 sz = gw.dragItemOrient.applyToSize(itemBaseGridSize(gw.dragItemType));
        char dbuf[96];
        std::snprintf(dbuf, sizeof(dbuf), "DRAG %s %dX%dX%d  [LMB] PLACE  [R/T/Y] ROTATE  [RMB] CANCEL",
                      itemDisplayName(gw.dragItemType), sz.x, sz.y, sz.z);
        int dw = static_cast<int>(std::strlen(dbuf)) * 8;
        fillRect(cx - dw / 2 - 10, 44, dw + 20, 24, rgba(12, 20, 28, 220));
        drawText(cx - dw / 2, 51, dbuf, rgba(140, 235, 255, 245), 2);
    } else if (gw.hasHeldItem && gw.heldPlaceMode) {
        Int3 sz = gw.heldItemOrient.applyToSize(itemBaseGridSize(gw.heldItemType));
        char pbuf[112];
        std::snprintf(pbuf, sizeof(pbuf), "PLACE %s %dX%dX%d  [LMB] CONFIRM  [R/T/Y] ROTATE  [RMB] CANCEL",
                      itemDisplayName(gw.heldItemType), sz.x, sz.y, sz.z);
        int pw = static_cast<int>(std::strlen(pbuf)) * 8;
        fillRect(cx - pw / 2 - 10, 44, pw + 20, 24, rgba(12, 22, 26, 220));
        drawText(cx - pw / 2, 51, pbuf, rgba(140, 245, 220, 245), 2);
        fillRect(cx - 2, cy - 2, 5, 5, rgba(120, 240, 220, 195));
    } else if (gw.hoveredBackpackItemId >= 0) {
        const PackedItem* pi = gw.backpack.findById(gw.hoveredBackpackItemId);
        if (pi) {
            Int3 sz = pi->size();
            char bbuf[96];
            if (gw.hoveredBackpackBlocked) {
                std::snprintf(bbuf, sizeof(bbuf), "%s %dX%dX%d - BLOCKED ABOVE",
                              itemDisplayName(pi->type), sz.x, sz.y, sz.z);
                int bw = static_cast<int>(std::strlen(bbuf)) * 8;
                fillRect(cx - bw / 2 - 8, cy + 16, bw + 16, 22, rgba(35, 12, 12, 225));
                drawText(cx - bw / 2, cy + 22, bbuf, rgba(255, 105, 95, 245), 2);
            } else {
                std::snprintf(bbuf, sizeof(bbuf), "%s %dX%dX%d  [LMB] HAND  [RMB] DRAG",
                              itemDisplayName(pi->type), sz.x, sz.y, sz.z);
                int bw = static_cast<int>(std::strlen(bbuf)) * 8;
                fillRect(cx - bw / 2 - 8, cy + 16, bw + 16, 22, rgba(12, 20, 28, 220));
                drawText(cx - bw / 2, cy + 22, bbuf, rgba(185, 235, 255, 245), 2);
            }
        }
    } else if (gw.grabbedDoorIdx >= 0) {
        fillRect(cx - 5, cy - 5, 10, 10, rgba(130, 215, 255, 190));
        drawText(cx - 56, cy + 16, "DRAG MOUSE", rgba(160, 225, 255, 230), 2);
    } else if (gw.hoveredDoorIdx >= 0) {
        const auto& hd = gw.doors[gw.hoveredDoorIdx];
        if (hd.locked) {
            if (gw.inventory.lockpicks > 0) {
                fillRect(cx - 4, cy - 4, 8, 8, rgba(255, 175, 85, 210));
                char pbuf[64];
                std::snprintf(pbuf, sizeof(pbuf), "[LMB] PICK LOCK [X%d]", gw.inventory.lockpicks);
                drawText(cx - 88, cy + 16, pbuf, rgba(255, 200, 120, 240), 2);
            } else {
                fillRect(cx - 4, cy - 4, 8, 8, rgba(235, 75, 65, 220));
                drawText(cx - 88, cy + 16, "LOCKED - NEED LOCKPICK", rgba(245, 105, 95, 240), 2);
            }
        } else {
            fillRect(cx - 4, cy - 4, 8, 8, rgba(160, 225, 255, 170));
            const char* label = hd.isHatch ? "[LMB DRAG / F] HATCH"
                              : (hd.isCabinet ? "[LMB DRAG] CABINET" : "[LMB DRAG] DOOR");
            int lw = static_cast<int>(std::strlen(label)) * 4;
            drawText(cx - lw, cy + 16, label, rgba(210, 230, 245, 230), 2);
        }
    } else if (gw.hoveredItemIdx >= 0) {
        fillRect(cx - 4, cy - 4, 8, 8, rgba(255, 230, 120, 190));
        ItemType itT = gw.worldItems[gw.hoveredItemIdx].type;
        Int3 bsz = itemBaseGridSize(itT);
        char ibuf[96];
        std::snprintf(ibuf, sizeof(ibuf), "[LMB] %s %dX%dX%d  [RMB] DRAG", itemDisplayName(itT), bsz.x, bsz.y, bsz.z);
        int iw = static_cast<int>(std::strlen(ibuf)) * 4;
        drawText(cx - iw, cy + 16, ibuf, rgba(255, 235, 150, 235), 2);
    } else if (gw.hoveredCreatureIdx >= 0 && gw.hoveredCreatureIdx < static_cast<int>(gw.creatures.size())) {
        if (gw.creatures[gw.hoveredCreatureIdx].state == RatState::Dead) {
            fillRect(cx - 4, cy - 4, 8, 8, rgba(245, 165, 125, 220));
            const char* rPrompt = (gw.hasHeldItem && gw.heldItemType == ItemType::Knife)
                                      ? "[LMB] BUTCHER RAT (3X MEAT)   [F] PACK ON BACK"
                                      : "[LMB / F] STRAP RAT TO BACKPACK";
            int rw = static_cast<int>(std::strlen(rPrompt)) * 4;
            drawText(cx - rw, cy + 16, rPrompt, rgba(255, 205, 165, 245), 2);
        } else {
            fillRect(cx - 3, cy - 3, 6, 6, rgba(220, 210, 175, 190));
            drawText(cx - 60, cy + 16, "HORNED RAT", rgba(235, 225, 195, 225), 2);
        }
    } else if (gw.hoveredStagIdx >= 0 && gw.hoveredStagIdx < static_cast<int>(gw.saberStags.size())) {
        if (gw.saberStags[gw.hoveredStagIdx].state == StagState::Dead) {
            fillRect(cx - 4, cy - 4, 8, 8, rgba(245, 145, 115, 225));
            const char* sPrompt = (gw.hasHeldItem && gw.heldItemType == ItemType::Knife)
                                      ? "[LMB] BUTCHER SABER STAG (6X MEAT)"
                                      : "SABER STAG CARCASS - NEED KNIFE";
            int sw = static_cast<int>(std::strlen(sPrompt)) * 4;
            drawText(cx - sw, cy + 16, sPrompt, rgba(255, 195, 155, 245), 2);
        } else {
            fillRect(cx - 3, cy - 3, 6, 6, rgba(240, 120, 100, 215));
            drawText(cx - 64, cy + 16, "SABER STAG", rgba(255, 165, 140, 235), 2);
        }
    } else if (gw.hoveredValveIdx >= 0 && gw.hoveredValveIdx < static_cast<int>(gw.pipeHazards.size())) {
        const auto& hz = gw.pipeHazards[gw.hoveredValveIdx];
        fillRect(cx - 4, cy - 4, 8, 8, hz.active ? rgba(255, 195, 85, 225) : rgba(120, 220, 145, 225));
        const char* vPrompt = nullptr;
        if (hz.isMasterValve) {
            if (hz.kind == PipeHazardKind::GasLeak)
                vPrompt = hz.active ? "[LMB / F] SHUT OFF BOILER GAS MAIN" : "[LMB / F] OPEN BOILER GAS MAIN";
            else
                vPrompt = hz.active ? "[LMB / F] SHUT OFF BOILER STEAM MAIN" : "[LMB / F] OPEN BOILER STEAM MAIN";
        } else {
            vPrompt = hz.active ? "[LMB / F] CLOSE BRANCH VALVE" : "[LMB / F] OPEN BRANCH VALVE";
        }
        int vw = static_cast<int>(std::strlen(vPrompt)) * 4;
        drawText(cx - vw, cy + 16, vPrompt, hz.active ? rgba(255, 215, 125, 245) : rgba(155, 240, 175, 245), 2);
    } else if (gw.hoveredMossIdx >= 0) {
        if (gw.playerHasKnifeForMoss()) {
            fillRect(cx - 4, cy - 4, 8, 8, rgba(130, 235, 110, 215));
            const char* mPrompt = "[LMB / F] SCRAPE MOSS (KNIFE)";
            int mw = static_cast<int>(std::strlen(mPrompt)) * 4;
            drawText(cx - mw, cy + 16, mPrompt, rgba(165, 245, 140, 245), 2);
        } else {
            fillRect(cx - 4, cy - 4, 8, 8, rgba(225, 130, 90, 215));
            const char* mPrompt = "SEWER MOSS - NEED KNIFE";
            int mw = static_cast<int>(std::strlen(mPrompt)) * 4;
            drawText(cx - mw, cy + 16, mPrompt, rgba(245, 150, 115, 240), 2);
        }
    } else if (gw.hoveredGroundedBackpack) {
        fillRect(cx - 4, cy - 4, 8, 8, rgba(145, 225, 175, 210));
        drawText(cx - 104, cy + 16, "[B] PICK UP BACKPACK  [LMB] PACK", rgba(165, 235, 190, 240), 2);
    } else if (!gw.isCameraPausedForInventory()) {
        fillRect(cx - 1, cy - 1, 3, 3, rgba(200, 220, 240, 140));
    }

    // Diegetic 3D Backpack controls header when held in hands
    if (gw.backpackMode == BackpackMode::InHands && !gw.draggingItem) {
        const char* bpHint = "PACK 6X8X4 + REAR 2X30X6  [HOLD RMB] SPIN  [LMB] HAND  [RMB] DRAG  [B] DROP";
        int bw = static_cast<int>(std::strlen(bpHint)) * 8;
        fillRect(cx - bw / 2 - 10, 44, bw + 20, 24, rgba(12, 18, 26, 215));
        drawText(cx - bw / 2, 51, bpHint, rgba(180, 225, 250, 240), 2);
    }

    // Immersive Surface Crafting popup when compatible items are arranged near each other on a 3D grid!
    if (!gw.availableCrafts.empty() && !gw.lockpick.active && gw.backpackMode != BackpackMode::InHands) {
        int maxLen = 22;
        for (const auto& c : gw.availableCrafts) {
            maxLen = std::max(maxLen, static_cast<int>(c.label.size()));
        }
        int cw = maxLen * 8 + 24;
        int ch = 26 + static_cast<int>(gw.availableCrafts.size()) * 20 + 8;
        int cbx = cx - cw / 2;
        int cby = cy + 46;
        fillRect(cbx, cby, cw, ch, rgba(12, 22, 26, 225));
        fillRect(cbx, cby, cw, 2, rgba(95, 225, 195, 240));
        fillRect(cbx, cby + ch - 2, cw, 2, rgba(95, 225, 195, 240));
        drawText(cbx + 12, cby + 8, "SURFACE CRAFTING", rgba(115, 245, 210, 245), 2);
        for (size_t i = 0; i < gw.availableCrafts.size(); ++i) {
            drawText(cbx + 12, cby + 28 + static_cast<int>(i) * 20,
                     gw.availableCrafts[i].label.c_str(), rgba(245, 235, 165, 245), 2);
        }
    }

    // Bottom-right hand item indicator & backpack count summary
    {
        char hbuf[128];
        if (gw.hasHeldItem) {
            Int3 sz = gw.heldItemOrient.applyToSize(itemBaseGridSize(gw.heldItemType));
            if (isMeleeWeapon(gw.heldItemType)) {
                if ((gw.heldItemType == ItemType::Broom || gw.heldItemType == ItemType::Mop) && gw.heldItemDurability > 0) {
                    std::snprintf(hbuf, sizeof(hbuf), "HAND: %s (HITS:%d)  [LMB] STRIKE  [RMB] PLACE",
                                  itemDisplayName(gw.heldItemType), gw.heldItemDurability);
                } else {
                    std::snprintf(hbuf, sizeof(hbuf), "HAND: %s  [LMB] STRIKE  [RMB] PLACE",
                                  itemDisplayName(gw.heldItemType));
                }
            } else if (gw.heldItemType == ItemType::Water) {
                int pct = std::clamp(static_cast<int>(std::round(gw.consumeRemaining * 100.0f)), 0, 100);
                std::snprintf(hbuf, sizeof(hbuf), "HAND: WATER (%d%%)  [HOLD LMB] DRINK  [RMB] PLACE", pct);
            } else if (gw.heldItemType == ItemType::Food) {
                int pct = std::clamp(static_cast<int>(std::round(gw.consumeRemaining * 100.0f)), 0, 100);
                std::snprintf(hbuf, sizeof(hbuf), "HAND: FOOD BAR (%d%%)  [HOLD LMB] EAT  [RMB] PLACE", pct);
            } else if (gw.heldItemType == ItemType::Battery) {
                std::snprintf(hbuf, sizeof(hbuf), "HAND: BATTERY  [LMB] RECHARGE  [RMB] PLACE");
            } else if (gw.heldItemType == ItemType::Flashlight) {
                std::snprintf(hbuf, sizeof(hbuf), "HAND: FLASHLIGHT  [L] TOGGLE  [RMB] PLACE");
            } else {
                std::snprintf(hbuf, sizeof(hbuf), "HAND: %s %dX%dX%d  [RMB] PLACE",
                              itemDisplayName(gw.heldItemType), sz.x, sz.y, sz.z);
            }
            int hw = static_cast<int>(std::strlen(hbuf)) * 8;
            fillRect(width_ - hw - 26, height_ - 36, hw + 18, 24, rgba(12, 18, 24, 210));
            drawText(width_ - hw - 18, height_ - 29, hbuf, rgba(255, 225, 140, 240), 2);
        } else {
            const char* modeStr = (gw.backpackMode == BackpackMode::OnGround) ? "GROUND" :
                                  (gw.backpackMode == BackpackMode::InHands) ? "HANDS" : "BACK";
            std::snprintf(hbuf, sizeof(hbuf), "PACK:%s  ITEMS:%d  PICKS:%d  [TAB] OPEN  [B] DROP",
                          modeStr, static_cast<int>(gw.backpack.items.size()), gw.inventory.lockpicks);
            int hw = static_cast<int>(std::strlen(hbuf)) * 8;
            fillRect(width_ - hw - 26, height_ - 36, hw + 18, 24, rgba(12, 16, 22, 185));
            drawText(width_ - hw - 18, height_ - 29, hbuf, rgba(175, 210, 230, 230), 2);
        }
    }

    if (gw.hudNoticeTimer > 0.0f && !gw.hudNoticeText.empty()) {
        int textW = static_cast<int>(gw.hudNoticeText.size()) * 8;
        int nx = cx - textW / 2;
        int ny = cy - 165;
        fillRect(nx - 10, ny - 6, textW + 20, 22, rgba(24, 14, 14, 215));
        drawText(nx, ny, gw.hudNoticeText.c_str(), rgba(255, 145, 110, 245), 2);
    }

    // Bottom-left survival bars (HP, Hunger, Thirst, Energy, Battery + dynamic O2 when in gas)
    bool showO2 = (gw.playerInGasCloud || gw.oxygen < 99.5f);
    int bx = 18;
    int by = height_ - (showO2 ? 136 : 116);
    fillRect(bx - 8, by - 8, 218, showO2 ? 128 : 108, rgba(10, 14, 18, 175));

    drawText(bx, by + 2,  "HP",  rgba(220, 225, 235, 230), 2);
    drawBar(bx + 68, by, 130, 12, gw.health / std::max(1.0f, gw.settings.maxHealth), rgba(205, 55, 55, 230));

    drawText(bx, by + 20, "FOOD", rgba(220, 190, 130, 230), 2);
    drawBar(bx + 68, by + 18, 130, 12, gw.hunger / std::max(1.0f, gw.settings.maxHunger), rgba(210, 145, 55, 230));

    drawText(bx, by + 38, "H2O",  rgba(120, 200, 245, 230), 2);
    drawBar(bx + 68, by + 36, 130, 12, gw.thirst / std::max(1.0f, gw.settings.maxThirst), rgba(65, 165, 230, 230));

    drawText(bx, by + 56, "NRG",  rgba(165, 230, 145, 230), 2);
    drawBar(bx + 68, by + 54, 130, 12, gw.energy / std::max(1.0f, gw.settings.maxEnergy), rgba(110, 205, 95, 230));

    if (gw.inventory.hasFlashlight) {
        drawText(bx, by + 76, "LAMP", rgba(240, 235, 145, 230), 2);
        drawBar(bx + 68, by + 74, 130, 12, gw.inventory.flashlightBattery / std::max(1.0f, gw.settings.maxBattery),
                gw.flashlightOn ? rgba(180, 235, 255, 240) : rgba(110, 135, 155, 210));
    } else {
        drawText(bx, by + 76, "NO FLASHLIGHT", rgba(140, 150, 165, 200), 2);
    }

    if (showO2) {
        drawText(bx, by + 96, "O2", rgba(175, 235, 140, 240), 2);
        drawBar(bx + 68, by + 94, 130, 12, gw.oxygen / 100.0f,
                gw.playerInGasCloud ? rgba(175, 215, 75, 240) : rgba(135, 220, 245, 230));
    }
    if (gw.playerInSteamMaskZone) {
        fillRect(bx - 8, by - 32, 160, 20, rgba(16, 28, 34, 185));
        drawText(bx, by - 28, "STEAM: SOUND MASKED", rgba(165, 225, 235, 235), 2);
    }

    // (Flat 2D inventory replaced by Diegetic 3D Backpack rendered directly in 3D space!)
    (void)0;

    if (gw.showMinimap) {
        drawMinimap(gw);
        const char* bName = gw.currentBiomeName();
        int bw = static_cast<int>(std::strlen(bName)) * 4;
        int bxPos = std::max(8, width_ - bw - 8);
        fillRect(bxPos - 4, 82, bw + 8, 12, rgba(12, 18, 24, 185));
        uint32_t bCol = (gw.currentBiome() == BiomeType::CorrosionSewers)
                            ? rgba(160, 235, 120, 235)
                            : rgba(165, 210, 240, 225);
        drawText(bxPos, 85, bName, bCol, 1);
    }

    if (gw.player.onLadder && !gw.lockpick.active) {
        const char* lHint = "LADDER  [W/S OR SPACE/CTRL] CLIMB";
        int lw = static_cast<int>(std::strlen(lHint)) * 8;
        fillRect(cx - lw / 2 - 10, height_ - 72, lw + 20, 22, rgba(12, 20, 22, 210));
        drawText(cx - lw / 2, height_ - 66, lHint, rgba(160, 235, 185, 240), 2);
    }

    // Top-left God Mode status banner
    if (gw.godMode || gw.godNoclip || gw.godInvisible || gw.godSpeedMult > 1.01f || gw.godTimeScale > 1.01f) {
        char gbuf[128];
        std::snprintf(gbuf, sizeof(gbuf), "GOD:%s  NOCLIP:%s  INVIS:%s  SPD:X%d  TIME:X%d",
                      gw.godMode ? "ON" : "OFF",
                      gw.godNoclip ? "ON" : "OFF",
                      gw.godInvisible ? "ON" : "OFF",
                      static_cast<int>(std::round(gw.godSpeedMult)),
                      static_cast<int>(std::round(gw.godTimeScale)));
        int gwPx = static_cast<int>(std::strlen(gbuf)) * 8;
        fillRect(10, 10, gwPx + 16, 24, rgba(16, 24, 34, 210));
        fillRect(10, 10, gwPx + 16, 2, rgba(95, 225, 180, 235));
        drawText(18, 17, gbuf, rgba(120, 245, 195, 245), 2);
    }

    if (gw.player.crouched && !gw.lockpick.active && !gw.settingsMenuOpen) {
        fillRect(bx - 8, by - 32, 92, 20, rgba(14, 22, 28, 195));
        drawText(bx + 2, by - 26, "CROUCH", rgba(155, 220, 245, 235), 2);
    }

    // Bottom-center accessible weapon hotkeys bar (only shows weapons accessible in hand/backpack!)
    if (!gw.lockpick.active && !gw.settingsMenuOpen && gw.backpackMode != BackpackMode::InHands) {
        auto wSlots = gw.getAccessibleWeaponSlots();
        if (!wSlots.empty()) {
            char wbuf[160];
            wbuf[0] = '\0';
            for (size_t i = 0; i < wSlots.size() && i < 5; ++i) {
                char part[32];
                bool active = (gw.hasHeldItem && gw.heldItemType == wSlots[i]);
                std::snprintf(part, sizeof(part), "%s[%zu] %s%s",
                              (i > 0 ? "  " : ""), i + 1, itemDisplayName(wSlots[i]),
                              active ? "*" : "");
                std::strncat(wbuf, part, sizeof(wbuf) - std::strlen(wbuf) - 1);
            }
            int ww = static_cast<int>(std::strlen(wbuf)) * 8;
            fillRect(cx - ww / 2 - 10, height_ - 36, ww + 20, 24, rgba(12, 18, 24, 195));
            drawText(cx - ww / 2, height_ - 29, wbuf, rgba(220, 235, 200, 235), 2);
        }
    }

    if (gw.settingsMenuOpen) {
        drawSettingsMenu(gw);
    }

    if (gw.gameOver) {
        fillRect(cx - 150, cy - 42, 300, 84, rgba(20, 8, 8, 235));
        drawText(cx - 88, cy - 22, "SIGNAL LOST", rgba(255, 70, 70), 2);
        drawText(cx - 128, cy + 8, "PRESS R TO RESTART", rgba(230, 230, 230), 2);
    }

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(program_);
    glActiveTexture(GL_TEXTURE0);
    int p = frameParity_;
    frameParity_ ^= 1;
    glBindTexture(GL_TEXTURE_2D, tex_[p]);

    int upY0 = std::min(dirtyY0_, prevDirtyY0_[p]);
    int upY1 = std::max(dirtyY1_, prevDirtyY1_[p]);
    if (upY1 >= upY0) {
        upY0 = std::clamp(upY0, 0, height_ - 1);
        upY1 = std::clamp(upY1, 0, height_ - 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, upY0, width_, upY1 - upY0 + 1,
                        GL_RGBA, GL_UNSIGNED_BYTE,
                        pixels_.data() + static_cast<size_t>(upY0 * width_));
    }
    prevDirtyY0_[p] = dirtyY0_;
    prevDirtyY1_[p] = dirtyY1_;
    glUniform1i(uHudLoc_, 0);

    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

void HudRenderer::drawLockpickMinigame(const GameWorld& gw) {
    const auto& lp = gw.lockpick;
    int cx = width_ / 2;
    int cy = height_ / 2;

    int bw = 460, bh = 264;
    int bx = cx - bw / 2;
    int by = cy - bh / 2;
    fillRect(bx, by, bw, bh, rgba(12, 16, 22, 232));
    fillRect(bx, by, bw, 2, rgba(105, 145, 180, 240));
    fillRect(bx, by + bh - 2, bw, 2, rgba(105, 145, 180, 240));
    char hdr[64];
    if (lp.snapped) {
        std::snprintf(hdr, sizeof(hdr), "PICK SNAPPED - REPLACING...");
    } else if (lp.breakChance <= 0.0001f) {
        std::snprintf(hdr, sizeof(hdr), "LOCKPICK  PICKS:%d  SAFE  [ESC]", gw.inventory.lockpicks);
    } else {
        std::snprintf(hdr, sizeof(hdr), "LOCKPICK  PICKS:%d  [ESC EXIT]", gw.inventory.lockpicks);
    }
    drawText(bx + 18, by + 12, hdr, lp.snapped ? rgba(255, 115, 95, 250) : rgba(185, 225, 250, 240), 2);

    int chLeft = bx + 95;
    int chW = 290;
    int chamberTop = by + 46;
    int chamberBot = by + 186; // chamberH = 140px
    int chamberH = chamberBot - chamberTop;
    int chTop = chamberBot;
    int chBot = chamberBot + 42; // Compact 42px keyway channel
    fillRect(chLeft, chTop, chW, chBot - chTop, rgba(24, 30, 38, 240));
    fillRect(chLeft, chTop, chW, 2, rgba(120, 135, 150, 240));
    fillRect(chLeft, chBot - 2, chW, 2, rgba(120, 135, 150, 240));

    int pinH = 22;
    int travelH = chamberH - pinH - 18; // 100px -> 20% = 20px!

    for (int i = 0; i < 3; ++i) {
        const auto& pin = lp.pins[i];
        int camX = chLeft + 34 + i * 92;
        int camW = 54;

        fillRect(camX, chamberTop, camW, chamberH, rgba(20, 25, 32, 240));
        fillRect(camX, chamberTop, 2, chamberH, rgba(110, 125, 140, 240));
        fillRect(camX + camW - 2, chamberTop, 2, chamberH, rgba(110, 125, 140, 240));
        fillRect(camX, chamberTop, camW, 2, rgba(110, 125, 140, 240));

        int targetY = chamberBot - pinH - static_cast<int>(pin.target * travelH);
        uint32_t targetCol = pin.pinned ? rgba(95, 245, 145, 240) : rgba(235, 195, 75, 200);
        fillRect(camX - 4, targetY, camW + 8, 2, targetCol);

        int pinY = chamberBot - pinH - static_cast<int>(pin.pos * travelH);
        uint32_t pinCol = pin.pinned
                              ? rgba(85, 225, 130, 255)
                              : (pin.brokenTimer > 0.0f ? rgba(235, 85, 75, 255) : rgba(165, 180, 195, 255));
        fillRect(camX + 8, pinY, camW - 16, pinH, pinCol);

        int sprTop = chamberTop + 4;
        int sprBot = pinY - 2;
        int coils = 6;
        uint32_t sprCol = (pin.brokenTimer > 0.0f) ? rgba(255, 110, 85, 255) : rgba(190, 205, 220, 240);

        if (pin.brokenTimer > 0.0f) {
            int midY = (sprTop + sprBot) / 2;
            int kinkX = static_cast<int>(pin.kinkDir * 14.0f);
            drawLine(camX + camW / 2, sprTop, camX + camW / 2 + kinkX, midY - 4, sprCol, 2);
            drawLine(camX + camW / 2 - kinkX / 2, midY + 4, camX + camW / 2, sprBot, sprCol, 2);
            fillRect(camX + 10, midY - 6, 6, 3, sprCol);
            fillRect(camX + camW - 16, midY + 5, 6, 3, sprCol);
        } else {
            int prevX = camX + camW / 2;
            int prevY = sprTop;
            for (int c = 1; c <= coils; ++c) {
                float frac = static_cast<float>(c) / static_cast<float>(coils);
                int waveOff = (c >= 1 && c <= 4) ? static_cast<int>(pin.coilWave[c - 1] * 26.0f) : 0;
                int ny = sprTop + static_cast<int>((sprBot - sprTop) * frac) + waveOff;
                ny = std::clamp(ny, sprTop, sprBot + 4);
                int nx = (c == coils) ? (camX + camW / 2)
                                      : (camX + camW / 2 + ((c % 2 == 1) ? 13 : -13));
                drawLine(prevX, prevY, nx, ny, sprCol, 2);
                prevX = nx;
                prevY = ny;
            }
        }
    }

    // Rigid L-shaped pick with tip = 20% of spring chamber height (28px of 140px)
    // When snapped: show fractured shaft + detached tip falling to the bottom of the keyway!
    constexpr int FIXED_TIP_LEN = 28;
    int handleX = bx + 22;
    uint32_t pickCol = rgba(220, 230, 240, 255);

    if (lp.snapped) {
        int stubX = chLeft + 34 + static_cast<int>((lp.snapFreezeX - 0.5f) * 92.0f) + 27;
        int stubY = chamberBot - static_cast<int>(lp.snapFreezeY * travelH) + FIXED_TIP_LEN;
        int breakX = stubX - 6;
        fillRect(handleX, stubY - 4, 42, 9, rgba(80, 95, 110, 255));
        drawLine(handleX + 42, stubY, breakX, stubY, pickCol, 3);
        // Jagged crack flash at break point
        drawLine(breakX, stubY - 4, breakX + 4, stubY + 3, rgba(255, 115, 85, 255), 2);

        // Detached broken L-tip falling down to the bottom of the keyway
        int tipX = chLeft + 34 + static_cast<int>((lp.brokenTipX - 0.5f) * 92.0f) + 27;
        int tipY = chamberBot - static_cast<int>(lp.brokenTipY * travelH);
        tipY = std::min(tipY, chBot - 6);
        int tipBotY = std::min(chBot - 4, tipY + static_cast<int>(std::cos(lp.brokenTipRot) * FIXED_TIP_LEN * 0.75f));
        int tipRotX = tipX + static_cast<int>(std::sin(lp.brokenTipRot) * 14.0f);
        drawLine(tipX - 5, tipBotY, tipRotX, tipBotY, rgba(235, 180, 165, 255), 3);
        drawLine(tipRotX, tipBotY, tipX, tipY, rgba(235, 180, 165, 255), 3);
    } else {
        int tipX = chLeft + 34 + static_cast<int>((lp.pickX - 0.5f) * 92.0f) + 27;
        int tipY = chamberBot - static_cast<int>(lp.pickY * travelH);
        int shaftY = tipY + FIXED_TIP_LEN;

        fillRect(handleX, shaftY - 4, 42, 9, rgba(80, 95, 110, 255));
        drawLine(handleX + 42, shaftY, tipX, shaftY, pickCol, 3);
        drawLine(tipX, shaftY, tipX, tipY, pickCol, 3);
    }
}

void HudRenderer::drawSettingsMenu(const GameWorld& gw) {
    // Semi-transparent dark backdrop over the 3D scene
    fillRect(0, 0, width_, height_, rgba(6, 10, 14, 175));

    const int px = 390, py = 145, pw = 500, ph = 472;
    fillRect(px, py, pw, ph, rgba(14, 20, 28, 240));
    fillRect(px, py, pw, 3, rgba(110, 215, 245, 245));
    fillRect(px, py + ph - 3, pw, 3, rgba(110, 215, 245, 245));
    fillRect(px, py, 3, ph, rgba(70, 140, 170, 220));
    fillRect(px + pw - 3, py, 3, ph, rgba(70, 140, 170, 220));

    drawText(px + 150, py + 22, "SETTINGS / PAUSE", rgba(165, 235, 255, 250), 3);
    drawText(px + 68, py + 52, "CLICK OR USE ARROWS/ENTER  -  ESC TO RESUME", rgba(145, 170, 190, 215), 2);

    auto drawRowBg = [&](int row) -> int {
        int ry = 215 + row * 52;
        bool sel = (gw.settingsSelectedRow == row);
        fillRect(px + 16, ry, pw - 32, 40, sel ? rgba(32, 52, 70, 235) : rgba(18, 26, 36, 215));
        if (sel) {
            fillRect(px + 16, ry, 4, 40, rgba(120, 235, 255, 250));
        }
        return ry;
    };

    // Row 0: Master Volume (0%..200%)
    {
        int ry = drawRowBg(0);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "VOLUME: %d%%", static_cast<int>(std::round(gw.settings.masterVolume * 100.0f)));
        drawText(px + 30, ry + 14, buf, rgba(225, 235, 245, 245), 2);
        float pct = std::clamp(gw.settings.masterVolume / 2.0f, 0.0f, 1.0f);
        drawBar(640, ry + 12, 215, 16, pct, rgba(95, 210, 245, 240));
    }

    // Row 1: Mouse Sensitivity (0.0004..0.0060)
    {
        int ry = drawRowBg(1);
        float mult = gw.settings.mouseSensitivity / cfg::MOUSE_SENS;
        char buf[32];
        std::snprintf(buf, sizeof(buf), "MOUSE SENS: %.1fX", mult);
        drawText(px + 30, ry + 14, buf, rgba(225, 235, 245, 245), 2);
        float pct = std::clamp((gw.settings.mouseSensitivity - 0.0004f) / (0.0060f - 0.0004f), 0.0f, 1.0f);
        drawBar(640, ry + 12, 215, 16, pct, rgba(145, 230, 155, 240));
    }

    // Row 2: Fullscreen toggle
    {
        int ry = drawRowBg(2);
        drawText(px + 30, ry + 14, "FULLSCREEN", rgba(225, 235, 245, 245), 2);
        const char* val = gw.settings.fullscreen ? "[ON]" : "[OFF]";
        uint32_t col = gw.settings.fullscreen ? rgba(125, 245, 160, 250) : rgba(210, 150, 130, 240);
        drawText(730, ry + 14, val, col, 2);
    }

    // Row 3: World Seed Mode (FIXED vs RANDOM)
    {
        int ry = drawRowBg(3);
        drawText(px + 30, ry + 14, "WORLD SEED", rgba(225, 235, 245, 245), 2);
        const char* val = gw.settings.useRandomSeed ? "[RANDOM]" : "[FIXED]";
        uint32_t col = gw.settings.useRandomSeed ? rgba(245, 215, 115, 250) : rgba(145, 220, 250, 250);
        drawText(710, ry + 14, val, col, 2);
    }

    // Row 4: Editable Fixed Seed (type 0-9 / Backspace / Left-Right)
    {
        int ry = drawRowBg(4);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "SEED: %llu", static_cast<unsigned long long>(gw.settings.fixedSeed));
        drawText(px + 30, ry + 14, buf, rgba(165, 225, 255, 250), 2);
        const char* hint = gw.settings.useRandomSeed ? "(RANDOM)" : "(EDIT 0-9)";
        drawText(700, ry + 14, hint, rgba(145, 175, 195, 210), 2);
    }

    // Row 5: Regenerate World
    {
        int ry = drawRowBg(5);
        drawText(px + 125, ry + 14, "NEW WORLD (APPLY SEED)", rgba(250, 225, 135, 245), 2);
    }

    // Row 6: Resume
    {
        int ry = drawRowBg(6);
        drawText(px + 185, ry + 14, "RESUME GAME", rgba(155, 240, 200, 250), 2);
    }

    // Controls quick reference footer
    drawText(px + 28, py + ph - 26, "Q/E PEEK  CTRL CROUCH  F INTERACT  L LIGHT  1-5 WEAPON", rgba(135, 160, 180, 215), 2);
}

void HudRenderer::drawMossMinigame(const GameWorld& gw) {
    const auto& mm = gw.mossMinigame;
    const int cx = width_ / 2;
    const int cy = height_ / 2;
    const int bw = 396;
    const int bh = 376;
    const int bx = cx - bw / 2;
    const int by = cy - bh / 2;

    // Damp dark sewer brick frame background
    fillRect(bx - 4, by - 4, bw + 8, bh + 8, rgba(10, 14, 12, 235));
    fillRect(bx, by, bw, bh, rgba(26, 32, 26, 245));
    // Subtle brick mortar lines on exposed wall canvas
    for (int ry = by + 44; ry < by + bh - 16; ry += 28) {
        fillRect(bx + 16, ry, bw - 32, 2, rgba(17, 21, 17, 235));
        int brickOff = ((ry / 28) % 2) * 32;
        for (int rx = bx + 24 + brickOff; rx < bx + bw - 20; rx += 64) {
            fillRect(rx, ry - 26, 2, 26, rgba(17, 21, 17, 235));
        }
    }

    bool isButcher = (mm.mode == ScrapeMode::ButcherRat || mm.mode == ScrapeMode::ButcherStag);
    const char* modeTitle = (mm.mode == ScrapeMode::ButcherStag)
                                ? "BUTCHER SABER STAG"
                                : (mm.mode == ScrapeMode::ButcherRat ? "BUTCHER RAT" : "SCRAPE MOSS");
    fillRect(bx, by, bw, 3, isButcher ? rgba(205, 85, 75, 240) : rgba(95, 185, 85, 240));
    fillRect(bx, by + bh - 3, bw, 3, isButcher ? rgba(205, 85, 75, 240) : rgba(95, 185, 85, 240));
    fillRect(bx, by, 3, bh, isButcher ? rgba(145, 60, 55, 220) : rgba(65, 125, 60, 220));
    fillRect(bx + bw - 3, by, 3, bh, isButcher ? rgba(145, 60, 55, 220) : rgba(65, 125, 60, 220));

    int pct = std::clamp(static_cast<int>(std::round(mm.progress() * 100.0f)), 0, 100);
    char hdr[80];
    std::snprintf(hdr, sizeof(hdr), "%s (%d%%)   [HOLD LMB + DRAG]   ESC EXIT",
                  modeTitle, pct);
    int hw = static_cast<int>(std::strlen(hdr)) * 4;
    drawText(cx - hw, by + 14, hdr, isButcher ? rgba(245, 175, 160, 245) : rgba(175, 240, 155, 245), 2);

    // 1. Render 44x44 irregular moss/hide patch (5x5 px per cell = 220x220 px) with crisp dark silhouette border!
    constexpr int CELL_PX = 5;
    constexpr int PATCH_W = MossMinigame::GRID_W * CELL_PX;
    constexpr int PATCH_H = MossMinigame::GRID_H * CELL_PX;
    const int patchX = cx - PATCH_W / 2;
    const int patchY = cy - PATCH_H / 2 - 6;

    const uint32_t mossCols[4] = {
        0,
        isButcher ? rgba(135, 58, 52, 255) : rgba(48, 108, 38, 255),
        isButcher ? rgba(168, 72, 62, 255) : rgba(64, 136, 48, 255),
        isButcher ? rgba(122, 108, 96, 255) : rgba(82, 162, 58, 255)
    };
    const uint32_t outlineCol = isButcher ? rgba(48, 18, 16, 255) : rgba(18, 42, 16, 255);

    for (int gy = 0; gy < MossMinigame::GRID_H; ++gy) {
        for (int gx = 0; gx < MossMinigame::GRID_W; ++gx) {
            uint8_t sh = mm.cells[static_cast<size_t>(gy * MossMinigame::GRID_W + gx)];
            if (sh == 0) continue;
            int px0 = patchX + gx * CELL_PX;
            int py0 = patchY + gy * CELL_PX;
            fillRect(px0, py0, CELL_PX, CELL_PX, mossCols[std::min<uint8_t>(sh, 3)]);

            // Crisp dark border along outer & freshly-scraped inner edges (matches sketch!)
            auto emptyAt = [&](int nx, int ny) {
                if (nx < 0 || nx >= MossMinigame::GRID_W || ny < 0 || ny >= MossMinigame::GRID_H) return true;
                return mm.cells[static_cast<size_t>(ny * MossMinigame::GRID_W + nx)] == 0;
            };
            if (emptyAt(gx - 1, gy)) fillRect(px0, py0, 2, CELL_PX, outlineCol);
            if (emptyAt(gx + 1, gy)) fillRect(px0 + CELL_PX - 2, py0, 2, CELL_PX, outlineCol);
            if (emptyAt(gx, gy - 1)) fillRect(px0, py0, CELL_PX, 2, outlineCol);
            if (emptyAt(gx, gy + 1)) fillRect(px0, py0 + CELL_PX - 2, CELL_PX, 2, outlineCol);
        }
    }

    // 2. Render falling scraped moss chunks & crumbs tumbling downward below the blade!
    for (const auto& ch : mm.chunks) {
        int fx = patchX + static_cast<int>(std::round(ch.x * PATCH_W));
        int fy = patchY + static_cast<int>(std::round(ch.y * PATCH_H));
        if (fx < bx + 8 || fx > bx + bw - 8 || fy < by + 34 || fy > by + bh - 8) continue;
        int sz = std::max(3, static_cast<int>(std::round(ch.size)));
        int hs = sz / 2;
        uint32_t fillC = mossCols[1 + (ch.shade % 3)];
        // Irregular chunky moss silhouette (offset sub-rects rotated by sin/cos)
        int ox = static_cast<int>(std::round(std::cos(ch.rot) * (hs * 0.45f)));
        int oy = static_cast<int>(std::round(std::sin(ch.rot) * (hs * 0.45f)));
        fillRect(fx - hs - 1, fy - hs - 1, sz + 2, sz + 2, outlineCol);
        fillRect(fx - hs + ox, fy - hs - oy, sz, sz, fillC);
        fillRect(fx - hs, fy - hs, sz - 1, sz - 1, fillC);
    }

    // 3. Render Model-Accurate Angled Knife (matches ItemType::Knife: dark handle + crossguard + tapered steel blade!)
    {
        float press = mm.scrapingHeld ? 2.0f : 0.0f;
        float kx = static_cast<float>(patchX) + mm.knifeX * PATCH_W - press;
        float ky = static_cast<float>(patchY) + mm.knifeY * PATCH_H - press;

        // Unit vector along blade from crossguard toward tip (~32 deg left of vertical, identical to sketch!)
        const float ux = -0.515f;
        const float uy = -0.857f;
        // Perpendicular vector pointing up-right (spine direction)
        const float nx = 0.857f;
        const float ny = -0.515f;

        auto toScreen = [&](float sAlong, float nPerp, int& outX, int& outY) {
            outX = static_cast<int>(std::round(kx + ux * sAlong + nx * nPerp));
            outY = static_cast<int>(std::round(ky + uy * sAlong + ny * nPerp));
        };

        const uint32_t darkRim   = rgba(24, 28, 32, 255);
        const uint32_t bladeEdge = rgba(226, 236, 248, 255);
        const uint32_t bladeFlat = rgba(168, 180, 196, 255);
        const uint32_t guardCol  = rgba(132, 142, 155, 255);
        const uint32_t gripCol   = rgba(70, 64, 58, 255);
        const uint32_t rivetCol  = rgba(185, 192, 200, 255);

        // Steel Blade: s in [-26 .. +28], curved cutting edge on -n side, straight spine on +n side, tapering to sharp tip!
        for (int si = -52; si <= 56; ++si) {
            float s = si * 0.5f;
            float t = (s + 26.0f) / 54.0f; // 0 at guard -> 1 at tip
            float spineN = 4.5f * (1.0f - t);
            float belly = std::sin(t * 3.14159f) * 3.2f;
            float edgeN = -(5.5f * (1.0f - t * 0.85f) + belly * (1.0f - t * 0.35f));
            for (int ni = static_cast<int>(std::floor((edgeN - 1.5f) * 2.0f));
                 ni <= static_cast<int>(std::ceil((spineN + 1.5f) * 2.0f)); ++ni) {
                float n = ni * 0.5f;
                int sx, sy;
                toScreen(s, n, sx, sy);
                bool isBorder = (n <= edgeN - 0.4f || n >= spineN + 0.4f || si >= 54);
                uint32_t col = isBorder ? darkRim : ((n < 0.0f) ? bladeEdge : bladeFlat);
                putPixel(sx, sy, col);
            }
        }

        // Crossguard / Bolster: s in [-30 .. -25], n in [-13 .. +13]
        for (int si = -60; si <= -50; ++si) {
            float s = si * 0.5f;
            for (int ni = -26; ni <= 26; ++ni) {
                float n = ni * 0.5f;
                int sx, sy;
                toScreen(s, n, sx, sy);
                bool rim = (si <= -59 || si >= -51 || ni <= -24 || ni >= 24);
                putPixel(sx, sy, rim ? darkRim : guardCol);
            }
        }

        // Tactical Handle: s in [-62 .. -30], n in [-5.5 .. +5.5] with two metallic rivets
        for (int si = -124; si <= -61; ++si) {
            float s = si * 0.5f;
            for (int ni = -11; ni <= 11; ++ni) {
                float n = ni * 0.5f;
                int sx, sy;
                toScreen(s, n, sx, sy);
                bool rim = (si <= -122 || ni <= -9 || ni >= 9);
                bool rivet = (std::abs(n) <= 1.6f && (std::abs(s + 39.0f) <= 1.6f || std::abs(s + 51.0f) <= 1.6f));
                putPixel(sx, sy, rim ? darkRim : (rivet ? rivetCol : gripCol));
            }
        }
    }
}

} // namespace mega
