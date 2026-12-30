#pragma once

#include <grpc_generated/FileLockingInfoProvider.grpc.pb.h>
#include "Shared/GrpcAddress.h"
#include "Shared/Utils/LockGuard.h"
#include "ComDll/FileLockingInfoProvider/ProcessInfo.h"
#include "ComDll/FileLockingInfoProvider/DevicePathToDrivePathConverter.h"

class LockedFilesDatabase final : private boost::noncopyable {
public:
  static LockedFilesDatabase* GetInstance() {
    static LockedFilesDatabase instance;
    return &instance;
  }

  std::vector<ATL::CComPtr<IProcessInfo>> GetLockingProcesses(std::wstring path) const {
    NormalizeFilePath(path);

    LOCK_GUARD(_databaseMutex);
    const auto& [pidsByPath, processesByPid] = _snapshot;

    std::set<uint64_t> uniquePids;
    if (!path.ends_with(L'\\')) {
      const auto fileIt = pidsByPath.find(path);
      if (fileIt == pidsByPath.end()) {
        return {};
      }
      uniquePids.insert_range(fileIt->second);
    }
    else {
      for (auto it = pidsByPath.lower_bound(path); it != pidsByPath.end() && it->first.starts_with(path); ++it) {
        uniquePids.insert_range(it->second);
      }
    }

    std::vector<ATL::CComPtr<IProcessInfo>> result;
    result.reserve(uniquePids.size());
    for (uint64_t pid : uniquePids) {
      if (auto it = processesByPid.find(pid); it != processesByPid.end()) {
        result.push_back(it->second);
      }
    }

    return result;
  }

  ~LockedFilesDatabase() {
    _stopEvent.Notify();
    _updateThread.join();
  }

private:
  struct Snapshot {
    std::map<std::wstring, std::set<uint64_t>> pidsByPath;
    std::map<uint64_t, ATL::CComPtr<IProcessInfo>> processesByPid;
  };

  LockedFilesDatabase() {
    _connection = GrpcGenerated::FileLockingInfoProviderServiceGrpc::NewStub(CreateFileLockingInfoChannel(GetGrpcUnixSocketAddress()));
    _updateThread = std::thread(&LockedFilesDatabase::UpdateDatabaseThread, this);
  }

  void UpdateDatabaseThread() {
    SPDLOG_INFO("Start UpdateDatabaseThread");

    try {
      while (!_stopEvent.HasBeenNotified()) {
        spdlog::stopwatch sw;
        SPDLOG_INFO("Update locked files database");

        SPDLOG_INFO("Create DevicePathToDrivePathConverter");
        DevicePathToDrivePathConverter devicePathToDrivePathConverter;

        SPDLOG_INFO("Call _connection->GetLockingProcessInfos");
        GrpcGenerated::LockingProcessInfos response;
        grpc::ClientContext context;
        const auto& res = _connection->GetLockingProcessInfos(&context, google::protobuf::Empty(), &response);
        if (!res.ok()) {
          SPDLOG_ERROR("GRPC call `GetLockingProcessInfos` failed:\n{}", res.error_message());
        }
        SPDLOG_INFO("_connection->GetLockingProcessInfos finished. Took {} seconds", sw);

        UpdateSnapshot(response, devicePathToDrivePathConverter);

        SPDLOG_INFO("Update database finished. Took {} seconds", sw);
        _stopEvent.WaitForNotificationWithTimeout(absl::Seconds(5));
      }
    }
    catch (const std::exception& ex) {
      SPDLOG_ERROR("Exit UpdateDatabaseThread because of exception:\n{}", ex.what());
    }
  }

  void UpdateSnapshot(const GrpcGenerated::LockingProcessInfos& response, const DevicePathToDrivePathConverter& converter) {
    Snapshot next;
    for (const auto& [pid, processInfo] : response.process_infos()) {
      next.processesByPid[pid] = CreateComObject<CProcessInfo, IProcessInfo>([&](auto& obj) {
        obj.Init(static_cast<UINT>(pid),
                 ToUtf16(processInfo.executable_path()),
                 ToUtf16(processInfo.domain_name()),
                 ToUtf16(processInfo.user_name()));
      });

      for (const auto& lockedPath : boost::range::join(processInfo.locked_files(), processInfo.modules())) {
        if (auto path = ConvertLockedPath(ToUtf16(lockedPath), converter)) {
          boost::algorithm::to_lower(*path);
          next.pidsByPath[std::move(*path)].emplace(pid);
        }
      }
    }

    LOCK_GUARD(_databaseMutex);
    std::swap(_snapshot, next);
  }

  static std::optional<std::wstring> ConvertLockedPath(std::wstring path, const DevicePathToDrivePathConverter& converter) {
    // Non-device paths are modules, so they don't need a directory check.
    if (!path.starts_with(L"\\Device\\")) {
      return path;
    }

    constexpr std::wstring_view mupPrefix = L"\\Device\\Mup\\";
    if (path.starts_with(mupPrefix)) {
      // Convert \Device\Mup\server\share to \\server\share.
      path.replace(0, mupPrefix.size(), L"\\\\");
    }
    else {
      auto drivePath = converter.GetDriveLetterBasedFullName(path);
      if (!drivePath) {
        return std::nullopt;
      }
      path = std::move(*drivePath);
    }

    AddTrailingBackslashIfDirectory(path);
    return path;
  }

  // The host executable may not be longPathAware. Extend paths for filesystem
  // calls only; the database uses ordinary drive and UNC paths as keys.
  static std::filesystem::path ExtendPathWithLongPathPrefix(std::filesystem::path path) {
    if (path.native().size() < MAX_PATH || path.is_relative()) {
      return path;
    }

    const auto& name = path.make_preferred().native();
    if (name.starts_with(LR"(\\?\)") || name.starts_with(LR"(\\.\)") || name.starts_with(LR"(\??\)")) {
      return path;
    }

    // Win32 doesn't resolve "." and ".." after the extended-length prefix.
    const auto normalized = path.lexically_normal();
    if (normalized.native().starts_with(LR"(\\)")) {
      return LR"(\\?\UNC\)" + normalized.native().substr(2);
    }
    return LR"(\\?\)" + normalized.native();
  }

  // Examples:
  // * "C:\Test\File.txt" -> "c:\test\file.txt"
  // * "C:/Test/File.txt" -> "c:\test\file.txt"
  // * "C:\Test\Directory" -> "c:\test\directory\"
  // * "C:\Test\Directory\\" -> "c:\test\directory\"
  // * "C:\Test\Directory\" -> "c:\test\directory\"
  // * "Z:\home\user" -> "\\wsl.localhost\ubuntu-24.04\home\user\"
  static void NormalizeFilePath(std::wstring& path) {
    std::error_code ec;
    auto normalizedPath = std::filesystem::canonical(ExtendPathWithLongPathPrefix(path), ec);
    path = ec ? std::filesystem::absolute(path).lexically_normal() : std::move(normalizedPath);
    AddTrailingBackslashIfDirectory(path);
    boost::algorithm::to_lower(path);
  }

  static void AddTrailingBackslashIfDirectory(std::wstring& path) {
    std::error_code ec;
    if (!path.ends_with(L'\\') && std::filesystem::is_directory(ExtendPathWithLongPathPrefix(path), ec)) {
      path.push_back(L'\\');
    }
  }

  mutable std::mutex _databaseMutex;
  Snapshot _snapshot;
  std::thread _updateThread;
  absl::Notification _stopEvent;
  std::unique_ptr<GrpcGenerated::FileLockingInfoProviderServiceGrpc::Stub> _connection;
};
