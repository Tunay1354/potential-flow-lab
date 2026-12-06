#include "physics/parallel.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace flowy::physics {

namespace {

// one call's pieces: its own counters, so a worker still leaving an older job never takes a piece of a newer one
struct Job {
    const std::function<void(size_t)> *piece = nullptr;
    size_t pieces = 0;
    std::atomic<size_t> next{0};
    size_t done = 0;                                    // (under the pool's mutex)
};

class Pool {
public:
    Pool() {
        const unsigned n = std::max(1u, std::min(32u, std::thread::hardware_concurrency()));
        for (unsigned i = 1; i < n; ++i)
            workers_.emplace_back([this] { work(); });
    }
    ~Pool() {
        {
            std::lock_guard<std::mutex> lock(m_);
            stop_ = true;
        }
        wake_.notify_all();
        for (std::thread &t : workers_)
            t.join();
    }
    int threads() const { return int(workers_.size()) + 1; }

    void run(size_t pieces, const std::function<void(size_t)> &piece) {
        std::lock_guard<std::mutex> turn(call_);         // (one job at a time)
        auto job = std::make_shared<Job>();
        job->piece = &piece;
        job->pieces = pieces;
        {
            std::lock_guard<std::mutex> lock(m_);
            current_ = job;
            ++generation_;
        }
        wake_.notify_all();
        take(*job);                                     // the caller works too
        std::unique_lock<std::mutex> lock(m_);
        finished_.wait(lock, [&] { return job->done == job->pieces; });
        current_.reset();
    }

private:
    void take(Job &job) {
        for (;;) {
            const size_t k = job.next.fetch_add(1);
            if (k >= job.pieces)
                return;
            (*job.piece)(k);
            std::lock_guard<std::mutex> lock(m_);
            if (++job.done == job.pieces)
                finished_.notify_all();
        }
    }
    void work() {
        long seen = 0;
        for (;;) {
            std::shared_ptr<Job> job;
            {
                std::unique_lock<std::mutex> lock(m_);
                wake_.wait(lock, [&] { return stop_ || generation_ != seen; });
                if (stop_)
                    return;
                seen = generation_;
                job = current_;
            }
            if (job)
                take(*job);
        }
    }

    std::vector<std::thread> workers_;
    std::mutex m_, call_;
    std::condition_variable wake_, finished_;
    std::shared_ptr<Job> current_;
    long generation_ = 0;
    bool stop_ = false;
};

Pool &pool() {
    static Pool p;
    return p;
}

}  // namespace

int parallelThreads() { return pool().threads(); }

void parallelFor(size_t n, size_t minChunk, const std::function<void(size_t, size_t)> &fn) {
    if (n == 0)
        return;
    const size_t threads = size_t(parallelThreads());
    const size_t pieces = std::min(threads * 4, std::max<size_t>(1, n / std::max<size_t>(1, minChunk)));
    if (pieces <= 1 || threads <= 1) {
        fn(0, n);
        return;
    }
    const size_t size = (n + pieces - 1) / pieces;
    const std::function<void(size_t)> piece = [&](size_t k) {
        const size_t b = k * size, e = std::min(n, b + size);
        if (b < e)
            fn(b, e);
    };
    pool().run(pieces, piece);
}

}  // namespace flowy::physics
