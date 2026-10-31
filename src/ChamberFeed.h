#pragma once
#include <bit>
#include <cstdint>

namespace diamond {
// Physical chamber occupancy is distinct from native ammunition count: a shot
// leaves a spent case in its chamber until that chamber is actually extracted.
class ChamberFeed {
public:
    enum class Content { Empty, Live, Spent };
    static constexpr unsigned maxChambers=8;
    static constexpr std::uint32_t knownFlag=0x80,liveMask=0xff00,spentMask=0xff0000,storageMask=knownFlag|liveMask|spentMask;
    bool initialize(unsigned chambers,unsigned rounds,std::uint32_t storedFlags=0) noexcept {
        if(!chambers||chambers>maxChambers)return false;
        count_=chambers;
        const auto limit=(1u<<chambers)-1;
        if(storedFlags&knownFlag) {
            live_=(storedFlags>>8)&255;spent_=(storedFlags>>16)&255;
            if((live_|spent_)&~limit||live_&spent_||static_cast<unsigned>(std::popcount(live_))>rounds||(!live_&&rounds))return false;
            extraRounds_=rounds-static_cast<unsigned>(std::popcount(live_));
        }else {
            const auto physical=rounds<chambers?rounds:chambers;
            live_=(1u<<physical)-1;spent_=0;extraRounds_=rounds-physical;
        }
        return true;
    }
    unsigned surplus() const noexcept {return extraRounds_;}
    void extractSurplus() noexcept {extraRounds_=0;}
    unsigned count() const noexcept {return count_;}
    unsigned rounds() const noexcept {return static_cast<unsigned>(std::popcount(live_))+extraRounds_;}
    unsigned firstEmpty() const noexcept {for(unsigned i=0;i<count_;++i)if(at(i)==Content::Empty)return i;return count_;}
    bool consumeTo(unsigned remaining) noexcept {
        if(remaining>rounds())return false;
        auto consumed=rounds()-remaining;
        const auto extra=consumed<extraRounds_?consumed:extraRounds_;extraRounds_-=extra;consumed-=extra;
        for(unsigned i=0;i<maxChambers&&consumed;++i,--consumed)if(!fire())return false;
        if(consumed)return false;
        return true;
    }
    Content at(unsigned chamber) const noexcept {
        if(chamber>=count_)return Content::Empty;
        const auto bit=1u<<chamber;
        return live_&bit?Content::Live:spent_&bit?Content::Spent:Content::Empty;
    }
    bool insert(unsigned chamber) noexcept {
        if(chamber>=count_||at(chamber)!=Content::Empty)return false;
        live_|=1u<<chamber;return true;
    }
    bool fire() noexcept {
        if(extraRounds_){--extraRounds_;return true;}
        if(!live_)return false;
        const auto bit=live_&(~live_+1u);live_&=~bit;spent_|=bit;return true;
    }
    // Call after the native extraction transaction succeeds. A failed
    // spawn leaves its chamber intact and cannot duplicate another chamber.
    Content extract(unsigned chamber) noexcept {
        const auto content=at(chamber);
        if(chamber<count_){const auto bit=1u<<chamber;live_&=~bit;spent_&=~bit;}
        return content;
    }
    std::uint32_t storedFlags() const noexcept {return knownFlag|(live_<<8)|(spent_<<16);}
    static bool validStoredFlags(std::uint32_t flags,unsigned rounds) noexcept {
        if(!(flags&knownFlag))return !(flags&(liveMask|spentMask));
        const auto live=(flags>>8)&255,spent=(flags>>16)&255;
        return !(live&spent)&&static_cast<unsigned>(std::popcount(live))<=rounds&&(live||!rounds);
    }
private:
    unsigned count_{},extraRounds_{};
    std::uint32_t live_{},spent_{};
};
}
