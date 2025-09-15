// Copyright (c) 2024 The Electron Authors. All rights reserved.
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

#include "shell/common/gin_helper/fast_ipc_reply_channel.h"

#include <cstring>

#include "base/debug/stack_trace.h"
#include "base/time/time.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "gin/data_object_builder.h"
#include "gin/handle.h"
#include "gin/object_template_builder.h"
#include "shell/browser/javascript_environment.h"
#include "shell/common/api/fast_ipc_message.h"
#include "shell/common/api/shared_memory_serializer/shared_memory_serializer.h"
#include "shell/common/gin_converters/value_converter.h"

namespace gin_helper::internal {

// static
using InvokeCallback = electron::mojom::ElectronApiFastIPC::FastIpcInvokeCallback;
gin::Handle<FastIpcReplyChannel> FastIpcReplyChannel::Create(
    v8::Isolate* isolate,
    InvokeCallback callback) {
  return gin::CreateHandle(isolate, new FastIpcReplyChannel(std::move(callback)));
}

gin::ObjectTemplateBuilder FastIpcReplyChannel::GetObjectTemplateBuilder(
    v8::Isolate* isolate) {
  return gin::Wrappable<FastIpcReplyChannel>::GetObjectTemplateBuilder(isolate)
      .SetMethod("sendReply", &FastIpcReplyChannel::SendReply);
}

const char* FastIpcReplyChannel::GetTypeName() {
  return "FastIpcReplyChannel";
}

FastIpcReplyChannel::FastIpcReplyChannel(InvokeCallback callback)
    : callback_(std::move(callback)) {}

FastIpcReplyChannel::~FastIpcReplyChannel() {
  if (callback_)
    SendError("reply was never sent");
}

void FastIpcReplyChannel::SendError(const std::string& msg) {

  if (!callback_) {
    return;
  }

  // For errors from destructor, send an empty message
  electron::FastIpcMessage empty_message;
  std::move(callback_).Run(std::move(empty_message));
}

bool FastIpcReplyChannel::SendReply(v8::Isolate* isolate, v8::Local<v8::Value> arg) {
  if (!callback_)
    return false;

  electron::shared_memory_serializer::SharedMemorySerializer::Serialize(
      isolate, arg,
      base::BindOnce(
          [](InvokeCallback callback,
             electron::shared_memory_serializer::SerializationResult result) {
            if (!result.success) {
              electron::FastIpcMessage empty_message;
              std::move(callback).Run(std::move(empty_message));
              return;
            }
            std::move(callback).Run(std::move(result.message));
          },
          std::move(callback_)));

  return true;
}

gin::WrapperInfo FastIpcReplyChannel::kWrapperInfo = {gin::kEmbedderNativeGin};

}  // namespace gin_helper::internal