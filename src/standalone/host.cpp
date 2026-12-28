#include "host.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../core/defaults.hpp"
#include "../core/hitbox.hpp"
#include "../core/i18n.hpp"
#include "../win/log.hpp"

namespace p4fm {
namespace {

using p4im::FrameKind;
using p4im::MeterView;
using p4im::MoveDisplayOptions;
using p4im::MoveSummary;
using p4im::win::Overlay;
using p4im::win::Log;

constexpr DWORD kTrack = 0xFF3F454A;
constexpr DWORD kMoveCyan = 0xFF52FFFA;
constexpr DWORD kIdle = 0xA3707074;
constexpr DWORD kBusy = 0xBE8296AA;
constexpr DWORD kText = 0xFFFFFFFF;
constexpr DWORD kInk = 0xEB0A0A0C;

DWORD kindColor(FrameKind k, const MeterStyle& style) {
    switch (k) {
        case FrameKind::Startup: return style.colors[static_cast<int>(MeterColorPart::Startup)];
        case FrameKind::Active: return style.colors[static_cast<int>(MeterColorPart::Active)];
        case FrameKind::Recovery: return style.colors[static_cast<int>(MeterColorPart::Recovery)];
        case FrameKind::Busy: return kBusy;
        case FrameKind::Hitstun: return style.colors[static_cast<int>(MeterColorPart::Hitstun)];
        case FrameKind::Blockstun: return style.colors[static_cast<int>(MeterColorPart::Blockstun)];
        case FrameKind::Move: return style.colors[static_cast<int>(MeterColorPart::Move)];
        case FrameKind::Idle: return kIdle;
    }
    return kIdle;
}

DWORD ramp(DWORD c, float f) {
    const DWORD a = c & 0xFF000000u;
    auto scale = [f](DWORD v) {
        const int x = static_cast<int>(static_cast<float>(v) * f);
        return static_cast<DWORD>(std::clamp(x, 0, 255));
    };
    const DWORD r = scale(c >> 16 & 0xFF);
    const DWORD g = scale(c >> 8 & 0xFF);
    const DWORD b = scale(c & 0xFF);
    return a | (r << 16) | (g << 8) | b;
}

void outlined(Overlay& o, const std::string& text, float x, float midY, float px, int radius, DWORD color) {
    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx)
            if (dx || dy) o.text(text, x + dx, midY + dy, px, true, kInk);
    o.text(text, x, midY, px, true, color);
}

const char* uiText(p4im::Lang lang, const char* zh, const char* en) {
    return lang == p4im::Lang::En ? en : zh;
}

int uiLangIndex(p4im::Lang lang) {
    return lang == p4im::Lang::En ? 1 : 0;
}

std::string label(int side, const std::optional<MoveSummary>& move, std::optional<int> advantageP1,
                  p4im::Lang lang) {
    int startup = 0, active = 0, recovery = 0;
    if (move) {
        startup = move->startup;
        active = move->active;
        recovery = move->recovery;
    }
    std::string adv = "--";
    if (advantageP1) adv = std::to_string(side == 0 ? *advantageP1 : -*advantageP1);
    if (lang == p4im::Lang::En) {
        return "Startup: " + std::to_string(startup) + ", Active: " + std::to_string(active) +
               ", Recovery: " + std::to_string(recovery) + ", Advantage: " + adv;
    }
    return "启动: " + std::to_string(startup) + ", 持续: " + std::to_string(active) +
           ", 恢复: " + std::to_string(recovery) + ", 帧差: " + adv;
}

void drawMeterView(Overlay& o, const MeterView& v, const std::optional<MoveSummary>& p1,
                   const std::optional<MoveSummary>& p2, std::optional<int> advantageP1,
                   int w, int h, float scale, const MeterStyle& style, p4im::Lang lang) {
    constexpr int N = MeterView::kCells;
    const float s = std::max(0.3f, scale);
    const float trackW = std::round(w * 0.8146f);
    const float x0 = std::round(w * 0.1219f);
    const float y1 = std::round(h * 0.7111f);
    const float y2 = std::round(h * 0.7370f) + std::max(2.f, std::round(6 * s));
    const int trackH = std::max(6, static_cast<int>(24 * s));
    const int cellH = std::max(4, static_cast<int>(20 * s));
    int pitch = std::max(5, static_cast<int>(13 * s));
    const int maxPitch = std::max(1, static_cast<int>(std::floor(trackW / N)));
    if (pitch > maxPitch) pitch = maxPitch;
    const int cellW = std::min(std::max(3, static_cast<int>(11 * s)), pitch);
    const int insetY = std::max(1, static_cast<int>(2 * s));
    const float padX = 5 * s, padY = 2 * s;

    const DWORD chrome = style.grid ? 0xFF000000u : kTrack;
    o.round(x0 - padX, y1 - padY, x0 + trackW + padX, y1 + trackH + padY, 3 * s, chrome);
    o.round(x0 - padX, y2 - padY, x0 + trackW + padX, y2 + trackH + padY, 3 * s, chrome);

    // Each coloured run gets a left-to-right brightness ramp centred on its
    // own colour. The factors are computed from the run's cell positions, so
    // the mean stays exactly 1.0 and a long run never marches toward black.
    constexpr float kRunGradient = 0.20f;
    float shade[2][N];
    for (int p = 0; p < 2; ++p)
        for (int i = 0; i < N; ++i) shade[p][i] = 1.f;
    if (style.gradient) {
        for (int p = 0; p < 2; ++p) {
            int i = 0;
            while (i < N) {
                const auto& first = v.cells[p][i];
                if (!first.used || first.kind == FrameKind::Idle) {
                    ++i;
                    continue;
                }
                int j = i + 1;
                while (j < N && v.cells[p][j].used && v.cells[p][j].kind == first.kind) ++j;
                const int len = j - i;
                for (int k = i; k < j; ++k) {
                    const float t = (static_cast<float>(k - i) + 0.5f) / static_cast<float>(len);
                    shade[p][k] = 1.f + kRunGradient * (1.f - 2.f * t);
                }
                i = j;
            }
        }
    }

    const float rowTop[2] = {y1, y2};
    for (int i = 0; i < N; ++i) {
        const float x = x0 + i * pitch;
        for (int p = 0; p < 2; ++p) {
            const auto& c = v.cells[p][i];
            DWORD color;
            if (style.grid) {
                // The old grid look fills every column, including empty and
                // free-tail cells, with a dark cell and a black-ish gap.
                const bool colored = c.used && c.kind != FrameKind::Idle;
                color = colored ? ramp(kindColor(c.kind, style), shade[p][i])
                                : style.colors[static_cast<int>(MeterColorPart::Empty)];
            } else {
                if (!c.used) continue;
                color = c.kind == FrameKind::Idle ? kindColor(c.kind, style)
                                                  : ramp(kindColor(c.kind, style), shade[p][i]);
            }
            o.fill(x, rowTop[p] + insetY, x + cellW, rowTop[p] + insetY + cellH, color);
            if (pitch > cellW)
                o.fill(x + cellW, rowTop[p] + insetY, x + pitch, rowTop[p] + insetY + cellH, ramp(color, 0.42f));
        }
    }

    const float numPx = 16 * s;
    for (int p = 0; p < 2; ++p) {
        for (int i = 0; i < N; ++i) {
            const auto& c = v.cells[p][i];
            if (c.count < 2 || c.kind == FrameKind::Idle || c.kind == FrameKind::Move) continue;
            const std::string n = std::to_string(c.count);
            const float tw = o.measure(n, numPx, true);
            const float x = std::round(x0 + i * pitch + (cellW - tw) / 2);
            outlined(o, n, x, rowTop[p] + trackH / 2, numPx, 1, kText);
        }
    }

    const float labelPx = 19 * s;
    outlined(o, label(0, p1, advantageP1, lang), x0, y1 - 14.5f * s, labelPx, 2, kText);
    outlined(o, label(1, p2, advantageP1, lang), x0, y2 + trackH + 8 * s, labelPx, 2, kText);
}

struct MenuBox {
    float x = 0.f, y = 0.f;
    float w = 0.f, h = 0.f;
    float scale = 1.f;
};

constexpr int kMenuPageHome = 0;
constexpr int kMenuPageMovement = 1;
constexpr int kMenuPageDisplay = 2;
constexpr int kMenuPagePicker = 3;
constexpr int kMenuPageLanguage = 4;
constexpr int kMenuHomeRows = 3;       // Movement + display + language categories.
constexpr int kMenuMovementRows = 9;   // Back + eight movement-action switches.
constexpr int kMenuDisplayRows = 10;   // Back + grid + gradient + seven colour rows.
constexpr int kMenuLanguageRows = 3;   // Back + English + Simplified Chinese.
constexpr int kMenuMainRows = 10;      // Shared main-menu panel height.
constexpr float kMenuWidthUnits = 500.f;
constexpr float kMenuPickerWidthUnits = 560.f;
constexpr float kMenuPadTopUnits = 12.f;
constexpr float kMenuPadBottomUnits = 12.f;
constexpr float kMenuRowHeightUnits = 34.f;
constexpr float kMenuHeightUnits =
    kMenuPadTopUnits + kMenuMainRows * kMenuRowHeightUnits + kMenuPadBottomUnits;
constexpr float kMenuPickerHeightUnits = 360.f;
const char* const kHomeLabels[2][kMenuHomeRows] = {
    {"移动", "显示", "语言"},
    {"Movement", "Display", "Language"}};
const char* const kMenuMoveLabels[2][8] = {
    {"冲刺", "后撤步", "跳跃", "二段跳", "空中冲刺", "AC/前冲刺", "前走", "后退"},
    {"Dash", "Backstep", "Jump", "Double Jump", "Air Dash", "AC/Fwd Dash", "Walk Fwd",
     "Walk Back"}};
const char* const kColorLabels[2][kMeterColorPartCount] = {
    {"启动", "持续", "恢复", "防御硬直", "受击硬直", "移动", "空"},
    {"Startup", "Active", "Recovery", "Blockstun", "Hitstun", "Move", "Empty"}};

int menuRowsForPage(int page) {
    switch (page) {
        case kMenuPageHome: return kMenuHomeRows;
        case kMenuPageMovement: return kMenuMovementRows;
        case kMenuPageDisplay: return kMenuDisplayRows;
        case kMenuPageLanguage: return kMenuLanguageRows;
        default: return 0;
    }
}

float menuWidthUnitsForPage(int page) {
    return page == kMenuPagePicker ? kMenuPickerWidthUnits : kMenuWidthUnits;
}

float menuHeightUnitsForPage(int page) {
    return page == kMenuPagePicker ? kMenuPickerHeightUnits : kMenuHeightUnits;
}

// The F2 window starts centered and can be dragged from its interior.
MenuBox makeMenuBox(int viewW, int viewH, float centerX, float centerY, float scale, int page) {
    MenuBox b;
    b.scale = std::max(0.3f, scale);
    b.w = std::min(static_cast<float>(viewW), menuWidthUnitsForPage(page) * b.scale);
    b.h = std::min(static_cast<float>(viewH), menuHeightUnitsForPage(page) * b.scale);
    const float halfW = b.w / 2.f;
    const float halfH = b.h / 2.f;
    const float cx = std::clamp(centerX * viewW, halfW, std::max(halfW, static_cast<float>(viewW) - halfW));
    const float cy = std::clamp(centerY * viewH, halfH, std::max(halfH, static_cast<float>(viewH) - halfH));
    b.x = std::round(cx - halfW);
    b.y = std::round(cy - halfH);
    return b;
}

int menuRowAt(const MenuBox& b, float x, float y, int rows) {
    const float s = b.scale;
    const float top = b.y + kMenuPadTopUnits * s;
    const float rowH = kMenuRowHeightUnits * s;
    if (x < b.x || x > b.x + b.w || y < top || y >= top + rowH * rows) return -1;
    const int row = static_cast<int>((y - top) / rowH);
    return row >= 0 && row < rows ? row : -1;
}

void drawMenuView(Overlay& o, const MenuBox& b, const MoveDisplayOptions& options,
                  const MeterStyle& style, int page, int selected, p4im::Lang lang) {
    const float s = b.scale;
    o.round(b.x, b.y, b.x + b.w, b.y + b.h, 6 * s, 0xEE181B20u);
    o.roundFrame(b.x, b.y, b.x + b.w, b.y + b.h, 6 * s, 0x603F454Au);

    const float left = b.x + 20 * s;
    const float right = b.x + b.w - 20 * s;
    const float top = b.y + kMenuPadTopUnits * s;
    const float rowH = kMenuRowHeightUnits * s;
    const int rows = menuRowsForPage(page);
    const int li = uiLangIndex(lang);
    const DWORD white = 0xFFFFFFFFu;
    const DWORD dim = 0xFFAEB8C0u;
    for (int i = 0; i < rows; ++i) {
        const float y = top + i * rowH;
        const float mid = y + rowH / 2;
        if (i == selected) {
            o.fill(b.x + 4 * s, y + 3 * s, b.x + 8 * s, y + rowH - 3 * s, kMoveCyan);
            o.fill(b.x + 9 * s, y + 1 * s, b.x + b.w - 9 * s, y + rowH - 1 * s, 0x2C52FFFAu);
        }
        if (page == kMenuPageHome) {
            o.text(kHomeLabels[li][i], left, mid, 19 * s, false, white);
            o.text(">", right, mid, 19 * s, false, i == selected ? white : dim,
                   p4im::win::Align::Right);
            continue;
        }
        if (page == kMenuPageMovement) {
            if (i == 0) {
                o.text(uiText(lang, "返回", "Back"), left, mid, 19 * s, false, white);
                continue;
            }
            o.text(kMenuMoveLabels[li][i - 1], left, mid, 19 * s, false, white);
            const bool on = options.enabled[i - 1];
            o.text(on ? uiText(lang, "<开>", "<On>") : uiText(lang, "<关>", "<Off>"),
                   right, mid, 19 * s, false, on ? white : dim, p4im::win::Align::Right);
            continue;
        }
        if (page == kMenuPageLanguage) {
            if (i == 0) {
                o.text(uiText(lang, "返回", "Back"), left, mid, 19 * s, false, white);
            } else if (i == 1) {
                o.text("English", left, mid, 19 * s, false, white);
                if (lang == p4im::Lang::En)
                    o.text(uiText(lang, "<当前>", "<Current>"), right, mid, 19 * s, false, white,
                           p4im::win::Align::Right);
            } else {
                o.text(uiText(lang, "简体中文", "Simplified Chinese"), left, mid, 19 * s, false,
                       white);
                if (lang == p4im::Lang::Zh)
                    o.text(uiText(lang, "<当前>", "<Current>"), right, mid, 19 * s, false, white,
                           p4im::win::Align::Right);
            }
            continue;
        }
        if (page != kMenuPageDisplay) continue;
        if (i == 0) {
            o.text(uiText(lang, "返回", "Back"), left, mid, 19 * s, false, white);
            continue;
        }
        if (i == 1) {
            o.text(uiText(lang, "分格", "Grid"), left, mid, 19 * s, false, white);
            o.text(style.grid ? uiText(lang, "<开>", "<On>") : uiText(lang, "<关>", "<Off>"),
                   right, mid, 19 * s, false, style.grid ? white : dim, p4im::win::Align::Right);
            continue;
        }
        if (i == 2) {
            o.text(uiText(lang, "渐变", "Gradient"), left, mid, 19 * s, false, white);
            o.text(style.gradient ? uiText(lang, "<开>", "<On>") : uiText(lang, "<关>", "<Off>"),
                   right, mid, 19 * s, false, style.gradient ? white : dim,
                   p4im::win::Align::Right);
            continue;
        }
        const int part = i - 3;
        if (part < 0 || part >= kMeterColorPartCount) continue;
        o.text(kColorLabels[li][part], left, mid, 19 * s, false, white);
        const char* palette = uiText(lang, "调色盘", "Palette");
        const float textW = o.measure(palette, 19 * s, false);
        const float swatch = 14 * s;
        const float gap = 8 * s;
        const float swatchX = right - textW - gap - swatch;
        const float swatchY = mid - swatch / 2;
        o.fill(swatchX, swatchY, swatchX + swatch, swatchY + swatch, style.colors[part]);
        o.frame(swatchX, swatchY, swatchX + swatch, swatchY + swatch, 0xFF6B7280u);
        o.text(palette, right, mid, 19 * s, false, i == selected ? white : dim,
               p4im::win::Align::Right);
    }
}

struct PickerRects {
    float svX = 0, svY = 0, svSize = 0;
    float hueX = 0, hueY = 0, hueW = 0, hueH = 0;
    float previewX = 0, previewY = 0, previewW = 0, previewH = 0;
    float resetX = 0, resetY = 0, resetW = 0, resetH = 0;
    float cancelX = 0, cancelY = 0, cancelW = 0, cancelH = 0;
    float okX = 0, okY = 0, okW = 0, okH = 0;
};

PickerRects pickerRects(const MenuBox& b) {
    const float s = b.scale;
    PickerRects r;
    r.svX = b.x + 20 * s;
    r.svY = b.y + 50 * s;
    r.svSize = 200 * s;
    r.hueX = r.svX;
    r.hueY = r.svY + r.svSize + 14 * s;
    r.hueW = r.svSize;
    r.hueH = 16 * s;
    r.previewX = r.svX + r.svSize + 24 * s;
    r.previewY = r.svY;
    r.previewW = 120 * s;
    r.previewH = 70 * s;
    r.okW = r.cancelW = r.resetW = 84 * s;
    r.okH = r.cancelH = r.resetH = 28 * s;
    r.resetX = r.svX;
    r.resetY = b.y + b.h - 16 * s - r.resetH;
    r.okX = b.x + b.w - 20 * s - r.okW;
    r.okY = r.resetY;
    r.cancelX = r.okX - 8 * s - r.cancelW;
    r.cancelY = r.resetY;
    return r;
}

bool inRect(float x, float y, float l, float t, float r, float b) {
    return x >= l && x <= r && y >= t && y <= b;
}

DWORD hsvColor(float h, float s, float v) {
    h = std::fmod(h, 360.f);
    if (h < 0.f) h += 360.f;
    s = std::clamp(s, 0.f, 1.f);
    v = std::clamp(v, 0.f, 1.f);
    const float c = v * s;
    const float hp = h / 60.f;
    const float x = c * (1.f - std::fabs(std::fmod(hp, 2.f) - 1.f));
    float r = 0.f, g = 0.f, b = 0.f;
    switch (static_cast<int>(std::floor(hp)) % 6) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    const float m = v - c;
    const int ri = static_cast<int>(std::lround((r + m) * 255.f));
    const int gi = static_cast<int>(std::lround((g + m) * 255.f));
    const int bi = static_cast<int>(std::lround((b + m) * 255.f));
    return 0xFF000000u | (static_cast<DWORD>(ri) << 16) |
           (static_cast<DWORD>(gi) << 8) | static_cast<DWORD>(bi);
}

void rgbToHsv(DWORD c, float& h, float& s, float& v) {
    const float r = static_cast<float>((c >> 16) & 0xFF) / 255.f;
    const float g = static_cast<float>((c >> 8) & 0xFF) / 255.f;
    const float b = static_cast<float>(c & 0xFF) / 255.f;
    const float hi = std::max({r, g, b});
    const float lo = std::min({r, g, b});
    const float d = hi - lo;
    v = hi;
    s = hi > 0.f ? d / hi : 0.f;
    if (d <= 0.f) {
        h = 0.f;
    } else if (hi == r) {
        h = 60.f * std::fmod((g - b) / d, 6.f);
    } else if (hi == g) {
        h = 60.f * ((b - r) / d + 2.f);
    } else {
        h = 60.f * ((r - g) / d + 4.f);
    }
    if (h < 0.f) h += 360.f;
}

void drawPickerCross(Overlay& o, float x, float y, float s) {
    const float arm = 6 * s;
    const float thick = std::max(1.f, 2 * s);
    const float inner = std::max(1.f, s);
    o.fill(x - arm, y - thick / 2, x + arm, y + thick / 2, 0xFF000000u);
    o.fill(x - thick / 2, y - arm, x + thick / 2, y + arm, 0xFF000000u);
    o.fill(x - arm + inner, y - inner / 2, x + arm - inner, y + inner / 2, 0xFFFFFFFFu);
    o.fill(x - inner / 2, y - arm + inner, x + inner / 2, y + arm - inner, 0xFFFFFFFFu);
}

void drawPickerButton(Overlay& o, float x, float y, float w, float h, float s, const char* label,
                      DWORD fill, DWORD border) {
    o.round(x, y, x + w, y + h, 4 * s, fill);
    o.roundFrame(x, y, x + w, y + h, 4 * s, border);
    o.text(label, x + w / 2, y + h / 2, 18 * s, false, 0xFFFFFFFFu, p4im::win::Align::Center);
}

void drawPickerView(Overlay& o, const MenuBox& b, int part, float hue, float sat, float val,
                    p4im::Lang lang) {
    const float s = b.scale;
    const PickerRects r = pickerRects(b);
    const DWORD white = 0xFFFFFFFFu;
    const DWORD dim = 0xFFAEB8C0u;
    o.round(b.x, b.y, b.x + b.w, b.y + b.h, 6 * s, 0xEE181B20u);
    o.roundFrame(b.x, b.y, b.x + b.w, b.y + b.h, 6 * s, 0x603F454Au);

    const int index = std::clamp(part, 0, kMeterColorPartCount - 1);
    o.text(kColorLabels[uiLangIndex(lang)][index], b.x + 20 * s, b.y + 24 * s, 19 * s, false, white);
    o.text(uiText(lang, "调色盘", "Palette"), b.x + b.w - 20 * s, b.y + 24 * s, 16 * s, false, dim,
           p4im::win::Align::Right);

    const DWORD pure = hsvColor(hue, 1.f, 1.f);
    o.gradientH(r.svX, r.svY, r.svX + r.svSize, r.svY + r.svSize, 0xFFFFFFFFu, pure);
    o.gradientV(r.svX, r.svY, r.svX + r.svSize, r.svY + r.svSize, 0x00000000u, 0xFF000000u);
    o.frame(r.svX - 1, r.svY - 1, r.svX + r.svSize + 1, r.svY + r.svSize + 1, 0x804A5562u);

    static const float stops[7] = {0, 60, 120, 180, 240, 300, 360};
    for (int i = 0; i < 6; ++i) {
        const float x0 = r.hueX + r.hueW * stops[i] / 360.f;
        const float x1 = r.hueX + r.hueW * stops[i + 1] / 360.f;
        o.gradientH(x0, r.hueY, x1, r.hueY + r.hueH, hsvColor(stops[i], 1.f, 1.f),
                    hsvColor(stops[i + 1], 1.f, 1.f));
    }
    o.frame(r.hueX - 1, r.hueY - 1, r.hueX + r.hueW + 1, r.hueY + r.hueH + 1, 0x804A5562u);

    drawPickerCross(o, r.svX + sat * r.svSize, r.svY + (1.f - val) * r.svSize, s);
    const float hx = r.hueX + hue / 360.f * r.hueW;
    o.fill(hx - 2 * s, r.hueY - 3 * s, hx + 2 * s, r.hueY + r.hueH + 3 * s, 0xFF000000u);
    o.fill(hx - std::max(1.f, s), r.hueY - 2 * s, hx + std::max(1.f, s), r.hueY + r.hueH + 2 * s,
           0xFFFFFFFFu);

    const DWORD draft = hsvColor(hue, sat, val);
    o.fill(r.previewX, r.previewY, r.previewX + r.previewW, r.previewY + r.previewH, draft);
    o.frame(r.previewX - 1, r.previewY - 1, r.previewX + r.previewW + 1, r.previewY + r.previewH + 1,
            0xFF6B7280u);
    char hex[16];
    std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", static_cast<int>((draft >> 16) & 0xFF),
                  static_cast<int>((draft >> 8) & 0xFF), static_cast<int>(draft & 0xFF));
    o.text(hex, r.previewX, r.previewY + r.previewH + 20 * s, 17 * s, false, white);
    char rgb[48];
    std::snprintf(rgb, sizeof(rgb), "R %d  G %d  B %d", static_cast<int>((draft >> 16) & 0xFF),
                  static_cast<int>((draft >> 8) & 0xFF), static_cast<int>(draft & 0xFF));
    o.text(rgb, r.previewX, r.previewY + r.previewH + 42 * s, 14 * s, false, dim);

    drawPickerButton(o, r.resetX, r.resetY, r.resetW, r.resetH, s, uiText(lang, "默认", "Default"),
                     0xCC252A33u, 0x804A5562u);
    drawPickerButton(o, r.cancelX, r.cancelY, r.cancelW, r.cancelH, s, uiText(lang, "取消", "Cancel"),
                     0xCC252A33u, 0x804A5562u);
    drawPickerButton(o, r.okX, r.okY, r.okW, r.okH, s, uiText(lang, "确定", "OK"), 0xCC1E3F47u,
                     kMoveCyan);
}

bool gameFocused() {
    const HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

bool keyPressed(int vk, bool& last) {
    const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool pressed = down && !last;
    last = down;
    return pressed;
}

// Keep unsupported game builds from reading a different data layout.
bool knownGameBuild() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    return nt->Signature == IMAGE_NT_SIGNATURE &&
           nt->FileHeader.TimeDateStamp == 0x6315C28D &&
           nt->OptionalHeader.SizeOfImage == 0x183CF000;
}

const char* const kMoveSettingKeys[p4im::MoveDisplayOptions::kCount] = {
    "dash", "backstep", "jump", "double_jump", "air_dash", "forward_dodge",
    "walk_forward", "walk_backward"};
const char* const kColorSettingKeys[kMeterColorPartCount] = {
    "startup", "active", "recovery", "blockstun", "hitstun", "move", "empty"};

std::filesystem::path settingsPath() {
    wchar_t buf[1024]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    std::filesystem::path path;
    if (n > 0 && n < std::size(buf)) path = std::wstring(buf, n);
    path.replace_filename(L"p4fm.ini");
    return path;
}

std::string trimSetting(std::string s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lowerSetting(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool parseSettingBool(const std::string& value, bool& out) {
    const std::string v = lowerSetting(trimSetting(value));
    if (v == "1" || v == "true" || v == "on" || v == "yes") { out = true; return true; }
    if (v == "0" || v == "false" || v == "off" || v == "no") { out = false; return true; }
    return false;
}

bool parseSettingColor(const std::string& value, uint32_t& out) {
    std::string v = trimSetting(value);
    if (!v.empty() && v[0] == '#') v.erase(0, 1);
    else if (v.size() > 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) v.erase(0, 2);
    if (v.size() != 6 && v.size() != 8) return false;
    for (char c : v)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(v.c_str(), &end, 16);
    if (end == v.c_str() || *end != '\0') return false;
    out = static_cast<uint32_t>(parsed);
    if (v.size() == 6) out |= 0xFF000000u;
    return true;
}

bool parseSettingUnitFloat(const std::string& value, float& out) {
    const std::string v = trimSetting(value);
    char* end = nullptr;
    const float parsed = std::strtof(v.c_str(), &end);
    if (end == v.c_str() || *end != '\0' || !std::isfinite(parsed)) return false;
    out = std::clamp(parsed, 0.f, 1.f);
    return true;
}

std::string colorSettingText(uint32_t c) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08X", static_cast<unsigned>(c));
    return buf;
}

}  // namespace

Host& Host::instance() {
    static Host host;
    return host;
}

Host::Host()
    : layout_(makeLayout()), reader_(layout_), gate_(makeGateConfig()), raw_(480) {
    loadSettings();
    overlay_.setLang(language_);
    menuOverlay_.setLang(language_);
    display_.setMoveOptions(moveOptions_);
}

void Host::loadSettings() {
    std::ifstream in(settingsPath(), std::ios::binary);
    if (!in) return;
    std::string line, section;
    bool first = true;
    while (std::getline(in, line)) {
        if (first) {
            if (line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
            first = false;
        }
        line = trimSetting(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[') {
            const size_t close = line.find(']');
            if (close != std::string::npos)
                section = lowerSetting(trimSetting(line.substr(1, close - 1)));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = lowerSetting(trimSetting(line.substr(0, eq)));
        const std::string value = trimSetting(line.substr(eq + 1));

        if (section == "movement") {
            for (int i = 0; i < p4im::MoveDisplayOptions::kCount; ++i) {
                if (key != kMoveSettingKeys[i]) continue;
                bool on = false;
                if (parseSettingBool(value, on)) moveOptions_.enabled[i] = on;
                break;
            }
        } else if (section == "display") {
            bool on = false;
            if (key == "grid" && parseSettingBool(value, on)) {
                meterStyle_.grid = on;
            } else if (key == "gradient" && parseSettingBool(value, on)) {
                meterStyle_.gradient = on;
            } else {
                for (int i = 0; i < kMeterColorPartCount; ++i) {
                    if (key != kColorSettingKeys[i]) continue;
                    uint32_t color = 0;
                    if (parseSettingColor(value, color)) meterStyle_.colors[i] = color;
                    break;
                }
            }
        } else if (section == "menu") {
            float v = 0.f;
            if (key == "center_x" && parseSettingUnitFloat(value, v)) menuCenterX_ = v;
            else if (key == "center_y" && parseSettingUnitFloat(value, v)) menuCenterY_ = v;
        } else if (section == "ui") {
            if (key == "language") {
                const auto parsed = p4im::langFromCode(lowerSetting(value));
                if (parsed && (*parsed == p4im::Lang::En || *parsed == p4im::Lang::Zh))
                    language_ = *parsed;
            }
        }
    }
}

void Host::saveSettings() {
    const std::filesystem::path path = settingsPath();
    std::filesystem::path tmp = path;
    tmp += L".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
        Log::line("settings: cannot open p4fm.ini for writing");
        return;
    }
    out << "[meta]\nversion=1\n\n[movement]\n";
    for (int i = 0; i < p4im::MoveDisplayOptions::kCount; ++i)
        out << kMoveSettingKeys[i] << '=' << (moveOptions_.enabled[i] ? 1 : 0) << '\n';
    out << "\n[display]\ngrid=" << (meterStyle_.grid ? 1 : 0)
        << "\ngradient=" << (meterStyle_.gradient ? 1 : 0) << '\n';
    for (int i = 0; i < kMeterColorPartCount; ++i)
        out << kColorSettingKeys[i] << '=' << colorSettingText(meterStyle_.colors[i]) << '\n';
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6f", menuCenterX_);
    out << "\n[menu]\ncenter_x=" << buf;
    std::snprintf(buf, sizeof(buf), "%.6f", menuCenterY_);
    out << "\ncenter_y=" << buf << "\n[ui]\nlanguage=" << p4im::langCode(language_) << '\n';
    out.close();
    if (!out) {
        Log::line("settings: failed to write p4fm.ini");
        return;
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        Log::line("settings: failed to replace p4fm.ini");
}

p4im::GameLayout Host::makeLayout() {
    std::vector<std::string> warnings;
    return p4im::GameLayout::fromIni(p4im::defaultIni(), &warnings);
}

p4im::GateConfig Host::makeGateConfig() {
    p4im::GateConfig c;
    c.modes.training = {9};
    c.modes.replay = {7};
    c.modes.offlineVersus = {3};
    c.modes.offlineOther = {0, 1, 2, 15, 16};
    c.modes.online = {4};
    c.modes.menu = {13};
    c.overlayAllowed = {p4im::ModeCategory::Training, p4im::ModeCategory::Replay};
    c.debounceFrames = 30;
    return c;
}

bool Host::knownGame() {
    return knownGameBuild();
}

void Host::logUnsupportedOnce() {
    if (unsupportedLogged_) return;
    unsupportedLogged_ = true;
    Log::line("unsupported P4U2 build; frame meter disabled");
}

void Host::onDeviceCreated(IDirect3DDevice9* dev) {
    device_ = dev;
    overlay_.setDevice(dev);
    menuOverlay_.setDevice(dev);
    Log::line("Direct3D device hooked");
}

void Host::onDeviceLost() {
    overlay_.lost();
    menuOverlay_.lost();
}

void Host::onDeviceReset(IDirect3DDevice9* dev) {
    device_ = dev;
    overlay_.setDevice(dev);
    menuOverlay_.setDevice(dev);
}

void Host::resetMeter() {
    raw_.clear();
    filter_.reset();
    display_.clear();
}

void Host::resetAll() {
    resetMeter();
    lastCounter_.reset();
    inMatch_ = false;
    allowed_ = false;
}

void Host::setMoveOption(int index, bool on) {
    if (index < 0 || index >= p4im::MoveDisplayOptions::kCount) return;
    if (moveOptions_.enabled[index] == on) return;
    moveOptions_.enabled[index] = on;
    display_.setMoveOptions(moveOptions_);
    saveSettings();
}

void Host::setGrid(bool on) {
    if (meterStyle_.grid == on) return;
    meterStyle_.grid = on;
    saveSettings();
}

void Host::setGradient(bool on) {
    if (meterStyle_.gradient == on) return;
    meterStyle_.gradient = on;
    saveSettings();
}

void Host::setLanguage(p4im::Lang lang) {
    if (lang != p4im::Lang::En && lang != p4im::Lang::Zh) return;
    if (language_ == lang) return;
    language_ = lang;
    overlay_.setLang(language_);
    menuOverlay_.setLang(language_);
    saveSettings();
}

void Host::openPicker(int part) {
    if (part < 0 || part >= kMeterColorPartCount) return;
    pickerPart_ = part;
    rgbToHsv(meterStyle_.colors[part], pickerHue_, pickerSat_, pickerVal_);
    menuPage_ = kMenuPagePicker;
    menuHover_ = part + 3;
    pickerDrag_ = 0;
    menuPressed_ = false;
    menuDragging_ = false;
}

void Host::closePicker(bool apply) {
    if (apply) {
        meterStyle_.colors[pickerPart_] = hsvColor(pickerHue_, pickerSat_, pickerVal_);
        saveSettings();
    }
    menuPage_ = kMenuPageDisplay;
    menuHover_ = pickerPart_ + 3;
    pickerDrag_ = 0;
    menuPressed_ = false;
    menuDragging_ = false;
}

void Host::resetPickerColor() {
    if (pickerPart_ < 0 || pickerPart_ >= kMeterColorPartCount) return;
    rgbToHsv(kDefaultMeterColors[pickerPart_], pickerHue_, pickerSat_, pickerVal_);
}

void Host::updatePicker(int w, int h, float scale) {
    if (w <= 0 || h <= 0) return;
    const bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    float mx = 0.f, my = 0.f;
    const bool hasCursor = cursorOverlay(&mx, &my);
    if (hasCursor) {
        menuMouseX_ = mx;
        menuMouseY_ = my;
        menuMouseValid_ = true;
    } else {
        menuMouseValid_ = false;
    }
    const MenuBox box = makeMenuBox(w, h, menuCenterX_, menuCenterY_, scale, kMenuPagePicker);
    const PickerRects r = pickerRects(box);
    auto setSv = [&]() {
        pickerSat_ = std::clamp((mx - r.svX) / r.svSize, 0.f, 1.f);
        pickerVal_ = std::clamp(1.f - (my - r.svY) / r.svSize, 0.f, 1.f);
    };
    auto setHue = [&]() {
        pickerHue_ = std::clamp((mx - r.hueX) / r.hueW, 0.f, 1.f) * 359.999f;
    };
    if (hasCursor && down && !lmbDown_) {
        if (inRect(mx, my, r.svX, r.svY, r.svX + r.svSize, r.svY + r.svSize)) {
            pickerDrag_ = 1;
            setSv();
        } else if (inRect(mx, my, r.hueX, r.hueY, r.hueX + r.hueW, r.hueY + r.hueH)) {
            pickerDrag_ = 2;
            setHue();
        } else if (inRect(mx, my, r.resetX, r.resetY, r.resetX + r.resetW, r.resetY + r.resetH)) {
            resetPickerColor();
        } else if (inRect(mx, my, r.cancelX, r.cancelY, r.cancelX + r.cancelW, r.cancelY + r.cancelH)) {
            closePicker(false);
        } else if (inRect(mx, my, r.okX, r.okY, r.okX + r.okW, r.okY + r.okH)) {
            closePicker(true);
        }
    }
    if (down && pickerDrag_ && hasCursor) {
        if (pickerDrag_ == 1) setSv();
        else if (pickerDrag_ == 2) setHue();
    }
    if (!down) pickerDrag_ = 0;
    lmbDown_ = down;
}

void Host::pollToggle(bool allowMenu) {
    const bool f2 = (GetAsyncKeyState(VK_F2) & 0x8000) != 0;
    if (f2 && !f2Down_ && allowMenu) {
        menuOpen_ = !menuOpen_;
        Log::line(menuOpen_ ? "menu shown" : "menu hidden");
        if (menuOpen_) {
            menuPage_ = kMenuPageHome;
            menuHover_ = 0;
            menuMouseValid_ = false;
            menuPressed_ = false;
            menuDragging_ = false;
            pickerDrag_ = 0;
        } else {
            pickerDrag_ = 0;
            saveSettings();
        }
    }
    f2Down_ = f2;
    if (!allowMenu) {
        if (menuOpen_) Log::line("menu hidden");
        menuOpen_ = false;
        menuPage_ = kMenuPageHome;
        menuHover_ = 0;
        menuMouseValid_ = false;
        menuPressed_ = false;
        menuDragging_ = false;
        pickerDrag_ = 0;
    }

    const bool f3 = (GetAsyncKeyState(VK_F3) & 0x8000) != 0;
    if (f3 && !f3Down_) {
        show_ = !show_;
        Log::line(show_ ? "frame meter shown" : "frame meter hidden");
    }
    f3Down_ = f3;

    // Update the navigation edges even while the menu is closed, so a held
    // arrow key does not move the cursor when the menu opens.
    const bool up = keyPressed(VK_UP, keyUp_);
    const bool down = keyPressed(VK_DOWN, keyDown_);
    const bool left = keyPressed(VK_LEFT, keyLeft_);
    const bool right = keyPressed(VK_RIGHT, keyRight_);
    const bool enter = keyPressed(VK_RETURN, keyEnter_);
    const bool space = keyPressed(VK_SPACE, keySpace_);
    const bool esc = keyPressed(VK_ESCAPE, keyEsc_);
    if (!menuOpen_ || !gameFocused()) return;

    if (menuPage_ == kMenuPagePicker) {
        if (enter || space) closePicker(true);
        else if (esc) closePicker(false);
        return;
    }

    if (menuPage_ == kMenuPageHome) {
        if (up) menuHover_ = (menuHover_ + kMenuHomeRows - 1) % kMenuHomeRows;
        if (down) menuHover_ = (menuHover_ + 1) % kMenuHomeRows;
        if (enter || space) {
            if (menuHover_ == 0) menuPage_ = kMenuPageMovement;
            else if (menuHover_ == 1) menuPage_ = kMenuPageDisplay;
            else menuPage_ = kMenuPageLanguage;
            menuHover_ = 0;
        } else if (esc) {
            menuOpen_ = false;
            saveSettings();
        }
        return;
    }

    if (menuPage_ == kMenuPageMovement) {
        if (up) menuHover_ = (menuHover_ + kMenuMovementRows - 1) % kMenuMovementRows;
        if (down) menuHover_ = (menuHover_ + 1) % kMenuMovementRows;
        if (menuHover_ > 0) {
            const int index = menuHover_ - 1;
            if (left) setMoveOption(index, false);
            if (right) setMoveOption(index, true);
            if (enter || space) setMoveOption(index, !moveOptions_.enabled[index]);
        } else if (enter || space) {
            menuPage_ = kMenuPageHome;
            menuHover_ = 0;
        }
        if (esc) {
            menuPage_ = kMenuPageHome;
            menuHover_ = 0;
        }
        return;
    }

    if (menuPage_ == kMenuPageDisplay) {
        if (up) menuHover_ = (menuHover_ + kMenuDisplayRows - 1) % kMenuDisplayRows;
        if (down) menuHover_ = (menuHover_ + 1) % kMenuDisplayRows;
        if (menuHover_ == 0) {
            if (enter || space) {
                menuPage_ = kMenuPageHome;
                menuHover_ = 1;
            }
        } else if (menuHover_ == 1) {
            if (left) setGrid(false);
            if (right) setGrid(true);
            if (enter || space) setGrid(!meterStyle_.grid);
        } else if (menuHover_ == 2) {
            if (left) setGradient(false);
            if (right) setGradient(true);
            if (enter || space) setGradient(!meterStyle_.gradient);
        } else {
            const int part = menuHover_ - 3;
            if (part >= 0 && part < kMeterColorPartCount && (enter || space)) openPicker(part);
        }
        if (esc) {
            menuPage_ = kMenuPageHome;
            menuHover_ = 1;
        }
        return;
    }

    if (menuPage_ == kMenuPageLanguage) {
        if (up) menuHover_ = (menuHover_ + kMenuLanguageRows - 1) % kMenuLanguageRows;
        if (down) menuHover_ = (menuHover_ + 1) % kMenuLanguageRows;
        if (menuHover_ == 0) {
            if (enter || space) {
                menuPage_ = kMenuPageHome;
                menuHover_ = 2;
            }
        } else if (menuHover_ == 1) {
            if (enter || space || left || right) setLanguage(p4im::Lang::En);
        } else {
            if (enter || space || left || right) setLanguage(p4im::Lang::Zh);
        }
        if (esc) {
            menuPage_ = kMenuPageHome;
            menuHover_ = 2;
        }
    }
}

void Host::drawMeter() {
    if (!show_) return;
    const MeterView view = display_.renderView();
    int w = 0, h = 0;
    if (!overlay_.begin(&w, &h)) return;
    // Keep the base tracks and labels visible even while the timeline is empty
    // (for example after a training reset). Columns are painted only when
    // there is actual action data.
    drawMeterView(overlay_, view, display_.displayMove(0), display_.displayMove(1), raw_.advantage(),
                  w, h, static_cast<float>(h) / 1080.f, meterStyle_, language_);
    overlay_.end();
}

bool Host::cursorOverlay(float* outX, float* outY) const {
    if (!device_ || !outX || !outY) return false;
    const HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) return false;

    RECT client{};
    if (!GetClientRect(fg, &client) || client.right <= client.left || client.bottom <= client.top)
        return false;
    POINT origin{};
    if (!ClientToScreen(fg, &origin)) return false;
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return false;

    IDirect3DSurface9* back = nullptr;
    if (FAILED(device_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || !back) return false;
    D3DSURFACE_DESC desc{};
    const HRESULT hr = back->GetDesc(&desc);
    back->Release();
    if (FAILED(hr) || desc.Width == 0 || desc.Height == 0) return false;

    const p4im::GameRect g = p4im::gameRect(static_cast<int>(desc.Width), static_cast<int>(desc.Height));
    const float clientW = static_cast<float>(client.right - client.left);
    const float clientH = static_cast<float>(client.bottom - client.top);
    const float bx = (cursor.x - origin.x) * static_cast<float>(desc.Width) / clientW;
    const float by = (cursor.y - origin.y) * static_cast<float>(desc.Height) / clientH;
    *outX = bx - static_cast<float>(g.x);
    *outY = by - static_cast<float>(g.y);
    return true;
}

void Host::updateMenuDrag(int w, int h, float scale) {
    if (w <= 0 || h <= 0) return;
    const bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    float mx = 0.f, my = 0.f;
    const bool hasCursor = cursorOverlay(&mx, &my);
    const MenuBox box = makeMenuBox(w, h, menuCenterX_, menuCenterY_, scale, menuPage_);
    const int rows = menuRowsForPage(menuPage_);
    const int row = hasCursor ? menuRowAt(box, mx, my, rows) : -1;

    bool mouseMoved = false;
    if (hasCursor) {
        mouseMoved = !menuMouseValid_ || mx != menuMouseX_ || my != menuMouseY_;
        menuMouseX_ = mx;
        menuMouseY_ = my;
        menuMouseValid_ = true;
    } else {
        menuMouseValid_ = false;
    }
    if (!menuPressed_ && mouseMoved && row >= 0) menuHover_ = row;

    if (down && !lmbDown_) {
        const bool inside = hasCursor && mx >= box.x && mx <= box.x + box.w &&
                            my >= box.y && my <= box.y + box.h;
        if (inside) {
            menuPressed_ = true;
            menuDragging_ = false;
            menuPressX_ = mx;
            menuPressY_ = my;
            menuPressCenterX_ = menuCenterX_;
            menuPressCenterY_ = menuCenterY_;
            if (row >= 0) menuHover_ = row;
        }
    }

    if (down && menuPressed_) {
        if (!menuDragging_) {
            const float threshold = 6.f * box.scale;
            if (std::fabs(mx - menuPressX_) > threshold || std::fabs(my - menuPressY_) > threshold)
                menuDragging_ = true;
        }
        if (menuDragging_ && hasCursor) {
            menuCenterX_ = menuPressCenterX_ + (mx - menuPressX_) / w;
            menuCenterY_ = menuPressCenterY_ + (my - menuPressY_) / h;
            const MenuBox moved = makeMenuBox(w, h, menuCenterX_, menuCenterY_, scale, menuPage_);
            menuCenterX_ = (moved.x + moved.w / 2.f) / w;
            menuCenterY_ = (moved.y + moved.h / 2.f) / h;
        }
    }

    if (!down && lmbDown_ && menuPressed_) {
        if (!menuDragging_) {
            const MenuBox clickBox = makeMenuBox(w, h, menuCenterX_, menuCenterY_, scale, menuPage_);
            const int clickRows = menuRowsForPage(menuPage_);
            const int clickRow = hasCursor ? menuRowAt(clickBox, mx, my, clickRows) : -1;
            if (menuPage_ == kMenuPageHome) {
                if (clickRow == 0) {
                    menuPage_ = kMenuPageMovement;
                    menuHover_ = 0;
                } else if (clickRow == 1) {
                    menuPage_ = kMenuPageDisplay;
                    menuHover_ = 0;
                } else if (clickRow == 2) {
                    menuPage_ = kMenuPageLanguage;
                    menuHover_ = 0;
                }
            } else if (menuPage_ == kMenuPageMovement) {
                if (clickRow == 0) {
                    menuPage_ = kMenuPageHome;
                    menuHover_ = 0;
                } else if (clickRow >= 1) {
                    setMoveOption(clickRow - 1, !moveOptions_.enabled[clickRow - 1]);
                    menuHover_ = clickRow;
                }
            } else if (menuPage_ == kMenuPageDisplay) {
                if (clickRow == 0) {
                    menuPage_ = kMenuPageHome;
                    menuHover_ = 1;
                } else if (clickRow == 1) {
                    setGrid(!meterStyle_.grid);
                    menuHover_ = 1;
                } else if (clickRow == 2) {
                    setGradient(!meterStyle_.gradient);
                    menuHover_ = 2;
                } else if (clickRow >= 3) {
                    openPicker(clickRow - 3);
                }
            } else if (menuPage_ == kMenuPageLanguage) {
                if (clickRow == 0) {
                    menuPage_ = kMenuPageHome;
                    menuHover_ = 2;
                } else if (clickRow == 1) {
                    setLanguage(p4im::Lang::En);
                    menuHover_ = 1;
                } else if (clickRow == 2) {
                    setLanguage(p4im::Lang::Zh);
                    menuHover_ = 2;
                }
            }
        } else {
            saveSettings();
        }
        menuPressed_ = false;
        menuDragging_ = false;
    }
    if (!down) {
        menuPressed_ = false;
        menuDragging_ = false;
    }
    lmbDown_ = down;
}

void Host::drawMenu() {
    if (!menuOpen_) return;
    int w = 0, h = 0;
    if (!menuOverlay_.begin(&w, &h)) return;
    const float s = std::max(0.3f, static_cast<float>(h) / 1080.f);
    if (menuPage_ == kMenuPagePicker) updatePicker(w, h, s);
    else updateMenuDrag(w, h, s);
    if (menuOpen_) {
        const MenuBox box = makeMenuBox(w, h, menuCenterX_, menuCenterY_, s, menuPage_);
        if (menuPage_ == kMenuPagePicker)
            drawPickerView(menuOverlay_, box, pickerPart_, pickerHue_, pickerSat_, pickerVal_, language_);
        else
            drawMenuView(menuOverlay_, box, moveOptions_, meterStyle_, menuPage_, menuHover_,
                         language_);
    }
    menuOverlay_.end();
}

void Host::onPresent(IDirect3DDevice9* dev) {
    if (!knownGame()) {
        logUnsupportedOnce();
        return;
    }
    if (dev && dev != device_) {
        device_ = dev;
        overlay_.setDevice(dev);
        menuOverlay_.setDevice(dev);
    }
    const auto mode = layout_.mode.read(memory_);
    const auto onlineFlag = layout_.onlineFlag.read(memory_);
    p4im::GateInputs inputs;
    if (mode) inputs.modeRaw = static_cast<int64_t>(std::llround(*mode));
    inputs.onlineFlagConfigured = layout_.onlineFlag.configured();
    if (onlineFlag) inputs.onlineFlag = static_cast<int64_t>(std::llround(*onlineFlag));
    const p4im::Permissions perm = gate_.update(inputs);
    pollToggle(perm.overlay);
    if (!perm.overlay) {
        if (allowed_ || inMatch_ || lastCounter_) resetAll();
        drawMenu();
        return;
    }
    allowed_ = true;

    const p4im::GameFrame frame = reader_.read(memory_, true);
    const bool both = frame.players[0].valid && frame.players[1].valid &&
                      frame.players[0].frameFlagsKnown && frame.players[1].frameFlagsKnown;
    if (!both) {
        inMatch_ = false;
        drawMenu();
        return;
    }
    if (!inMatch_) {
        resetMeter();
        lastCounter_.reset();
        inMatch_ = true;
    }

    bool advanced = true;
    if (frame.frameCounter) {
        if (lastCounter_ && *frame.frameCounter < *lastCounter_) {
            if (perm.category == p4im::ModeCategory::Training) resetMeter();
            else filter_.reset();
        }
        advanced = !lastCounter_ || *frame.frameCounter != *lastCounter_;
        lastCounter_ = frame.frameCounter;
    }
    if (advanced) {
        const p4im::PlayerFrame& p1 = frame.players[0].frame;
        const p4im::PlayerFrame& p2 = frame.players[1].frame;
        bool real1 = false, real2 = false;
        if (filter_.classify(p1, p2, real1, real2))
            display_.pushColumn(p1, p2, real1, real2);
        // Advantage uses the display layer's current cyan-movement flag:
        // when a movement display option is enabled, that movement counts as
        // occupied time for the first-free-frame calculation.
        p4im::PlayerFrame p1Adv = p1;
        p4im::PlayerFrame p2Adv = p2;
        p1Adv.displayedMove = display_.lastMoveVisible(0);
        p2Adv.displayedMove = display_.lastMoveVisible(1);
        raw_.push(p1Adv, p2Adv);
    }
    drawMeter();
    drawMenu();
}

}  // namespace p4fm
