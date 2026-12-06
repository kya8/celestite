#ifndef CLST_COMMON_SCOPE_GUARD_HPP
#define CLST_COMMON_SCOPE_GUARD_HPP

#include <utility> // std::forward


namespace clst::util {

namespace detail {

template<bool>
class ScopeFlag{};

template<>
class ScopeFlag<true>{
protected:
    bool should_run_ = true;
public:
    // Set the null flag so the callable won't run on destruction.
    void release() noexcept {
        should_run_ = false;
    }
};

template<bool HasFlag, typename F>
class ScopeGuardImpl : public ScopeFlag<HasFlag> {
public:
    constexpr ScopeGuardImpl(F&& f) noexcept(noexcept(F(std::forward<F>(f)))) : func_(std::forward<F>(f)) {}
    ~ScopeGuardImpl() noexcept {
        if constexpr (HasFlag) {
            if (!this->should_run_) {
                return;
            }
        }
        std::forward<F>(func_)();
    }

    // ScopeGuard should not be copied or moved.
    ScopeGuardImpl(const ScopeGuardImpl&) = delete;
    ScopeGuardImpl& operator=(const ScopeGuardImpl&) = delete;
    ScopeGuardImpl(ScopeGuardImpl&&) = delete;
    ScopeGuardImpl& operator=(ScopeGuardImpl&&) = delete;

private:
    F func_;
};

} // namespace detail

template<typename F>
class ScopeGuard : public detail::ScopeGuardImpl<false, F> {
public:
    using detail::ScopeGuardImpl<false, F>::ScopeGuardImpl;
};

// Adds a flag so the user could skip running the wrapped callable,
// e.g., when exiting successfully.
template<typename F>
class ScopeExit : public detail::ScopeGuardImpl<true, F> {
public:
    using detail::ScopeGuardImpl<true, F>::ScopeGuardImpl;
};

// CTAD guide
// rvalue -> value(move in); lvalue -> lvalue ref
template<typename T>
ScopeGuard(T&&) -> ScopeGuard<T>;

template<typename T>
ScopeExit(T&&) -> ScopeExit<T>;

} // namespace clst::util


#endif /* CLST_COMMON_SCOPE_GUARD_HPP */
