#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <atomic>
static std::atomic<bool> cameraMode{false};
static bool nameActive=false;
#include <imgui.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <vector>
#include <array>
using namespace std;
using namespace ImGui;
namespace fs=filesystem;
static fs::path dir;
struct ModCredit {
    const char* title;
    const char* author;
};
static ModCredit sourceCredit{};
static string scriptHeader(const fs::path& scripts){
    ifstream in(scripts/"main.lua");
    string header;
    getline(in,header);
    if(header.compare(0,3,"\xEF\xBB\xBF")==0)header.erase(0,3);
    return header;
}
static ModCredit detectSourceCredit(const fs::path& mods){
    // Identify standalone Jiggle Control from its files and entry point,
    // including when its installation folder was renamed.
    error_code error;
    for(fs::directory_iterator it(mods,error),end;!error&&it!=end;it.increment(error)){
        const auto& mod=it->path();
        auto scripts=mod/"Scripts";
        error_code probe;
        if(fs::is_regular_file(mod/"JiggleControl.ini",probe)&&
           fs::is_regular_file(scripts/"profile_system.lua",probe)&&
           scriptHeader(scripts).rfind("-- Jiggle Control ",0)==0){
            return {"Jiggle Control","by deceptXS"};
        }
    }
    const auto scripts=mods/"JiggleUpdate"/"Scripts";
    const auto header=scriptHeader(scripts);
    // Both releases install to JiggleUpdate. The entry point distinguishes Better Jiggle
    // from an older updater install even when a previous profile file is still present.
    if(header.rfind("-- Better Jiggle Mod",0)==0)return {"Better Jiggle Mod","by Angelus01"};
    if(header.rfind("local ANIMBP_CLASS_PATH",0)==0&&
       fs::is_regular_file(scripts/"SpringBoneTweaks.lua",error)){
        return {"Eve Jiggle Updater","by TemplarGFX / MelancholyMastermind"};
    }
    return {};
}
static ImVec2 fraction(-1,-1),grab;
static bool moved=false;
static void loadPosition(){
    float x,y;
    fraction={-1,-1};moved=false;
    if(ifstream(dir/"panel.position")>>x>>y && x>=0 && y>=0 && x<=1 && y<=1)fraction={x,y};
}
static ImVec2 panelPosition(float width,float height,float scale){
    if(fraction.x<0)return {14,14};
    return {fraction.x*(width-520*scale),fraction.y*(height-894*scale)};
}
static string active,status,errorText,motionText,shortcut="F8";
#ifdef SELFTEST
static fs::path folderRequested;
#endif
static void openPresets(){
    const auto folder=fs::absolute(dir/"Presets");
#ifdef SELFTEST
    folderRequested=folder;
#else
    if(reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
        errorText="Could not open the Presets folder.";
    else errorText.clear();
#endif
}
static array<float,9> values{};
static array<array<int,6>,3> extra{};
static bool dirty=false,looped=true;
static ImFont *normal,*bold;
static float scaleUI=1;
static ULONGLONG nextRead=0;
static vector<string> names;
static string pendingTarget,notice;
static ULONGLONG noticeUntil=0;
static fs::file_time_type presetStamp{};
#ifdef SELFTEST
static unsigned presetScans=0;
#endif
static void scanPresets(){
#ifdef SELFTEST
    ++presetScans;
#endif
    presetStamp=fs::last_write_time(dir/"Presets");
    vector<string> controlPresets,betterPresets;
    for(auto &f:fs::directory_iterator(dir/"Presets")){
        auto stem=f.path().stem().u8string();
        if(f.is_regular_file() && !_wcsicmp(f.path().extension().c_str(),L".lua") &&
           stem.size()<=64 && stem.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-.+()")==string::npos){
            const bool imported=stem.size()==15 && stem.compare(0,14,"Better Jiggle ")==0 && stem.back()>='1' && stem.back()<='9';
            (imported?betterPresets:controlPresets).push_back(stem);
        }
    }
    sort(controlPresets.begin(),controlPresets.end());
    sort(betterPresets.begin(),betterPresets.end(),[](const string& a,const string& b){return a.back()<b.back();});
    names=move(controlPresets);
    names.push_back("@");
    names.insert(names.end(),betterPresets.begin(),betterPresets.end());
}
static void refresh(){
    ifstream motionFile(dir/"motion.state");string msgMotion,loop; if(getline(motionFile,msgMotion)){motionText=msgMotion;looped=!getline(motionFile,loop)||loop!="0";}
    if(names.empty()||presetStamp!=fs::last_write_time(dir/"Presets"))scanPresets();
    ifstream in(dir/"panel.state");
    string id,msg;
    array<float,9> v;
    if(!getline(in,id)||!getline(in,msg))return;
    for(auto &x:v)if(!(in>>x))return;
    string binding; if(in>>binding)shortcut=binding;
    auto flags=extra;
    for(auto &row:flags)for(auto &value:row)in>>value;
    if(id!=active||!dirty||msg!=status){values=v;extra=flags;dirty=false;}
    if(active!=id)pendingTarget.clear();
    active=id;status=msg;
}
static void sendCommand(string line){
    pendingTarget.clear();noticeUntil=0;
    auto tmp=dir/"panel.tmp";
    ofstream out(tmp);
    out<<line<<endl;
    out.close();
    if(!out || !MoveFileW(tmp.c_str(),(dir/"panel.cmd").c_str())){
        errorText="Could not queue command. Check UE4SS and try again.";return;
    }
    dirty=false;errorText.clear();nextRead=GetTickCount64()+400;
}
static const char *label(const string &s){return s=="@"?"Original":s.c_str();}
static void edit(){
    ostringstream cmd;cmd<<"edit";for(float x:values)cmd<<" "<<x;
    sendCommand(cmd.str());
}
static void draw(bool &open){
    if(GetTickCount64()>=nextRead){nextRead=GetTickCount64()+300;refresh();}
    const float s=scaleUI;
    auto o=GetWindowPos();auto d=GetWindowDrawList();
    auto p=[&](float x,float y){return ImVec2(o.x+x*s,o.y+y*s);};
    auto size=[&](float w,float h){return ImVec2(w*s,h*s);};
    const ImU32 white=IM_COL32(249,246,244,255),muted=IM_COL32(198,191,213,255),cyan=IM_COL32(70,229,243,255),
        green=IM_COL32(68,227,166,255),pink=IM_COL32(255,104,147,255),edge=IM_COL32(83,74,109,255),
        ink=IM_COL32(14,12,22,218),track=IM_COL32(42,36,58,255),hover=IM_COL32(59,51,77,255);
    auto box=[&](float x,float y,float w,float h,ImU32 c,float radius){
        d->AddRectFilled(p(x,y),p(x+w,y+h),c,radius*s);
    };
    auto line=[&](float y){box(22,y,476,1,IM_COL32(79,69,99,132),0);};
    auto drawText=[&](float x,float y,string t,float f,ImU32 c,bool heavy,float center,float maxW){
        y-=1.5f;ImFont* font=heavy?bold:normal;
        auto width=[&](){return font->CalcTextSizeA(f*s,FLT_MAX,0,t.c_str()).x/s;};
        if(width()>maxW){while(t.size()>1&&width()>maxW-16)t.pop_back();t+="...";}
        if(center)x+=(center-width())*.5f;
        d->AddText(font,f*s,p(x,y),c,t.c_str());
    };
    auto text=[&](float x,float y,string t,float f,ImU32 c,bool heavy=false,float center=0.f,float maxW=490.f){
        drawText(x,y,t,f*1.14f,c,heavy,center,maxW);
    };
    auto hit=[&](const char* id,float x,float y,float w,float h){
        SetCursorScreenPos(p(x,y));return InvisibleButton(id,size(w,h),ImGuiButtonFlags_EnableNav);
    };
    auto hot=[](){return IsItemHovered()||(IsItemFocused()&&GetIO().NavVisible);};
    auto dot=[&](float y,string t,ImU32 c){
        d->AddCircleFilled(p(26,y+8),3*s,c);
        text(36,y,t,14,c,true);
    };
    auto drawFooter=[&](){
        line(789);
        box(22,800,44,24,track,7);text(22,802,"Esc",15,pink,true,44);
        text(72,801,"Close",16,muted);
        box(131,800,44,24,track,7);text(131,802,"Ctrl",15,cyan,true,44);
        text(183,801,cameraMode?"Middle-click to reset":"Mouse to orbit, wheel to zoom",15,muted);
        if(hit("close",461,794,37,35))open=false;
        text(400,801,"\xC3\x97",17,hot()?pink:white,true,158);
    };
    box(0,0,520,894,IM_COL32(11,9,16,188),19);
    d->AddRect(p(0,0),p(519,893),IM_COL32(94,84,117,152),19*s);
    int firstVertex=d->VtxBuffer.Size;box(0,0,520,354,IM_COL32(112,105,121,42),19);
    for(int v=firstVertex;v<d->VtxBuffer.Size;v++){
        auto &vert=d->VtxBuffer[v];
        float factor=clamp(1.f-(vert.pos.y-o.y)/(354*s),0.f,1.f);
        vert.col=(vert.col&0x00ffffff)|(ImU32((vert.col>>24)*factor)<<24);
    }
    constexpr float titleSize=16.f, creditSize=13.f;
    const auto mint=IM_COL32(156,234,220,255);
    auto creditRow=[&](float y,const char* title,const char* author){
        float titleWidth=bold->CalcTextSizeA(titleSize*s,FLT_MAX,0,title).x/s;
        float authorWidth=normal->CalcTextSizeA(creditSize*s,FLT_MAX,0,author).x/s;
        float x=(520-titleWidth-8-authorWidth)*.5f;
        drawText(x,y,title,titleSize,mint,true,0,476);
        drawText(x+titleWidth+8,y+titleSize-creditSize,author,creditSize,muted,false,0,476);
    };
    if(sourceCredit.title)creditRow(14,sourceCredit.title,sourceCredit.author);
    creditRow(sourceCredit.title?38.f:24.f,"Jiggle Menu","by Acutecorn");
    d->AddRectFilledMultiColor(p(241,60),p(279,62),pink,IM_COL32(255,198,142,255),IM_COL32(255,198,142,255),pink);
    hit("drag-header",0,0,520,76);
    if(IsItemHovered()||IsItemActive())SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    auto mouse=GetIO().MousePos;
    if(IsItemActivated())grab={mouse.x-o.x,mouse.y-o.y};
    if(IsItemActive() && IsMouseDragging(0) && IsMousePosValid()){
        auto display=GetIO().DisplaySize;
        fraction={clamp((mouse.x-grab.x)/(display.x-520*s),0.f,1.f),
                  clamp((mouse.y-grab.y)/(display.y-894*s),0.f,1.f)};
        moved=true;
    }
    if(IsItemDeactivated() && moved){
        if(!(ofstream(dir/"panel.position")<<fraction.x<<" "<<fraction.y))errorText="Could not save panel position";
        moved=false;
    }
    line(76);
    o.y+=60*s;
    static bool advanced=false;
    box(22,27,215,38,ink,18);
    const char* tabIds[]={"simple-tab","advanced-tab"};
    const char* tabLabels[]={"Simple","Advanced"};
    bool tabHot[2]={};
    for(int i=0;i<2;i++){
        if(hit(tabIds[i],24+107*i,29,104,34))advanced=i==1;
        tabHot[i]=hot();
    }
    for(int i=0;i<2;i++){
        float x=24+107*i;
        bool selected=i==int(advanced);
        if(selected||tabHot[i])box(x,29,104,34,tabHot[i]?hover:track,16);
        text(x,36,tabLabels[i],17,selected||tabHot[i]?white:muted,selected,104);
    }
    auto preview=motionText.find("In-place walk")==0?0:motionText.find("In-place run")==0?1:2;
    bool busy=fs::exists(dir/"panel.cmd");
    const char* actions[]={"Walk","Run","Stop"};
    const char* cmds[]={"motion walk","motion run","motion stop"};
    string helpTitle="Motion preview",help=looped?"Walk or run in place until you press Stop or close the panel.":"Walk or run in place for 12 seconds, then return to idle.";
    string help2="You can adjust the springs while the animation plays.";
    box(251,27,247,38,ink,19);
    for(int i=0;i<3;i++){
        float x=253+81*i;
        if(hit(actions[i],x,29,81,34)&&!busy)sendCommand(cmds[i]);
        if(preview==i||hot()){
            box(x,29,81,34,hot()?hover:track,17);
            d->AddRect(p(x,29),p(x+81,63),edge,17*s);
        }
        text(x,36,actions[i],17,preview==i?white:muted,preview==i,81);
    }
    text(22,73,preview==2?"In-place preview":(preview==0?"Walking in place":"Running in place"),16,muted);
    text(252,73,preview==2?status:(looped?"Continuous loop":"12 second preview"),15,preview==2?muted:green,false,246,241);
    static int group=0;
    const char* groups[]={"Breast","Thigh","Hip"};
    box(22,104,476,40,ink,20);
    for(int i=0;i<3;i++){
        float x=24+i*158;
        if(hit(groups[i],x,106,156,36))group=i;
        if(group==i||hot())box(x,106,156,36,hot()?hover:track,18);
        text(x,112,groups[i],19,i==group?white:muted,true,156);
        if(group==i){
            box(x+53,138,50,3,pink,2);
            d->AddRectFilledMultiColor(p(x+54,138),p(x+88,141),IM_COL32(255,174,96,255),pink,pink,IM_COL32(255,174,96,255));
        }
    }
// Advanced controls are rendered inline from original.h after the shared preset picker.

    if(active.empty()){
        text(22,167,"Waiting for Jiggle Menu...",17,muted);
        drawFooter();
        return;
    }
    BeginDisabled(busy);
    text(22,159,"Physics preset",18,white,true);
    dot(183,"All regions",IM_COL32(108,190,253,255));
    auto cycle=[&](int step){
        int n=int(names.size()),index=int(find(names.begin(),names.end(),active)-names.begin());
        if(n)sendCommand("load "+names[(index+step+n)%n]);
    };
    for(int i=0;i<2;i++){
        float x=i?484:275;
        if(hit(i?"next":"prev",x-15,158,30,44))cycle(i?1:-1);
        float a=i?1.f:-1.f;
        d->AddTriangleFilled(p(x+5*a,180),p(x-4*a,173),p(x-4*a,187),hot()?cyan:muted);
    }
    if(hit("presets",291,158,177,44))OpenPopup("choose");
    text(291,168,active=="@"?"Original":active,18,hot()?cyan:muted,true,177,168);
    if(IsMouseHoveringRect(p(20,151),p(500,209))){
        helpTitle="Physics preset";help="Click the name for all presets or use the arrows to cycle.";help2="Switching replaces unsaved edits in all three regions.";
    }
    SetNextWindowPos(p(192,200));
    SetNextWindowSizeConstraints(size(306,0),size(306,320));
    PushStyleVar(ImGuiStyleVar_WindowPadding,size(10,9));
    if(BeginPopup("choose")){
        bool controlShown=false,betterShown=false;
        for(auto &id:names){
            bool betterPreset=id=="@" || (id.size()==15 && id.compare(0,14,"Better Jiggle ")==0 && id.back()>='1' && id.back()<='9');
            if(betterPreset&&!betterShown){
                Separator();
                TextColored(ImVec4(.45f,.88f,.94f,1.f),"BETTER JIGGLE PRESETS");
                betterShown=true;
            }else if(!betterPreset&&!controlShown){
                Separator();
                TextColored(ImVec4(.72f,.69f,.79f,1.f),"JIGGLE MENU PRESETS");
                controlShown=true;
            }
            if(Selectable(id=="@"?"Original":id.c_str(),active==id))sendCommand("load "+id);
        }
        EndPopup();
    }
    PopStyleVar();
    line(211);
    const char* keys[]={"Max displacement","Spring stiffness","Spring damping","Velocity frames"};
    const char* first[]={"Limits how far the selected region can move from its rest pose.","Controls how strongly the spring pulls back toward rest.","Controls how quickly the spring loses energy.","Sets the number of frames used to average velocity."};
    const char* second[]={"Raise the limit for a wider range of motion.","Higher values make the return faster and firmer.","Lower values let the motion continue for longer.","Higher values average velocity over more frames."};
    const float limits[]={12,1000,30,120};
    auto slider=[&](int i,float y,float height){
        float midpoint=y+height*.5f;
        float value=i==3?float(extra[group][5]):values[group*3+i];
        const char* format=i==1||i==3?"%.0f":"%.2f";
        text(22,advanced?midpoint-12:y+11,keys[i],18,white,true);
        if(!advanced)dot(y+35,"Live",green);
        SetCursorScreenPos(p(238,midpoint-19));
        PushStyleVar(ImGuiStyleVar_Alpha,0.f);
        PushStyleVar(ImGuiStyleVar_GrabMinSize,14*s);
        PushStyleVar(ImGuiStyleVar_FramePadding,size(5,10));
        SetNextItemWidth(176*s);
        if(SliderFloat(keys[i],&value,0,limits[i],format,ImGuiSliderFlags_AlwaysClamp|ImGuiSliderFlags_NoInput)){
            if(i==3)extra[group][5]=int(value+.5f);
            else values[group*3+i]=value;
            dirty=true;
        }
        PopStyleVar(3);
        bool engaged=hot()||IsItemActive();
        if(IsItemDeactivatedAfterEdit()&&dirty){
            if(advanced){
                char setting[32];snprintf(setting,sizeof(setting),i==3?"%.0f":"%.4f",value);
                sendCommand("better set "+to_string(group+1)+" "+to_string(i==3?9:i+1)+" "+setting);
            }else edit();
        }
        if(engaged||IsMouseHoveringRect(p(20,y),p(500,y+height))){
            helpTitle=keys[i];help=first[i];help2=second[i];
        }
        float ratio=clamp(value/limits[i],0.f,1.f);
        float knob=247+158*ratio;
        box(247,midpoint-3,158,6,track,3);
        if(ratio>0)box(247,midpoint-3,knob-247,6,cyan,3);
        d->AddCircleFilled(p(knob,midpoint),s*(engaged?10:8.5f),white,32);
        char shown[40];snprintf(shown,sizeof(shown),format,value);
        text(419,midpoint-12,shown,18,engaged?cyan:muted,true,79);
        line(y+height-1);
    };
    auto drawSwitch=[&](float y,bool on,bool hovered){
        box(445,y,51,26,on?cyan:track,13);
        d->AddRect(p(445,y),p(496,y+26),hovered?white:edge,13*s);
        d->AddCircleFilled(p(on?483:458,y+13),10*s,on?ink:muted,32);
    };
    auto drawUtility=[&](bool confirming){
        if(hit("shortcut-button",12,738,242,37)&&!busy&&!confirming)OpenPopup("shortcut-picker");
        box(12,738,242,37,hot()?hover:ink,18);
        text(12,745,"Shortcut   Alt + "+shortcut+"  v",16,cyan,true,242);
        if(hit("open-presets",266,738,242,37))openPresets();
        box(266,738,242,37,hot()?hover:ink,18);
        text(266,745,"Open presets folder",16,cyan,true,242);
        SetNextWindowPos(p(12,456));
        SetNextWindowSize(size(496,273));
        PushStyleVar(ImGuiStyleVar_WindowPadding,size(12,10));
        if(BeginPopup("shortcut-picker")){
            PushFont(normal,17*s);
            SetCursorPos(size(14,9));TextUnformatted("Choose Alt + key");
            int i=0;
            auto choice=[&](string label){
                SetCursorPos(size(14+52*(i%9),40+42*(i/9)));
                if(Selectable(label.c_str(),label==shortcut,0,size(46,34))&&!busy)
                    sendCommand("shortcut "+label);
                ++i;
            };
            for(int k=1;k<=12;k++)if(k!=4&&k!=7)choice("F"+to_string(k));
            for(char k='A';k<='Z';++k)if(k!='J')choice(string(1,k));
            SetCursorPos(size(14,216));TextUnformatted("Default   Alt + F8       Backup   Alt + J");
            SetCursorPos(size(14,241));TextUnformatted("Click outside to cancel.");
            PopFont();
            EndPopup();
        }
        PopStyleVar();
    };
    if(advanced){
        auto setFlag=[&](int index,bool on){
            sendCommand("better set "+to_string(group+1)+" "+to_string(4+index)+(on?" 1":" 0"));
        };
        text(22,220,"Springs",15,muted,true);
        for(int i=0;i<4;i++)slider(i,242+48*i,48);
        text(22,442,"Motion limits",15,muted,true);
        text(22,478,"Translate axes",18,white,true);
        const char* axes[]={"X","Y","Z"};
        const char* axisHelp[]={"Allows spring motion along the X axis.","Allows spring motion along the Y axis.","Allows spring motion along the Z axis."};
        for(int i=0;i<3;i++){
            float x=303+66*i;
            bool on=extra[group][i]!=0;
            if(hit(axes[i],x,472,61,34)&&!busy)setFlag(i,!on);
            bool hovered=hot();
            box(x,472,61,34,hovered?hover:on?track:ink,17);
            d->AddRect(p(x,472),p(x+61,506),hovered?cyan:edge,17*s);
            text(x-6,479,axes[i],17,on||hovered?white:muted,true,61);
            d->AddCircleFilled(p(x+45,489),3*s,on?cyan:edge,16);
            if(hovered){
                helpTitle=string("Translate ")+axes[i];help=axisHelp[i];
                help2=on?"This axis is enabled.":"This axis is disabled.";
            }
        }
        line(513);
        const char* switches[]={"Local space","Limit displacement"};
        const char* switchHelp[]={"Calculates spring movement in local space.","Clamps spring movement to the configured limit."};
        for(int i=0;i<2;i++){
            float y=514+48*i;
            bool on=extra[group][i+3]!=0;
            text(22,y+12,switches[i],18,white,true);
            if(hit(switches[i],381,y+2,117,44)&&!busy)setFlag(i+3,!on);
            bool hovered=hot();
            drawSwitch(y+11,on,hovered);
            text(386,y+13,on?"On":"Off",15,on?white:muted,false,55);
            if(hovered||IsMouseHoveringRect(p(20,y),p(500,y+48))){
                helpTitle=switches[i];help=switchHelp[i];
                help2=on?"This setting is enabled.":"This setting is disabled.";
            }
            line(y+47);
        }
        string error=errorText;
        if(status.find("Error")!=string::npos)error=status;
        if(cameraMode){helpTitle="Camera control";help="Move the mouse to orbit. Scroll to zoom in or out.";help2="Middle-click to reset. Release Ctrl to return to the panel.";}
        if(!error.empty()){helpTitle="Jiggle Menu";help=error;help2="";}
        box(12,620,496,69,ink,14);
        d->AddRect(p(12,620),p(508,689),edge,14*s);
        text(26,626,helpTitle,18,!error.empty()?pink:white,true);
        text(26,648,help,16,muted,false,0,466);text(26,667,help2,16,muted,false,0,466);
        const char* ids[]={"apply","reset","reload"};
        const char* titles[]={"Reapply","Reset sliders","Reload all"};
        const char* commands[]={"better reapply","better reset","better reload"};
        for(int i=0;i<3;i++){
            float x=12+166*i;
            if(hit(ids[i],x,696,164,37)&&!busy)sendCommand(commands[i]);
            bool hovered=hot()&&!busy;
            box(x,696,164,37,hovered?hover:ink,19);
            d->AddRect(p(x,696),p(x+164,733),hovered?cyan:edge,19*s);
            text(x,703,titles[i],17,busy?muted:white,true,164);
        }
        EndDisabled();
        drawUtility(false);
        drawFooter();
        return;
    }
    for(int i=0;i<3;i++)slider(i,212+66*i,66);
    text(22,421,"Loop preview",18,white,true);
    dot(445,looped?"Continuous":"12 seconds",looped?green:muted);
    if(hit("loop",421,416,77,51))sendCommand(looped?"loop off":"loop on");
    drawSwitch(429,looped,hot());
    line(475);
    static char name[65]={};
    if((!*name&&!IsAnyItemActive())||active==name){
        int n=1;while(fs::exists(dir/"Presets"/("Custom "+to_string(n)+".lua")))++n;
        strcpy_s(name,("Custom "+to_string(n)).c_str());
    }
    text(22,486,"New preset name",18,white,true);
    dot(510,"Save a copy",muted);
    PushFont(normal,19*s);SetCursorScreenPos(p(244,492));SetNextItemWidth(254*s);
    InputTextWithHint("##name","Preset name",name,sizeof(name));nameActive=IsItemActive();PopFont();
    if(IsItemActive()||IsMouseHoveringRect(p(20,476),p(500,540))){
        helpTitle="Save preset";help="Choose a unique name for your new Lua preset.";help2="Use a unique name of up to 64 characters.";
    }
    EndDisabled();
    if(cameraMode){
        helpTitle="Camera control";help="Move the mouse to orbit. Scroll to zoom in or out.";
        help2="Middle-click to reset. Release Ctrl to return to the panel.";
    }
    string error=errorText;
    if(status.find("Error")!=string::npos)error=status;
    if(!motionText.empty()&&preview==2&&motionText.find("Stand still,")==string::npos&&motionText!="Preview stopped"&&motionText!="Preview finished")error=motionText;
    if(!error.empty()){helpTitle="Jiggle Menu";help=error;help2="";}
    bool canOverwrite=active!="@" && find(names.begin(),names.end(),active)!=names.end();
    if(!canOverwrite)pendingTarget.clear();
    bool confirming=!pendingTarget.empty()&&pendingTarget==active;
    if(IsMouseHoveringRect(p(12,690),p(254,731))){
        helpTitle="Refresh presets";help="Scan the Presets folder for new or removed Lua files.";
        help2="Your current values and preview stay unchanged.";
    }
    if(IsMouseHoveringRect(p(266,690),p(508,731))){
        helpTitle="Overwrite preset";
        help=canOverwrite?"Replace the selected preset with your current settings.":"Select a saved preset first. Original is read-only.";
        help2=canOverwrite?"A backup is kept beside the preset.":"Use Save new preset to create an editable copy.";
    }
    if(GetTickCount64()<noticeUntil){
        helpTitle=notice;help="Click the preset name to open the updated list.";help2="Your current settings are unchanged.";
    }
    if(confirming){
        helpTitle="Overwrite the selected preset?";
        help=pendingTarget+".lua";
        help2="All three regions will be saved. A backup will be kept.";
    }
    box(12,547,496,85,ink,14);
    d->AddRect(p(12,547),p(508,632),confirming?pink:edge,14*s);
    text(26,556,helpTitle,18,confirming||!error.empty()?pink:white,true);
    text(26,581,help,16,muted,false,0,466);text(26,603,help2,16,muted,false,0,466);
    const char* ids[]={"reload","save","refresh","overwrite"};
    const char* titles[]={"Reload preset","Save new preset",confirming?"Cancel":"Refresh presets",confirming?"Confirm overwrite":"Overwrite preset"};
    for(int i=0;i<4;i++){
        float x=i%2?266:12,y=i<2?646:692;
        bool clicked=hit(ids[i],x,y,242,37);
        bool enabled=!busy && (i!=1||(*name&&!dirty)) && (i!=3||(canOverwrite&&!dirty)) && (!confirming||i>=2);
        auto color=i==3&&confirming?pink:cyan;
        box(x,y,242,37,hot()&&enabled?hover:ink,19);
        d->AddRect(p(x,y),p(x+242,y+37),hot()&&enabled?color:edge,19*s);
        text(x,y+7,titles[i],17,!enabled?IM_COL32(141,134,156,255):i==3&&confirming?pink:white,true,242);
        if(!clicked||!enabled)continue;
        if(i==0)sendCommand("load "+active);
        if(i==1)sendCommand(string("save ")+name);
        if(i==2){
            if(confirming)pendingTarget.clear();
            else{
                scanPresets();
                notice="Presets refreshed  /  "+to_string(names.size()-1)+" saved";
                noticeUntil=GetTickCount64()+2200;
            }
        }
        if(i==3){
            if(confirming)sendCommand("overwrite "+pendingTarget);
            else pendingTarget=active;
        }
    }
    drawUtility(confirming);
    drawFooter();
}


