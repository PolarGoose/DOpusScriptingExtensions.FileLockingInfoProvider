#pragma once

#include <Windows.h>
#include <winternl.h>
#include <wtypes.h>
#include <Psapi.h>
#include <aclapi.h>

#include <atlbase.h>
#include <atlcom.h>
#include <atlctl.h>
#include <atlsafe.h>
#include <atlstr.h>

#include <comdef.h>

#include <array>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <absl/synchronization/notification.h>

#pragma warning(push)
#pragma warning(disable : 4996)
#include <grpcpp/grpcpp.h>
#pragma warning(pop)
#include <google/protobuf/empty.pb.h>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/locale/encoding_utf.hpp>
#include <boost/noncopyable.hpp>
#include <boost/preprocessor/wstringize.hpp>
#include <boost/range/join.hpp>
#include <boost/system/error_code.hpp>
#include <boost/filesystem.hpp>

#include <spdlog/spdlog.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/stopwatch.h>
