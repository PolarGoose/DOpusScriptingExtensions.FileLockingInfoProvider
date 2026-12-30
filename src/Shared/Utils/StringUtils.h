#pragma once

inline std::string ToUtf8(std::wstring_view wideStr) {
  return boost::locale::conv::utf_to_utf<char>(
    wideStr.data(),
    wideStr.data() + wideStr.size()
  );
}

inline std::wstring ToUtf16(std::string_view utf8Str) {
  return boost::locale::conv::utf_to_utf<wchar_t>(
    utf8Str.data(),
    utf8Str.data() + utf8Str.size()
  );
}
