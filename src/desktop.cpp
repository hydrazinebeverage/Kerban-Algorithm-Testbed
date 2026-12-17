#include "view.hpp"
#include "tools.hpp"
#include <windows.h>
#include <d3d11.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <fstream>
#ifdef LAB_PREVIEW
#include "../tests/capture.hpp"
#endif
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
using namespace lab;
namespace {
LRESULT CALLBACK handle(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(ImGui_ImplWin32_WndProcHandler(h,msg,w,l)) return 1;
    if(msg==WM_GETMINMAXINFO) { reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={900,630};return 0; }
    if(msg==WM_CLOSE){PostQuitMessage(0);return 0;}
    return DefWindowProcW(h,msg,w,l);
}
void theme(HWND h) {
    auto& io=I::GetIO();
    io.IniFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_ViewportsEnable;
    float dpi=ImGui_ImplWin32_GetDpiScaleForHwnd(h);
    wchar_t win[MAX_PATH]; GetWindowsDirectoryW(win,MAX_PATH);
    auto font=fs::path(win)/"Fonts/msyh.ttc";
    if(fs::exists(font)) io.Fonts->AddFontFromFileTTF(utf8(font).c_str(),16*std::clamp(dpi,1.f,1.45f));
    auto& st=I::GetStyle();
    st.FrameRounding=5; st.ChildRounding=7; st.WindowPadding={12,10};
    st.FramePadding={9,5}; st.ItemSpacing={7,7};
    st.Colors[ImGuiCol_WindowBg]={.064,.064,.064,1};
    st.Colors[ImGuiCol_ChildBg]={.092,.092,.092,1};
    st.Colors[ImGuiCol_Border]={.14,.22,.3,1};
    st.Colors[ImGuiCol_Text]={.95,.95,.95,1};
    st.Colors[ImGuiCol_FrameBg]={.094,.16,.205,1};
    st.Colors[ImGuiCol_Button]={.12,.23,.31,1};
    st.Colors[ImGuiCol_ButtonHovered]={.1,.43,.47,1};
    P::GetStyle().Colors[ImPlotCol_PlotBg]={.025,.025,.025,1};
    P::GetStyle().FitPadding={0.02f,0.18f};
}
}
int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR args,int) {
    bool smoke=std::string_view(args).find("--smoke")!=std::string_view::npos;
    wchar_t path[32768]; GetModuleFileNameW(nullptr,path,32768);
    fs::path root=fs::path(path).parent_path();
    // Child executables may be in scripts/ or cache/ and need the bundled DLLs.
    std::wstring paths=root.wstring();
    Tools tools(root);
    if(!tools.cpp.empty() && fs::exists(file(tools.cpp)))
        paths+=L";"+file(tools.cpp).parent_path().wstring();
    if(auto pathEnv=_wgetenv(L"PATH")) paths+=L";"+std::wstring(pathEnv);
    SetEnvironmentVariableW(L"PATH",paths.c_str());
#ifdef LAB_PREVIEW
    smoke=true;
#endif
    ImGui_ImplWin32_EnableDpiAwareness();
    WNDCLASSW wc{}; wc.lpfnWndProc=handle; wc.hInstance=instance;
    wc.lpszClassName=L"KSPController.Lab"; wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    RegisterClassW(&wc);
    HWND h=CreateWindowW(wc.lpszClassName,L"Kerban-Algorithm-Testbed   /   " KAT_VERSION,WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,std::min(1440,GetSystemMetrics(SM_CXSCREEN)-40),
        std::min(960,GetSystemMetrics(SM_CYSCREEN)-75),nullptr,nullptr,instance,nullptr);
    if(!h) return 1;
#ifdef LAB_PREVIEW
    SetWindowPos(h,nullptr,0,0,1440,1050,SWP_NOACTIVATE|SWP_NOZORDER);
#endif
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount=2; desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.OutputWindow=h;
    desc.SampleDesc.Count=1; desc.Windowed=TRUE;
    IDXGISwapChain* chain=nullptr;
    ID3D11Device* device=nullptr;
    ID3D11DeviceContext* ctx=nullptr;
    ID3D11RenderTargetView* target=nullptr;
    for(auto kind:{D3D_DRIVER_TYPE_HARDWARE,D3D_DRIVER_TYPE_WARP})
        if(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr,kind,nullptr,0,nullptr,0,D3D11_SDK_VERSION,
            &desc,&chain,&device,nullptr,&ctx))) break;
    if(!device) return 2;
    IMGUI_CHECKVERSION(); I::CreateContext(); P::CreateContext();
    theme(h);
    ImGui_ImplWin32_Init(h); ImGui_ImplDX11_Init(device,ctx);
    if(!smoke) ShowWindow(h,SW_SHOW);
    Bus bus;
    std::jthread worker(engine,std::ref(bus),root);
    View view{bus,root};
    if(smoke || std::string_view(args)=="--demo") view.command("demo");
#ifdef LAB_PREVIEW
    bool verify=std::string_view(args)=="--ui-test",checked=false,ended=false;
    int checkStep=0;
    bool zoomY=false,zoomX=false,closeSent=false,restored=false;
    I::GetPlatformIO().Platform_ShowWindow=[](ImGuiViewport*){};
    view.command("exp new demo");
    view.command("queue ascent.exe hold_speed.exe");
    view.window=10;
    view.command("plot altitude");
    view.command("plot pid.p pid.i pid.d");
    if(verify) {
        view.command("pop 3");
        view.plots[2].pin=true;
    }
#endif
    RECT last{}; int code=0;
    auto start=Clock::now();
    while(!bus.quit) {
        MSG msg;
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg); DispatchMessageW(&msg);
            if(msg.message==WM_QUIT) bus.quit=true;
        }
        if(bus.quit) break;
        RECT rect; GetClientRect(h,&rect);
        if(rect.right<1 || rect.bottom<1){Sleep(40);continue;}
        if(!EqualRect(&rect,&last)) {
            last=rect;
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
            if(target) {target->Release();target=nullptr;}
            ID3D11Texture2D* buffer=nullptr;
            if(FAILED(chain->ResizeBuffers(0,rect.right,rect.bottom,DXGI_FORMAT_UNKNOWN,0)) ||
               FAILED(chain->GetBuffer(0,IID_PPV_ARGS(&buffer)))) {code=3;break;}
            device->CreateRenderTargetView(buffer,nullptr,&target); buffer->Release();
            if(!target){code=4;break;}
        }
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame();
#ifdef LAB_PREVIEW
        // ImGui-only test input. Never move the system cursor or send OS input.
        if(verify && Clock::now()-start>750ms && checkStep<14) {
            auto& io=I::GetIO();
            io.ConfigInputTrickleEventQueue=false;
            auto pos=checkStep<7?view.testY:view.testX;
            io.AddMouseViewportEvent(I::GetMainViewport()->ID);
            io.AddMousePosEvent(pos.x,pos.y);
            if(checkStep==2 || checkStep==9)io.AddMouseWheelEvent(0,1);
            ++checkStep;
        }
#endif
        I::NewFrame();
        view.frame(); I::Render();
        float bg[4]={.04,.06,.1,1};
        ctx->OMSetRenderTargets(1,&target,nullptr);
        ctx->ClearRenderTargetView(target,bg);
        ImGui_ImplDX11_RenderDrawData(I::GetDrawData());
#ifdef LAB_PREVIEW
        if(verify && checkStep==6) {
            zoomY=view.freeze && view.plots[0].manual && !view.plots[1].manual && view.high-view.low==10;
            view.followLive();view.plots[0].manual=false;
        }
        if(verify && checkStep==13) {
            zoomX=view.freeze && view.high-view.low<9;
            view.followLive();
        }
        if(verify && !checked && Clock::now()-start>1500ms) {
            for(auto* vp:I::GetPlatformIO().Viewports) {
                auto hwnd=static_cast<HWND>(vp->PlatformHandleRaw);
                if(vp->ID==view.testPopup && hwnd && hwnd!=h && IsWindow(hwnd) &&
                   (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST) &&
                   view.testGrid==std::vector<int>{1,2,4}) {
                    checked=true;
                    closeSent=PostMessageW(hwnd,WM_CLOSE,0,0);
                }
            }
        }
        if(verify && closeSent && !view.plots[2].out && view.testGrid==std::vector<int>{1,2,3,4})
            restored=true;
        if(verify && !ended && Clock::now()-start>3s) {
            view.command("exp end");ended=true;
        }
        if(Clock::now()-start> (verify?5s:9s)) {
            if(!capture(device,ctx,chain)||(!verify&&view.s.task.empty()))code=7;
            if(verify && (!checked||!view.review||view.review->trials.empty()))code=checked?9:8;
            if(verify && !restored)code=11;
            if(verify && (!zoomY||!zoomX))code=(!zoomY?10:0)+(!zoomX?20:0);
            break;
        }
#endif
        I::UpdatePlatformWindows(); I::RenderPlatformWindowsDefault();
        HRESULT hr=chain->Present(1,0);
        if(FAILED(hr)){code=5;break;}
        if(hr==DXGI_STATUS_OCCLUDED) Sleep(25);
#ifndef LAB_PREVIEW
        if(smoke && Clock::now()-start>1200ms) {
            if(!view.s.demo || view.live["altitude"].size()<5 || I::GetDrawData()->TotalVtxCount<100) code=6;
            break;
        }
    #endif
    }
    bus.quit=true; worker.join();
    I::DestroyPlatformWindows();
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown();
    P::DestroyContext(); I::DestroyContext();
    if(target) target->Release();
    chain->Release();ctx->Release();device->Release();
    DestroyWindow(h); UnregisterClassW(wc.lpszClassName,instance);
    return code;
}
