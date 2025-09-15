// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_SHARED_MEMORY_SERIALIZER_H_
#define ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_SHARED_MEMORY_SERIALIZER_H_

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "shell/common/api/shared_memory_serializer/serialization_result.h"
#include "v8/include/v8.h"

namespace electron::shared_memory_serializer {

// Main API for hybrid V8/shared memory serialization
class SharedMemorySerializer {
 public:
  // Serialize a V8 value using hybrid approach:
  // - V8 handles all objects except typed arrays
  // - Typed arrays are extracted and copied in background thread
  // - Returns single shared memory region with both parts
  static void Serialize(
      v8::Isolate* isolate,
      v8::Local<v8::Value> value,
      base::OnceCallback<void(SerializationResult)> callback);

  // Synchronous version for testing
  static SerializationResult SerializeSync(
      v8::Isolate* isolate,
      v8::Local<v8::Value> value);

  // Async deserialize from FastIpcMessage back to V8 value
  // Creates typed arrays on main thread, fills data in background
  static void Deserialize(
      v8::Isolate* isolate,
      const electron::FastIpcMessage& message,
      base::OnceCallback<void(v8::Local<v8::Value>)> callback);

  // Synchronous deserialize
  static v8::Local<v8::Value> DeserializeSync(
      v8::Isolate* isolate,
      const electron::FastIpcMessage& message);

  // Initialize/shutdown dedicated serialization threads
  static void InitializeThreads(bool is_renderer);
  static void ShutdownThreads();

 private:
  // Get dedicated serialization threads
  static scoped_refptr<base::SequencedTaskRunner> GetMainProcessSerializationThread();
  static scoped_refptr<base::SequencedTaskRunner> GetRendererSerializationThread();
  // Background thread task to combine buffers into shared memory
  static void BuildSharedMemoryBackground(
      std::vector<uint8_t> v8_buffer,
      size_t v8_data_size,
      std::vector<TypedArrayInfo> typed_arrays,
      base::OnceCallback<void(SerializationResult)> callback,
      scoped_refptr<base::SequencedTaskRunner> main_task_runner);


  // Background thread task to fill typed array backing stores
  static void FillTypedArraysBackground(
      std::unique_ptr<uint8_t[]> typed_arrays_data,
      size_t typed_arrays_size,
      std::vector<std::pair<std::shared_ptr<v8::BackingStore>, size_t>> arrays_to_fill,
      base::OnceCallback<void()> callback,
      scoped_refptr<base::SequencedTaskRunner> main_task_runner);

  // Dedicated serialization thread instances
  static scoped_refptr<base::SequencedTaskRunner> main_serialization_thread_;
  static scoped_refptr<base::SequencedTaskRunner> renderer_serialization_thread_;
};

}  // namespace electron::shared_memory_serializer

#endif  // ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_SHARED_MEMORY_SERIALIZER_H_