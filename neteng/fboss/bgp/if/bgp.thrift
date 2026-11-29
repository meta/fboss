/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

namespace py3 neteng
namespace cpp2 facebook.bgp.thrift
namespace py neteng.bgp
namespace py.asyncio neteng.asyncio.bgp
namespace go neteng.bgp

include "thrift/annotation/thrift.thrift"

@thrift.AllowLegacyMissingUris
package;

@thrift.DeprecatedUnvalidatedAnnotations{items = {"cpp.virtual": "1"}}
exception BgpBaseError {
  @thrift.ExceptionMessage
  1: string message;
}
