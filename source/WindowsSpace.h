#pragma once
#include <windows.h>
#include <commctrl.h>
#include <functional>

namespace virgil {
// Only the outer VIRGIL window receives this subclass. Its embedded editor
// gets first refusal. JUCE may forward several WM_CHARs for one key down.
class WindowsSpace {
    HWND window{};
    std::function<void()> pressed;
    static bool plainSpace(HWND hwnd, WPARAM key) {
        if(key!=VK_SPACE || GetForegroundWindow()!=hwnd)return false;
        GUITHREADINFO info{sizeof(info)};
        if(!GetGUIThreadInfo(GetCurrentThreadId(),&info)||info.hwndCaret||
           GetAncestor(info.hwndFocus,GA_ROOT)!=hwnd)return false;
        for(int modifier:{VK_SHIFT,VK_CONTROL,VK_MENU,VK_LWIN,VK_RWIN})
            if(GetKeyState(modifier)&0x8000)return false;
        return true;
    }
    static LRESULT CALLBACK dispatch(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
        auto& self=*reinterpret_cast<WindowsSpace*>(data);
        if(msg==WM_NCDESTROY){
            RemoveWindowSubclass(hwnd,dispatch,id);
            self.window=nullptr;
        }
        if(msg==WM_KEYDOWN && plainSpace(hwnd,wp)){
            if(!(lp & (1L<<30)))self.pressed(); // ignore auto-repeat
            return 0;
        }
        return DefSubclassProc(hwnd,msg,wp,lp);
    }
public:
    WindowsSpace()=default;
    WindowsSpace(const WindowsSpace&)=delete;
    WindowsSpace& operator=(const WindowsSpace&)=delete;
    void attach(juce::Component& owner,std::function<void()> callback){
        auto h=static_cast<HWND>(owner.getWindowHandle());
        if(!window && h && SetWindowSubclass(h,dispatch,1,reinterpret_cast<DWORD_PTR>(this))){
            window=h;
            pressed=std::move(callback);
        }
    }
    ~WindowsSpace(){if(window)RemoveWindowSubclass(window,dispatch,1);}
};
}
