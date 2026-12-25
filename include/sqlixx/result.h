// Result<T> and Status: explicit error propagation without exceptions.
#ifndef SQLIXX_RESULT_H_
#define SQLIXX_RESULT_H_

#include <utility>
#include <variant>

#include "sqlixx/error.h"

namespace sqlixx {

namespace detail {
// Terminates the process for a violated precondition, e.g. value() on a failed Result.
[[noreturn]] void FailPrecondition(const char* message) noexcept;
}  // namespace detail

// Either a value of type T or an Error. Accessing the wrong alternative is a programming error
// and terminates the process.
//
//   Result<Connection> db = Connection::Open(params);
//   if (!db.ok()) return db.error();
template <class T>
class [[nodiscard]] Result {
 public:
    Result(T value) : state_(std::in_place_index<0>, std::move(value)) {}      // NOLINT
    Result(Error error) : state_(std::in_place_index<1>, std::move(error)) {}  // NOLINT

    [[nodiscard]] bool ok() const noexcept { return state_.index() == 0; }
    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] T& value() & {
        RequireValue();
        return std::get<0>(state_);
    }
    [[nodiscard]] const T& value() const& {
        RequireValue();
        return std::get<0>(state_);
    }
    [[nodiscard]] T&& value() && {
        RequireValue();
        return std::get<0>(std::move(state_));
    }
    T& operator*() & { return value(); }
    const T& operator*() const& { return value(); }
    T&& operator*() && { return std::move(*this).value(); }
    T* operator->() { return &value(); }
    const T* operator->() const { return &value(); }

    [[nodiscard]] const Error& error() const& {
        if (ok()) detail::FailPrecondition("Result::error() called on a value");
        return std::get<1>(state_);
    }

 private:
    void RequireValue() const {
        if (!ok()) detail::FailPrecondition("Result::value() called on an error");
    }

    std::variant<T, Error> state_;
};

// Success or an Error.
template <>
class [[nodiscard]] Result<void> {
 public:
    Result() = default;
    Result(Error error) : error_(std::move(error)), failed_(true) {}  // NOLINT

    [[nodiscard]] bool ok() const noexcept { return !failed_; }
    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] const Error& error() const& {
        if (!failed_) detail::FailPrecondition("Status::error() called on success");
        return error_;
    }

 private:
    Error error_{StatusCode::kOk, ""};
    bool failed_ = false;
};

using Status = Result<void>;

[[nodiscard]] inline Status OkStatus() {
    return Status();
}

}  // namespace sqlixx

#endif  // SQLIXX_RESULT_H_
