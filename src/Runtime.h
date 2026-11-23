#pragma once
#include "Admission.h"
#include "SlideDriver.h"
#include "ReloadDriver.h"
#include "AmmoPouch.h"
#include "Settings.h"
#include "PouchUI.h"
#include "MagazineCounter.h"
#include "PalmSample.h"
#include "MagazineHands.h"
#include "MagazinePersistence.h"
#include "MagazineRest.h"
#include <ROCK/Client.h>
#include <ROCK/Storage.h>
#include <ROCK/Input.h>
#include <PAPER/Client.h>
#include <PAPER/PhysicalReload.h>
#include <optional>

namespace diamond {
    // Authored reload admission and owner-thread lifecycle. Reload Maker owns
    // the authored motion/poses; DIAMOND preserves ammunition per magazine.
    class Runtime {
    public:
        void load(const std::filesystem::path& profilePath);
        bool connect();
        void resolveForms();
        void reset() noexcept;
        bool initializePersistence() noexcept {return magazinePersistence_.install();}
        void prepareSave();
        void prepareLoad();
        void resumeAfterSerialization() noexcept {magazinePersistence_.resumeFrames();}
    private:
        static void ROCK_CALL onFrame(const rock::api::core::Snapshot*,void*) noexcept;
        void frame(const rock::api::core::Snapshot&);
        void claimPhysicalReload(const rock::api::core::Snapshot&);
        void forgetClaim() noexcept;
        void report(int state,const char* message);
        void reportSlide(const SlideUpdate& update);
        void clearMechanisms();
        void recover(const rock::api::core::Snapshot&,
            const rock::api::weapon::WeaponState&);
        static rock::api::storage::StashResult ROCK_CALL convertStash(std::uint32_t,std::uint32_t,void*) noexcept;
        rock::api::storage::StashResult returnMagazine(std::uint32_t,std::uint32_t);
        void pouchReturn(const rock::api::core::Snapshot&);
        rock::api::OwnerToken stashRegisteredOwner_{};
        std::array<std::uint32_t,2> returnCandidate_{};
        std::uint32_t returnWorld_{},returnSkeleton_{};
        bool pouchInput(const rock::api::core::Snapshot&);
        void samplePalms(const rock::api::core::Snapshot&);
        void updateWeaponCounter(const rock::api::core::Snapshot&);
        void releaseWeaponCounter() noexcept;
        void updateMagazineHUD(const rock::api::core::Snapshot&,const Point* viewer);
        void hideMagazineHUD() noexcept;
        // A magazine's rounds; peek reads a loose one without recording it.
        bool readMagazine(std::uint32_t reference,bool peek,MagazineReadout&,Point& center,float& radius);
        void takeSettings();
        void updateMagazineRest(const rock::api::core::Snapshot&);
        struct WeaponEntry {SlidePack pack;ResolvedSlidePack forms;std::vector<MagazineProfile> magazines;std::vector<SoundProfile> sounds;std::string generatedPlugin;std::string packId;std::int64_t installed{};};
        std::vector<WeaponEntry> catalog_;
        // The equipped slot-0 item the PAPER claim describes, by the native identity
        // PAPER's lease binds. The pointers are compared, never dereferenced.
        struct ClaimItem {
            std::uint32_t form{};std::uintptr_t data{},instance{};
            bool operator==(const ClaimItem&) const=default;
        };
        ClaimItem claimItem_{};
        const WeaponEntry* claimPack_{};
        WeaponMagazineKey claimKey_{};
        bool claimKeyRead_{},claimDeclined_{};
        paper::api::Status claimStatus_{paper::api::Status::Ok};
        std::filesystem::path contentPath_;
        bool contentLoaded_{};
        const SlidePack* pack_{};
        const Profile* profile_{};
        std::optional<MagazineProfile> boundMagazine_;
        const ResolvedSlidePack* forms_{};
        rock::api::Client rock_;
        rock::api::Client magazineRock_;
        const rock::api::weapon::Api* weapon_{};
        const rock::api::weaponparts::Api* parts_{};
        const rock::api::hands::Api* hands_{};
        const rock::api::collision::Api* collision_{};
        std::array<std::optional<rock::api::Transform>,2> palms_; // right, left
        std::array<std::optional<rock::api::Transform>,2> hudPalms_;
        const rock::api::input::Api* input_{};
        const rock::api::animation::Api* animation_{};
        const rock::api::touch::Api* authoredHands_{};
        const rock::api::grab::Api* grab_{};
        const rock::api::storage::Api* storage_{};
        const paper::api::physical_reload::Api* physical_{};
        paper::api::Client paper_;
        std::uint64_t callback_{},paperOwner_{};
        std::array<rock::api::weaponparts::Source,rock::api::weaponparts::kMaxSources> sources_{};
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
        std::optional<Config> config_;
        PouchPress pouchPress_;
        PouchFeedback pouchFeedback_;
        PouchUI pouchUI_;
        MagazineCounter magazineCounter_;
        bool counterLease_{};
        struct MagazineType {std::uint32_t base{},full{},empty{},capacity{};};
        std::vector<MagazineType> magazineTypes_;
        const MagazineType* magazineType(std::uint32_t base) const noexcept;
        rock::api::Status counterIssue_{rock::api::Status::Ok};
        rock::api::Hand pouchHand_{rock::api::Hand::None};
        rock::api::Transform pouchWorld_;
        bool pouchAvailable_{},pouchVisible_{},pouchInside_{},pouchNear_{},pouchFree_{},pouchNeedsConfigure_{};
        MagazineHands magazineHands_;
        bool pouchGrab_{},magazineGripFailed_{};
        bool nativeReady_{},casingReady_{},cleanupPending_{};
        const char* lastSlideFailure_{};
        std::uint32_t lastSlideFailureStatus_{};
    };
}
