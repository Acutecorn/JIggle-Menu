#include <commctrl.h>
static atomic<bool> filtering{false};
static atomic<int> mx{0},my{0},scrollDelta{0};
static atomic<bool> typing{false},resetCam{false};
static atomic<int> orbitX{0},orbitY{0},zoom{0};
static bool ctrlHeld(){return (GetAsyncKeyState(VK_CONTROL)&0x8000)!=0;}
static bool filterKey(UINT key){
    return key>0 && key<255 && key!=VK_MENU &&
        key!=VK_LMENU && key!=VK_RMENU && key!=VK_LWIN && key!=VK_RWIN;
}
// Window thread only. Track raw and ordinary messages independently. A
// release belonging to a press before opening must still reach the game.
static array<unsigned char,256> captured{};
static unsigned heldCount=0;
static atomic<UINT> primaryKey{VK_F8};
static atomic<bool> toggleRequested{false};
static HWND listener=nullptr;
static bool altDown=false;
static bool captureKey(UINT,bool,unsigned,bool);
static bool shortcutKey(UINT key,bool down,bool alt,unsigned channel,bool repeat){
    if(key==VK_MENU||key==VK_LMENU||key==VK_RMENU)altDown=down;
    if(key>=256)return false;
    if(!down)return captureKey(key,false,channel,false);
    if(captured[key]&channel)return true;
    if(!alt || (key!='J' && key!=primaryKey))return false;
    // Raw input and WM_SYSKEYDOWN describe the same physical press.
    if(!captured[key]&&!repeat)toggleRequested=true;
    captured[key]|=channel;++heldCount;
    return true;
}
static bool captureKey(UINT key,bool down,unsigned channel,bool repeat=false){
    if(!filterKey(key))return false;
    auto& mask=captured[key];
    if(mask&channel){
        if(!down){mask&=~channel;--heldCount;}
        return true;
    }
    if(!down||!show)return false;
    if(repeat)return true;
    mask|=channel;++heldCount;
    if(key==VK_ESCAPE)show=false;
    return true;
}
static void clearPanelInput(){
    typing=false;cameraMode=false;resetCam=false;orbitX=0;orbitY=0;zoom=0;
}
static bool mouseMessage(UINT msg){
    return msg>=WM_MOUSEFIRST && msg<=WM_MOUSELAST;
}
static LRESULT CALLBACK panelInput(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
    if(msg==WM_NCDESTROY||msg==WM_KILLFOCUS){
        show=false;toggleRequested=false;altDown=false;
        captured.fill(0);heldCount=0;
        if(msg==WM_NCDESTROY){
            RemoveWindowSubclass(h,panelInput,id);
            listener=nullptr;filtering=false;
        }
        return DefSubclassProc(h,msg,wp,lp);
    }
    if(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN||msg==WM_KEYUP||msg==WM_SYSKEYUP){
        bool down=msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN;
        bool repeat=(lp&(1LL<<30))!=0;
        bool alt=altDown||(lp&(1LL<<29))!=0;
        if(shortcutKey(UINT(wp),down,alt,1,repeat))return 0;
        if(msg==WM_KEYDOWN && captureKey(UINT(wp),true,1,repeat))return 0;
    }
    if(msg==WM_SYSCHAR && wp<128 && captured[toupper(int(wp))])return 0;
    if(show && (msg==WM_CHAR||msg==WM_DEADCHAR||msg==WM_UNICHAR))
        return msg==WM_UNICHAR && wp==UNICODE_NOCHAR ? TRUE : 0;
    if(msg==WM_INPUT && (show||heldCount||altDown||(GetAsyncKeyState(VK_MENU)&0x8000))){
        RAWINPUT input{};UINT bytes=sizeof(input);
        if(GetRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,&input,&bytes,sizeof(RAWINPUTHEADER))==UINT(-1))
            return DefSubclassProc(h,msg,wp,lp);
        if(input.header.dwType==RIM_TYPEKEYBOARD){
            const auto& k=input.data.keyboard;
            bool down=!(k.Flags&RI_KEY_BREAK);
            bool alt=altDown||k.Message==WM_SYSKEYDOWN||(GetAsyncKeyState(VK_MENU)&0x8000);
            if(shortcutKey(k.VKey,down,alt,2,false) ||
               (down && k.Message!=WM_SYSKEYDOWN && captureKey(k.VKey,true,2)))
                return DefWindowProcW(h,msg,wp,lp);
        }
        if(show && input.header.dwType==RIM_TYPEMOUSE && GetForegroundWindow()==h){
            if(!(input.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE)){
                mx+=input.data.mouse.lLastX;my+=input.data.mouse.lLastY;
            }
            return DefWindowProcW(h,msg,wp,lp);
        }
    }
    if(show && filtering && GetForegroundWindow()==h){
        if(mouseMessage(msg)){
            if(msg==WM_MOUSEWHEEL){
                if(!typing && (GET_KEYSTATE_WPARAM(wp)&MK_CONTROL))zoom+=GET_WHEEL_DELTA_WPARAM(wp);
                else scrollDelta+=GET_WHEEL_DELTA_WPARAM(wp);
            }
            if(msg==WM_MBUTTONDOWN && !typing && (wp&MK_CONTROL))resetCam=true;
            return 0;
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static void inputStart(HWND h){
    if(listener==h && filtering)return;
    filtering=GetWindowThreadProcessId(h,nullptr)==GetCurrentThreadId() &&
        SetWindowSubclass(h,panelInput,0x4a47,0)!=FALSE;
    if(filtering){listener=h;trace("Shortcut listener attached");}
}
