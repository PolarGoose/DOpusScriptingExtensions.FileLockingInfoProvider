#include <doctest/doctest.h>
#include "Shared/GrpcAddress.h"
#include "WindowsService/FileLockingInfoProviderServiceGrpcImpl.h"
#include "ComDll/FileLockingInfoProvider/DevicePathToDrivePathConverter.h"

static void AssertContainsProcess(const GrpcGenerated::LockingProcessInfos& lockingProcessInfos,
                                  std::function<bool(const GrpcGenerated::ProcessInfo&)> predicate,
                                  const std::string_view errorMessage) {
  for (const auto& [pid, processInfo] : lockingProcessInfos.process_infos()) {
    if (predicate(processInfo)) {
      return;
    }
  }
  FAIL(errorMessage);
}

static void AssertDoesNotContainProcess(const GrpcGenerated::LockingProcessInfos& lockingProcessInfos,
                                        std::function<bool(const GrpcGenerated::ProcessInfo&)> predicate,
                                        const std::string_view errorMessage) {
  for (const auto& [pid, processInfo] : lockingProcessInfos.process_infos()) {
    if (predicate(processInfo)) {
      FAIL(errorMessage);
    }
  }
}

static bool ContainsElement(const google::protobuf::RepeatedPtrField<std::string>& array, const std::string& element) {
  for (const auto& item : array) {
    if (_stricmp(item.c_str(), element.c_str()) == 0) {
      return true;
    }
  }
  return false;
}

static bool ContainsElement(const google::protobuf::RepeatedPtrField<std::string>& array, std::function<bool(const std::string&)> predicate) {
  for (const auto& item : array) {
    if (predicate(item)) {
      return true;
    }
  }
  return false;
}

static bool ContainsFilePath(const DevicePathToDrivePathConverter& devicePathToDrivePathConverter, const google::protobuf::RepeatedPtrField<std::string>& array, std::wstring filePath) {
  return ContainsElement(array, [&](const std::string& path) {
    const auto& driveBasedPath = devicePathToDrivePathConverter.GetDriveLetterBasedFullName(ToUtf16(path));
    if(!driveBasedPath) {
      return false;
    }
    return boost::algorithm::to_lower_copy(*driveBasedPath) == boost::algorithm::to_lower_copy(filePath);
  });
}

static std::string GetUniqueUnixSocketTempFile() {
  return std::string("unix:") + (boost::filesystem::temp_directory_path() / boost::filesystem::unique_path("%%%%-%%%%-%%%%.sock")).string();
}

static GrpcGenerated::LockingProcessInfos FetchSnapshot(GrpcGenerated::FileLockingInfoProviderServiceGrpc::Service& service) {
  const auto tempUnixSocketPath = GetUniqueUnixSocketTempFile();

  grpc::ServerBuilder builder;
  builder.AddListeningPort(tempUnixSocketPath, grpc::InsecureServerCredentials());
  builder.RegisterService(&service);
  const auto grpcServer = builder.BuildAndStart();

  REQUIRE(grpcServer != nullptr);

  auto client = GrpcGenerated::FileLockingInfoProviderServiceGrpc::NewStub(CreateFileLockingInfoChannel(tempUnixSocketPath));

  GrpcGenerated::LockingProcessInfos response;
  grpc::ClientContext context;
  spdlog::stopwatch sw;
  const auto status = client->GetLockingProcessInfos(&context, google::protobuf::Empty(), &response);
  SPDLOG_INFO("client->GetLockingProcessInfos time taken: {} seconds\n", sw);

  REQUIRE_MESSAGE(status.ok(), status.error_message());
  return response;
}

TEST_CASE("ProcessHandlesServiceGrpcServer test") {
  FileLockingInfoProviderServiceGrpcImpl processHandlesServiceGrpcImpl;
  DevicePathToDrivePathConverter devicePathToDrivePathConverter;
  const auto response = FetchSnapshot(processHandlesServiceGrpcImpl);

  REQUIRE(response.process_infos_size() > 0);
  REQUIRE(response.process_infos().contains(4)); // Contains "System" process with PID=4

  AssertContainsProcess(response,
    [](const auto& info) { return info.domain_name() == "NT AUTHORITY"; },
    "Should have process with domain_name = 'NT AUTHORITY'");

  AssertContainsProcess(response,
    [](const auto& info) { return info.user_name() == "SYSTEM"; },
    "Should have process with user_name = 'SYSTEM'");

  AssertContainsProcess(response,
    [](const auto& info) { return ContainsElement(info.modules(), "C:\\WINDOWS\\SYSTEM32\\ntdll.dll"); },
    "Should contain module 'C:\\WINDOWS\\SYSTEM32\\ntdll.dll'");

  AssertContainsProcess(response,
    [](const auto& info) { return ContainsElement(info.modules(), "C:\\Windows\\System32\\svchost.exe"); },
    "Should contain module 'C:\\Windows\\System32\\svchost.exe'");

  AssertContainsProcess(response,
    [&](const auto& info) { return ContainsFilePath(devicePathToDrivePathConverter, info.locked_files(), L"C:\\Windows\\System32\\en-US\\svchost.exe.mui"); },
    "Should contain locked file 'C:\\Windows\\System32\\en-US\\svchost.exe.mui'");

  AssertContainsProcess(response,
    [&](const auto& info) { return ContainsFilePath(devicePathToDrivePathConverter, info.locked_files(), L"C:\\Windows\\System32"); },
    "Should contain locked folder 'C:\\Windows\\System32\\'");

  AssertDoesNotContainProcess(response,
    [](const auto& info) {
      return ContainsElement(info.modules(), [](const std::string& path) {
        return path.starts_with(R"(\\?\)");
        });
    },
    "Should not contain path that start with \\\\?\\");
}
