#pragma once

#include <grpc_generated/FileLockingInfoProvider.pb.h>
#include "Shared/Utils/StringUtils.h"
#include "WindowsService/ProcExp152Driver.h"
#include "WindowsService/NtDll.h"

class LockedFilesProvider final : boost::noncopyable {
  ProcExp152Driver _procExp152Driver;
  NtDll _ntdll;

public:
  void GetLockingProcessInfos(GrpcGenerated::LockingProcessInfos& out) const {
    std::optional<USHORT> fileObjectTypeIndex;
    auto processInfos = out.mutable_process_infos();
    const auto table = _ntdll.QuerySystemHandleInformation();
    for (const auto& handle : table.handles) {
      try {
        // A process can lock a file through a loaded module even without a file handle.
        if (!processInfos->contains(handle.UniqueProcessId)) {
          processInfos->emplace(handle.UniqueProcessId, GetProcessInfo(handle.UniqueProcessId));
        }

        if (!fileObjectTypeIndex) {
          if (_procExp152Driver.GetHandleType(handle) != L"File") {
            continue;
          }
          fileObjectTypeIndex = handle.ObjectTypeIndex;
        }
        else if (handle.ObjectTypeIndex != *fileObjectTypeIndex) {
          continue;
        }

        auto name = _procExp152Driver.GetHandleName(handle);
        if (name && name->starts_with(L"\\Device\\") && !name->starts_with(L"\\Device\\NamedPipe\\") &&
            name != L"\\Device\\NamedPipe" && name != L"\\Device\\Afd" && name != L"\\Device\\CNG" &&
            name != L"\\Device\\DeviceApi" && name != L"\\Device\\KsecDD" && name != L"\\Device\\Nsi" &&
            name != L"\\Device\\Tcp" && !name->starts_with(L"\\Device\\NetBT_Tcpip_{") && name != L"\\Device\\RESOURCE_HUB" &&
            name != L"\\Device\\KsecDD" && name != L"\\Device\\PcwDrv" && name != L"\\Device\\ConDrv") {
          processInfos->at(handle.UniqueProcessId).add_locked_files(ToUtf8(*name));
        }
      }
      catch (const std::exception&) {
      }
    }
  }

private:
  GrpcGenerated::ProcessInfo GetProcessInfo(const ULONG_PTR pid) const {
    GrpcGenerated::ProcessInfo processInfo;

    const auto& openedProcess = _procExp152Driver.OpenProcess(pid);
    if (openedProcess == nullptr || openedProcess.get() == INVALID_HANDLE_VALUE) {
      return processInfo;
    }

    auto processFullName = GetProcessFullName(openedProcess.get());
    if (processFullName) {
      processInfo.set_executable_path(ToUtf8(*processFullName));
    }

    auto userAndDomainName = GetUserAndDomainName(openedProcess.get());
    if (userAndDomainName) {
      const auto& [userName, domainName] = *userAndDomainName;
      processInfo.set_user_name(ToUtf8(userName));
      processInfo.set_domain_name(ToUtf8(domainName));
    }

    for (const auto module : GetProcessModuleHandles(openedProcess.get())) {
      if (auto name = GetProcessModuleName(openedProcess.get(), module)) {
        processInfo.add_modules(ToUtf8(*name));
      }
    }

    return processInfo;
  }

  static std::optional<std::wstring> GetProcessFullName(const HANDLE openedProcess) {
    for (DWORD capacity = 1024; ; capacity *= 2) {
      auto buffer = std::make_unique_for_overwrite<wchar_t[]>(capacity);
      DWORD size = capacity;

      if (!QueryFullProcessImageNameW(/* hProcess  */ openedProcess,
                                      /* dwFlags   */ 0,
                                      /* lpExeName */ buffer.get(),
                                      /* lpdwSize  */ &size)) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
          return std::nullopt;
        }
        continue;
      }

      return std::wstring(buffer.get(), size);
    }
  }

  static std::optional<std::pair<std::wstring, std::wstring>> GetUserAndDomainName(const HANDLE openedProcess) {
    HANDLE token;
    if (!OpenProcessToken(/* ProcessHandle */ openedProcess,
                          /* DesiredAccess */ TOKEN_QUERY,
                          /* TokenHandle   */ &token)) {
      return std::nullopt;
    }
    
    ScopedHandle scopedToken{ token };
    
    DWORD tokenSize = 0;
    if (!GetTokenInformation(/* TokenHandle            */ scopedToken.get(),
                             /* TokenInformationClass  */ TokenUser,
                             /* TokenInformation       */ nullptr,
                             /* TokenInformationLength */ 0,
                             /* ReturnLength           */ &tokenSize)
         && GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
      return std::nullopt;
    }
    
    auto buf = std::make_unique_for_overwrite<std::byte[]>(tokenSize);
    if (!GetTokenInformation(/* TokenHandle            */ scopedToken.get(),
                             /* TokenInformationClass  */ TokenUser,
                             /* TokenInformation       */ buf.get(),
                             /* TokenInformationLength */ tokenSize,
                             /* ReturnLength           */ &tokenSize)) {
      return std::nullopt;
    }
    
    const auto* userInfo = reinterpret_cast<const TOKEN_USER*>(buf.get());
    
    DWORD userSize = 0;
    DWORD domainSize = 0;
    SID_NAME_USE sidName{};
    if (!LookupAccountSid(/* lpSystemName            */ nullptr,
                          /* Sid                     */ userInfo->User.Sid,
                          /* Name                    */ nullptr,
                          /* cchName                 */ &userSize,
                          /* ReferencedDomainName    */ nullptr,
                          /* cchReferencedDomainName */ &domainSize,
                          /* peUse                   */ &sidName)
        && GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
      return std::nullopt;
    }
    
    auto user = std::make_unique_for_overwrite<wchar_t[]>(userSize);
    auto domain = std::make_unique_for_overwrite<wchar_t[]>(domainSize);
    
    if (!LookupAccountSid(/* lpSystemName            */ nullptr,
                          /* Sid                     */ userInfo->User.Sid,
                          /* Name                    */ user.get(),
                          /* cchName                 */ &userSize,
                          /* ReferencedDomainName    */ domain.get(),
                          /* cchReferencedDomainName */ &domainSize,
                          /* peUse                   */ &sidName)) {
      return std::nullopt;
    }
    
    return std::pair{ std::wstring(user.get()), std::wstring(domain.get()) };
  }

  static std::vector<HMODULE> GetProcessModuleHandles(const HANDLE openedProcess) {
    std::vector<HMODULE> modules(1024);
    for (;;) {
      DWORD bufferSizeNeededInBytes = 0;
      if (!EnumProcessModules(/* hProcess   */ openedProcess,
                              /* lphModule  */ modules.data(),
                              /* cb         */ static_cast<DWORD>(modules.size() * sizeof(HMODULE)),
                              /* lpcbNeeded */ &bufferSizeNeededInBytes)) {
        return {};
      }

      const auto& requiredNumberOfModules = bufferSizeNeededInBytes / sizeof(HMODULE);

      if (requiredNumberOfModules <= modules.size()) {
        modules.resize(requiredNumberOfModules);
        return modules;
      }

      modules.resize(requiredNumberOfModules);
    }
  }

  static std::optional<std::wstring> GetProcessModuleName(const HANDLE openedProcess, const HMODULE processModuleHandle) {
    for (DWORD capacity = 1024; ; capacity *= 2) {
      auto buffer = std::make_unique_for_overwrite<wchar_t[]>(capacity);

      const auto& size = GetModuleFileNameExW(/* hProcess   */ openedProcess,
                                              /* hModule    */ processModuleHandle,
                                              /* lpFilename */ buffer.get(),
                                              /* nSize      */ capacity);

      if (size == 0) {
        return std::nullopt;
      }

      if (size == capacity) {
        continue;
      }

      std::wstring_view path(buffer.get(), size);

      // Some path contain '\\?\' at the beginning.
      // Remove it to convert a path like '\\?\C:\path' to 'C:\path'
      if (path.size() >= 7 &&
          path.starts_with(LR"(\\?\)") &&
          ((path[4] >= L'A' && path[4] <= L'Z') || (path[4] >= L'a' && path[4] <= L'z')) &&
          path[5] == L':' &&
          path[6] == L'\\') {
        return std::wstring(path.substr(4));
      }

      return std::wstring(path);
    }
  }
};
