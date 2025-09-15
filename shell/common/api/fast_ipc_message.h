// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef ELECTRON_SHELL_COMMON_API_FAST_IPC_MESSAGE_H_
#define ELECTRON_SHELL_COMMON_API_FAST_IPC_MESSAGE_H_

#include <vector>

#include "base/memory/raw_span.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "mojo/public/cpp/base/big_buffer.h"

namespace electron {

// Wrapper for FastIPC messages that allows zero-copy transfer for small messages
// Similar to blink::CloneableMessage but optimized for Electron's FastIPC
struct FastIpcMessage {
  FastIpcMessage();
  ~FastIpcMessage();
  FastIpcMessage(FastIpcMessage&&);
  FastIpcMessage& operator=(FastIpcMessage&&);

  // Copy operations (needed for mojom)
  FastIpcMessage(const FastIpcMessage&);
  FastIpcMessage& operator=(const FastIpcMessage&);

  // For small messages: owned buffer and span to avoid copy
  std::vector<uint8_t> owned_v8_buffer;
  base::raw_span<const uint8_t> v8_data_span;

  // For large messages: BigBuffer with shared memory
  mojo_base::BigBuffer v8_data_buffer;

  // Typed arrays always use shared memory
  mutable base::ReadOnlySharedMemoryRegion typed_arrays_region;

  // Metadata
  uint32_t v8_data_size = 0;
  uint32_t typed_arrays_size = 0;
  bool use_buffer_view = false;  // true for small messages using span
};

}  // namespace electron

#endif  // ELECTRON_SHELL_COMMON_API_FAST_IPC_MESSAGE_H_