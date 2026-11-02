#pragma once
#include "Admission.h"
#include "SlideDriver.h"
#include "ReloadDriver.h"
#include "AmmoPouch.h"
#include "PouchSettingsMailbox.h"
#include "PouchUI.h"
#include "AmmoUI.h"
#include "PalmSample.h"
#include "MagazineHands.h"
#include "MagazinePersistence.h"
#include "MagazineRest.h"
#include <ROCK/Client.h>
#include <ROCK/StashConversion.h>
#include <ROCK/InputV1_4.h>
#include <PAPER/Client.h>
#include <PAPER/PhysicalReload.h>
#include <optional>

namespace diamond {
    // Authored reload admission and owner-thread lifecycle. Reload Maker owns
    // the authored motion/poses; DIAMOND preserves ammunition per magazine.
    class Runtime {
    public:
        void load(const std::filesystem::path& profilePath);
        void settings(const std::filesystem::path& path);
        bool reloadSettings(bool createIfMissing=false) noexcept;
        bool connect();
        void resolveForms();
        void reset() noexcept;
        bool initializePersistence() noexcept {return magazinePersistence_.install();}
        void prepareSave();
        void prepareLoad();
        void resumeAfterSerialization() noexcept {magazinePersistence_.resumeFrames();}
    private:
        static void ROCK_CALL onFrame(const rock::api::core::SnapshotV1*,void*) noexcept;
        void frame(const rock::api::core::SnapshotV1&);
        void claimPhysicalReload(const rock::api::core::SnapshotV1&);
        void report(int state,const char* message);
        void reportSlide(const SlideUpdate& update);
        void clearMechanisms();
        void recover(const rock::api::core::SnapshotV1&,
            const rock::api::weapon::EquippedWeaponStateV1&);
        static rock::api::stash_conversion::Result ROCK_CALL convertStash(std::uint32_t,std::uint32_t,void*) noexcept;
        rock::api::stash_conversion::Result returnMagazine(std::uint32_t,std::uint32_t);
        void pouchReturn(const rock::api::core::SnapshotV1&);
        const rock::api::stash_conversion::ApiV1* stashConversion_{};
        rock::api::OwnerToken stashRegisteredOwner_{};
        std::array<std::uint32_t,2> returnCandidate_{};
        std::uint32_t returnWorld_{},returnSkeleton_{};
        bool pouchInput(const rock::api::core::SnapshotV1&);
        void samplePalms(const rock::api::core::SnapshotV1&);
        void updateAmmoHUD(const rock::api::core::SnapshotV1&,const Point* viewer);
        void updateMagazineHUD(const rock::api::core::SnapshotV1&,const Point* viewer);
        void hideMagazineHUD() noexcept;
        void updateMagazineRest(const rock::api::core::SnapshotV1&);
        struct WeaponEntry {SlidePack pack;ResolvedSlidePack forms;std::vector<MagazineProfile> magazines;std::vector<SoundProfile> sounds;std::string generatedPlugin;std::string packId;std::int64_t installed{};};
        std::vector<WeaponEntry> catalog_;
        std::filesystem::path contentPath_;
        bool contentLoaded_{};
        const SlidePack* pack_{};
        const Profile* profile_{};
        std::optional<MagazineProfile> boundMagazine_;
        const ResolvedSlidePack* forms_{};
        rock::api::Client rock_;
        rock::api::Client magazineRock_;
        const rock::api::weapon::ApiV1* weapon_{};
        const rock::api::weaponparts::ApiV1* parts_{};
        const rock::api::weaponparts::v1_6::Api* grabLocations_{};
        const rock::api::weaponparts::v1_2::Api* partCollision_{};
        const rock::api::hands::ApiV1* hands_{};
        const rock::api::collision::ApiV1* collision_{};
        std::array<std::optional<rock::api::Transform>,2> palms_; // right, left
        std::array<std::optional<rock::api::Transform>,2> hudPalms_;
        const rock::api::references::ApiV1* references_{};
        const rock::api::input::v1_4::Api* input_{};
        const rock::api::animation::ApiV1* animation_{};
        const rock::api::touch::v1_1::Api* authoredHands_{};
        const rock::api::grab::v1_3::Api* grab_{};
        const rock::api::storage::ApiV1* contacts_{};
        const rock::api::object_rest::ApiV1* objectRest_{};
        const rock::api::ejection_contacts::v2::Api* ejectionContacts_{};
        const paper::api::physical_reload::Api* physical_{};
        paper::api::Client paper_;
        std::uint64_t callback_{},paperOwner_{};
        std::array<rock::api::weaponparts::SourceV1,rock::api::weaponparts::kMaxSources> sources_{};
        std::uint64_t checkedWeapon_{},checkedComposition_{};
        std::uint32_t checkedCollision_{};
        std::uint32_t world_{},skeleton_{},provider_{};
        int reported_{-1};
        bool faulted_{};
        bool recovering_{};
        float recoveryDelay_{},recoveryInterval_{};
        std::uint32_t recoveryWeapon_{};
        std::uint64_t recoveryGeneration_{};
        bool resetPending_{};
        SlideDriver slide_;
        MagazinePersistence magazinePersistence_;
        MagazineRest magazineRest_;
        rock::api::Status restIssue_{rock::api::Status::Ok};
        std::uint64_t magazineEpoch_{};
        ReloadDriver reload_;
        AmmoPouch pouch_;
        std::optional<PouchConfig> pouchConfig_;
        PouchPress pouchPress_;
        PouchFeedback pouchFeedback_;
        std::filesystem::path settingsPath_;
        PouchSettingsMailbox pouchSettings_;
        PouchUI pouchUI_;
        AmmoUI ammoUI_;
        std::array<AmmoUI,2> magazineUI_{AmmoUI{AmmoUI::Kind::MagazineRight},AmmoUI{AmmoUI::Kind::MagazineLeft}};
        struct MagazineType {std::uint32_t base{},full{},empty{},capacity{};};
        std::vector<MagazineType> magazineTypes_;
        const MagazineType* magazineType(std::uint32_t base) const noexcept;
        WeaponHudAnchor hudAnchor_;
        const char* hudReason_{};
        std::uint64_t hudLogFrame_{};
        rock::api::Hand pouchHand_{rock::api::Hand::None};
        rock::api::Transform pouchWorld_;
        bool pouchAvailable_{},pouchVisible_{},pouchInside_{},pouchFree_{},pouchNeedsConfigure_{};
        MagazineHands magazineHands_;
        bool pouchGrab_{},magazineGripFailed_{};
        bool nativeReady_{},casingReady_{},cleanupPending_{};
        const char* lastSlideFailure_{};
        std::uint32_t lastSlideFailureStatus_{};
    };
}
