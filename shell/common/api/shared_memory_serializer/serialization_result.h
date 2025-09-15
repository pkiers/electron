// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_SERIALIZATION_RESULT_H_
#define ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_SERIALIZATION_RESULT_H_

#include <memory>
#include <string>
#include <vector>

#include "base/memory/read_only_shared_memory_region.h"
#include "electron/shell/common/api/fast_ipc_message.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "v8/include/v8.h"

namespace electron::shared_memory_serializer {

// Result of serialization operation
struct SerializationResult {
  SerializationResult();
  ~SerializationResult();
  SerializationResult(SerializationResult&&);
  SerializationResult& operator=(SerializationResult&&);

  // Delete copy operations
  SerializationResult(const SerializationResult&) = delete;
  SerializationResult& operator=(const SerializationResult&) = delete;

  // The FastIpcMessage that can be sent via mojom
  electron::FastIpcMessage message;

  bool success = false;
  std::string error_message;

  // Get total size of serialized data
  size_t size() const {
    return message.v8_data_size + message.typed_arrays_size;
  }
};

// Information about a typed array for serialization
struct TypedArrayInfo {
  enum Type {
    kInt8Array,
    kUint8Array,
    kUint8ClampedArray,
    kInt16Array,
    kUint16Array,
    kInt32Array,
    kUint32Array,
    kFloat32Array,
    kFloat64Array,
    kBigInt64Array,
    kBigUint64Array,
    kArrayBuffer,
    kDataView
  };

  TypedArrayInfo();
  ~TypedArrayInfo();
  TypedArrayInfo(TypedArrayInfo&&);
  TypedArrayInfo& operator=(TypedArrayInfo&&);

  // Delete copy operations
  TypedArrayInfo(const TypedArrayInfo&) = delete;
  TypedArrayInfo& operator=(const TypedArrayInfo&) = delete;

  Type type;
  std::shared_ptr<v8::BackingStore> backing_store;
  size_t byte_offset = 0;
  size_t byte_length = 0;
  uint32_t serialized_id = 0;  // ID written to V8 stream
};

}  // namespace electron::shared_memory_serializer

#endif  // ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_SERIALIZATION_RESULT_H_