#include "runner.hpp"
#include "tools.hpp"
#include <windows.h>
#include <fstream>

namespace lab {
namespace {
struct Handle {
    HANDLE h=nullptr;
    ~Handle(){ if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
};
std::string read(const fs::path& f) {
    std::ifstream input(f,std::ios::binary);
    if(!input) throw std::runtime_error("Cannot read "+utf8(f));
    return {std::istreambuf_iterator<char>(input),{}};
}
void start(Handle& process,const fs::path& exe,const std::wstring& args,HANDLE out=nullptr) {
    PROCESS_INFORMATION p{};
    STARTUPINFOW startup{}; startup.cb=sizeof(startup);
    if(out) {
        startup.dwFlags=STARTF_USESTDHANDLES;
        startup.hStdOutput=startup.hStdError=out;
    }
    auto cmd=L"\""+exe.wstring()+L"\" "+args;
    if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,out!=nullptr,CREATE_NO_WINDOW,
                       nullptr,nullptr,&startup,&p))
        throw std::runtime_error("Cannot start "+utf8(exe)+" (Windows "+std::to_string(GetLastError())+")");
    process.h=p.hProcess; CloseHandle(p.hThread);
}
std::wstring quote(const fs::path& p) {
    auto x=p.generic_wstring();
    if(x.find_first_of(L"\"\r\n;")!=x.npos) throw std::runtime_error("Invalid path");
    return L"\""+x+L"\"";
}
std::string runBuild(fs::path cmake,fs::path dir,std::wstring args,Bus& bus) {
    auto log=dir/"build.log";
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    Handle out{CreateFileW(log.c_str(),GENERIC_WRITE,FILE_SHARE_READ,&sa,CREATE_ALWAYS,0,nullptr)};
    if(out.h==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create build log");
    Handle proc;
    start(proc,cmake,args,out.h);
    if(WaitForSingleObject(proc.h,180000)!=WAIT_OBJECT_0) {
        TerminateProcess(proc.h,2); throw std::runtime_error("Build timed out");
    }
    DWORD code=1; GetExitCodeProcess(proc.h,&code);
    CloseHandle(out.h); out.h=nullptr;
    auto text=read(log);
    if(code) {
        bus.log("! "+text.substr(0,12000));
        throw std::runtime_error("Build failed: "+utf8(log));
    }
    return text;
}
Program prepareOne(fs::path root,fs::path source,Bus& bus) {
    if(source.is_relative()) source=root/"scripts"/source;
    source=fs::weakly_canonical(source);
    if(!fs::is_regular_file(source)) throw std::runtime_error("Missing script: "+utf8(source));
    if(source.extension()==".exe") {
        auto cpp=source;cpp.replace_extension(".cpp");
        return {source,utf8(source.filename()),fs::exists(cpp)?read(cpp):"","Precompiled SDK v1"};
    }
    if(source.extension()!=".cpp") throw std::runtime_error("Expected an SDK .cpp or .exe");
    auto contents=read(source);
    bool direct=contents.find("KSP_DIRECT")!=std::string::npos;
    auto [cm,cpp,ninja,vcpkg]=Tools(root);
    if(cm.empty()||cpp.empty()||ninja.empty()||!fs::exists(file(cm))||!fs::exists(file(cpp))||!fs::exists(file(ninja)))
        throw std::runtime_error("Configure toolchain.txt or run a precompiled .exe");
    auto tag=std::hash<std::string>{}(utf8(source)+cm+cpp+ninja+vcpkg+utf8(root)+contents);
    auto dir=root/"cache"/std::to_string(tag);
    fs::create_directories(dir);
    bus.log("Building "+utf8(source.filename()));
    std::wstring args=L"-G Ninja -S "+quote(root/"sdk")+L" -B "+quote(dir)
        +L" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="+quote(file(cpp))
        +L" -DCMAKE_MAKE_PROGRAM="+quote(file(ninja))+L" -DSCRIPT_FILE="+quote(source);
    if(direct) {
        if(vcpkg.empty()) throw std::runtime_error("KSP_DIRECT requires P2 vcpkg");
        args+=L" -DKSP_LINK_RPC=ON -DVCPKG_MANIFEST_INSTALL=OFF -DVCPKG_TARGET_TRIPLET=x64-mingw-static"
              L" -DVCPKG_HOST_TRIPLET=x64-mingw-static -DCMAKE_TOOLCHAIN_FILE="+quote(file(vcpkg)/"scripts/buildsystems/vcpkg.cmake");
    }
    runBuild(file(cm),dir,args,bus);
    auto info=runBuild(file(cm),dir,L"--build "+quote(dir),bus);
    if(contents!=read(source)) throw std::runtime_error("Source changed during build, retry");
    bus.log(info.find("no work to do")!=info.npos?"Cache hit":"Build OK");
    return {dir/"script.exe",utf8(source.filename()),contents,"SDK v1.1 / C++20 Release / "+cpp+" / "+std::to_string(tag)};
}
}
Queue prepare(fs::path root,Words paths,Bus& bus) {
    Queue result;
    for(size_t i=0;i<paths.size();++i) {
        auto p=prepareOne(root,file(paths[i]),bus);
        p.alias=utf8(file(paths[i]).stem());
        if(i+1<paths.size() && paths[i+1]=="as") {
            i+=2;
            if(i>=paths.size()) throw std::runtime_error("Expected alias after as");
            p.alias=paths[i];
        }
        if(p.alias.empty()||p.alias.size()>64||p.alias.find_first_of(" .[]=\\/\"#\t\r\n")!=p.alias.npos)
            throw std::runtime_error("Use a simple script alias: file.exe as name");
        for(auto& prev:result) if(prev.alias==p.alias)
            throw std::runtime_error("Duplicate script name. Use: a.exe as first a.exe as second");
        // Only dispatch Describe to an SDK that advertises it. Old scripts
        // map any unknown operation to on_stop, which must never run here.
        p.modern=read(p.exe).find("ksp_describe_1_1")!=std::string::npos;
        if(p.modern) {
            ksp::wire::Request req;req.op=ksp::wire::Op::Describe;req.demo=true;
            p.schema=Child(p.exe).request(req);
        } else bus.log("Legacy script "+p.alias+": parameters available after first setup");
        result.push_back(std::move(p));
    }
    return result;
}
struct Child::Impl {
    Handle pipe,proc;
    ~Impl() {
        if(proc.h && WaitForSingleObject(proc.h,50)==WAIT_TIMEOUT) {
            TerminateProcess(proc.h,1);
            WaitForSingleObject(proc.h,500);
        }
    }
};
Child::Child(const fs::path& exe):impl(std::make_unique<Impl>()) {
    static std::atomic_uint count{};
    std::wstring name=L"\\\\.\\pipe\\KSPController."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(++count);
    auto pipe=impl->pipe.h=CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,1,16384,16384,0,nullptr);
    if(pipe==INVALID_HANDLE_VALUE) throw std::runtime_error("Pipe create failed");
    start(impl->proc,exe,name);
    auto limit=Clock::now()+3s;
    while(!ConnectNamedPipe(pipe,nullptr)) {
        auto error=GetLastError();
        if(error==ERROR_PIPE_CONNECTED) break;
        if(error!=ERROR_PIPE_LISTENING || !alive() || Clock::now()>limit)
            throw std::runtime_error("SDK handshake failed: "+utf8(exe));
        Sleep(1);
    }
    ULONG pid=0;
    if(!GetNamedPipeClientProcessId(pipe,&pid)||pid!=GetProcessId(impl->proc.h))
        throw std::runtime_error("Unexpected pipe client");
}
Child::~Child()=default;
bool Child::alive(){return WaitForSingleObject(impl->proc.h,0)==WAIT_TIMEOUT;}
ksp::wire::Reply Child::request(const ksp::wire::Request& req) {
    using namespace ksp::wire;
    auto p=impl->pipe.h;
    DWORD n;
    if(!WriteFile(p,&req,sizeof(req),&n,nullptr)||n!=sizeof(req))
        throw std::runtime_error("Script pipe closed");
    auto until=Clock::now()+(req.op==Op::Setup?5000ms:req.op==Op::Tick?500ms:req.op==Op::Describe?2000ms:150ms);
    Reply result;
    while(!ReadFile(p,&result,sizeof(result),&n,nullptr)) {
        if(GetLastError()!=ERROR_NO_DATA || !alive()) throw std::runtime_error("Script exited or invalid reply");
        if(Clock::now()>until) throw std::runtime_error("Script timeout");
        Sleep(1);
    }
    if((n!=sizeof(result) && n!=sizeof(LegacyReply)) || result.version!=abi || result.fields.count<0 || result.fields.count>capacity)
        throw std::runtime_error("Script ABI mismatch");
    result.log[sizeof(result.log)-1]=0;
    for(int i=0;i<result.fields.count;i++) {
        auto& f=result.fields.items[i];
        f.name[sizeof(f.name)-1]=0;
        if(!std::isfinite(f.value)) throw std::runtime_error("Invalid script data");
    }
    for(auto* list:{&result.metrics,&result.consumed}) {
        if(list->count<0 || list->count>capacity) throw std::runtime_error("Invalid SDK reply");
        for(int i=0;i<list->count;++i) {
            list->items[i].name[47]=0;
            if(!std::isfinite(list->items[i].value)) throw std::runtime_error("Non-finite metric");
        }
    }
    for(auto& unit:result.units) unit[23]=0;
    if(result.error) throw std::runtime_error(result.log);
    if(!ksp::valid(result.command)) throw std::runtime_error("Control out of range");
    return result;
}
}
