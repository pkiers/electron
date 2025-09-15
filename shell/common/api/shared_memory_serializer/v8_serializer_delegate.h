// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#ifndef ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_V8_SERIALIZER_DELEGATE_H_
#define ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_V8_SERIALIZER_DELEGATE_H_

#include <vector>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "shell/common/api/shared_memory_serializer/serialization_result.h"
#include "v8/include/v8-value-serializer.h"

namespace electron::shared_memory_serializer {

// Custom delegate for V8 ValueSerializer that intercepts typed arrays
class V8SerializerDelegate : public v8::ValueSerializer::Delegate {
 public:
  explicit V8SerializerDelegate(v8::ValueSerializer* serializer);
  ~V8SerializerDelegate() override;

  // v8::ValueSerializer::Delegate overrides
  void* ReallocateBufferMemory(void* old_buffer,
                               size_t size,
                               size_t* actual_size) override;
  void FreeBufferMemory(void* buffer) override;
  void ThrowDataCloneError(v8::Local<v8::String> message) override;
  v8::Maybe<bool> WriteHostObject(v8::Isolate* isolate,
                                  v8::Local<v8::Object> object) override;

  // Get collected typed arrays after serialization
  std::vector<TypedArrayInfo> TakeTypedArrays() {
    return std::move(typed_arrays_);
  }

  // Get total size of typed array data
  size_t GetTypedArraysTotalSize() const {
    return typed_arrays_total_size_;
  }

  // Get the serialized buffer
  std::vector<uint8_t> GetBuffer() {
    return std::move(buffer_);
  }

  // Header handling removed - now handled via mojom fields

 private:
  // Extract typed array information
  bool ExtractTypedArrayInfo(v8::Isolate* isolate,
                             v8::Local<v8::Object> object,
                             TypedArrayInfo& info);

  raw_ptr<v8::ValueSerializer> serializer_ = nullptr;
  std::vector<uint8_t> buffer_;
  std::vector<TypedArrayInfo> typed_arrays_;
  size_t typed_arrays_total_size_ = 0;
  uint32_t next_typed_array_id_ = 1;

public:
  void SetSerializer(v8::ValueSerializer* s) { serializer_ = s; }
};


// Custom delegate for V8 ValueDeserializer that reconstructs typed arrays
class V8DeserializerDelegate : public v8::ValueDeserializer::Delegate {
 public:
  V8DeserializerDelegate(v8::ValueDeserializer* deserializer,
                        const uint8_t* typed_arrays_buffer,
                        size_t typed_arrays_size,
                        bool async_mode = false);
  ~V8DeserializerDelegate() override;

  // v8::ValueDeserializer::Delegate overrides
  v8::MaybeLocal<v8::Object> ReadHostObject(v8::Isolate* isolate) override;

  // Get arrays that need background filling (async mode only)
  std::vector<std::pair<std::shared_ptr<v8::BackingStore>, size_t>> TakeArraysToFill() {
    return std::move(arrays_to_fill_);
  }

 private:
  // Reconstruct typed array from buffer
  v8::MaybeLocal<v8::Object> ReadTypedArray(v8::Isolate* isolate,
                                            uint32_t typed_array_id);

  // Create empty typed array for async filling
  v8::MaybeLocal<v8::Object> ReadTypedArrayAsync(v8::Isolate* isolate,
                                                  uint32_t typed_array_id);

  raw_ptr<v8::ValueDeserializer> deserializer_ = nullptr;
  const uint8_t* typed_arrays_buffer_;  // Regular pointer for arithmetic
  size_t typed_arrays_size_;
  size_t typed_arrays_offset_ = 0;
  bool async_mode_ = false;

  // For async mode: arrays that need data filled in background
  std::vector<std::pair<std::shared_ptr<v8::BackingStore>, size_t>> arrays_to_fill_;

public:
  void SetDeserializer(v8::ValueDeserializer* d) { deserializer_ = d; }
};

}  // namespace electron::shared_memory_serializer

#endif  // ELECTRON_SHELL_COMMON_API_SHARED_MEMORY_SERIALIZER_V8_SERIALIZER_DELEGATE_H_