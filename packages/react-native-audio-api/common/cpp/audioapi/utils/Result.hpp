#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace audioapi {

template <typename T>
struct Ok_wrapper {
  T value;
};

template <typename E>
struct Err_wrapper {
  E value;
};

template <typename T>
auto Ok(T &&value) {
  return Ok_wrapper<std::decay_t<T>>{std::forward<T>(value)};
}

template <typename E>
auto Err(E &&error) {
  return Err_wrapper<std::decay_t<E>>{std::forward<E>(error)};
}

struct NoneType {};
inline constexpr NoneType None{};

/// @brief A Result type that can represent either a success (Ok) or an error (Err).
/// @tparam T value type for success
/// @tparam E error type for failure
/// @note Specializations for void T and/or void E are not provided. Use NoneType instead.
/// Design inspired by Rust's Result type.
/// https://doc.rust-lang.org/std/result/
///
/// Callbacks passed to the methods below may take no parameter when they do not need the value.
///
/// @example
/// /// Creating an Ok Result and mapping its error:
/// Result<int, std::string> res = Result<int, int>::Err(404)
///   .map_err<std::string>([](auto code){
///      return "Error code: " + std::to_string(code);
///    });
///
template <typename T = NoneType, typename E = NoneType>
class [[nodiscard]] Result {
  static constexpr size_t OK_INDEX = 0;
  static constexpr size_t ERR_INDEX = 1;

  template <typename F, typename V>
  static decltype(auto) call(F &&func, V &&value) {
    if constexpr (std::is_invocable_v<F, V>) {
      return std::forward<F>(func)(std::forward<V>(value));
    } else {
      return std::forward<F>(func)();
    }
  }

  template <typename F, typename V>
  using CallResult = decltype(call(std::declval<F>(), std::declval<V>()));

 public:
  template <typename U>
    requires std::is_constructible_v<T, U>
  Result(Ok_wrapper<U> &&ok) // NOLINT(cppcoreguidelines-explicit-constructor)
      : storage_(std::in_place_index<OK_INDEX>, std::move(ok).value) {}

  template <typename F>
    requires std::is_constructible_v<E, F>
  Result(Err_wrapper<F> &&err) // NOLINT(cppcoreguidelines-explicit-constructor)
      : storage_(std::in_place_index<ERR_INDEX>, std::move(err).value) {}

  /// @brief Creates a success Result.
  static Result<T, E> Ok(const T &value) {
    return Ok_wrapper<T>{value};
  }

  /// @brief Creates a success Result from an rvalue.
  static Result<T, E> Ok(T &&value) {
    return Ok_wrapper<T>{std::move(value)};
  }

  /// @brief Creates an error Result.
  static Result<T, E> Err(const E &error) {
    return Err_wrapper<E>{error};
  }

  /// @brief Creates an error Result from an rvalue.
  static Result<T, E> Err(E &&error) {
    return Err_wrapper<E>{std::move(error)};
  }

  /// @brief Returns true if the result is Ok.
  [[nodiscard]] bool is_ok() const {
    return storage_.index() == OK_INDEX;
  }

  /// @brief Returns true if the result is Err.
  [[nodiscard]] bool is_err() const {
    return !is_ok();
  }

  /// @brief Returns the contained Ok value, consuming the Result.
  /// @throws std::runtime_error if the value is an Err.
  [[nodiscard]] T expect(std::string_view msg) && {
    if (!is_ok()) {
      throw std::runtime_error(std::string(msg));
    }
    return std::move(std::get<OK_INDEX>(storage_));
  }

  /// @brief Returns the contained Ok value.
  /// @throws std::runtime_error if the value is an Err.
  [[nodiscard]] const T &expect(std::string_view msg) const & {
    if (!is_ok()) {
      throw std::runtime_error(std::string(msg));
    }
    return std::get<OK_INDEX>(storage_);
  }

  /// @brief Returns the contained Ok value, consuming the Result.
  /// @throws std::runtime_error if the value is an Err.
  [[nodiscard]] T unwrap() && {
    return std::move(*this).expect("Called unwrap on an Err value");
  }

  /// @brief Returns the contained Ok value.
  /// @throws std::runtime_error if the value is an Err.
  [[nodiscard]] const T &unwrap() const & {
    return expect("Called unwrap on an Err value");
  }

  /// @brief Returns the contained Ok value or a default. Consumes self.
  [[nodiscard]] T unwrap_or(T &&default_value) && {
    if (is_ok()) {
      return std::move(std::get<OK_INDEX>(storage_));
    }
    return std::move(default_value);
  }

  /// @brief Returns a copy of the contained Ok value or a default.
  [[nodiscard]] T unwrap_or(T default_value) const & {
    if (is_ok()) {
      return std::get<OK_INDEX>(storage_);
    }
    return default_value;
  }

  /// @brief Returns the contained Ok value or computes it from a closure. Consumes self.
  template <typename F>
  [[nodiscard]] T unwrap_or_else(F &&err_func) && {
    if (is_ok()) {
      return std::move(std::get<OK_INDEX>(storage_));
    }
    return call(std::forward<F>(err_func), std::move(std::get<ERR_INDEX>(storage_)));
  }

  /// @brief Returns a copy of the contained Ok value or computes it from a closure.
  template <typename F>
  [[nodiscard]] T unwrap_or_else(F &&err_func) const & {
    if (is_ok()) {
      return std::get<OK_INDEX>(storage_);
    }
    return call(std::forward<F>(err_func), std::get<ERR_INDEX>(storage_));
  }

  /// @brief Returns the contained Err value, consuming the Result.
  /// @throws std::runtime_error if the value is Ok.
  [[nodiscard]] E unwrap_err() && {
    return std::move(*this).expect_err("Called unwrap_err on an Ok value");
  }

  /// @brief Returns the contained Err value.
  /// @throws std::runtime_error if the value is Ok.
  [[nodiscard]] const E &unwrap_err() const & {
    return expect_err("Called unwrap_err on an Ok value");
  }

  /// @brief Returns the contained Err value, consuming the Result.
  /// @throws std::runtime_error if the value is Ok.
  [[nodiscard]] E expect_err(std::string_view msg) && {
    if (is_ok()) {
      throw std::runtime_error(std::string(msg));
    }
    return std::move(std::get<ERR_INDEX>(storage_));
  }

  /// @brief Returns the contained Err value.
  /// @throws std::runtime_error if the value is Ok.
  [[nodiscard]] const E &expect_err(std::string_view msg) const & {
    if (is_ok()) {
      throw std::runtime_error(std::string(msg));
    }
    return std::get<ERR_INDEX>(storage_);
  }

  /// @brief Maps a Result<T, E> to Result<U, E> by applying a function to a contained Ok value.
  template <typename F>
  [[nodiscard]] auto map(F &&ok_func) && {
    using U = CallResult<F, T>;
    using ResultType = Result<U, E>;
    if (is_ok()) {
      return ResultType::Ok(
          call(std::forward<F>(ok_func), std::move(std::get<OK_INDEX>(storage_))));
    }
    return ResultType::Err(std::move(std::get<ERR_INDEX>(storage_)));
  }

  /// @brief Maps a Result<T, E> to Result<T, F> by applying a function to a contained Err value.
  template <typename F>
  [[nodiscard]] auto map_err(F &&err_func) && {
    using U = CallResult<F, E>;
    using ResultType = Result<T, U>;
    if (is_ok()) {
      return ResultType::Ok(std::move(std::get<OK_INDEX>(storage_)));
    }
    return ResultType::Err(
        call(std::forward<F>(err_func), std::move(std::get<ERR_INDEX>(storage_))));
  }

  /// @brief Puts @p prefix in front of a contained error message.
  [[nodiscard]] Result prefix_err(std::string_view prefix) &&
    requires std::is_same_v<E, std::string>
  {
    if (is_err()) {
      std::get<ERR_INDEX>(storage_).insert(0, prefix);
    }
    return std::move(*this);
  }

  /// @brief Calls a function with a contained Err value, for side effects such as cleanup.
  template <typename F>
  [[nodiscard]] Result inspect_err(F &&err_func) && {
    if (is_err()) {
      call(std::forward<F>(err_func), std::as_const(std::get<ERR_INDEX>(storage_)));
    }
    return std::move(*this);
  }

  /// @brief Returns the provided default (if Err), or applies a function to the contained value (if Ok).
  template <typename F, typename U>
  [[nodiscard]] auto map_or(F &&ok_func, U &&default_value) && {
    if (is_ok()) {
      return call(std::forward<F>(ok_func), std::move(std::get<OK_INDEX>(storage_)));
    }
    return std::forward<U>(default_value);
  }

  /// @brief Maps a Result<T, E> to U by applying fallback function default to a contained Err value, or function f to a contained Ok value.
  template <typename FT, typename FE>
  [[nodiscard]] auto map_or_else(FT &&ok_func, FE &&err_func) && {
    if (is_ok()) {
      return call(std::forward<FT>(ok_func), std::move(std::get<OK_INDEX>(storage_)));
    }
    return call(std::forward<FE>(err_func), std::move(std::get<ERR_INDEX>(storage_)));
  }

  /// @brief Calls the provided closure with the contained Ok value, if any, otherwise returns the Err value of self.
  /// @tparam for Result<T,E> F is a closure that takes T and returns Result<TNew, E>
  template <typename F>
  [[nodiscard]] auto and_then(F &&ok_func) && {
    using ResultType = CallResult<F, T>;
    if (is_ok()) {
      return call(std::forward<F>(ok_func), std::move(std::get<OK_INDEX>(storage_)));
    }
    return ResultType::Err(std::move(std::get<ERR_INDEX>(storage_)));
  }

  /// @brief Calls the provided closure with the contained Err value, if any, otherwise returns the Ok value of self.
  /// @tparam for Result<T,E> F is a closure that takes E and returns Result<T, ENew>
  template <typename F>
  [[nodiscard]] auto or_else(F &&err_func) && {
    using ResultType = CallResult<F, E>;
    if (is_ok()) {
      return ResultType::Ok(std::move(std::get<OK_INDEX>(storage_)));
    }
    return call(std::forward<F>(err_func), std::move(std::get<ERR_INDEX>(storage_)));
  }

 private:
  // Selected by index, not by type: T and E can be the same type.
  std::variant<T, E> storage_;
};

template <typename T>
inline constexpr bool isResult = false;

template <typename T, typename E>
inline constexpr bool isResult<Result<T, E>> = true;

template <typename T>
concept ResultConcept = isResult<std::remove_cvref_t<T>>;

} // namespace audioapi
