#pragma once
#include "lab.hpp"
#include <fstream>
namespace lab {
struct Tools {
    std::string cm,cpp,ninja,vcpkg;
    explicit Tools(const fs::path& root) {
        std::ifstream in(root/"toolchain.txt");
        if(in) {
            std::getline(in,cm);std::getline(in,cpp);
            std::getline(in,ninja);std::getline(in,vcpkg);
        } else {
            // A portable folder unpacked directly beside the P2 installation.
            auto p=root.parent_path()/"p2-vcpkg";
            if(!fs::exists(p/"installed/x64-mingw-static")) return;
            vcpkg=utf8(p);
            cm=utf8(p/"downloads/tools/cmake-4.4.5-windows/cmake-4.4.5-windows-x86_64/bin/cmake.exe");
            auto bin=root.parent_path()/"p2-ucrt64/bin";
            if(!fs::exists(bin/"g++.exe")) bin="D:/msys64/ucrt64/bin";
            cpp=utf8(bin/"g++.exe");ninja=utf8(bin/"ninja.exe");
        }
    }
};
}
