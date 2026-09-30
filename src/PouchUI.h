#pragma once
#include "PouchGuide.h"
#include <ROCK/Core.h>
#include <RPSUIPassivePanelApi.h>
#include <atomic>
#include <memory>

namespace diamond {
// Control state belongs to ROCK's animation callback. Only the small hint enum
// crosses to the RPS render callback; renderer resources belong to that thread.
class PouchUI {
public:
    PouchUI();
    ~PouchUI();
    void connect(rock::api::OwnerToken owner,const rock::api::diagnostics::ApiV1* api,
        const rpsui::sdk::ApiV1* ui=rpsui::sdk::RequestApiV1(),
        const rpsui::sdk::PassivePanelApiV1* passive=rpsui::sdk::RequestPassivePanelApiV1()) noexcept {
        owner_=owner;diagnostics_=api;ui_=ui;passive_=passive;
    }
    void present(const PouchConfig&,const rock::api::Transform&,const rock::api::core::SnapshotV1&,PouchHint,bool inside,const Point* viewer);
    void hide() noexcept;
private:
    bool registerPanel();
    static void RPSUI_CALL render(const rpsui::sdk::PanelRenderFrameV1*,void*) noexcept;
    struct Renderer;
    std::unique_ptr<Renderer> renderer_;
    rock::api::OwnerToken owner_{};
    const rock::api::diagnostics::ApiV1* diagnostics_{};
    const rpsui::sdk::ApiV1* ui_{};
    const rpsui::sdk::PassivePanelApiV1* passive_{};
    std::uint64_t uiOwner_{},panel_{},sequence_{};
    bool lines_{},open_{};
    rock::api::Status lineResult_{rock::api::Status::Ok};
    rpsui::sdk::ResultV1 uiResult_{rpsui::sdk::ResultV1::Ok};
    std::atomic<PouchHint> hint_{PouchHint::Outside};
    std::atomic_bool renderFailed_{};
};
}
