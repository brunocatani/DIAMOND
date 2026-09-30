#pragma once
#include "SlideMotion.h"
#include <filesystem>
#include <memory>

namespace diamond {
    struct PouchConfig {
        rock::api::Transform chestLocal;
        Point grabCenter{},grabHalfExtents{};
    };
    PouchConfig loadPouchConfig(const std::filesystem::path&);
    bool insidePouch(const PouchConfig&,const rock::api::Transform& pouchWorld,const Point& handWorld) noexcept;
    class PouchPress {
    public:
        bool update(bool available,bool held,bool inside,bool enabled) noexcept {
            if(!available){seen_=false;return false;}
            const bool pressed=seen_&&!held_&&held;
            seen_=true;held_=held;return pressed&&inside&&enabled;
        }
        void reset() noexcept {*this={};}
    private:
        bool seen_{},held_{};
    };
    // Owns only the visual pouch. All magazine creation/grabs stay in the
    // existing reload/native provider path. No scene lookup or file I/O loops.
    class AmmoPouch {
    public:
        AmmoPouch();
        ~AmmoPouch();
        bool prepare(const PouchConfig&);
        bool update(std::uint32_t skeletonGeneration,rock::api::Transform& world);
        void detach() noexcept;
        const PouchConfig& config() const noexcept {return config_;}
    private:
        struct Scene;
        std::unique_ptr<Scene> scene_;
        PouchConfig config_;
    };
}
