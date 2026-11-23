#pragma once
#include "PouchGuide.h"
#include <ROCK/Core.h>
#include <RPS_UI_Framework/PassivePanel.h>
#include <RPS_UI_Framework/WorldDraw.h>
#include <atomic>

namespace diamond {
// Control state belongs to ROCK's frame callback. Only the small hint enum
// crosses to RPS UI's render callback, which draws into the host's context.
class PouchUI {
public:
    void connect() noexcept;
    void present(const PouchConfig&,const rock::api::Transform&,PouchHint,bool inside,const Point* viewer);
    void hide() noexcept;
private:
    bool registerConsumer();
    bool registerPanel();
    static void RPSUI_CALL render(const rpsui::api::framework::PanelDrawFrame*,void*) noexcept;
    const rpsui::api::framework::Api* ui_{};
    const rpsui::api::passive_panel::Api* passive_{};
    const rpsui::api::world_draw::Api* draw_{};
    std::uint64_t uiOwner_{},panel_{},sequence_{};
    bool lines_{},open_{};
    rpsui::api::Result lineResult_{rpsui::api::Result::Ok};
    rpsui::api::Result uiResult_{rpsui::api::Result::Ok};
    std::atomic<PouchHint> hint_{PouchHint::Outside};
    std::atomic_bool renderFailed_{};
};
}
