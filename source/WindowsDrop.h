#pragma once
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#ifdef MessageBox
#undef MessageBox
#endif

namespace virgil {
// JUCE handles OLE. Also support applications which deliver an HDROP directly.
// Subclass only our own floating window, never FL's wrapper or its parent.
class WindowsDrop {
    HWND window{};
    std::function<void(juce::StringArray)> receive;
    static LRESULT CALLBACK dispatch(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
        auto& self=*reinterpret_cast<WindowsDrop*>(data);
        if(msg==WM_NCDESTROY){
            RemoveWindowSubclass(hwnd,dispatch,id);
            self.window=nullptr;
        }
        if(msg!=WM_DROPFILES)return DefSubclassProc(hwnd,msg,wp,lp);
        auto h=reinterpret_cast<HDROP>(wp);
        auto count=DragQueryFileW(h,0xffffffff,nullptr,0);
        juce::StringArray files;
        if(count==1){
            auto n=DragQueryFileW(h,0,nullptr,0);
            if(n>0&&n<32768){
                std::vector<wchar_t> path(n+1);
                if(DragQueryFileW(h,0,path.data(),n+1)==n)files.add(juce::String(path.data()));
            }
        }
        DragFinish(h);
        self.receive(std::move(files));
        return 0;
    }
public:
    void attach(juce::Component& target,std::function<void(juce::StringArray)> callback){
        receive=std::move(callback);
        auto h=static_cast<HWND>(target.getWindowHandle());
        if(h&&SetWindowSubclass(h,dispatch,1,reinterpret_cast<DWORD_PTR>(this))){
            window=h;
            DragAcceptFiles(h,TRUE);
        }
    }
    ~WindowsDrop(){
        if(window){
            DragAcceptFiles(window,FALSE);
            RemoveWindowSubclass(window,dispatch,1);
        }
    }
};
}
