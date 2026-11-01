#pragma once
#include <initializer_list>
#include <memory>
#include <vector>

namespace diamond {
// Parsed curves are immutable and owned by the catalog. Copies of a binding
// retain the same samples; replacing a curve never changes another binding.
template<class T> class SharedCurve {
public:
    SharedCurve() = default;
    SharedCurve(std::vector<T> values) : values_(std::make_shared<const std::vector<T>>(std::move(values))) {}
    SharedCurve(std::initializer_list<T> values) : SharedCurve(std::vector<T>(values)) {}
    const std::vector<T>& values() const noexcept {static const std::vector<T> empty;return values_?*values_:empty;}
    operator const std::vector<T>&() const noexcept {return values();}
    auto begin() const noexcept {return values().begin();}
    auto end() const noexcept {return values().end();}
    auto size() const noexcept {return values().size();}
    bool empty() const noexcept {return values().empty();}
    const T& operator[](std::size_t index) const noexcept {return values()[index];}
    const T& at(std::size_t index) const {return values().at(index);}
    const T& front() const noexcept {return values().front();}
    const T& back() const noexcept {return values().back();}
    const T* data() const noexcept {return values().data();}
private:
    std::shared_ptr<const std::vector<T>> values_;
};
}
