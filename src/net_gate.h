#pragma once
// Whether ViceWave may use the internet. Offline Mode closes this gate, and everything here that goes online asks it
// first: the update check, lyrics, names and covers, downloads and the server sync. It starts closed, so nothing is
// sent before the saved setting has been read.
#include <atomic>

namespace net {

inline std::atomic<bool>& gate() { static std::atomic<bool> open{false}; return open; }
inline bool allowed() { return gate().load(std::memory_order_acquire); }
inline void allow(bool open) { gate().store(open, std::memory_order_release); }

}  // namespace net
