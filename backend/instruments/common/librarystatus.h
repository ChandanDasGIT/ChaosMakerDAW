#pragma once

#include <string>

// A sample library's line on its instrument page while it loads in the background: its message
// while loading or missing; settled once it is ready or missing (nothing more to wait for).
namespace librarystatus {

constexpr int PollMs = 250;

struct PageStatus {
    std::string text;
    bool missing = false, settled = false;
};

template <typename Library>
PageStatus of(const Library& library)
{
    using State = typename Library::State;
    const auto state = library.state();
    PageStatus status;
    status.missing = state == State::Missing;
    status.settled = state == State::Ready || status.missing;
    if (state == State::Loading || status.missing) status.text = library.message();
    return status;
}

} // namespace librarystatus
