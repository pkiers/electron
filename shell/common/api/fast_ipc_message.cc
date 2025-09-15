// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "electron/shell/common/api/fast_ipc_message.h"

namespace electron {

FastIpcMessage::FastIpcMessage() = default;
FastIpcMessage::~FastIpcMessage() = default;
FastIpcMessage::FastIpcMessage(FastIpcMessage&&) = default;
FastIpcMessage& FastIpcMessage::operator=(FastIpcMessage&&) = default;

FastIpcMessage::FastIpcMessage(const FastIpcMessage& other)
    : v8_data_span(other.v8_data_span),
      typed_arrays_region(other.typed_arrays_region.Duplicate()),
      v8_data_size(other.v8_data_size),
      typed_arrays_size(other.typed_arrays_size),
      use_buffer_view(other.use_buffer_view) {
  if (!other.use_buffer_view && other.v8_data_buffer.size() > 0) {
    v8_data_buffer = mojo_base::BigBuffer(base::as_bytes(
        base::span<const uint8_t>(
            static_cast<const uint8_t*>(other.v8_data_buffer.data()),
            other.v8_data_buffer.size())));
  }
}

FastIpcMessage& FastIpcMessage::operator=(const FastIpcMessage& other) {
  if (this != &other) {
    v8_data_span = other.v8_data_span;
    typed_arrays_region = other.typed_arrays_region.Duplicate();
    v8_data_size = other.v8_data_size;
    typed_arrays_size = other.typed_arrays_size;
    use_buffer_view = other.use_buffer_view;

    if (!other.use_buffer_view && other.v8_data_buffer.size() > 0) {
      v8_data_buffer = mojo_base::BigBuffer(base::as_bytes(
          base::span<const uint8_t>(
              static_cast<const uint8_t*>(other.v8_data_buffer.data()),
              other.v8_data_buffer.size())));
    } else {
      v8_data_buffer = mojo_base::BigBuffer();
    }
  }
  return *this;
}

}  // namespace electron