#pragma once

#include <cstddef>
#include <memory>
#include <utility>

namespace detail {

class control_block_base {
public:
  void add_strong_ref() noexcept {
    ++_strong_refs;
  }

  void release_strong_ref() noexcept {
    if (--_strong_refs == 0) {
      destroy_data();
      release_weak_ref();
    }
  }

  std::size_t get_strong_ref() const noexcept {
    return _strong_refs;
  }

  void add_weak_ref() noexcept {
    ++_weak_refs;
  }

  void release_weak_ref() noexcept {
    if (--_weak_refs == 0) {
      delete this;
    }
  }

  std::size_t get_weak_ref() const noexcept {
    return _weak_refs;
  }

protected:
  virtual ~control_block_base() = default;
  virtual void destroy_data() noexcept = 0;

private:
  std::size_t _strong_refs = 1;
  std::size_t _weak_refs = 1;
};

template <typename T, typename Deleter>
class regular_control_block final : public control_block_base {
public:
  explicit regular_control_block(T* data, Deleter deleter = std::default_delete<T>())
      : _data(data)
      , _deleter(std::move(deleter)) {}

protected:
  void destroy_data() noexcept override {
    if (!_data) {
      return;
    }
    _deleter(_data);
  }

private:
  T* _data;
  [[no_unique_address]] Deleter _deleter = std::default_delete<T>();
};

template <typename T>
class inplace_control_block final : public control_block_base {
public:
  template <typename... Args>
  explicit inplace_control_block(Args&&... args)
      : _data(std::forward<Args>(args)...) {}

  T* get_data() noexcept {
    return &_data;
  }

  virtual ~inplace_control_block() {}

protected:
  void destroy_data() noexcept override {
    _data.~T();
  }

private:
  union {
    T _data;
  };
};

} // namespace detail

template <typename T>
class weak_ptr;

template <typename T>
class shared_ptr {
  using control_block = detail::control_block_base;

  template <typename Y>
  friend class shared_ptr;

  template <typename Y>
  friend class weak_ptr;

  friend class weak_ptr<T>;

public:
  shared_ptr() noexcept
      : _cb(nullptr)
      , _ptr(nullptr) {}

  shared_ptr(std::nullptr_t) noexcept
      : _cb(nullptr)
      , _ptr(nullptr) {}

  template <typename Y>
  explicit shared_ptr(Y* ptr)
    requires std::is_convertible_v<Y*, T*>
  try : _cb(new detail::regular_control_block<Y, std::default_delete<Y>>(ptr)), _ptr(ptr) {
  } catch (...) {
    delete ptr;
  }

  template <typename Y, typename Deleter>
  shared_ptr(Y* ptr, Deleter deleter) try
      : _cb(new detail::regular_control_block<Y, Deleter>(ptr, std::move(deleter)))
      , _ptr(ptr) {
  } catch (...) {
    if (ptr) {
      deleter(ptr);
      throw;
    }
  }

  template <typename Y>
  shared_ptr(const shared_ptr<Y>& other, T* ptr) noexcept
      : _cb(other._cb)
      , _ptr(ptr) {
    if (_cb) {
      _cb->add_strong_ref();
    }
  }

  template <typename Y>
  shared_ptr(shared_ptr<Y>&& other, T* ptr) noexcept
      : _cb(std::exchange(other._cb, nullptr))
      , _ptr(ptr) {
    other._ptr = nullptr;
  }

  shared_ptr(const shared_ptr& other) noexcept
      : _cb(other._cb)
      , _ptr(other._ptr) {
    if (_cb) {
      _cb->add_strong_ref();
    }
  }

  template <typename Y>
  shared_ptr(const shared_ptr<Y>& other) noexcept
    requires std::is_convertible_v<Y*, T*>
      : _cb(other._cb)
      , _ptr(static_cast<T*>(other._ptr)) {
    if (_cb) {
      _cb->add_strong_ref();
    }
  }

  shared_ptr(shared_ptr&& other) noexcept
      : _cb(std::exchange(other._cb, nullptr))
      , _ptr(std::exchange(other._ptr, nullptr)) {}

  template <typename Y>
  shared_ptr(shared_ptr<Y>&& other) noexcept
      : _cb(std::exchange(other._cb, nullptr))
      , _ptr(std::exchange(other._ptr, nullptr)) {}

  template <typename Y>
  explicit shared_ptr(const weak_ptr<Y>& other)
      : _cb(other._cb)
      , _ptr(other._ptr) {
    if (_cb) {
      _cb->add_strong_ref();
    } else {
      _cb = nullptr;
      _ptr = nullptr;
    }
  }

  shared_ptr& operator=(const shared_ptr& other) noexcept {
    if (this == &other) {
      return *this;
    }
    if (_cb && _cb->get_strong_ref() == 1) {
      reset();
    }
    shared_ptr<T>(other).swap(*this);
    return *this;
  }

  template <typename Y>
  shared_ptr& operator=(const shared_ptr<Y>& other) noexcept {
    if (this->_cb == other._cb && this->_ptr == other._ptr) {
      return *this;
    }
    if (_cb && _cb->get_strong_ref() == 1) {
      reset();
    }
    shared_ptr<T>(other).swap(*this);
    return *this;
  }

  shared_ptr& operator=(shared_ptr&& other) noexcept {
    if (this == &other) {
      return *this;
    }
    if (_cb && _cb->get_strong_ref() == 1) {
      reset();
    }
    shared_ptr<T>(std::move(other)).swap(*this);
    return *this;
  }

  template <typename Y>
  shared_ptr& operator=(shared_ptr<Y>&& other) noexcept {
    if (this->_cb == other._cb && this->_ptr == other._ptr) {
      return *this;
    }
    if (_cb && _cb->get_strong_ref() == 1) {
      reset();
    }
    shared_ptr<T>(std::move(other)).swap(*this);
    return *this;
  }

  ~shared_ptr() noexcept {
    if (!_cb) {
      return;
    }
    _cb->release_strong_ref();
  }

  T* get() const noexcept {
    return _ptr;
  }

  operator bool() const noexcept {
    return _ptr != nullptr;
  }

  T& operator*() const noexcept {
    return *get();
  }

  T* operator->() const noexcept {
    return get();
  }

  std::size_t use_count() const noexcept {
    return _cb ? _cb->get_strong_ref() : 0;
  }

  void reset() noexcept {
    shared_ptr().swap(*this);
  }

  template <typename Y>
  void reset(Y* new_ptr) {
    shared_ptr<Y>(std::move(new_ptr)).swap(*this);
  }

  template <typename Y, typename Deleter>
  void reset(Y* new_ptr, Deleter deleter) {
    shared_ptr<Y>(std::move(new_ptr), std::move(deleter)).swap(*this);
  }

  template <typename Y>
  friend bool operator==(const std::shared_ptr<T>& lhs, const std::shared_ptr<Y>& rhs) noexcept {
    return lhs.get() == rhs.get();
  }

  template <typename Y>
  friend bool operator!=(const std::shared_ptr<T>& lhs, const std::shared_ptr<Y>& rhs) noexcept {
    return !(lhs == rhs);
  }

  template <typename Y>
  bool operator!=(const shared_ptr<Y>& rhs) const noexcept {
    return !(*this == rhs);
  }

  template <typename Y>
  bool operator==(const shared_ptr<Y>& rhs) const noexcept {
    return this->get() == rhs.get();
  }

  std::strong_ordering operator<=>(std::nullptr_t) const noexcept {
    return std::compare_three_way{}(get(), nullptr);
  }

  friend std::strong_ordering operator<=>(std::nullptr_t, const shared_ptr& rhs) noexcept {
    return std::compare_three_way{}(nullptr, rhs.get());
  }

  bool operator==(std::nullptr_t) const noexcept {
    return _ptr == nullptr;
  }

  friend bool operator==(std::nullptr_t, const shared_ptr& rhs) noexcept {
    return rhs._ptr == nullptr;
  }

  template <typename Y>
  void swap(shared_ptr<Y>& other) noexcept
    requires (std::is_convertible_v<Y*, T*> || std::is_convertible_v<T*, Y*>)
  {
    std::swap(this->_cb, other._cb);
    auto temp = this->_ptr;
    this->_ptr = static_cast<T*>(other._ptr);
    other._ptr = static_cast<Y*>(temp);
  }

  void swap(shared_ptr& other) noexcept {
    std::swap(this->_cb, other._cb);
    std::swap(this->_ptr, other._ptr);
  }

  void swap(shared_ptr&& other) noexcept {
    std::swap(this->_cb, other._cb);
    std::swap(this->_ptr, other._ptr);
  }

private:
  control_block* _cb;
  T* _ptr;
};

template <typename T>
class weak_ptr {
  using control_block = detail::control_block_base;

  template <typename Y>
  friend class weak_ptr;

  template <typename Y>
  friend class shared_ptr;

  friend class shared_ptr<T>;

public:
  weak_ptr() noexcept
      : _cb(nullptr)
      , _ptr(nullptr) {}

  template <typename Y>
  weak_ptr(const shared_ptr<Y>& other) noexcept
      : _cb(other._cb)
      , _ptr(other._ptr) {
    if (_cb) {
      _cb->add_weak_ref();
    }
  }

  weak_ptr(const weak_ptr& other) noexcept
      : _cb(other._cb)
      , _ptr(other._ptr) {
    if (_cb) {
      _cb->add_weak_ref();
    }
  }

  template <typename Y>
  weak_ptr(const weak_ptr<Y>& other) noexcept
      : _cb(other._cb)
      , _ptr(other._ptr) {
    if (_cb) {
      _cb->add_weak_ref();
    }
  }

  weak_ptr(weak_ptr&& other) noexcept
      : _cb(std::exchange(other._cb, nullptr))
      , _ptr(std::exchange(other._ptr, nullptr)) {}

  template <typename Y>
  weak_ptr(weak_ptr<Y>&& other) noexcept
      : _cb(std::exchange(other._cb, nullptr))
      , _ptr(std::exchange(other._ptr, nullptr)) {}

  template <typename Y>
  weak_ptr& operator=(const shared_ptr<Y>& other) noexcept {
    if (_cb != other._cb || _ptr != other._ptr) {
      weak_ptr<T>(other).swap(*this);
    }
    return *this;
  }

  weak_ptr& operator=(const weak_ptr& other) noexcept {
    if (_cb == other._cb && _ptr == other._ptr) {
      return *this;
    }
    weak_ptr<T>(std::move(other)).swap(*this);
    return *this;
  }

  template <typename Y>
  weak_ptr& operator=(const weak_ptr<Y>& other) noexcept {
    if (_cb == other._cb && _ptr == other._ptr) {
      return *this;
    }
    weak_ptr<T>(std::move(other)).swap(*this);
    return *this;
  }

  weak_ptr& operator=(weak_ptr&& other) noexcept {
    if (_cb == other._cb) {
      return *this;
    }
    weak_ptr<T>(std::move(other)).swap(*this);
    return *this;
  }

  template <typename Y>
  weak_ptr& operator=(weak_ptr<Y>&& other) noexcept {
    if (_cb == other._cb) {
      return *this;
    }
    weak_ptr<T>(std::move(other)).swap(*this);
    return *this;
  }

  ~weak_ptr() {
    if (!_cb) {
      return;
    }
    _cb->release_weak_ref();
  }

  std::size_t use_count() const noexcept {
    return _cb ? _cb->get_strong_ref() : 0;
  }

  bool expired() const noexcept {
    return use_count() == 0;
  }

  shared_ptr<T> lock() const noexcept {
    return expired() ? shared_ptr<T>() : shared_ptr<T>(*this);
  }

  void reset() noexcept {
    weak_ptr().swap(*this);
  }

  template <typename Y>
  void swap(weak_ptr<Y>& other) noexcept {
    std::swap(this->_cb, other._cb);
    std::swap(this->_ptr, other._ptr);
  }

  void swap(weak_ptr& other) noexcept {
    std::swap(this->_cb, other._cb);
    std::swap(this->_ptr, other._ptr);
  }

  void swap(weak_ptr&& other) noexcept {
    std::swap(this->_cb, other._cb);
    std::swap(this->_ptr, other._ptr);
  }

private:
  control_block* _cb;
  T* _ptr;
};

template <typename T, typename... Args>
shared_ptr<T> make_shared(Args&&... args) {
  auto* cb = new detail::inplace_control_block<T>(std::forward<Args>(args)...);
  return shared_ptr<T>(cb->get_data(), [cb](T* ptr) {
    if (ptr) {
      ptr->~T();
      delete cb;
    }
  });
}
