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

#include <functional>
#include <type_traits>

/*
 * This file contains template helpers for implementing DeltaFunctions.
 */

namespace facebook::fboss {

namespace DeltaFunctions {
namespace detail {

/*
 * Invoke a user-supplied function and return a LoopAction.
 *
 * If the user-supplied function returns a LoopAction, the return value is
 * passed through.  If the user-supplied function returns void,
 * LoopAction::CONTINUE is returned.
 */
template <
    typename Fn,
    typename... Args,
    typename Result = std::invoke_result_t<Fn, Args...>>
std::enable_if_t<
    std::is_void_v<Result> || std::is_same_v<Result, LoopAction>,
    LoopAction>
invokeFn(const Fn& fn, const Args&... args) {
  if constexpr (std::is_void_v<Result>) {
    std::invoke(fn, args...);
    return LoopAction::CONTINUE;
  } else {
    return std::invoke(fn, args...);
  }
}

/*
 * Templates to check if a function is valid for passing to
 * forEachChanged(), forEachAdded(), or forEachRemoved()
 *
 * These are used with std::enable_if<> below
 */
template <typename ChangedFn, typename Node, typename... Args>
using IsActionChangedFn = std::is_same<
    std::invoke_result_t<ChangedFn, Args..., const Node&, const Node&>,
    LoopAction>;
template <typename ChangedFn, typename Node, typename... Args>
using IsVoidChangedFn = std::is_same<
    std::invoke_result_t<ChangedFn, Args..., const Node&, const Node&>,
    void>;
template <typename ChangedFn, typename Node, typename... Args>
using IsValidChangedFn = std::integral_constant<
    bool,
    IsActionChangedFn<ChangedFn, Node, Args...>::value ||
        IsVoidChangedFn<ChangedFn, Node, Args...>::value>;
template <typename AddRmFn, typename Node, typename... Args>
using IsActionAddRmFn = std::
    is_same<std::invoke_result_t<AddRmFn, Args..., const Node&>, LoopAction>;
template <typename AddRmFn, typename Node, typename... Args>
using IsVoidAddRmFn =
    std::is_same<std::invoke_result_t<AddRmFn, Args..., const Node&>, void>;
template <typename AddRmFn, typename Node, typename... Args>
using IsValidAddRmFn = std::integral_constant<
    bool,
    IsActionAddRmFn<AddRmFn, Node, Args...>::value ||
        IsVoidAddRmFn<AddRmFn, Node, Args...>::value>;

/*
 * Convenience wrappers around std::enable_if
 *
 * These evaluate to the LoopAction type, if the specified function arguments
 * are valid.
 */
template <
    typename ChangedFn,
    typename AddFn,
    typename RmFn,
    typename Node,
    typename... Args>
using EnableIfChangedAddRmFn = std::enable_if_t<
    IsValidChangedFn<ChangedFn, Node, Args...>::value &&
        IsValidAddRmFn<AddFn, Node, Args...>::value &&
        IsValidAddRmFn<RmFn, Node, Args...>::value,
    LoopAction>;
template <typename ChangedFn, typename Node, typename... Args>
using EnableIfChangedFn = std::
    enable_if_t<IsValidChangedFn<ChangedFn, Node, Args...>::value, LoopAction>;
template <typename AddRmFn, typename Node, typename... Args>
using EnableIfAddRmFn =
    std::enable_if_t<IsValidAddRmFn<AddRmFn, Node, Args...>::value, LoopAction>;

} // namespace detail
} // namespace DeltaFunctions

} // namespace facebook::fboss
