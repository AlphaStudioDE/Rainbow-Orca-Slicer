#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace Slic3r::PrismSlots {
// Indexed by global filament ID, never by position in a compacted list.
struct Layout {
    std::array<int,16> head{};
    bool invalid = false;
    void add(int i, int unit, int lane, int physical) {
        if (i<0 || i>=16 || unit!=i/4+1 || lane!=i%4+1 ||
            physical<1 || physical>4 || head[i]) { invalid=true; return; }
        head[i]=physical;
    }
    bool complete() const {
        if (invalid) return false;
        for (int i=0;i<16;i+=4) {
            if (!head[i]) return false;
            for (int j=2;j<=3;++j) if (!!head[i+j]!=!!head[i+1]) return false;
        }
        return true;
    }
    bool visible(size_t i) const { return i>=16 || head[i]!=0; }
    int tool(size_t i) const { return i<16 ? (head[i] ? head[i] : int(i/4+1)) : 4; }
    void apply(std::vector<int>& map) const {
        for (size_t i=0; i<map.size() && i<16; ++i) map[i]=tool(i);
    }
};
// The pull agent runs synchronously on the caller's thread. Limit the
// side channel to one fetch, including nested calls and early returns.
inline thread_local Layout *receiver=nullptr;
struct Capture {
    Layout layout;
    Layout *previous=receiver;
    Capture() { receiver=&layout; }
    ~Capture() { receiver=previous; }
    Capture(const Capture&)=delete;
};
template<class Entries> Layout read(const Entries& entries) {
    Layout result;
    for (const auto& pair: entries) {
        if (pair.first<0 || pair.first>=16 || !pair.second.has("prismflow_head")) return {};
        result.head[pair.first]=pair.second.opt_int("prismflow_head");
    }
    return result.complete() ? result : Layout{};
}
}
