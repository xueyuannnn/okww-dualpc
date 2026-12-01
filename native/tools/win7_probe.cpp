// Standalone loader probe: no Qt, Python, capture device or input operations.
#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <initializer_list>
namespace {
HANDLE output = INVALID_HANDLE_VALUE;
void log(const wchar_t *value) {
    char buffer[4096];
    const auto n = WideCharToMultiByte(CP_UTF8,0,value,-1,buffer,sizeof(buffer),nullptr,nullptr);
    DWORD written=0;
    if(n>1)WriteFile(output,buffer,DWORD(n-1),&written,nullptr);
    WriteFile(output,"\r\n",2,&written,nullptr);
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR command,int) {
    const bool quiet=command && wcsstr(command,L"--quiet");
    wchar_t root[MAX_PATH],path[MAX_PATH],message[1024];
    GetModuleFileNameW(nullptr,root,MAX_PATH);
    auto slash=wcsrchr(root,L'\\');if(!slash)return 2;*slash=0;
    SetCurrentDirectoryW(root);SetDllDirectoryW(root);
    swprintf_s(path,L"%s\\win7-loader-report.txt",root);
    output=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(output==INVALID_HANDLE_VALUE){MessageBoxW(nullptr,L"无法创建诊断记录，请解压到可写目录。",L"Win7 检测",MB_OK);return 3;}
    log(L"OK-WW DualPC Win7 loader test (no device input)");
    SYSTEM_INFO si{};GetNativeSystemInfo(&si);
    swprintf_s(message,L"Native architecture=%u (9=AMD64, 0=x86)",si.wProcessorArchitecture);log(message);
    struct Version {ULONG size,major,minor,build,platform;WCHAR service[128];};
    using Query=LONG(WINAPI*)(Version*);
    const auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion"));
    Version version{};version.size=sizeof(version);
    if(query && query(&version)==0){swprintf_s(message,L"Windows=%lu.%lu.%lu %s",version.major,version.minor,version.build,version.service);log(message);}
    bool ok=si.wProcessorArchitecture==PROCESSOR_ARCHITECTURE_AMD64;
    for(const auto name : {L"Qt6Core.dll",L"Qt6Gui.dll",L"Qt6Widgets.dll",L"Qt6Network.dll",L"opencv_world500.dll"}) {
        SetLastError(0);const auto module=LoadLibraryW(name);const auto error=GetLastError();
        swprintf_s(message,L"%s: %s (error=%lu)",name,module?L"LOAD OK":L"LOAD FAILED",module?0:error);log(message);
        if(!module)ok=false;
        // Keep modules loaded until process exit to avoid plugin teardown order.
    }
    log(L"Next: run the application and send this file together with its logs.");
    CloseHandle(output);
    if(!quiet)MessageBoxW(nullptr,ok?L"基础运行库可以加载。请继续启动软件测试。\n诊断文件：win7-loader-report.txt":L"运行库检测失败，请把 win7-loader-report.txt 发给开发者。\n本工具未打开采集卡、未发送键鼠输入。",L"Win7 检测",MB_OK|(ok?MB_ICONINFORMATION:MB_ICONWARNING));
    return ok?0:1;
}
