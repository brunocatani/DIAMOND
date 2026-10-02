#pragma once
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>

namespace diamond {
struct ContentSource {std::string path,digest;};
bool validContentSource(const ContentSource&) noexcept;
std::string contentSha256(std::string_view bytes);
// Startup-only effective-resource view. A filename is read once even when
// several packs were authored against different versions of that same file.
class ContentSourceAudit {
public:
    using Read=std::function<std::string(std::string_view)>;
    explicit ContentSourceAudit(Read read):read_(std::move(read)){}
    std::string verify(std::span<const ContentSource>);
private:
    struct Result {std::string digest,error;};
    Read read_;
    std::map<std::string,Result> results_;
    std::size_t remaining_{512*1024*1024};
};
}
