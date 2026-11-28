#ifndef CLST_COMMON_THREAD_POOL_HPP
#define CLST_COMMON_THREAD_POOL_HPP

#include <thread>
#include <concepts>
#include <type_traits>
#include <cstddef>  // max_align_t

#if HAVE_MOVE_ONLY_FUNCTION
#include <functional>
#else
#include <boost/compat/move_only_function.hpp>
#endif

/**
 * Thread pool class.
 * @tparam Bounded Whether the internal task queue has a maximum size.
 */
template<bool Bounded>
class ThreadPool {
public:

    /**
     * Constructs a bounded thread pool, with an upper limit on task queue size.
     */
    ThreadPool(std::size_t nb_threads, std::size_t max_jobs) //NOLINT(cppcoreguidelines-pro-type-member-init)
    requires (Bounded)
    {
        init_impl(nb_threads, max_jobs);
        start_workers(nb_threads);
    }

    /**
     * Constructs an unbounded thread pool, with no upper limit on task queue size.
     */
    ThreadPool(std::size_t nb_threads) //NOLINT(cppcoreguidelines-pro-type-member-init)
    requires (!Bounded)
    {
        init_impl(nb_threads);
        start_workers(nb_threads);
    }

    /**
     * Initialize workers with a custom callable.
     * `init_fn` must be copyable.
     */
    template<typename F>
    requires std::invocable<F> && std::copy_constructible<F> && Bounded
    ThreadPool(const F& init_fn, std::size_t nb_threads, std::size_t max_jobs) //NOLINT(cppcoreguidelines-pro-type-member-init)
    {
        init_impl(nb_threads, max_jobs);
        start_workers(init_fn, nb_threads);
    }

    template<typename F>
    requires std::invocable<F> && std::copy_constructible<F> && (!Bounded)
    ThreadPool(const F& init_fn, std::size_t nb_threads) //NOLINT(cppcoreguidelines-pro-type-member-init)
    {
        init_impl(nb_threads);
        start_workers(init_fn, nb_threads);
    }

    // Not copyable or movable.
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    /**
     * Destructor.
     * Wait for all tasks to finish, then join the threads.
     */
    ~ThreadPool() noexcept;

    /**
     * Request to stop the pool.
     * Remaining tasks will continue to run. Enqueuing is blocked.
     */
    void stop();

    /**
     * Request to stop the pool immediately. Discards tasks in the queue.
     */
    void stop_now();

    /**
     * Wait for all tasks to finish.
     */
    void wait_all();

    /**
     * Enqueue a task
     *
     * @return Returns `false` if pool is stopped and therefore the task cannot be enqueued.
     */
    template<typename F>
    bool enqueue(F&& f)
    {
        return enqueue_task(std::forward<F>(f));
    }

    static constexpr auto is_bounded = Bounded;

private:
#ifdef _WIN32
    static constexpr auto impl_size = Bounded ? 400 : 320;
#else
    static constexpr auto impl_size = Bounded ? 296 : 264;
#endif
    static constexpr auto impl_align = alignof(std::max_align_t);
    alignas(impl_align) unsigned char storage_[impl_size]; // inline PIMPL storage

    struct Impl;
    Impl& impl() noexcept;
    Impl* init_impl(std::size_t nb_threads, std::size_t max_jobs) requires (Bounded);
    Impl* init_impl(std::size_t nb_threads) requires (!Bounded);

#if HAVE_MOVE_ONLY_FUNCTION
    using Task = std::move_only_function<void() &>;
#else
    using Task = boost::compat::move_only_function<void() &>;
#endif

    void add_worker(std::thread&&) noexcept;
    bool enqueue_task(Task&&);
    void worker_loop();

    void start_workers(std::size_t nb_threads) noexcept
    {
        for (std::size_t i = 0; i < nb_threads; ++i) {
            add_worker(std::thread([this] { worker_loop(); }));
        }
    }

    template<typename F>
    void start_workers(const F& init_fn, std::size_t nb_threads) noexcept(std::is_nothrow_copy_constructible_v<F> && std::is_nothrow_invocable_v<F>)
    {
        for (std::size_t i = 0; i < nb_threads; ++i) {
            add_worker(std::thread([this, init_fn] { // init_fn must be copyable
                init_fn();
                worker_loop();
            }));
        }
    }
};

// CTAD guides
ThreadPool(std::size_t, std::size_t) -> ThreadPool<true>;
ThreadPool(std::size_t) -> ThreadPool<false>;
template<std::invocable F>
ThreadPool(const F&, std::size_t, std::size_t) -> ThreadPool<true>;
template<std::invocable F>
ThreadPool(const F&, std::size_t) -> ThreadPool<false>;

extern template class ThreadPool<true>;
extern template class ThreadPool<false>;

// Alias
using TPool = ThreadPool<true>;
using UTPool = ThreadPool<false>;

#endif /* CLST_COMMON_THREAD_POOL_HPP */
