// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstdlib>
#include <string>
#ifndef _WIN32
#include <filesystem>
#endif
namespace utvk {
// Keep user data outside read-only Unix game directories and app bundles.
inline std::string profileFile(const char* name){
#ifndef _WIN32
    if(const char* home=std::getenv("HOME");home&&home[0]=='/'){
#ifdef __APPLE__
        const auto root=std::filesystem::path(home)/"Library/Application Support/UT2004/System";
#else
        const auto root=std::filesystem::path(home)/".ut2004/System";
#endif
        std::error_code ec;
        std::filesystem::create_directories(root,ec);
        return (root/name).string();
    }
#endif
    return name;
}
}
