// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "shell/common/api/shared_memory_serializer/v8_serializer_delegate.h"

#include "base/logging.h"

namespace electron::shared_memory_serializer {

// V8SerializerDelegate implementation
V8SerializerDelegate::V8SerializerDelegate(v8::ValueSerializer* serializer)
    : serializer_(serializer) {}

V8SerializerDelegate::~V8SerializerDelegate() = default;

void* V8SerializerDelegate::ReallocateBufferMemory(void* old_buffer,
                                                   size_t size,
                                                   size_t* actual_size) {
  // Resize the vector to accommodate the new size
  buffer_.resize(size);
  *actual_size = buffer_.capacity();

  // Return pointer to the buffer
  return buffer_.data();
}

void V8SerializerDelegate::FreeBufferMemory(void* buffer) {
  // Clear the buffer when V8 is done with it
  buffer_ = {};
}

void V8SerializerDelegate::ThrowDataCloneError(v8::Local<v8::String> message) {
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  isolate->ThrowException(v8::Exception::Error(message));
}

// Header writing removed - now handled via mojom fields

v8::Maybe<bool> V8SerializerDelegate::WriteHostObject(
    v8::Isolate* isolate,
    v8::Local<v8::Object> object) {

  // Check if this is a typed array or ArrayBuffer
  if (object->IsArrayBuffer() || object->IsArrayBufferView()) {
    TypedArrayInfo info;
    if (!ExtractTypedArrayInfo(isolate, object, info)) {
      return v8::Nothing<bool>();
    }

    // Write a marker and ID to the V8 stream
    // This tells the deserializer to reconstruct from our typed array buffer
    serializer_->WriteUint32(0xFA57D1C0);  // Magic marker (FAST DIC0)
    serializer_->WriteUint32(info.serialized_id);

    typed_arrays_.push_back(std::move(info));
    return v8::Just(true);
  }

  // Not a typed array - let V8 handle it or reject
  return v8::Just(false);
}

bool V8SerializerDelegate::ExtractTypedArrayInfo(
    v8::Isolate* isolate,
    v8::Local<v8::Object> object,
    TypedArrayInfo& info) {

  info.serialized_id = next_typed_array_id_++;

  if (object->IsArrayBuffer()) {
    auto ab = object.As<v8::ArrayBuffer>();
    info.type = TypedArrayInfo::kArrayBuffer;
    info.backing_store = ab->GetBackingStore();
    info.byte_offset = 0;
    info.byte_length = ab->ByteLength();
  } else if (object->IsTypedArray()) {
    auto ta = object.As<v8::TypedArray>();
    auto buffer = ta->Buffer();

    // Determine type
    if (object->IsInt8Array()) {
      info.type = TypedArrayInfo::kInt8Array;
    } else if (object->IsUint8Array()) {
      info.type = TypedArrayInfo::kUint8Array;
    } else if (object->IsUint8ClampedArray()) {
      info.type = TypedArrayInfo::kUint8ClampedArray;
    } else if (object->IsInt16Array()) {
      info.type = TypedArrayInfo::kInt16Array;
    } else if (object->IsUint16Array()) {
      info.type = TypedArrayInfo::kUint16Array;
    } else if (object->IsInt32Array()) {
      info.type = TypedArrayInfo::kInt32Array;
    } else if (object->IsUint32Array()) {
      info.type = TypedArrayInfo::kUint32Array;
    } else if (object->IsFloat32Array()) {
      info.type = TypedArrayInfo::kFloat32Array;
    } else if (object->IsFloat64Array()) {
      info.type = TypedArrayInfo::kFloat64Array;
    } else if (object->IsBigInt64Array()) {
      info.type = TypedArrayInfo::kBigInt64Array;
    } else if (object->IsBigUint64Array()) {
      info.type = TypedArrayInfo::kBigUint64Array;
    } else {
      LOG(ERROR) << "Unknown typed array type";
      return false;
    }

    info.backing_store = buffer->GetBackingStore();
    info.byte_offset = ta->ByteOffset();
    info.byte_length = ta->ByteLength();
  } else if (object->IsDataView()) {
    auto dv = object.As<v8::DataView>();
    auto buffer = dv->Buffer();

    info.type = TypedArrayInfo::kDataView;
    info.backing_store = buffer->GetBackingStore();
    info.byte_offset = dv->ByteOffset();
    info.byte_length = dv->ByteLength();
  } else {
    return false;
  }

  typed_arrays_total_size_ += info.byte_length;
  return true;
}

// V8DeserializerDelegate implementation
V8DeserializerDelegate::V8DeserializerDelegate(
    v8::ValueDeserializer* deserializer,
    const uint8_t* typed_arrays_buffer,
    size_t typed_arrays_size,
    bool async_mode)
    : deserializer_(deserializer),
      typed_arrays_buffer_(typed_arrays_buffer),
      typed_arrays_size_(typed_arrays_size),
      async_mode_(async_mode) {}

V8DeserializerDelegate::~V8DeserializerDelegate() = default;

v8::MaybeLocal<v8::Object> V8DeserializerDelegate::ReadHostObject(
    v8::Isolate* isolate) {

  // Read the marker and ID we wrote during serialization
  uint32_t marker;
  if (!deserializer_->ReadUint32(&marker) || marker != 0xFA57D1C0) {
    LOG(ERROR) << "Invalid typed array marker";
    return v8::MaybeLocal<v8::Object>();
  }

  uint32_t typed_array_id;
  if (!deserializer_->ReadUint32(&typed_array_id)) {
    LOG(ERROR) << "Failed to read typed array ID";
    return v8::MaybeLocal<v8::Object>();
  }

  if (async_mode_) {
    return ReadTypedArrayAsync(isolate, typed_array_id);
  } else {
    return ReadTypedArray(isolate, typed_array_id);
  }
}

v8::MaybeLocal<v8::Object> V8DeserializerDelegate::ReadTypedArray(
    v8::Isolate* isolate,
    uint32_t typed_array_id) {

  // Check bounds
  if (typed_arrays_offset_ + sizeof(uint32_t) * 3 > typed_arrays_size_) {
    LOG(ERROR) << "Typed array buffer underflow";
    return v8::MaybeLocal<v8::Object>();
  }

  // Read type and size from typed arrays buffer
  const uint8_t* ptr = typed_arrays_buffer_ + typed_arrays_offset_;

  uint32_t stored_id;
  memcpy(&stored_id, ptr, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  if (stored_id != typed_array_id) {
    LOG(ERROR) << "Typed array ID mismatch";
    return v8::MaybeLocal<v8::Object>();
  }

  uint32_t type;
  memcpy(&type, ptr, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  uint32_t byte_length;
  memcpy(&byte_length, ptr, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  // Check data bounds
  size_t header_size = 3 * sizeof(uint32_t);
  if (typed_arrays_offset_ + header_size + byte_length > typed_arrays_size_) {
    LOG(ERROR) << "Typed array data out of bounds";
    return v8::MaybeLocal<v8::Object>();
  }

  // Create ArrayBuffer with data
  v8::Local<v8::ArrayBuffer> ab = v8::ArrayBuffer::New(isolate, byte_length);
  if (byte_length > 0) {
    memcpy(ab->GetBackingStore()->Data(), ptr, byte_length);
  }

  typed_arrays_offset_ += header_size + byte_length;

  // Create appropriate typed array view
  v8::Local<v8::Object> result;
  auto typed_array_type = static_cast<TypedArrayInfo::Type>(type);

  switch (typed_array_type) {
    case TypedArrayInfo::kArrayBuffer:
      result = ab;
      break;
    case TypedArrayInfo::kInt8Array:
      result = v8::Int8Array::New(ab, 0, byte_length);
      break;
    case TypedArrayInfo::kUint8Array:
      result = v8::Uint8Array::New(ab, 0, byte_length);
      break;
    case TypedArrayInfo::kUint8ClampedArray:
      result = v8::Uint8ClampedArray::New(ab, 0, byte_length);
      break;
    case TypedArrayInfo::kInt16Array:
      result = v8::Int16Array::New(ab, 0, byte_length / 2);
      break;
    case TypedArrayInfo::kUint16Array:
      result = v8::Uint16Array::New(ab, 0, byte_length / 2);
      break;
    case TypedArrayInfo::kInt32Array:
      result = v8::Int32Array::New(ab, 0, byte_length / 4);
      break;
    case TypedArrayInfo::kUint32Array:
      result = v8::Uint32Array::New(ab, 0, byte_length / 4);
      break;
    case TypedArrayInfo::kFloat32Array:
      result = v8::Float32Array::New(ab, 0, byte_length / 4);
      break;
    case TypedArrayInfo::kFloat64Array:
      result = v8::Float64Array::New(ab, 0, byte_length / 8);
      break;
    case TypedArrayInfo::kBigInt64Array:
      result = v8::BigInt64Array::New(ab, 0, byte_length / 8);
      break;
    case TypedArrayInfo::kBigUint64Array:
      result = v8::BigUint64Array::New(ab, 0, byte_length / 8);
      break;
    case TypedArrayInfo::kDataView:
      result = v8::DataView::New(ab, 0, byte_length);
      break;
    default:
      LOG(ERROR) << "Unknown typed array type: " << type;
      return v8::MaybeLocal<v8::Object>();
  }

  return result;
}

v8::MaybeLocal<v8::Object> V8DeserializerDelegate::ReadTypedArrayAsync(
    v8::Isolate* isolate,
    uint32_t typed_array_id) {

  // Check bounds
  if (typed_arrays_offset_ + sizeof(uint32_t) * 3 > typed_arrays_size_) {
    LOG(ERROR) << "Typed array buffer underflow";
    return v8::MaybeLocal<v8::Object>();
  }

  // Save current offset for background filling
  size_t current_offset = typed_arrays_offset_;

  // Read type and size from typed arrays buffer
  const uint8_t* ptr = typed_arrays_buffer_ + typed_arrays_offset_;

  uint32_t stored_id;
  memcpy(&stored_id, ptr, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  if (stored_id != typed_array_id) {
    LOG(ERROR) << "Typed array ID mismatch";
    return v8::MaybeLocal<v8::Object>();
  }

  uint32_t type;
  memcpy(&type, ptr, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  uint32_t byte_length;
  memcpy(&byte_length, ptr, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  // Check data bounds
  size_t header_size = 3 * sizeof(uint32_t);
  if (typed_arrays_offset_ + header_size + byte_length > typed_arrays_size_) {
    LOG(ERROR) << "Typed array data out of bounds";
    return v8::MaybeLocal<v8::Object>();
  }

  // Create ArrayBuffer with uninitialized data
  v8::Local<v8::ArrayBuffer> ab = v8::ArrayBuffer::New(isolate, byte_length);

  // Save backing store reference for background filling
  if (byte_length > 0) {
    arrays_to_fill_.push_back({ab->GetBackingStore(), current_offset});
  }

  typed_arrays_offset_ += header_size + byte_length;

  // Create appropriate typed array view
  v8::Local<v8::Object> result;
  auto typed_array_type = static_cast<TypedArrayInfo::Type>(type);

  switch (typed_array_type) {
    case TypedArrayInfo::kArrayBuffer:
      result = ab;
      break;
    case TypedArrayInfo::kInt8Array:
      result = v8::Int8Array::New(ab, 0, byte_length);
      break;
    case TypedArrayInfo::kUint8Array:
      result = v8::Uint8Array::New(ab, 0, byte_length);
      break;
    case TypedArrayInfo::kUint8ClampedArray:
      result = v8::Uint8ClampedArray::New(ab, 0, byte_length);
      break;
    case TypedArrayInfo::kInt16Array:
      result = v8::Int16Array::New(ab, 0, byte_length / 2);
      break;
    case TypedArrayInfo::kUint16Array:
      result = v8::Uint16Array::New(ab, 0, byte_length / 2);
      break;
    case TypedArrayInfo::kInt32Array:
      result = v8::Int32Array::New(ab, 0, byte_length / 4);
      break;
    case TypedArrayInfo::kUint32Array:
      result = v8::Uint32Array::New(ab, 0, byte_length / 4);
      break;
    case TypedArrayInfo::kFloat32Array:
      result = v8::Float32Array::New(ab, 0, byte_length / 4);
      break;
    case TypedArrayInfo::kFloat64Array:
      result = v8::Float64Array::New(ab, 0, byte_length / 8);
      break;
    case TypedArrayInfo::kBigInt64Array:
      result = v8::BigInt64Array::New(ab, 0, byte_length / 8);
      break;
    case TypedArrayInfo::kBigUint64Array:
      result = v8::BigUint64Array::New(ab, 0, byte_length / 8);
      break;
    case TypedArrayInfo::kDataView:
      result = v8::DataView::New(ab, 0, byte_length);
      break;
    default:
      LOG(ERROR) << "Unknown typed array type: " << type;
      return v8::MaybeLocal<v8::Object>();
  }

  return result;
}

}  // namespace electron::shared_memory_serializer