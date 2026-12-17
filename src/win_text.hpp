#pragma once
#include <windows.h>
#include <string>
#include <string_view>
namespace lab {
// MinGW's std::system_error can append a localized ANSI FormatMessage string.
// Keep valid UTF-8 (including game-supplied names) unchanged.
inline std::string messageUtf8(std::string_view text,UINT fallback=CP_ACP) {
    if(text.empty())return {};
    int n=static_cast<int>(text.size());
    if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),n,nullptr,0)>0)
        return std::string(text);
    int count=MultiByteToWideChar(fallback,0,text.data(),n,nullptr,0);
    if(!count)return "Windows error (message unavailable)";
    std::wstring wide(count,L' ');
    MultiByteToWideChar(fallback,0,text.data(),n,wide.data(),count);
    auto bytes=WideCharToMultiByte(CP_UTF8,0,wide.data(),count,nullptr,0,nullptr,nullptr);
    std::string utf8(bytes,' ');
    WideCharToMultiByte(CP_UTF8,0,wide.data(),count,utf8.data(),bytes,nullptr,nullptr);
    return utf8;
}
}
