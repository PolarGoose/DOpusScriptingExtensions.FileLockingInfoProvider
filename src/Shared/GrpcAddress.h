#pragma once

inline std::string GetGrpcUnixSocketAddress() {
  return "unix:C:\\Program Files\\DOpusScriptingExtensions.FileLockingInfoProvider\\grpc.sock";
}

inline std::shared_ptr<grpc::Channel> CreateFileLockingInfoChannel(const std::string& address) {
  // A single snapshot contains files and modules for every process and can exceed gRPC's 4 MiB default.
  grpc::ChannelArguments args;
  args.SetMaxReceiveMessageSize(64 * 1024 * 1024);
  return grpc::CreateCustomChannel(address, grpc::InsecureChannelCredentials(), args);
}
