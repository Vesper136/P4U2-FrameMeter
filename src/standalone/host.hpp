#pragma once
#include <d3d9.h>

#include <cstdint>
#include <optional>

#include "../core/display_meter.hpp"
#include "../core/frame_meter.hpp"
#include "../core/i18n.hpp"
#include "../core/game_layout.hpp"
#include "../core/mode_gate.hpp"
#include "../win/memory.hpp"
#include "../win/overlay.hpp"

namespace p4fm {

// Display-only colour overrides. Only the opaque block colours are editable;
// text, outlines, busy cells and the base track keep their existing palette.
enum class MeterColorPart : uint8_t { Startup, Active, Recovery, Blockstun, Hitstun, Move, Empty };
constexpr int kMeterColorPartCount = 7;
constexpr uint32_t kDefaultMeterColors[kMeterColorPartCount] = {
    0xFFFFF439u,  // startup
    0xFFFF4646u,  // active
    0xFFFFA430u,  // recovery
    0xFF5395FFu,  // blockstun
    0xFF51EB7Bu,  // hitstun
    0xFF52FFFAu,  // movement actions
    0xFF202024u   // empty cells while the grid view is enabled
};

struct MeterStyle {
    bool grid = false;
    bool gradient = true;
    uint32_t colors[kMeterColorPartCount] = {
        0xFFFFF439u, 0xFFFF4646u, 0xFFFFA430u, 0xFF5395FFu,
        0xFF51EB7Bu, 0xFF52FFFAu, 0xFF202024u};
};

// Minimal frame-meter-only host. It intentionally uses no Improvement Mod
// settings, menus, game writes, networking, colours or other tools.
class Host {
public:
    static Host& instance();

    void onDeviceCreated(IDirect3DDevice9* dev);
    void onDeviceLost();
    void onDeviceReset(IDirect3DDevice9* dev);
    void onPresent(IDirect3DDevice9* dev);

private:
    Host();
    static p4im::GameLayout makeLayout();
    static p4im::GateConfig makeGateConfig();
    static bool knownGame();
    void pollToggle(bool allowMenu);
    void setMoveOption(int index, bool on);
    void setGrid(bool on);
    void setGradient(bool on);
    void setLanguage(p4im::Lang lang);
    void loadSettings();
    void saveSettings();
    void resetMeter();
    void resetAll();
    void drawMeter();
    void drawMenu();
    bool cursorOverlay(float* x, float* y) const;
    void updateMenuDrag(int w, int h, float scale);
    void updatePicker(int w, int h, float scale);
    void openPicker(int part);
    void closePicker(bool apply);
    void resetPickerColor();
    void logUnsupportedOnce();

    p4im::GameLayout layout_;
    p4im::GameReader reader_;
    p4im::Gate gate_;
    p4im::FrameMeter raw_;
    p4im::HitstopGate filter_;
    p4im::DisplayMeter display_;
    p4im::win::ProcessMemory memory_;
    p4im::win::Overlay overlay_;
    p4im::win::Overlay menuOverlay_;
    p4im::MoveDisplayOptions moveOptions_;
    MeterStyle meterStyle_;
    p4im::Lang language_ = p4im::Lang::Zh;
    int pickerPart_ = 0;
    float pickerHue_ = 0.f;
    float pickerSat_ = 0.f;
    float pickerVal_ = 0.f;
    int pickerDrag_ = 0;
    std::optional<int64_t> lastCounter_;
    IDirect3DDevice9* device_ = nullptr;
    bool allowed_ = false;
    bool inMatch_ = false;
    bool show_ = true;
    bool menuOpen_ = false;
    bool f2Down_ = false;
    bool f3Down_ = false;
    bool unsupportedLogged_ = false;
    float menuCenterX_ = 0.5f;
    float menuCenterY_ = 0.5f;
    float menuPressX_ = 0.f, menuPressY_ = 0.f;
    float menuPressCenterX_ = 0.5f, menuPressCenterY_ = 0.5f;
    float menuMouseX_ = 0.f, menuMouseY_ = 0.f;
    int menuHover_ = 0;
    int menuPage_ = 0;
    bool menuMouseValid_ = false;
    bool menuPressed_ = false;
    bool menuDragging_ = false;
    bool lmbDown_ = false;
    bool keyUp_ = false, keyDown_ = false, keyLeft_ = false, keyRight_ = false;
    bool keyEnter_ = false, keySpace_ = false, keyEsc_ = false;
};

}  // namespace p4fm
