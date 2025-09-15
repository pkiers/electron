// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "shell/common/api/shared_memory_serializer/shared_memory_serializer.h"

#include <cstring>
#include <memory>

#include "base/logging.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/task/thread_pool.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "shell/common/api/shared_memory_serializer/typed_array_handler.h"
#include "shell/common/api/shared_memory_serializer/v8_serializer_delegate.h"
#include "v8/include/v8-value-serializer.h"

namespace electron::shared_memory_serializer {

// Static thread instance storage
scoped_refptr<base::SequencedTaskRunner> SharedMemorySerializer::main_serialization_thread_;
scoped_refptr<base::SequencedTaskRunner> SharedMemorySerializer::renderer_serialization_thread_;

// SerializationResult implementation
SerializationResult::SerializationResult() = default;
SerializationResult::~SerializationResult() = default;
SerializationResult::SerializationResult(SerializationResult&&) = default;
SerializationResult& SerializationResult::operator=(SerializationResult&&) = default;

// TypedArrayInfo implementation
TypedArrayInfo::TypedArrayInfo() = default;
TypedArrayInfo::~TypedArrayInfo() = default;
TypedArrayInfo::TypedArrayInfo(TypedArrayInfo&&) = default;
TypedArrayInfo& TypedArrayInfo::operator=(TypedArrayInfo&&) = default;

// Thread management implementation
scoped_refptr<base::SequencedTaskRunner> SharedMemorySerializer::GetMainProcessSerializationThread() {
  if (!main_serialization_thread_) {
    main_serialization_thread_ = base::ThreadPool::CreateSequencedTaskRunner(
        {base::TaskPriority::USER_BLOCKING,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN,
         base::MayBlock()});
  }
  return main_serialization_thread_;
}

scoped_refptr<base::SequencedTaskRunner> SharedMemorySerializer::GetRendererSerializationThread() {
  if (!renderer_serialization_thread_) {
    renderer_serialization_thread_ = base::ThreadPool::CreateSequencedTaskRunner(
        {base::TaskPriority::USER_BLOCKING,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN,
         base::MayBlock()});
  }
  return renderer_serialization_thread_;
}

void SharedMemorySerializer::InitializeThreads(bool is_renderer) {
  // Pre-create the appropriate thread for this process type
  if (is_renderer) {
    GetRendererSerializationThread();
  } else {
    GetMainProcessSerializationThread();
  }
}

void SharedMemorySerializer::ShutdownThreads() {
  // Allow threads to be released
  main_serialization_thread_ = nullptr;
  renderer_serialization_thread_ = nullptr;
}

void SharedMemorySerializer::Serialize(
    v8::Isolate* isolate,
    v8::Local<v8::Value> value,
    base::OnceCallback<void(SerializationResult)> callback) {

  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = isolate->GetCurrentContext();

  // Phase 1: Use V8 serializer with our delegate on main thread
  V8SerializerDelegate delegate(nullptr);
  v8::ValueSerializer serializer(isolate, &delegate);
  delegate.SetSerializer(&serializer);

  // Tell V8 to treat typed arrays as host objects
  serializer.SetTreatArrayBufferViewsAsHostObjects(true);

  // Write header and serialize
  serializer.WriteHeader();
  if (!serializer.WriteValue(context, value).IsJust()) {
    SerializationResult result;
    result.success = false;
    result.error_message = "V8 serialization failed";
    std::move(callback).Run(std::move(result));
    return;
  }

  // Get V8 buffer and typed arrays
  auto [ptr, size] = serializer.Release();  // This finalizes the serialization
  (void)ptr; (void)size;  // We use the vector buffer instead
  auto typed_arrays = delegate.TakeTypedArrays();

  // Calculate sizes
  size_t v8_data_size = size;

  // Fast path: No typed arrays
  if (typed_arrays.empty()) {
    SerializationResult result;
    result.message.owned_v8_buffer = delegate.GetBuffer();  // Move the buffer

    // For small data, use BigBufferView to avoid copy
    if (v8_data_size < mojo_base::BigBuffer::kMaxInlineBytes) {
      result.message.v8_data_span = base::raw_span<const uint8_t>(
          result.message.owned_v8_buffer.data(),
          result.message.owned_v8_buffer.size());
      result.message.use_buffer_view = true;
    } else {
      // For large data, BigBuffer will create shared memory
      result.message.v8_data_buffer = mojo_base::BigBuffer(
          base::span<uint8_t>(result.message.owned_v8_buffer));
      result.message.use_buffer_view = false;
    }

    result.message.v8_data_size = v8_data_size;
    result.message.typed_arrays_size = 0;
    result.success = true;
    std::move(callback).Run(std::move(result));
    return;
  }

  // Slow path: Large message or has typed arrays - use background thread
  scoped_refptr<base::SequencedTaskRunner> main_task_runner =
      base::SequencedTaskRunner::GetCurrentDefault();

  // Determine which thread to use based on process type
  bool is_renderer = false;
  auto serialization_thread = is_renderer ?
      GetRendererSerializationThread() :
      GetMainProcessSerializationThread();

  // Slow path: Has typed arrays - use background thread
  auto v8_buffer = delegate.GetBuffer();
  serialization_thread->PostTask(
      FROM_HERE,
      base::BindOnce(&SharedMemorySerializer::BuildSharedMemoryBackground,
                     std::move(v8_buffer),
                     v8_data_size,
                     std::move(typed_arrays),
                     std::move(callback),
                     main_task_runner));
}

SerializationResult SharedMemorySerializer::SerializeSync(
    v8::Isolate* isolate,
    v8::Local<v8::Value> value) {

  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = isolate->GetCurrentContext();

  SerializationResult result;

  // Phase 1: Serialize to V8 buffer (single pass)
  V8SerializerDelegate delegate(nullptr);
  v8::ValueSerializer serializer(isolate, &delegate);
  delegate.SetSerializer(&serializer);
  serializer.SetTreatArrayBufferViewsAsHostObjects(true);

  serializer.WriteHeader();
  if (!serializer.WriteValue(context, value).IsJust()) {
    result.success = false;
    result.error_message = "V8 serialization failed";
    return result;
  }

  auto [ptr, size] = serializer.Release();  // Finalize serialization
  (void)ptr;  // We use the vector buffer instead
  size_t v8_data_size = size;
  auto typed_arrays = delegate.TakeTypedArrays();
  size_t typed_arrays_size = TypedArrayHandler::CalculateTypedArraysSize(typed_arrays);

  // Get V8 buffer and keep it alive in the message
  result.message.owned_v8_buffer = delegate.GetBuffer();

  // For small data, use BigBufferView to avoid copy
  if (v8_data_size < mojo_base::BigBuffer::kMaxInlineBytes) {
    result.message.v8_data_span = base::raw_span<const uint8_t>(
        result.message.owned_v8_buffer.data(),
        result.message.owned_v8_buffer.size());
    result.message.use_buffer_view = true;
  } else {
    // For large data, create BigBuffer with shared memory
    result.message.v8_data_buffer = mojo_base::BigBuffer(base::span<uint8_t>(result.message.owned_v8_buffer));
    result.message.use_buffer_view = false;
  }
  result.message.v8_data_size = v8_data_size;

  // Create typed arrays region if needed
  if (typed_arrays_size > 0) {
    auto region_mapping = base::ReadOnlySharedMemoryRegion::Create(typed_arrays_size);
    if (!region_mapping.IsValid()) {
      result.success = false;
      result.error_message = "Failed to create shared memory region for typed arrays";
      return result;
    }

    // Write typed arrays directly to shared memory
    TypedArrayHandler::SerializeTypedArrays(
        typed_arrays,
        static_cast<uint8_t*>(region_mapping.mapping.memory()),
        typed_arrays_size);

    result.message.typed_arrays_region = std::move(region_mapping.region);
    result.message.typed_arrays_size = typed_arrays_size;
  } else {
    result.message.typed_arrays_size = 0;
  }

  result.success = true;
  return result;
}

void SharedMemorySerializer::BuildSharedMemoryBackground(
    std::vector<uint8_t> v8_buffer,
    size_t v8_data_size,
    std::vector<TypedArrayInfo> typed_arrays,
    base::OnceCallback<void(SerializationResult)> callback,
    scoped_refptr<base::SequencedTaskRunner> main_task_runner) {

  SerializationResult result;
  size_t typed_arrays_size = TypedArrayHandler::CalculateTypedArraysSize(typed_arrays);

  // Keep the buffer in the message
  result.message.owned_v8_buffer = std::move(v8_buffer);

  // For small data, use BigBufferView to avoid copy
  if (v8_data_size < mojo_base::BigBuffer::kMaxInlineBytes) {
    result.message.v8_data_span = base::raw_span<const uint8_t>(
        result.message.owned_v8_buffer.data(),
        result.message.owned_v8_buffer.size());
    result.message.use_buffer_view = true;
  } else {
    // For large data, create BigBuffer with shared memory
    result.message.v8_data_buffer = mojo_base::BigBuffer(base::span<uint8_t>(result.message.owned_v8_buffer));
    result.message.use_buffer_view = false;
  }
  result.message.v8_data_size = v8_data_size;

  // Create typed arrays shared memory region if needed
  if (typed_arrays_size > 0) {
    auto region_mapping = base::ReadOnlySharedMemoryRegion::Create(typed_arrays_size);
    if (!region_mapping.IsValid()) {
      LOG(ERROR) << "Failed to create shared memory region";
      result.success = false;
      result.error_message = "Failed to create shared memory region for typed arrays";
      main_task_runner->PostTask(
          FROM_HERE,
          base::BindOnce(std::move(callback), std::move(result)));
      return;
    }

    // Write typed arrays directly to shared memory
    size_t written = TypedArrayHandler::SerializeTypedArrays(
        typed_arrays,
        static_cast<uint8_t*>(region_mapping.mapping.memory()),
        typed_arrays_size);

    if (written != typed_arrays_size) {
      LOG(ERROR) << "Typed array serialization size mismatch";
      result.success = false;
      result.error_message = "Typed array serialization failed";
      main_task_runner->PostTask(
          FROM_HERE,
          base::BindOnce(std::move(callback), std::move(result)));
      return;
    }

    result.message.typed_arrays_region = std::move(region_mapping.region);
    result.message.typed_arrays_size = typed_arrays_size;
  } else {
    result.message.typed_arrays_size = 0;
  }

  result.success = true;

  main_task_runner->PostTask(
      FROM_HERE,
      base::BindOnce(std::move(callback), std::move(result)));
}

void SharedMemorySerializer::Deserialize(
    v8::Isolate* isolate,
    const electron::FastIpcMessage& message,
    base::OnceCallback<void(v8::Local<v8::Value>)> callback) {

  // Get the data pointer either from span or buffer
  const uint8_t* v8_data_ptr = nullptr;
  size_t v8_data_size = message.v8_data_size;

  if (message.use_buffer_view && !message.v8_data_span.empty()) {
    v8_data_ptr = message.v8_data_span.data();
  } else if (message.v8_data_buffer.size() > 0) {
    v8_data_ptr = message.v8_data_buffer.data();
    v8_data_size = message.v8_data_buffer.size();
  }

  if (!v8_data_ptr || v8_data_size == 0) {
    std::move(callback).Run(v8::Undefined(isolate));
    return;
  }

  // Map typed arrays region if present
  base::ReadOnlySharedMemoryMapping typed_arrays_mapping;
  const uint8_t* typed_arrays_data = nullptr;
  if (message.typed_arrays_size > 0 && message.typed_arrays_region.IsValid()) {
    typed_arrays_mapping = message.typed_arrays_region.Map();
    if (!typed_arrays_mapping.IsValid()) {
      LOG(ERROR) << "Failed to map typed arrays region";
      std::move(callback).Run(v8::Undefined(isolate));
      return;
    }
    typed_arrays_data = static_cast<const uint8_t*>(typed_arrays_mapping.memory());
  }

  // If no typed arrays, deserialize synchronously
  if (message.typed_arrays_size == 0) {
    V8DeserializerDelegate delegate(nullptr, typed_arrays_data, message.typed_arrays_size, false);
    v8::ValueDeserializer deserializer(isolate, v8_data_ptr, v8_data_size, &delegate);
    delegate.SetDeserializer(&deserializer);

    v8::Local<v8::Context> context = isolate->GetCurrentContext();
    if (!deserializer.ReadHeader(context).IsJust()) {
      LOG(ERROR) << "Failed to read V8 header";
      std::move(callback).Run(v8::Undefined(isolate));
      return;
    }

    v8::Local<v8::Value> result;
    if (!deserializer.ReadValue(context).ToLocal(&result)) {
      LOG(ERROR) << "Failed to deserialize value";
      std::move(callback).Run(v8::Undefined(isolate));
      return;
    }

    std::move(callback).Run(result);
    return;
  }

  // Phase 1: Create objects with empty typed arrays on main thread
  V8DeserializerDelegate delegate(nullptr, typed_arrays_data, message.typed_arrays_size, true);
  v8::ValueDeserializer deserializer(isolate, v8_data_ptr, v8_data_size, &delegate);
  delegate.SetDeserializer(&deserializer);

  v8::Local<v8::Context> context = isolate->GetCurrentContext();
  if (!deserializer.ReadHeader(context).IsJust()) {
    LOG(ERROR) << "Failed to read V8 header";
    std::move(callback).Run(v8::Undefined(isolate));
    return;
  }

  v8::Local<v8::Value> result;
  if (!deserializer.ReadValue(context).ToLocal(&result)) {
    LOG(ERROR) << "Failed to deserialize value";
    std::move(callback).Run(v8::Undefined(isolate));
    return;
  }

  // Get arrays that need filling
  auto arrays_to_fill = delegate.TakeArraysToFill();

  if (arrays_to_fill.empty()) {
    // No arrays to fill, return immediately
    std::move(callback).Run(result);
    return;
  }

  // Keep result alive using Global handle
  v8::Global<v8::Value> global_result(isolate, result);

  // Capture task runner for callback
  scoped_refptr<base::SequencedTaskRunner> main_task_runner =
      base::SequencedTaskRunner::GetCurrentDefault();

  // Phase 2: Fill typed arrays on background thread
  // Note: We need to keep the BigBuffer alive during background operation
  // Create a copy of the typed arrays data
  auto typed_arrays_copy = std::make_unique<uint8_t[]>(message.typed_arrays_size);
  memcpy(typed_arrays_copy.get(), typed_arrays_data, message.typed_arrays_size);

  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::TaskPriority::USER_VISIBLE, base::MayBlock()},
      base::BindOnce(&SharedMemorySerializer::FillTypedArraysBackground,
                     std::move(typed_arrays_copy),
                     message.typed_arrays_size,
                     std::move(arrays_to_fill),
                     base::BindOnce([](v8::Global<v8::Value> result,
                                      base::OnceCallback<void(v8::Local<v8::Value>)> callback) {
                       v8::Isolate* isolate = v8::Isolate::GetCurrent();
                       v8::HandleScope handle_scope(isolate);
                       std::move(callback).Run(result.Get(isolate));
                     }, std::move(global_result), std::move(callback)),
                     main_task_runner));
}

v8::Local<v8::Value> SharedMemorySerializer::DeserializeSync(
    v8::Isolate* isolate,
    const electron::FastIpcMessage& message) {

  // Get the data pointer either from span or buffer
  const uint8_t* v8_data_ptr = nullptr;
  size_t v8_data_size = message.v8_data_size;

  if (message.use_buffer_view && !message.v8_data_span.empty()) {
    v8_data_ptr = message.v8_data_span.data();
  } else if (message.v8_data_buffer.size() > 0) {
    v8_data_ptr = message.v8_data_buffer.data();
    v8_data_size = message.v8_data_buffer.size();
  }

  if (!v8_data_ptr || v8_data_size == 0) {
    return v8::Undefined(isolate);
  }

  // Map typed arrays region if present
  base::ReadOnlySharedMemoryMapping typed_arrays_mapping;
  const uint8_t* typed_arrays_data = nullptr;
  if (message.typed_arrays_size > 0 && message.typed_arrays_region.IsValid()) {
    typed_arrays_mapping = message.typed_arrays_region.Map();
    if (!typed_arrays_mapping.IsValid()) {
      LOG(ERROR) << "Failed to map typed arrays region";
      return v8::Undefined(isolate);
    }
    typed_arrays_data = static_cast<const uint8_t*>(typed_arrays_mapping.memory());
  }

  V8DeserializerDelegate delegate(nullptr, typed_arrays_data, message.typed_arrays_size, false);
  v8::ValueDeserializer deserializer(isolate, v8_data_ptr, v8_data_size, &delegate);
  delegate.SetDeserializer(&deserializer);

  v8::Local<v8::Context> context = isolate->GetCurrentContext();
  if (!deserializer.ReadHeader(context).IsJust()) {
    LOG(ERROR) << "Failed to read V8 header";
    return v8::Undefined(isolate);
  }

  v8::Local<v8::Value> result;
  if (!deserializer.ReadValue(context).ToLocal(&result)) {
    LOG(ERROR) << "Failed to deserialize value";
    return v8::Undefined(isolate);
  }

  return result;
}

void SharedMemorySerializer::FillTypedArraysBackground(
    std::unique_ptr<uint8_t[]> typed_arrays_data,
    size_t typed_arrays_size,
    std::vector<std::pair<std::shared_ptr<v8::BackingStore>, size_t>> arrays_to_fill,
    base::OnceCallback<void()> callback,
    scoped_refptr<base::SequencedTaskRunner> main_task_runner) {

  const uint8_t* source_data = typed_arrays_data.get();

  // Fill each typed array's backing store with data
  for (const auto& [backing_store, source_offset] : arrays_to_fill) {
    if (!backing_store) {
      LOG(ERROR) << "Invalid backing store";
      continue;
    }

    // Read header to get size
    const uint8_t* ptr = source_data + source_offset;
    uint32_t id, type, byte_length;

    memcpy(&id, ptr, sizeof(uint32_t));
    ptr += sizeof(uint32_t);
    memcpy(&type, ptr, sizeof(uint32_t));
    ptr += sizeof(uint32_t);
    memcpy(&byte_length, ptr, sizeof(uint32_t));
    ptr += sizeof(uint32_t);

    // Copy data into backing store
    if (byte_length > 0 && byte_length <= backing_store->ByteLength()) {
      memcpy(backing_store->Data(), ptr, byte_length);
    }
  }

  // Post callback back to main thread
  main_task_runner->PostTask(
      FROM_HERE,
      std::move(callback));
}


}  // namespace electron::shared_memory_serializer