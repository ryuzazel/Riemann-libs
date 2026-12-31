// Riemann client for C++17: a thin wrapper over riemann.c (add riemann.c / riemann.h to your build).
//
//   #include "riemann.hpp"
//   std::string json = riemann::fetch("ak_<auth>.<secret>");                  // default server
//   std::string json = riemann::fetch("ak_...", "https://my-server");         // explicit server
//   std::string json = riemann::fetch();                                      // RIEMANN_KEY / RIEMANN_SERVER
//
//   riemann::Json data = riemann::data(key, server);      // CnR riemann():  data[0]["price"].number()
//   riemann::Json now  = riemann::last(key, server);      // CnR riemannLast()
//   riemann::Watcher w = riemann::watch(key, server);     // CnR riemannWatch(); watch_last() too
//   riemann::Json ev   = w.next(1000);                    // ev["type"] == "idle" on timeout
//   w.listen([](const riemann::Json &ev) { return true; });  // false stops
//   riemann::Json r    = w.latest();                      // watch_last() handles only
//   (the watcher closes itself when destroyed; close() does it earlier)
//
// Throws riemann::Error on failure. Binary lookup: see riemann.h.
#pragma once
#include <cstdlib>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include "riemann.h"

namespace riemann {

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

inline std::string fetch(const std::string &key = "", const std::string &server = "") {
  char err[512] = {0};
  std::unique_ptr<char, void (*)(void *)> out(
      riemann_fetch(key.empty() ? nullptr : key.c_str(), server.empty() ? nullptr : server.c_str(), err, sizeof err),
      std::free);
  if (!out) throw Error(err[0] ? err : "fetch failed");
  return std::string(out.get());
}

/** A JSON value (or a part of one). Cheap to copy: parts share the whole document. */
class Json {
 public:
  Json() = default;
  explicit Json(riemann_json *root) : doc_(root, riemann_json_free), v_(root) {}
  explicit operator bool() const { return v_ != nullptr; }
  riemann_type type() const { return v_ ? v_->type : RIEMANN_NULL; }
  Json operator[](const char *key) const { return Json(doc_, riemann_json_get(v_, key)); }
  Json operator[](std::size_t i) const { return Json(doc_, riemann_json_at(v_, i)); }
  Json operator[](int i) const { return (*this)[static_cast<std::size_t>(i)]; }
  std::size_t size() const { return riemann_json_len(v_); }
  double number() const { return riemann_json_number(v_); }
  std::string str() const { char b[64]; return riemann_json_text(v_, b, sizeof b); }

 private:
  Json(std::shared_ptr<riemann_json> doc, const riemann_json *v) : doc_(std::move(doc)), v_(v) {}
  std::shared_ptr<riemann_json> doc_;
  const riemann_json *v_ = nullptr;
};

namespace detail {
inline const char *opt(const std::string &s) { return s.empty() ? nullptr : s.c_str(); }
inline Json wrap(riemann_json *v) {
  if (!v) throw Error(riemann_error());
  return Json(v);
}
}  // namespace detail

inline Json data(const std::string &key = "", const std::string &server = "") {
  return detail::wrap(riemann_data(detail::opt(key), detail::opt(server)));
}
inline Json last(const std::string &key = "", const std::string &server = "") {
  return detail::wrap(riemann_last(detail::opt(key), detail::opt(server)));
}

class Watcher {
 public:
  explicit Watcher(riemann_watcher *w) : w_(w, riemann_close) {
    if (!w) throw Error(riemann_error());
  }
  Json next(long timeout_ms = -1) { return detail::wrap(riemann_next(handle(), timeout_ms)); }
  Json latest(long timeout_ms = -1) { return detail::wrap(riemann_latest(handle(), timeout_ms)); }
  void listen(const std::function<bool(const Json &)> &on_event) {
    while (on_event(next())) {}
  }
  void close() { w_.reset(); }

 private:
  riemann_watcher *handle() const {
    if (!w_) throw Error("the watcher is closed");
    return w_.get();
  }
  std::unique_ptr<riemann_watcher, void (*)(riemann_watcher *)> w_;
};

/** since: data version to resume after, or -1 for "now". */
inline Watcher watch(const std::string &key = "", const std::string &server = "", bool snapshot = false, long since = -1) {
  return Watcher(riemann_watch(detail::opt(key), detail::opt(server), snapshot, since));
}
inline Watcher watch_last(const std::string &key = "", const std::string &server = "") {
  return Watcher(riemann_watch_last(detail::opt(key), detail::opt(server)));
}

}  // namespace riemann
