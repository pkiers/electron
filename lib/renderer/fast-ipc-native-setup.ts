import { fastIpcRendererInternal } from '@electron/internal/renderer/fast-ipc-renderer-internal';

import { fastIpcRenderer } from 'electron/renderer';

const v8Util = process._linkedBinding('electron_common_v8_util');

// ElectronApiServiceImpl will look for the "fastIpcNative" hidden object when
// invoking the 'onMessage' callback for FastIPC messages.
v8Util.setHiddenValue(globalThis, 'fastIpcNative', {
  onMessage (internal: boolean, channel: string, ports: MessagePort[], args: any[]) {
    const sender = internal ? fastIpcRendererInternal : fastIpcRenderer;
    sender.emit(channel, { sender, ports }, ...args);
  }
});
