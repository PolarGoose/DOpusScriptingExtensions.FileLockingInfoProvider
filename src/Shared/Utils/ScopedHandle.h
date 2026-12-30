#pragma once

namespace Priv {
template<typename Handle, auto Close>
struct HandleDeleter {
  using pointer = Handle;

  void operator()(Handle h) const noexcept {
    if (h != nullptr && h != INVALID_HANDLE_VALUE) {
      Close(h);
    }
  }
};

template<typename Handle, auto Close>
using UniqueHandle = std::unique_ptr<Handle, HandleDeleter<Handle, Close>>;
}

using ScopedHandle = Priv::UniqueHandle<HANDLE, CloseHandle>;
using ScopedServiceHandle = Priv::UniqueHandle<SC_HANDLE, CloseServiceHandle>;
using ScopedFindVolumeHandle = Priv::UniqueHandle<HANDLE, FindVolumeClose>;
