#pragma once
#include <windows.h>
#include <cmath>
#include <optional>
#include <string>
#include <sstream>
#include <iomanip>
#include <locale>
namespace sc::home {
struct Point {
    float x,y,z;
    bool operator==(const Point&) const = default;
    bool valid() const {
        return std::abs(x)<=100000 && std::abs(y)<=100000 && std::abs(z)<=10000 &&
               (x!=0 || y!=0 || z!=0);
    }
    float distance(Point p) const { return std::hypot(x-p.x,y-p.y,z-p.z); }
};
inline std::optional<Point> load(const std::wstring& path) {
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(f==INVALID_HANDLE_VALUE) return {};
    char buf[128]{};
    DWORD n{};
    const bool ok=ReadFile(f,buf,sizeof buf,&n,nullptr)!=0;
    CloseHandle(f);
    if(!ok || !n || n>=sizeof buf || buf[n-1]!='\n') return {};
    std::istringstream in(std::string(buf,n));
    in.imbue(std::locale::classic());
    Point p{};
    std::string version,extra;
    if(!(in>>version>>p.x>>p.y>>p.z) || version!="SC_HOME_1" || !p.valid() || (in>>extra)) return {};
    return p;
}
inline bool save(const std::wstring& path,Point p) {
    if(!p.valid()) return false;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<"SC_HOME_1 "<<std::setprecision(9)<<p.x<<' '<<p.y<<' '<<p.z<<'\n';
    const auto text=out.str();
    const auto tmp=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    HANDLE f=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE) return false;
    DWORD n{};
    const bool ok=WriteFile(f,text.data(),DWORD(text.size()),&n,nullptr) && n==text.size() && FlushFileBuffers(f);
    CloseHandle(f);
    if(ok && load(tmp)==p && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}
}
