#pragma once
#include "WeaponHUD.h"
#include <RPSUIPassivePanelApi.h>
#include <atomic>
#include <memory>
#include <mutex>

namespace diamond {
class AmmoUI {
public:
    enum class Kind { Weapon, MagazineRight, MagazineLeft };
    explicit AmmoUI(Kind kind=Kind::Weapon);
    ~AmmoUI();
    void connect(const rpsui::sdk::ApiV1* base=rpsui::sdk::RequestApiV1(),
        const rpsui::sdk::PassivePanelApiV1* passive=rpsui::sdk::RequestPassivePanelApiV1()) noexcept {ui_=base;passive_=passive;}
    // True means the replacement is healthy, including intentional view fade.
    bool present(const WeaponAmmo&,const WeaponHudPose&);
    void hide() noexcept;
private:
    bool registerPanel();
    static void RPSUI_CALL render(const rpsui::sdk::PanelRenderFrameV1*,void*) noexcept;
    struct Renderer;
    std::unique_ptr<Renderer> renderer_;
    Kind kind_;
    const rpsui::sdk::ApiV1* ui_{};
    const rpsui::sdk::PassivePanelApiV1* passive_{};
    std::uint64_t owner_{},panel_{},sequence_{};
    bool open_{};
    rpsui::sdk::ResultV1 result_{rpsui::sdk::ResultV1::Ok};
    // Render callback and animation owner exchange only a fixed value. Neither
    // waits for the other: preserve the previous complete value if contended.
    std::mutex mutex_;
    WeaponAmmo ammo_;
    float opacity_{};
    std::atomic<std::uint64_t> expires_{};
    std::atomic_bool renderFailed_{};
    std::atomic_bool rendered_{};
};
}
