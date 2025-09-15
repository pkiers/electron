// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "electron/shell/common/api/fast_ipc_message_mojom_traits.h"

#include "base/containers/span.h"
#include "base/logging.h"
#include "mojo/public/cpp/base/big_buffer_mojom_traits.h"
#include "mojo/public/cpp/base/shared_memory_mojom_traits.h"

namespace mojo {

// static
mojo_base::BigBufferView StructTraits<
    electron::mojom::FastIpcMessageDataView,
    electron::FastIpcMessage>::v8_data(const electron::FastIpcMessage& input) {
  // For small messages, return a view to avoid copy
  if (input.use_buffer_view) {
    // Convert raw_span to base::span for BigBufferView
    base::span<const uint8_t> span(input.v8_data_span.data(), input.v8_data_span.size());
    return mojo_base::BigBufferView(span);
  }
  // For large messages, we need to copy since we can't move from const
  // This is a trade-off for the mojom interface
  return mojo_base::BigBufferView(mojo_base::BigBuffer(base::as_bytes(
      base::span<const uint8_t>(
          static_cast<const uint8_t*>(input.v8_data_buffer.data()),
          input.v8_data_buffer.size()))));
}

// static
bool StructTraits<electron::mojom::FastIpcMessageDataView,
                  electron::FastIpcMessage>::
    Read(electron::mojom::FastIpcMessageDataView data,
         electron::FastIpcMessage* out) {
  mojo_base::BigBufferView v8_data_view;
  base::ReadOnlySharedMemoryRegion typed_arrays_region;

  if (!data.ReadV8Data(&v8_data_view) ||
      !data.ReadTypedArraysRegion(&typed_arrays_region)) {
    return false;
  }

  // Get the data span from BigBufferView
  auto v8_data_bytes = v8_data_view.data();

  // For receiving side, always copy the data to owned buffer
  // This ensures the data stays alive after deserialization
  out->owned_v8_buffer = {v8_data_bytes.begin(), v8_data_bytes.end()};
  out->v8_data_span = base::raw_span<const uint8_t>(out->owned_v8_buffer.data(), out->owned_v8_buffer.size());
  out->use_buffer_view = true;

  out->typed_arrays_region = std::move(typed_arrays_region);
  out->v8_data_size = data.v8_data_size();
  out->typed_arrays_size = data.typed_arrays_size();

  return true;
}

}  // namespace mojo