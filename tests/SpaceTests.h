#pragma once
#include "WindowsSpace.h"

namespace virgil {
// Exercise the native interface in a private JUCE window. SendMessage never
// types into the focused application. SetKeyboardState is thread-local.
static int spaceTests(){
    Component owner;
    owner.setBounds(80,80,180,100);
    WindowsSpace listener;
    int starts=0;
    auto attach=[&]{listener.attach(owner,[&]{++starts;});};
    attach(); // no peer yet
    owner.addToDesktop(0);
    attach();
    attach();
    const auto h=static_cast<HWND>(owner.getWindowHandle());
    auto send=[&](WPARAM k=VK_SPACE){SendMessageW(h,WM_KEYDOWN,k,1);};
    send(); // still hidden
    owner.setVisible(true);
    owner.toFront(true);
    SetForegroundWindow(h);
    SetFocus(h);
    if(!h||GetForegroundWindow()!=h)return fail("Space fixture requires an interactive desktop");
    send('A');
    SetFocus(nullptr);send();SetFocus(h);
    if(!CreateCaret(h,nullptr,1,12))return fail("Create text caret");
    send();
    DestroyCaret();
    BYTE original[256]{};
    if(!GetKeyboardState(original))return fail("Read keyboard state");
    for(auto modifier:{VK_SHIFT,VK_CONTROL,VK_MENU,VK_LWIN,VK_RWIN}){
        BYTE keys[256]{};
        keys[modifier]=0x80;
        if(!SetKeyboardState(keys))return fail("Set test modifier");
        send();
        if(!SetKeyboardState(original))return fail("Restore test modifier");
    }
    if(starts!=0)return fail("Space during typing, without focus or with a modifier");
    send();
    if(starts!=1)return fail("Duplicate Space listener");
    owner.removeFromDesktop(); // WM_NCDESTROY must retire the old handle
    owner.addToDesktop(0);
    attach();
    const auto other=static_cast<HWND>(owner.getWindowHandle());
    SetForegroundWindow(other);
    SetFocus(other);
    SendMessageW(other,WM_KEYDOWN,VK_SPACE,1);
    if(starts!=2)return fail("Space after window recreation");
    puts("PASS  Space focus, text caret, modifiers and window lifetime");
    return 0;
}
}
