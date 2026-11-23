#pragma once
#include "PouchGuide.h"
#include <ROCK/Core.h>
#include <RPS_UI_Framework/PassivePanel.h>
#include <RPS_UI_Framework/WorldDraw.h>
#include <atomic>
#include <mutex>

namespace diamond {
// What the pouch can still supply for the bound reload; known is false while
// no reload is bound.
struct PouchStock {
    bool known{};
    std::uint32_t rounds{},magazines{};
    bool operator==(const PouchStock&) const=default;
};

// Control state belongs to ROCK's frame callback. One small value crosses to
// RPS UI's render callback, which draws into the host's context: the frame
// owner writes it under mutex_, and the render callback copies it only when
// the lock is free and otherwise draws the copy it already has.
class PouchUI {
public:
    void connect() noexcept;
    // inside/nearby: where the drawing hand is relative to the pickup area.
    void present(const PouchConfig&,const rock::api::Transform&,PouchHint,bool inside,bool nearby,const PouchStock&,const Point* viewer);
    void hide() noexcept;
private:
    struct View {
        PouchHint hint{PouchHint::Outside};
        bool status{true},statusColors{true};
        std::uint32_t color{};
        float opacity{.8f};
        char stock[48]{};
    };
    bool registerConsumer();
    bool registerPanel();
    void closePanel() noexcept;
    static void RPSUI_CALL render(const rpsui::api::framework::PanelDrawFrame*,void*) noexcept;
    void draw(const rpsui::api::framework::PanelDrawFrame&,const View&) const;
    const rpsui::api::framework::Api* ui_{};
    const rpsui::api::passive_panel::Api* passive_{};
    const rpsui::api::world_draw::Api* draw_{};
    std::uint64_t uiOwner_{},panel_{},sequence_{};
    bool lines_{},open_{};
    rpsui::api::Result lineResult_{rpsui::api::Result::Ok};
    rpsui::api::Result uiResult_{rpsui::api::Result::Ok};
    PouchStock formattedStock_{};bool formattedMagazines_{},formattedRounds_{};
    std::mutex mutex_;
    View view_;  // Guarded by mutex_.
    View drawn_; // Render callback only.
    std::atomic_bool renderFailed_{};
};
}
