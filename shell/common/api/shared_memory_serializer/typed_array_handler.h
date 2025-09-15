// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_TYPED_ARRAY_HANDLER_H_
#define ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_TYPED_ARRAY_HANDLER_H_

#include <vector>

#include "shell/common/api/shared_memory_serializer/serialization_result.h"

namespace electron::shared_memory_serializer {

// Utility class for handling typed array serialization in background thread
class TypedArrayHandler {
 public:
  // Serialize typed arrays to buffer (runs on background thread)
  static size_t SerializeTypedArrays(
      const std::vector<TypedArrayInfo>& typed_arrays,
      uint8_t* buffer,
      size_t buffer_size);

  // Calculate total size needed for typed arrays
  static size_t CalculateTypedArraysSize(
      const std::vector<TypedArrayInfo>& typed_arrays);

 private:
  // Write single typed array to buffer
  static size_t WriteTypedArray(const TypedArrayInfo& info,
                                uint8_t* buffer,
                                size_t remaining);
};

}  // namespace electron::shared_memory_serializer

#endif  // ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_TYPED_ARRAY_HANDLER_H_