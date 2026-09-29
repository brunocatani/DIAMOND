#pragma once
#include "Admission.h"
#include <ROCK/Client.h>
#include <ROCK/InputV1_2.h>
#include <PAPERPhysicalReloadApi.h>
#include <optional>

namespace diamond {
    // Initial runtime bridge: imports the tested export, negotiates the regular
    // providers and qualifies the equipped configuration. It deliberately does
    // not acquire control until the complete physical magazine handover exists.
    class Runtime {
    public:
        void load(const std::filesystem::path& profilePath);
        bool connect();
        void resolveForms();
        void reset() noexcept;
    private:
        static void ROCK_CALL onFrame(const rock::api::core::SnapshotV1*,void*) noexcept;
        void frame(const rock::api::core::SnapshotV1&);
        void report(int state,const char* message);
        std::optional<Profile> profile_;
        ResolvedForms forms_;
        rock::api::Client rock_;
        const rock::api::weapon::ApiV1* weapon_{};
        const rock::api::weaponparts::ApiV1* parts_{};
        const rock::api::input::v1_2::Api* input_{};
        const paper::physical_reload::ApiV1* physical_{};
        const paper::api::PaperProviderApiV1* paper_{};
        std::uint64_t callback_{},paperOwner_{};
        std::array<rock::api::weaponparts::SourceV1,rock::api::weaponparts::kMaxSources> sources_{};
        std::uint64_t checkedWeapon_{},checkedComposition_{};
        std::uint32_t world_{},skeleton_{},provider_{};
        int reported_{-1};
        bool faulted_{};
    };
}
