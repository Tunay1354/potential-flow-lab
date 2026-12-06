// parallel.h — work spread over the processor's cores by a pool of threads that stays (made the first time it is
// needed): the animation steps its particles every frame, and starting threads 144 times a second would cost more
// than the work. No Qt here.
#pragma once

#include <cstddef>
#include <functional>

namespace flowy::physics {

// fn(begin, end) over [0, n) in pieces of at least `minChunk`, on every core (the calling thread works too); returns
// when all are done. The pieces never overlap, so a function that writes only its own indices gives the same result
// as one loop. Calls from several threads at once take turns. Small n (one piece) runs on the calling thread alone.
void parallelFor(size_t n, size_t minChunk, const std::function<void(size_t, size_t)> &fn);

int parallelThreads();                          // the pool's threads + the caller

}  // namespace flowy::physics
