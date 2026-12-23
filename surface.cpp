#include "panel.h"
#include <backends/imgui_impl_dx11.h>
#include <d3d11.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <atomic>
#include <thread>
using Microsoft::WRL::ComPtr;
static atomic<bool> show{false},running{false};
static void trace(const string& msg){
    ofstream(dir/"JigglePanel.log",ios::app)<<GetTickCount64()<<" "<<msg<<endl;
}
#define CHECK(expr) do{HRESULT hr_=(expr);if(FAILED(hr_)){ostringstream e;e<<#expr<<" failed: 0x"<<hex<<hr_;throw runtime_error(e.str());}}while(false)
#include "capture.h"
struct Overlay {
    float px=200,py=180;
    POINT anchor{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> dc;
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> target;
    struct Layer {
        ComPtr<IDCompositionVisual> visual;
        ComPtr<IDCompositionSurface> surface;
        ComPtr<ID3D11Texture2D> image;
        ComPtr<ID3D11RenderTargetView> view;
        int w=0,h=0,left=0,top=0;
        vector<unsigned char> last,current;
        unsigned renders=0;
        void init(Overlay& ui,int width,int height){
            w=width;h=height;
            CHECK(ui.comp->CreateVisual(&visual));
            CHECK(ui.comp->CreateSurface(w,h,DXGI_FORMAT_B8G8R8A8_UNORM,
                DXGI_ALPHA_MODE_PREMULTIPLIED,&surface));
            CHECK(visual->SetContent(surface.Get()));
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width=w;desc.Height=h;desc.MipLevels=1;desc.ArraySize=1;
            desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
            desc.BindFlags=D3D11_BIND_RENDER_TARGET;
            CHECK(ui.device->CreateTexture2D(&desc,nullptr,&image));
            CHECK(ui.device->CreateRenderTargetView(image.Get(),nullptr,&view));
        }
        template<class T> void append(const ImVector<T>& src){
            auto bytes=reinterpret_cast<const unsigned char*>(src.Data);
            if(src.Size)current.insert(current.end(),bytes,bytes+src.size_in_bytes());
        }
        bool update(ID3D11DeviceContext* dc,ImDrawData& data,int x,int y){
            // Retain the previous composition surface when ImGui output is identical.
            current.clear();
            for(auto list:data.CmdLists){
                append(list->CmdBuffer);append(list->IdxBuffer);append(list->VtxBuffer);
            }
            bool pending=false;
            if(data.Textures)for(auto tex:*data.Textures)pending|=tex->Status!=ImTextureStatus_OK;
            if(renders && !pending && x==left && y==top && current==last)return false;
            last.swap(current);
            left=x;top=y;
            CHECK(visual->SetOffsetX(float(x)));
            CHECK(visual->SetOffsetY(float(y)));
            data.DisplayPos={float(x),float(y)};
            data.DisplaySize={float(w),float(h)};
            const float transparent[4]={};
            dc->ClearRenderTargetView(view.Get(),transparent);
            dc->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
            ImGui_ImplDX11_RenderDrawData(&data);
            dc->OMSetRenderTargets(0,nullptr,nullptr);
            POINT offset{};
            ComPtr<IDXGISurface> output;
            CHECK(surface->BeginDraw(nullptr,IID_PPV_ARGS(&output),&offset));
            ComPtr<ID3D11Texture2D> dest;
            HRESULT result=output.As(&dest);
            if(SUCCEEDED(result))dc->CopySubresourceRegion(dest.Get(),0,offset.x,offset.y,0,image.Get(),0,nullptr);
            dest.Reset();output.Reset();
            CHECK(surface->EndDraw());
            CHECK(result);
            ++renders;
            return true;
        }
    } panel,cursor;
    bool cursorVisible=false;
    bool context=false,renderer=false,attached=false;
    HWND hwnd{};
    int width=0,height=0;
    bool previous[256]{};
    array<bool,32> used{};
    ~Overlay(){
        if(attached){target->SetRoot(nullptr);comp->Commit();}
        if(renderer)ImGui_ImplDX11_Shutdown();
        if(context)DestroyContext();
    }
    void init(HWND window){
        hwnd=window;
        RECT r{};GetClientRect(hwnd,&r);
        width=r.right;height=r.bottom;
        if(width<480||height<400)throw runtime_error("Client too small");
        D3D_DRIVER_TYPE type=D3D_DRIVER_TYPE_HARDWARE;
#ifdef SELFTEST
        if(!getenv("TEST_HARDWARE"))type=D3D_DRIVER_TYPE_WARP;
#endif
        CHECK(D3D11CreateDevice(nullptr,type,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&dc));
        ComPtr<IDXGIDevice> dx;
        CHECK(device.As(&dx));
        CHECK(DCompositionCreateDevice(dx.Get(),IID_PPV_ARGS(&comp)));
        CHECK(comp->CreateTargetForHwnd(hwnd,TRUE,&target));
        loadPosition();
        sourceCredit=detectSourceCredit(dir.parent_path().parent_path());
        CreateContext();context=true;
        auto &io=GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;
        io.DisplaySize={(float)width,(float)height};
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigFlags|=ImGuiConfigFlags_NoMouseCursorChange;
        scaleUI=min({1.45f,max(1.f,height/1080.f),(height-28)/894.f,(width-28)/520.f});
        panel.init(*this,int(ceilf(520*scaleUI))+4,int(ceilf(894*scaleUI))+4);
        cursor.init(*this,128,128);
        normal=io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf",17*scaleUI);
        if(!normal)normal=io.Fonts->AddFontDefault();
        bold=io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/seguisb.ttf",17*scaleUI);
        if(!bold)bold=normal;
        auto &style=GetStyle();
        style.WindowPadding={0,0};style.WindowBorderSize=0;style.FrameRounding=14;
        style.PopupRounding=12;style.FramePadding={12,6};style.ItemSpacing={8,7};
        style.Colors[ImGuiCol_PopupBg]={.065f,.058f,.095f,.995f};
        style.Colors[ImGuiCol_HeaderHovered]={.18f,.15f,.24f,1};
        style.Colors[ImGuiCol_Header]={.22f,.19f,.29f,1};
        style.Colors[ImGuiCol_FrameBg]={.09f,.08f,.13f,1};
        style.Colors[ImGuiCol_TextSelectedBg]={.14f,.45f,.53f,.9f};
        style.ScaleAllSizes(scaleUI);
        if(!ImGui_ImplDX11_Init(device.Get(),dc.Get()))throw runtime_error("ImGui init failed");
        renderer=true;
        if(!ImGui_ImplDX11_CreateDeviceObjects())throw runtime_error("Shader init failed");
    }
    void input(){
        auto &io=GetIO();
        POINT p{};GetCursorPos(&p);ScreenToClient(hwnd,&p);
        CURSORINFO ci{sizeof(ci)};io.MouseDrawCursor=GetCursorInfo(&ci)&&!(ci.flags&CURSOR_SHOWING);
        int x=mx.exchange(0),y=my.exchange(0);
        bool orbit=ctrlHeld()&&!typing&&!io.WantTextInput&&!IsAnyItemActive();
        bool wasOrbit=cameraMode.exchange(orbit);
        if(orbit){
            if(!wasOrbit)anchor=p;
            else{
                if(!x&&!y){x=p.x-anchor.x;y=p.y-anchor.y;}
                orbitX+=clamp(x,-256,256);orbitY+=clamp(y,-256,256);
                if((p.x!=anchor.x||p.y!=anchor.y)&&GetForegroundWindow()==hwnd){
                    POINT screen=anchor;ClientToScreen(hwnd,&screen);SetCursorPos(screen.x,screen.y);
                }
            }
        }else if(io.MouseDrawCursor&&filtering){
            px=clamp(px+x*.62f,0.f,float(width-1));py=clamp(py+y*.62f,0.f,float(height-1));
        }else{px=float(p.x);py=float(p.y);}
        if(orbit)io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);
        else io.AddMousePosEvent(px,py);
        int wheel=scrollDelta.exchange(0);
        if(wheel&&!orbit)io.AddMouseWheelEvent(0,wheel/120.f);
        io.AddMouseButtonEvent(0,!orbit&&(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0);
        const int codes[]={VK_TAB,VK_LEFT,VK_RIGHT,VK_UP,VK_DOWN,VK_RETURN,VK_SPACE,VK_BACK,VK_DELETE,VK_SHIFT};
        const ImGuiKey keys[]={ImGuiKey_Tab,ImGuiKey_LeftArrow,ImGuiKey_RightArrow,ImGuiKey_UpArrow,ImGuiKey_DownArrow,ImGuiKey_Enter,ImGuiKey_Space,ImGuiKey_Backspace,ImGuiKey_Delete,ImGuiMod_Shift};
        for(int i=0;i<10;++i)io.AddKeyEvent(keys[i],(GetAsyncKeyState(codes[i])&0x8000)!=0);
        if(io.WantTextInput){
            for(int k=32;k<=190;k++){
                if(!(k==32||k==189||(k>=48&&k<=57)||(k>=65&&k<=90)))continue;
                bool down=(GetAsyncKeyState(k)&0x8000)!=0;
                bool shift=(GetAsyncKeyState(VK_SHIFT)&0x8000)!=0;
                if(down&&!previous[k])io.AddInputCharacter(k==189?(shift?'_':'-'):(k>=65&&!shift?k+32:k));
                previous[k]=down;
            }
        }
    }
    void frame(){
        ImGui_ImplDX11_NewFrame();
        NewFrame();
        SetNextWindowPos(panelPosition(width,height,scaleUI),ImGuiCond_Always);
        SetNextWindowSize({520*scaleUI,894*scaleUI});
        bool open=true;nameActive=false;
        bool expanded=Begin("Jiggle Menu",nullptr,ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollWithMouse);
        auto origin=GetWindowPos();
        if(expanded)draw(open);
        typing=nameActive;End();auto foreground=GetForegroundDrawList();Render();
        if(!open)show=false;
        auto source=GetDrawData();
        // Only the software pointer uses ImGui's foreground list. Keep its
        // surface independent so it can leave the panel without being clipped.
        ImDrawData body,pointer;
        
        for(auto list:source->CmdLists){
            auto& data=list==foreground?pointer:body;
            data.CmdLists.push_back(list);
            ++data.CmdListsCount;
            data.TotalVtxCount+=list->VtxBuffer.Size;
            data.TotalIdxCount+=list->IdxBuffer.Size;
        }
        body.Valid=pointer.Valid=true;
        body.FramebufferScale=pointer.FramebufferScale=source->FramebufferScale;
        body.Textures=pointer.Textures=source->Textures;
        bool changed=panel.update(dc.Get(),body,int(origin.x)-2,int(origin.y)-2);
        bool visible=pointer.TotalVtxCount>0 && IsMousePosValid();
        if(visible){
            auto m=GetIO().MousePos;
            changed|=cursor.update(dc.Get(),pointer,int(m.x)-48,int(m.y)-48);
        }
        if(visible!=cursorVisible){
            if(visible){CHECK(panel.visual->AddVisual(cursor.visual.Get(),TRUE,nullptr));}
            else{CHECK(panel.visual->RemoveVisual(cursor.visual.Get()));}
            cursorVisible=visible;changed=true;
        }
        if(visible && changed){
            CHECK(cursor.visual->SetOffsetX(float(cursor.left-panel.left)));
            CHECK(cursor.visual->SetOffsetY(float(cursor.top-panel.top)));
        }
        if(!changed && attached)return;
        if(!attached){CHECK(target->SetRoot(panel.visual.Get()));}
        CHECK(comp->Commit());
        if(!attached){attached=true;trace("DirectComposition surface ready");}
    }
#ifdef SELFTEST
    void checkAlpha(){
        D3D11_TEXTURE2D_DESC d{};
        panel.image->GetDesc(&d);d.BindFlags=0;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> readback;
        CHECK(device->CreateTexture2D(&d,nullptr,&readback));
        dc->CopyResource(readback.Get(),panel.image.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        CHECK(dc->Map(readback.Get(),0,D3D11_MAP_READ,0,&map));
        auto origin=panelPosition(width,height,scaleUI);
        int outside=0,inside=0;
        for(int j=0;j<panel.h;j++)for(int i=0;i<panel.w;i++){
            int x=i+panel.left,y=j+panel.top;
            auto px=(unsigned char*)map.pData+j*map.RowPitch+4*i;
            if(x>origin.x+2+520*scaleUI||y>origin.y+2+894*scaleUI||x<origin.x-2||y<origin.y-2){if(px[0]||px[1]||px[2]||px[3])++outside;}
            else if(px[3]>170)++inside;
        }
        ofstream bytes(dir/("preview"+to_string(height)+".bgra"),ios::binary);
        for(int y=0;y<panel.h;++y)bytes.write((char*)map.pData+y*map.RowPitch,panel.w*4);
        dc->Unmap(readback.Get(),0);
        printf("Nontransparent pixels outside panel: %d, opaque inside: %d\n",outside,inside);
        if(outside||inside<100000)throw runtime_error("Alpha validation failed");
    }
#endif
};
#ifdef SELFTEST
int main(){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    dir="fixture";fs::create_directories(dir/"Presets");
    ofstream(dir/"panel.state")<<"@\nApplied to 6 live spring nodes\n2.9 290 6.9 1.9 359 6 4.9 199 2.9\n"
        <<"A\n0 0 0 0 0 1\n0 0 0 0 0 1\n0 0 0 0 0 1\n";
    HWND h=CreateWindowExW(0,L"STATIC",L"Surface test",WS_POPUP,0,0,1280,720,nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
    if(!h)return 2;
    show=true;inputStart(h);
    if(!filtering||!mouseMessage(WM_MOUSEMOVE)||!mouseMessage(WM_LBUTTONDOWN)||mouseMessage(WM_KEYDOWN))return 5;
    orbitX=20;orbitY=-10;clearPanelInput();
    if(orbitX||orbitY)return 9;
    fs::remove(dir/"panel.position");
    if(!filterKey(VK_F8)||captureKey(VK_MENU,true,1)||captureKey('W',false,1))return 23;
    for(UINT key:{UINT('P'),UINT(VK_TAB),UINT('N'),UINT('W')}){
        SendMessageW(h,WM_KEYDOWN,key,0);
        if(captured[key]!=1||!captureKey(key,true,2))return 24;
        SendMessageW(h,WM_KEYUP,key,0);
        if(captured[key]!=2||!captureKey(key,false,2)||heldCount)return 25;
    }
    SendMessageW(h,WM_KEYDOWN,'N',0);
    SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
    if(show||!captured[VK_ESCAPE])return 15;
    SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
    SendMessageW(h,WM_KEYUP,VK_ESCAPE,0);
    if(heldCount!=1||!captureKey('N',true,1,true)||captureKey('P',true,1))return 16;
    SendMessageW(h,WM_KEYUP,'N',0);
    SendMessageW(h,WM_NULL,0,0);if(!filtering||heldCount)return 6;
    show=true;inputStart(h);
    SendMessageW(h,WM_KEYDOWN,'P',0);
    SendMessageW(h,WM_KILLFOCUS,0,0);
    if(!filtering||heldCount||show)return 26;
    for(int i=0;i<100;i++){
        primaryKey=i%2?'A':VK_F8;
        UINT k=i%3?primaryKey.load():'J';
        if(shortcutKey(k,true,false,1,false))return 29;
        if(!shortcutKey(k,true,true,2,false)||!toggleRequested.exchange(false))return 30;
        SendMessageW(h,WM_SYSKEYDOWN,k,1LL<<29);
        SendMessageW(h,WM_SYSKEYDOWN,k,3LL<<29);
        if(toggleRequested||captured[k]!=3)return 31;
        SendMessageW(h,WM_SYSKEYUP,k,0);
        shortcutKey(k,false,false,2,false);
        show=true;
        SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
        SendMessageW(h,WM_KEYUP,VK_ESCAPE,0);
        if(show||heldCount||captureKey(VK_ESCAPE,true,1))return 32;
    }
    puts("100 shortcut, repeat and Escape cycles passed");
    try{
        for(int round=0;round<2;++round){
            nextRead=0;active.clear();pendingTarget.clear();noticeUntil=0;dirty=false;SetWindowPos(h,nullptr,0,0,round==0?1280:1920,round==0?720:1080,SWP_NOACTIVATE);Overlay ui;ui.init(h);
            if(round==1)sourceCredit={"Eve Jiggle Updater","by TemplarGFX / MelancholyMastermind"};
            for(int i=0;i<6;++i)ui.frame();
            auto scans=presetScans;
            refresh();refresh();
            if(presetScans!=scans)return 20;
            auto before=ui.panel.renders;
            for(int i=0;i<30;++i)ui.frame();
            printf("Panel %dx%d, redraws in 30 idle frames: %u\n",ui.panel.w,ui.panel.h,ui.panel.renders-before);
            if(ui.panel.renders!=before)return 17;
            GetIO().MouseDrawCursor=true;
            GetIO().AddMousePosEvent(float(ui.width-8),100);
            ui.frame();
            if(!ui.cursorVisible)return 18;
            auto pointerFrames=ui.cursor.renders;
            GetIO().AddMousePosEvent(float(ui.width-60),140);
            ui.frame();
            if(ui.cursor.renders==pointerFrames||ui.panel.renders!=before)return 21;
            GetIO().MouseDrawCursor=false;
            ui.frame();
            if(ui.cursorVisible)return 19;
            sendCommand("load Soft");
            string command;
            {ifstream in(dir/"panel.cmd");getline(in,command);}
            if(command!="load Soft")return 4;
            fs::remove(dir/"panel.cmd");
            if(!GetDrawData()->TotalVtxCount||active!="@"||values[7]!=199)return 3;
            ui.checkAlpha();
            auto moveMouse=[&](int x,int y){
                auto origin=panelPosition(ui.width,ui.height,scaleUI);
                GetIO().AddMousePosEvent(origin.x+x*scaleUI,origin.y+(y+60)*scaleUI);
            };
            auto click=[&](int x,int y){
                for(int i=0;i<4;i++){
                    moveMouse(x,y);
                    GetIO().AddMouseButtonEvent(0,i==1);
                    ui.frame();
                }
            };
            auto expect=[&](string prefix){
                string line;
                {ifstream in(dir/"panel.cmd");getline(in,line);}
                fs::remove(dir/"panel.cmd");
                if(line.find(prefix)!=0)throw runtime_error("Expected "+prefix+", got "+line);
            };
            click(386,756);
            if(folderRequested!=fs::absolute(dir/"Presets"))return 27;
            click(128,756);

            click(45,510);expect("shortcut F1");
            click(340,504);
            if(!typing||!filterKey('W')||!filterKey(VK_SPACE)||!filterKey(VK_F8))return 7;
            auto tabHasHoverColor=[&](int left){
                auto origin=panelPosition(ui.width,ui.height,scaleUI);
                for(auto list:GetDrawData()->CmdLists)for(const auto &v:list->VtxBuffer){
                    float x=(v.pos.x-origin.x)/scaleUI,y=(v.pos.y-origin.y)/scaleUI-60;
                    if(v.col==IM_COL32(59,51,77,255)&&x>=left-1&&x<=left+105&&y>=28&&y<=64)return true;
                }
                return false;
            };
            moveMouse(180,42);ui.frame();ui.frame();
            if(!tabHasHoverColor(131)||tabHasHoverColor(24))throw runtime_error("Advanced tab hover leaked to Simple");
            click(180,42);
            click(330,266);expect("better set 1 1 ");
            click(315,410);expect("better set 1 9 ");
            click(330,489);expect("better set 1 4 1");
            click(394,489);expect("better set 1 5 1");
            click(463,489);expect("better set 1 6 1");
            click(468,538);expect("better set 1 7 1");
            click(468,586);expect("better set 1 8 1");
            click(90,714);expect("better reapply");
            click(255,714);expect("better reset");
            click(426,714);expect("better reload");
            click(128,756);click(45,510);expect("shortcut F1");
            click(75,42);
            click(290,42);
            if(typing||!filterKey('W'))return 8;
            expect("motion walk");
            click(372,42);expect("motion run");
            click(454,42);expect("motion stop");
            click(470,440);expect("loop off");
            click(260,124);click(326,245);expect("edit ");
            if(values[3]<5||values[3]>7)throw runtime_error("Thigh value did not change");
            click(100,124);
            click(370,663);expect("save Custom");
            click(120,664);expect("load @");
            click(360,710);
            if(!pendingTarget.empty()||fs::exists(dir/"panel.cmd"))throw runtime_error("Original unprotected");
            auto id=string("Added (v1.2) ")+to_string(round);
            ofstream(dir/"Presets"/(id+".lua"))<<"return {}";
            auto unchanged=values;
            scans=presetScans;
            click(120,710);
            if(scans==presetScans)return 22;
            if(values!=unchanged||find(names.begin(),names.end(),id)==names.end()||noticeUntil==0)throw runtime_error("Refresh failed");
            active=id;nextRead=GetTickCount64()+5000;
            click(360,710);
            if(pendingTarget!=id||fs::exists(dir/"panel.cmd"))throw runtime_error("Confirm missing");
            click(120,710);
            if(!pendingTarget.empty()||fs::exists(dir/"panel.cmd"))throw runtime_error("Cancel failed");
            click(360,710);click(360,710);expect("overwrite "+id);
            auto drag=[&](float y){
                for(int i=0;i<6;i++){
                    GetIO().AddMousePosEvent(i<2?110.f:ui.width-1.f,i<2?y:ui.height-1.f);
                    GetIO().AddMouseButtonEvent(0,i>=1&&i<=3);
                    ui.frame();
                }
            };
            drag(130);
            if(fraction.x>=0)return 12;
            drag(40);
            if(fraction.x!=1||fraction.y!=1)return 13;
            ui.checkAlpha();
            loadPosition();
            if(fraction.x!=1||fraction.y!=1)return 14;
            fs::remove(dir/"panel.position");
            puts("Controls, header drag, edge clamp and saved position passed");
        }
    }catch(const exception &e){puts(e.what());return 1;}
    DestroyWindow(h);return 0;
}
#else
static void worker(HWND window){
    try{
        trace("Opening panel");active.clear();pendingTarget.clear();noticeUntil=0;dirty=false;nextRead=0;
        Overlay ui;ui.init(window);

        while(show&&IsWindow(window)&&GetForegroundWindow()==window&&!IsIconic(window)){
            RECT r{};GetClientRect(window,&r);
            if(r.right!=ui.width||r.bottom!=ui.height)break;
            ui.input();ui.frame();Sleep(16);
        }
        trace("Closing panel");
    }catch(const exception& e){trace(e.what());}

    show=false;clearPanelInput();running=false;
}
// The Lua wrapper supplies 127 arguments (63 ... -63). Returning a suffix
// leaves the requested signed value first, without linking a second Lua runtime.
static int axisCount(atomic<int>& axis,int unit){
    int n=clamp(axis.load()/unit,-63,63);
    axis.fetch_sub(n*unit);
    return 64+n;
}
#define PANEL_API extern "C" __declspec(dllexport) int
PANEL_API jiggle_orbit(void*){return cameraMode?1:0;}
PANEL_API jiggle_dx(void*){return axisCount(orbitX,1);}
PANEL_API jiggle_dy(void*){return axisCount(orbitY,1);}
PANEL_API jiggle_wheel(void*){return axisCount(zoom,120);}
PANEL_API jiggle_reset(void*){return resetCam.exchange(false)?1:0;}
PANEL_API jiggle_typing(void*){return typing?1:0;}
PANEL_API jiggle_pending(void*){return orbitX||orbitY||abs(zoom.load())>=120||resetCam?1:0;}
// Called from Lua with true on the stack, no Lua ABI dependency.
extern "C" __declspec(dllexport) int jiggle_is_open(void*){return show.load()?1:0;}
// Lua selects a fixed export, without adding UE4SS key callbacks.
#define KEY_API(name,value) PANEL_API jiggle_key_##name(void*){primaryKey=value;return 0;}
KEY_API(A,65)
KEY_API(B,66)
KEY_API(C,67)
KEY_API(D,68)
KEY_API(E,69)
KEY_API(F,70)
KEY_API(G,71)
KEY_API(H,72)
KEY_API(I,73)
KEY_API(K,75)
KEY_API(L,76)
KEY_API(M,77)
KEY_API(N,78)
KEY_API(O,79)
KEY_API(P,80)
KEY_API(Q,81)
KEY_API(R,82)
KEY_API(S,83)
KEY_API(T,84)
KEY_API(U,85)
KEY_API(V,86)
KEY_API(W,87)
KEY_API(X,88)
KEY_API(Y,89)
KEY_API(Z,90)
KEY_API(F1,VK_F1)
KEY_API(F2,VK_F2)
KEY_API(F3,VK_F3)
KEY_API(F5,VK_F5)
KEY_API(F6,VK_F6)
KEY_API(F8,VK_F8)
KEY_API(F9,VK_F9)
KEY_API(F10,VK_F10)
KEY_API(F11,VK_F11)
KEY_API(F12,VK_F12)
PANEL_API jiggle_listen(void*){
    try{
        HWND h=GetForegroundWindow();DWORD pid=0;
        if(!h||GetWindowThreadProcessId(h,&pid)!=GetCurrentThreadId()||
            pid!=GetCurrentProcessId()||GetWindow(h,GW_OWNER))return 0;
        if(!listener){
            HMODULE mod=nullptr;
            if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&jiggle_listen),&mod))return 0;
            wchar_t file[1024]={};GetModuleFileNameW(mod,file,1024);
            dir=fs::path(file).parent_path();
            inputStart(h);
        }
        return listener==h?1:0;
    }catch(...){return 0;}
}
PANEL_API jiggle_attached(void*){return filtering?1:0;}
PANEL_API jiggle_requested(void*){return toggleRequested.exchange(false)?1:0;}
PANEL_API luaopen_JigglePanel(void*){
    HWND h=GetForegroundWindow();
    if(!h||h!=listener)return 0;
    if(running.exchange(true)){show=false;return 0;}
    try{
        clearPanelInput();mx=0;my=0;scrollDelta=0;
        show=true;
        thread(worker,h).detach();
    }catch(...){running=false;show=false;}
    return 0;
}
#endif

