// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef ELECTRON_SHELL_COMMON_API_FAST_IPC_MESSAGE_MOJOM_TRAITS_H_
#define ELECTRON_SHELL_COMMON_API_FAST_IPC_MESSAGE_MOJOM_TRAITS_H_

#include "electron/shell/common/api/api_fast_ipc.mojom-shared.h"
#include "electron/shell/common/api/fast_ipc_message.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "mojo/public/cpp/bindings/struct_traits.h"

namespace mojo {

template <>
struct StructTraits<electron::mojom::FastIpcMessageDataView,
                    electron::FastIpcMessage> {
  // Return BigBufferView for v8_data to avoid copy for small messages
  static mojo_base::BigBufferView v8_data(const electron::FastIpcMessage& input);

  static base::ReadOnlySharedMemoryRegion& typed_arrays_region(
      const electron::FastIpcMessage& input) {
    return input.typed_arrays_region;  // mutable member allows this
  }

  static uint32_t v8_data_size(const electron::FastIpcMessage& input) {
    return input.v8_data_size;
  }

  static uint32_t typed_arrays_size(const electron::FastIpcMessage& input) {
    return input.typed_arrays_size;
  }

  static bool Read(electron::mojom::FastIpcMessageDataView data,
                   electron::FastIpcMessage* out);
};

}  // namespace mojo

#endif  // ELECTRON_SHELL_COMMON_API_FAST_IPC_MESSAGE_MOJOM_TRAITS_H_