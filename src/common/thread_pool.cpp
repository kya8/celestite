#include "thread_pool.hpp"
#include <vector>
#include <deque>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <type_traits>
#include <new>
#include <boost/circular_buffer.hpp>
#include "scope_guard.hpp"

namespace {

template<bool Bounded>
struct BoundedMembers {
};

template<>
struct BoundedMembers<true> {
    std::size_t max_jobs; // Runtime upper limit of stored tasks.
    std::condition_variable cond_enqueue{}; // Signals that enqueuing threads should continue.
};

} // namespace

template<bool Bounded>
struct ThreadPool<Bounded>::Impl : BoundedMembers<Bounded>{
    using Queue = std::conditional_t<Bounded, boost::circular_buffer<Task>, std::deque<Task>>;
    Queue tasks;
    std::vector<std::thread> workers{};

    std::mutex mutex{};
    std::condition_variable cond_work{}; // Signals worker threads to continue.
    bool stop = false;                // Whether workers shall stop.

    std::size_t nb_working = 0;            // Number of worker threads that are working on the task.
    std::condition_variable cond_all_done{}; // Signals that task queue is empty and no worker thread is working.
};

template<bool B>
ThreadPool<B>::Impl& ThreadPool<B>::impl() noexcept
{
    return *std::launder(reinterpret_cast<Impl*>(storage_));
}

template<bool B>
ThreadPool<B>::ThreadPool(nullptr_t, std::size_t nb_threads, std::size_t max_jobs)
requires (B)
{
    static_assert(sizeof(Impl) <= impl_size);
    static_assert(alignof(Impl) <= impl_align);
    const auto p = ::new (storage_) Impl{ {max_jobs}, typename Impl::Queue{max_jobs} };
    // `reserve` can throw, so make sure the placed Impl object is cleaned-up if that happens.
    clst::util::ScopeExit sg([p] {
        p->~Impl();
    });
    p->workers.reserve(nb_threads);
    sg.release();
}

template<bool B>
ThreadPool<B>::ThreadPool(nullptr_t, std::size_t nb_threads)
requires (!B)
{
    static_assert(sizeof(Impl) <= impl_size);
    static_assert(alignof(Impl) <= impl_align);
    const auto p = ::new (storage_) Impl{};
    clst::util::ScopeExit sg([p]{
        p->~Impl();
    });
    p->workers.reserve(nb_threads);
    sg.release();
}

template<bool B>
ThreadPool<B>::~ThreadPool() noexcept
{
    auto& im = impl();
    stop();
    for (auto& worker : im.workers) {
        worker.join();
    }
    impl().~Impl();
}

template<bool B>
void
ThreadPool<B>::stop()
{
    auto& im = impl();
    {
        std::lock_guard lk(im.mutex);
        im.stop = true;
    }
    im.cond_work.notify_all();
    if constexpr (B) {
        im.cond_enqueue.notify_all();
    }
}

template<bool B>
void
ThreadPool<B>::stop_now()
{
    auto& im = impl();
    {
        std::lock_guard lk(im.mutex);
        im.stop = true;
        im.tasks.clear();
        if (im.nb_working == 0) {
            im.cond_all_done.notify_all();
        }
    }
    im.cond_work.notify_all();
    if constexpr (B) {
        im.cond_enqueue.notify_all();
    }
}

template<bool B>
void
ThreadPool<B>::wait_all()
{
    auto& im = impl();
    std::unique_lock lk(im.mutex);
    im.cond_all_done.wait(lk, [&] {
        return im.nb_working == 0 && im.tasks.empty();
    });
}

template<bool B>
bool ThreadPool<B>::enqueue_task(ThreadPool::Task&& task)
{
    auto& im = impl();
    {
        using LockT = std::conditional_t<B, std::unique_lock<std::mutex>, std::lock_guard<std::mutex>>;
        LockT lk(im.mutex);
        if constexpr (B) {
            im.cond_enqueue.wait(lk, [&] {
                return (im.tasks.size() < im.max_jobs) || im.stop;
            });
        }
        if (im.stop) {
            return false;
        }
        im.tasks.push_back(std::move(task));
    }
    im.cond_work.notify_one();
    return true;
}

template<bool B>
void ThreadPool<B>::add_worker(std::thread && t) noexcept
{
    impl().workers.push_back(std::move(t));
}

template<bool B>
void ThreadPool<B>::worker_loop()
{
    auto& im = impl();
    for (;;) {
        Task task;
        {
            std::unique_lock lk(im.mutex);
            im.cond_work.wait(lk, [&] {
                return im.stop || !im.tasks.empty();
            });
            if (im.tasks.empty()) {
                return;
            }
            task = std::move(im.tasks.front());
            im.tasks.pop_front();
            im.nb_working += 1;
        }
        if constexpr (B) {
            im.cond_enqueue.notify_one();
        }

        task();

        {
            std::lock_guard lk(im.mutex);
            if (--im.nb_working == 0) {
                im.cond_all_done.notify_all();
            }
        }
    }
}

template class ThreadPool<true>;
template class ThreadPool<false>;
