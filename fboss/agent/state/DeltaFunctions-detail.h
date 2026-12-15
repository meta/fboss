/*
 *  Copyright (c) 2004-present, Facebook, Inc.
 *  All rights reserved.
 *
 *  This source code is licensed under the BSD-style license found in the
 *  LICENSE file in the root directory of this source tree. An additional grant
 *  of patent rights can be found in the PATENTS file in the same directory.
 *
 */
#pragma once

#include <concepts>
#include <functional>
#include <type_traits>

/*
 * This file contains template helpers for implementing DeltaFunctions.
 */

namespace facebook::fboss {

namespace DeltaFunctions {
namespace detail {

template <typename Fn, typename... Args>
using CallbackResult = std::invoke_result_t<const Fn&, const Args&...>;

template <typename Fn, typename... Args>
concept DeltaCallback = std::same_as<CallbackResult<Fn, Args...>, void> ||
    std::same_as<CallbackResult<Fn, Args...>, LoopAction>;

template <typename Fn, typename Delta, typename... Args>
concept ChangedCallback = DeltaCallback<
    Fn,
    Args...,
    const typename Delta::NodeWrapper&,
    const typename Delta::NodeWrapper&>;

template <typename Fn, typename Delta, typename... Args>
concept AddedOrRemovedCallback =
    DeltaCallback<Fn, Args..., const typename Delta::NodeWrapper&>;

/*
 * Invoke a user-supplied function and return a LoopAction.
 *
 * If the user-supplied function returns a LoopAction, the return value is
 * passed through.  If the user-supplied function returns void,
 * LoopAction::CONTINUE is returned.
 */
template <typename Fn, typename... Args>
  requires DeltaCallback<Fn, Args...>
LoopAction invokeFn(const Fn& fn, const Args&... args) {
  if constexpr (std::is_void_v<CallbackResult<Fn, Args...>>) {
    std::invoke(fn, args...);
    return LoopAction::CONTINUE;
  } else {
    return std::invoke(fn, args...);
  }
}

} // namespace detail
} // namespace DeltaFunctions

} // namespace facebook::fboss
