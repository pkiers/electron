// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "shell/common/api/shared_memory_serializer/typed_array_handler.h"

#include <cstring>
#include "base/logging.h"

namespace electron::shared_memory_serializer {

size_t TypedArrayHandler::SerializeTypedArrays(
    const std::vector<TypedArrayInfo>& typed_arrays,
    uint8_t* buffer,
    size_t buffer_size) {

  size_t offset = 0;

  for (const auto& info : typed_arrays) {
    size_t written = WriteTypedArray(info, buffer + offset, buffer_size - offset);
    if (written == 0) {
      LOG(ERROR) << "Failed to write typed array";
      return 0;
    }
    offset += written;
  }

  return offset;
}

size_t TypedArrayHandler::CalculateTypedArraysSize(
    const std::vector<TypedArrayInfo>& typed_arrays) {

  size_t total_size = 0;

  for (const auto& info : typed_arrays) {
    // Header: ID (4) + Type (4) + Length (4) = 12 bytes
    total_size += 3 * sizeof(uint32_t);
    // Data
    total_size += info.byte_length;
  }

  return total_size;
}

size_t TypedArrayHandler::WriteTypedArray(
    const TypedArrayInfo& info,
    uint8_t* buffer,
    size_t remaining) {

  size_t header_size = 3 * sizeof(uint32_t);
  size_t total_size = header_size + info.byte_length;

  if (remaining < total_size) {
    LOG(ERROR) << "Buffer too small for typed array";
    return 0;
  }

  uint8_t* ptr = buffer;

  // Write ID
  uint32_t id = info.serialized_id;
  memcpy(ptr, &id, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  // Write type
  uint32_t type = static_cast<uint32_t>(info.type);
  memcpy(ptr, &type, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  // Write length
  uint32_t length = static_cast<uint32_t>(info.byte_length);
  memcpy(ptr, &length, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  // Write data
  if (info.byte_length > 0 && info.backing_store) {
    const uint8_t* source = static_cast<const uint8_t*>(
        info.backing_store->Data()) + info.byte_offset;
    memcpy(ptr, source, info.byte_length);
  }

  return total_size;
}

}  // namespace electron::shared_memory_serializer