#pragma once
#include "lab.hpp"
#include "plot_samples.hpp"
#include "win_text.hpp"
#include "navball.hpp"
#include <implot.h>
#include <algorithm>
#include <fstream>
namespace lab {
namespace I=ImGui;
namespace P=ImPlot;
using Chart=std::map<std::string,Series>;
struct View {
    Bus& bus;
#ifdef LAB_PREVIEW
    ImVec2 testY{},testX{};
    ImGuiID testPopup=0;
    std::vector<int> testGrid;
#endif
    Status s;
    Chart live;
    double liveEnd=0,replayEnd=0,frozenEnd=0;
    bool allTime=false;
    std::map<int,Chart> past;
    struct Panel {
        int id;Words keys;
        bool manual=false,out=false,pin=false;
        double min=-1,max=1;
    };
    std::vector<Panel> plots={{1,{"vertical_speed","target_speed"}},{2,{"throttle","cmd.throttle"}}};
    std::optional<std::vector<Panel>> beforeCompare;
    int serial=2,columns=0,dragId=-1;
    bool dragY=false;
    fs::path root;
    std::optional<Review> review;
    View(Bus& b,fs::path path):bus(b),root(path){layout(false);}
    Words logs={"KSPController   /   Type help for commands, demo for an offline flight."},history;
    char line[1024]{};
    bool ball=true,follow=true,freeze=false,focus=true,scroll=true;
    double low=0,high=30,window=30;
    int cursor=0;
    float splitX=320,splitY=196;
    ImVec4 mint{.30f,.88f,.76f,1},muted{.55f,.68f,.78f,1},amber{1,.73f,.38f,1};
    static Words expand(std::string name) {
        if(name=="attitude") return {"pitch","heading","roll"};
        if(name=="input") return {"input.pitch","input.yaw","input.roll","throttle"};
        if(name=="velocity") return {"velocity.x","velocity.y","velocity.z"};
        return {name};
    }
    void log(std::string msg) {
        logs.push_back(std::move(msg)); scroll=true;
        if(logs.size()>600) logs.erase(logs.begin(),logs.begin()+100);
    }
    void finishReplay() {
        if(beforeCompare) {
            plots=std::move(*beforeCompare);
            beforeCompare.reset();
        }
        past.clear();followLive();
    }
    void fitTime() {
        if(past.empty()) {
            allTime=true;
            followLive();
        } else {
            low=0;
            high=std::max(1.,replayEnd);
        }
    }
    void trackTime() {
        if(!follow)return;
        high=std::max(allTime?1.:window,liveEnd);
        low=allTime?0:high-window;
    }
    double cutoff() const {
        return freeze?frozenEnd:std::numeric_limits<double>::infinity();
    }
    void command(std::string cmd) {
        auto w=split(cmd);
        if(w.empty()) return;
        log("> "+cmd);
        auto& op=w[0];
        if(op=="clear") logs.clear();
        else if(op=="help") {
            log("exp new NAME   load file [as alias] ...   param set alias.key 1   run   retry   exp end   exp review");
            log("param export best.toml   param import best.toml   columns auto|1..4   layout save|load   pop 1");
            log("Try: demo   then   queue ascent.exe hold_speed.exe --debug");
            log("connect   demo   disconnect   status   navball   clear   live   time all|10|30|120|300");
            log("plot <channel...>   plot attitude|input|velocity   unplot <channel|all>   channels");
            log("build file.cpp   run file.cpp [--debug]   queue a.cpp b.cpp [--debug]   stop   release   cut");
            log("param list|history [ID]|set key value|diff v1 v2|rollback v1 [ID]   runs   events ID   replay ID   compare ID ID field   export ID csv");
        } else if(op=="channels") {
            std::string list;
            auto all=channels(s.s);
            for(auto [k,v]:all) list+=k+"  ";
            for(auto& [k,v]:live) if(!all.contains(k)) list+=k+"  ";
            log(list);
        } else if(op=="navball") ball=!ball;
        else if(op=="plot" && w.size()>1) {
            Words group;
            for(size_t i=1;i<w.size();i++) for(auto& k:expand(w[i]))
                if(std::find(group.begin(),group.end(),k)==group.end()) group.push_back(k);
            if(std::none_of(plots.begin(),plots.end(),[&](auto& p){return p.keys==group;}))plots.push_back({++serial,group});
        } else if(op=="columns" && w.size()==2) {
            if(w[1]=="auto")columns=0;
            else if(w[1].size()==1 && w[1][0]>='1' && w[1][0]<='4')columns=w[1][0]-'0';
            else log("! columns auto or 1..4");
        } else if(op=="layout" && w.size()==2 && (w[1]=="save"||w[1]=="load"))layout(w[1]=="save");
        else if(op=="pop" && w.size()==2) {
            try{auto& p=plots.at(std::stoul(w[1])-1);p.out=!p.out;}catch(...){log("! Use pop 1 for first plot");}
        } else if(op=="unplot" && w.size()>1) {
            if(w[1]=="all") plots.clear();
            else for(auto& name:expand(w[1])) for(auto& g:plots) std::erase(g.keys,name);
            std::erase_if(plots,[](auto& g){return g.keys.empty();});
        } else if(op=="time") {
            if(w.size()==2 && w[1]=="all")fitTime();
            else if(w.size()==2 && (w[1]=="10"||w[1]=="30"||w[1]=="120"||w[1]=="300")){
                finishReplay();window=std::stoi(w[1]);allTime=false;
            } else log("! Use time all|10|30|120|300");
        } else if(op=="live") finishReplay();
        else bus.send(cmd);
    }
    static int edit(ImGuiInputTextCallbackData* d) {
        auto& self=*static_cast<View*>(d->UserData);
        std::string value;
        if(d->EventFlag==ImGuiInputTextFlags_CallbackHistory) {
            self.cursor=std::clamp(self.cursor+(d->EventKey==ImGuiKey_UpArrow?-1:1),0,int(self.history.size()));
            if(self.cursor<int(self.history.size())) value=self.history[self.cursor];
        } else {
            Words options=split("exp load retry columns pop time layout connect disconnect demo status plot unplot navball live help channels run build queue stop cut release param runs replay compare export clear altitude vertical_speed attitude input throttle speed heading velocity displacement");
            for(auto& [key,v]:self.s.params)options.push_back(key);
            for(auto& [key,v]:self.live) options.push_back(key);
            std::string text=d->Buf;
            auto at=text.find_last_of(' ')+1;
            for(auto& option:options) if(option.starts_with(text.substr(at))) {
                value=text.substr(0,at)+option+" "; break;
            }
            if(value.empty()) return 0;
        }
        d->DeleteChars(0,d->BufTextLen); d->InsertChars(0,value.c_str()); return 0;
    }
    void receive() {
        auto e=bus.receive(s);
        for(auto& m:e.messages) log(messageUtf8(m));
        if(e.resolved && review && review->group==e.resolved){review.reset();if(!s.groupId)bus.send("exp review");}
        if(e.review)review=std::move(e.review);
        if(e.reset) {live.clear();liveEnd=0;finishReplay();}
        for(auto& r:e.rows) for(auto& [k,v]:r.values) live[k].emplace_back(r.time,v);
        if(!e.rows.empty())liveEnd=e.rows.back().time;
        if(e.replay) {
            finishReplay();replayEnd=0;
            for(auto& [id,rows]:e.replay->runs) for(auto& row:rows) {
                replayEnd=std::max(replayEnd,row.time);
                for(auto& [k,v]:row.values) past[id][k].emplace_back(row.time,v);
            }
            if(!e.replay->only.empty()) {
                beforeCompare=std::move(plots);
                plots={{++serial,e.replay->only}};
            }
            follow=freeze=false;
            fitTime();
        }
    }
    void console() {
        I::TextColored(mint,"COMMAND"); I::SameLine(); I::TextColored(muted,"  Tab  complete     ↑ ↓  history");
        I::BeginChild("log",{0,-I::GetFrameHeightWithSpacing()},0,ImGuiWindowFlags_HorizontalScrollbar);
        for(auto& l:logs) I::TextColored(l.starts_with("!")?amber:l.starts_with(">")?mint:I::GetStyleColorVec4(ImGuiCol_Text),"%s",l.c_str());
        if(scroll) I::SetScrollHereY(1);
        scroll=false; I::EndChild();
        I::SetNextItemWidth(-1);
        if(focus) I::SetKeyboardFocusHere();
        focus=false;
        if(I::InputTextWithHint("##cmd",">  Enter command",line,sizeof line,
            ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_CallbackHistory|ImGuiInputTextFlags_CallbackCompletion,edit,this)) {
            if(line[0]) {history.emplace_back(line); cursor=history.size(); command(line); line[0]=0;}
            focus=true;
        }
    }
    void sidebar() {
        I::TextColored(muted,"FLIGHT   /   %s",s.body.empty()?"LOCAL":s.body.c_str());
        I::TextUnformatted(s.vessel.empty()?"No vessel":s.vessel.c_str());
        auto& a=s.s;
        if(ball) navball(a,std::clamp(I::GetContentRegionAvail().y*.145f,65.f,95.f));
        if(I::BeginTable("values",2,ImGuiTableFlags_RowBg)) {
            auto row=[](const char* name,double n,const char* unit) {
                I::TableNextRow(); I::TableNextColumn(); I::TextUnformatted(name);
                I::TableNextColumn(); I::Text("%.2f %s",n,unit);
            };
            row("Pitch",a.pitch,"°"); row("Heading",a.heading,"°"); row("Roll",a.roll,"°");
            row("Altitude",a.altitude,"m"); row("Vertical",a.vertical_speed,"m/s");
            row("Speed",a.speed,"m/s"); row("Throttle",a.input.throttle*100,"%");
            I::EndTable();
        }
        if(std::abs(a.pitch)>89) I::TextColored(amber,"Heading / roll ambiguous");
        I::Separator(); I::TextColored(mint,"PARAMETERS   /   v%d",s.version);
        if(s.params.empty())I::TextDisabled("load observe.exe");
        for(auto& [k,v]:s.params) {
            I::PushID(k.c_str());
            auto& r=s.ranges.at(k);
            bool used=std::find(s.consumed.begin(),s.consumed.end(),k)!=s.consumed.end();
            I::TextWrapped("%s%s",k.c_str(),used?"  (next trial)":"");
            I::SetNextItemWidth(95);
            double value=v;
            if(I::InputDouble("##edit",&value,0,0,"%.7g",ImGuiInputTextFlags_EnterReturnsTrue)) {
                std::ostringstream out;out<<"param set "<<k<<" "<<std::setprecision(17)<<value;command(out.str());
            }
            I::SameLine();I::TextDisabled("[%.5g, %.5g] %s",r.low,r.high,r.unit.c_str());
            I::PopID();
        }
        if(!s.metrics.empty()) {
            I::Separator();I::TextColored(mint,"METRICS");
            for(auto& [key,v]:s.metrics)I::TextWrapped("%s   %.5g",key.c_str(),v);
        }
    }
    void pauseCharts() {
        if(!freeze && past.empty()) { frozenEnd=liveEnd; freeze=true; }
        follow=false;
    }
    void followLive() {
        follow=true;freeze=false;
    }
    void layout(bool save) {
        auto p=root/"charts.txt";
        if(save) {
            std::ofstream out(p);
            out<<columns<<" "<<ball<<" "<<splitX<<" "<<splitY<<"\n";
            for(auto& g:plots) {
                for(auto& k:g.keys)out<<k<<" ";
                out<<"\n";
            }
            if(!out.good()) log("! Cannot write charts.txt"); else log("Layout saved");
        } else {
            std::ifstream in(p);
            int c; bool b;float x,y;
            if(!(in>>c>>b>>x>>y)||c<0||c>4||!std::isfinite(x)||!std::isfinite(y))return;
            columns=c;ball=b;splitX=x;splitY=y;plots.clear();
            for(std::string row;std::getline(in,row);) {
                auto keys=split(row);
                if(!keys.empty())plots.push_back({++serial,std::move(keys)});
            }
        }
    }
    static void scaleAxis(double& min,double& max,double offset,double fraction,float wheel) {
        auto span=max-min;
        double size=std::clamp(span*std::pow(.82,wheel),1e-8,1e12);
        min+=fraction*(span-size)+offset*span;
        max=min+size;
    }
    void graph(Panel& p,float height,bool bottom) {
        bool replay=!past.empty();
        auto each=[&](auto fn) {
            int index=0;
            auto draw=[&](Chart& data,std::string prefix) {
                for(auto& key:p.keys)fn(prefix+key,data[key],index++);
            };
            if(replay)for(auto& [id,data]:past)draw(data,"#"+std::to_string(id)+" ");
            else draw(live,"");
        };
        // Assign a distinct palette entry to each line within this plot.
        int base=int(std::hash<std::string>{}(p.keys.front())%7);
        if(!p.keys.empty()) {
            if(p.keys.front()=="vertical_speed")base=0;
            if(p.keys.front()=="altitude")base=4;
            if(p.keys.front()=="pid.p")base=5;
            if(p.keys.front()=="throttle")base=2;
        }
        struct Line {std::string label;std::vector<Point> points;int index;};
        std::vector<Line> lines;
        const int width=int(I::GetContentRegionAvail().x);
        double min=INFINITY,max=-INFINITY;
        each([&](const std::string& key,const Series& a,int index){
            auto points=plotSamples(a,low,high,cutoff(),width);
            if(!p.manual)fitVisible(points,low,high,min,max);
            lines.push_back({key,std::move(points),index});
        });
        if(min<=max) {
            double pad=max==min?std::max(0.05,std::abs(max)*.08):(max-min)*.09;
            p.min=min-pad;p.max=max+pad;
        }
        if(!P::BeginPlot("##graph",{-1,height},ImPlotFlags_NoTitle|ImPlotFlags_Crosshairs|
            ImPlotFlags_NoMouseText|ImPlotFlags_NoMenus|ImPlotFlags_NoBoxSelect)) return;
        P::SetupAxis(ImAxis_X1,bottom?"Time / s":nullptr,bottom?0:ImPlotAxisFlags_NoTickLabels|ImPlotAxisFlags_NoTickMarks);
        P::SetupAxis(ImAxis_Y1,nullptr);
        P::SetupAxisLimits(ImAxis_X1,low,high,ImPlotCond_Always);
        P::SetupAxisLimits(ImAxis_Y1,p.min,p.max,ImPlotCond_Always);
        for(auto& [key,series,index]:lines) {
            auto get=[](int n,void* data) {
                auto [x,y]=(*static_cast<std::vector<Point>*>(data))[n];return ImPlotPoint(x,y);
            };
            P::PlotLineG(key.c_str(),get,&series,int(series.size()),
                {ImPlotProp_LineWeight,2.0f,ImPlotProp_LineColor,color(base+index)});
        }
        auto pos=P::GetPlotPos(),size=P::GetPlotSize();
        auto& io=I::GetIO();
#ifdef LAB_PREVIEW
        if(height>0 && p.id==1)testY={pos.x-12,pos.y+size.y/2};
        if(height>0 && p.id==2)testX={pos.x+size.x/2,pos.y+size.y+10};
#endif
        bool overX=P::IsAxisHovered(ImAxis_X1),overY=P::IsAxisHovered(ImAxis_Y1);
        bool body=P::IsPlotHovered();
        int canvas=int(I::GetID("##drag"));
        if(I::IsMouseClicked(0)&&(overX||overY||body)) {dragId=canvas;dragY=overY;}
        bool dragging=dragId==canvas && I::IsMouseDragging(0);
        float wheel=(overX||overY||body)?io.MouseWheel:0;
        if((dragging||wheel!=0)&&size.x>0&&size.y>0) {
            pauseCharts();
            if(dragging?dragY:overY) {
                p.manual=true;
                scaleAxis(p.min,p.max,dragging?io.MouseDelta.y/size.y:0,
                          1-(io.MousePos.y-pos.y)/size.y,wheel);
            } else {
                scaleAxis(low,high,dragging?-io.MouseDelta.x/size.x:0,
                          (io.MousePos.x-pos.x)/size.x,wheel);
            }
        }
        if(overY && I::IsMouseDoubleClicked(0))p.manual=false;
        if(body) {
            double x=P::GetPlotMousePos().x;
            I::BeginTooltip(); I::Text("t  %.3f s",x);
            each([&](const std::string& key,Series& a,int index){
                if(auto it=nearest(a,x,cutoff()))I::TextColored(I::ColorConvertU32ToFloat4(color(base+index)),"%s   %.5g",key.c_str(),it->second);
            });
            I::EndTooltip();
        }
        P::EndPlot();
    }
    ImU32 color(int index) {
        constexpr ImU32 palette[]={IM_COL32(0,255,124,255),IM_COL32(255,202,35,255),IM_COL32(77,155,255,255),
            IM_COL32(255,82,82,255),IM_COL32(28,231,255,255),IM_COL32(255,126,216,255),IM_COL32(192,148,255,255)};
        return palette[index%7];
    }
    // Keep one canonical order. Floating panels reserve their original slots
    // even if the remaining grid is reordered while they are detached.
    std::vector<int> dockedSlots() const {
        std::vector<int> slots;
        for(int i=0;i<int(plots.size());++i)if(!plots[i].out)slots.push_back(i);
        return slots;
    }
    void reorder(const std::vector<int>& slots,int sourceId,int destination) {
        auto found=std::find_if(slots.begin(),slots.end(),[&](int slot){return plots[slot].id==sourceId;});
        if(found==slots.end() || destination<0 || destination>=int(slots.size()))return;
        int from=int(found-slots.begin());
        int step=from<destination?1:-1;
        for(int i=from;i!=destination;i+=step)std::swap(plots[slots[i]],plots[slots[i+step]]);
    }
    void chart() {
        if(!I::IsMouseDown(0))dragId=-1;
#ifdef LAB_PREVIEW
        testGrid.clear();
#endif
        if(past.empty()) {
            if(I::Button(freeze?"Resume":"Freeze")) { if(freeze)followLive();else pauseCharts(); }
            I::SameLine();
            if(I::Button("Follow"))followLive();
            I::SameLine();I::SetNextItemWidth(99);
            if(I::BeginCombo("##Time",allTime?"All":(std::to_string(int(window))+" s").c_str())) {
                if(I::Selectable("All",allTime))fitTime();
                for(int n:{10,30,120,300})if(I::Selectable((std::to_string(n)+" s").c_str(),!allTime && window==n)){
                    window=n;allTime=false;followLive();
                }
                I::EndCombo();
            }
        } else {
            if(I::Button("Return to live"))command("live");
            I::SameLine();if(I::Button("All"))fitTime();
            I::SameLine();I::TextColored(amber,"REPLAY");
        }
        if(I::GetContentRegionAvail().x>450)I::SameLine();
        I::SetNextItemWidth(137);
        I::Combo("##columns",&columns,"Auto grid\0""1 column\0""2 columns\0""3 columns\0""4 columns\0");
        if(I::GetContentRegionAvail().x>560)I::SameLine();
        if(I::Button("+ Plot"))I::OpenPopup("Add");
        if(I::BeginPopup("Add")) {
            for(auto name:{"altitude","displacement","velocity","speed","vertical_speed","attitude","input","throttle","speed_error"})
                if(I::MenuItem(name))command(std::string("plot ")+name);
            I::EndPopup();
        }
        if(I::GetContentRegionAvail().x>675) {
            I::SameLine();if(I::Button("Save layout"))layout(true);
        }
        trackTime();
        auto slots=dockedSlots();
        int count=int(slots.size());
        if(plots.empty()){I::TextDisabled("Use + Plot or enter plot altitude");return;}
        if(!count){
            I::TextDisabled("All plots are in separate windows.");
            if(I::Button("Dock all"))for(auto& p:plots)p.out=false;
            return;
        }
        int cols=std::min(count,columns?columns:(count<=2?1:count<=6?2:3));
        int rows=(count+cols-1)/cols;
        float h=std::max(152.f,(I::GetContentRegionAvail().y+2)/rows-8);
        int erase=-1,from=-1,to=-1,detach=-1;
        bool narrow=I::GetContentRegionAvail().x<cols*210.f;
        auto flags=ImGuiTableFlags_SizingStretchSame|ImGuiTableFlags_BordersInnerV;
        if(narrow)flags|=ImGuiTableFlags_ScrollX;
        if(I::BeginTable("Grid",cols,flags,{},narrow?cols*235.f:0)) {
            int i=0;
            for(int col=0;col<cols;++col) {
                I::TableNextColumn();
                int length=count/cols+(col<count%cols);
                auto id="col"+std::to_string(col);
                bool aligned=P::BeginAlignedPlots(id.c_str(),true);
                for(int j=0;j<length;++j,++i) {
                    int slot=slots[i];
                    auto& p=plots[slot];I::PushID(p.id);
#ifdef LAB_PREVIEW
                    testGrid.push_back(p.id);
#endif
                    std::string title=std::to_string(slot+1)+"  "+p.keys.front();
                    I::PushStyleColor(ImGuiCol_Button,ImVec4(.13,.15,.16,1));
                    I::Button(title.c_str(),{std::max(32.f,I::GetContentRegionAvail().x-141),0});
                    I::PopStyleColor();
                    if(I::IsItemHovered())I::SetTooltip("Drag onto another title to reorder");
                    if(I::BeginDragDropSource()) {
                        I::SetDragDropPayload("PANEL",&p.id,sizeof(p.id));
                        I::TextUnformatted(title.c_str());I::EndDragDropSource();
                    }
                    if(I::BeginDragDropTarget()) {
                        if(auto* data=I::AcceptDragDropPayload("PANEL")) {from=*(const int*)data->Data;to=i;}
                        I::EndDragDropTarget();
                    }
                    I::SameLine();if(I::Button("Y"))p.manual=false;
                    if(I::IsItemHovered())I::SetTooltip("Restore automatic vertical scale");
                    I::SameLine();if(I::Button("Pop"))detach=slot;
                    I::SameLine();if(I::Button("x"))erase=slot;
                    graph(p,h-I::GetFrameHeightWithSpacing(),j==length-1);

                    I::PopID();
                }
                if(aligned)P::EndAlignedPlots();
            }
            I::EndTable();
        }
        if(erase>=0)plots.erase(plots.begin()+erase);
        else if(detach>=0)plots[detach].out=true;
        else if(from>=0)reorder(slots,from,to);
    }
    void popouts() {
        for(int i=0;i<int(plots.size());++i) {
            auto& p=plots[i];
            if(!p.out)continue;
            ImGuiWindowClass cls;
            cls.ViewportFlagsOverrideSet=ImGuiViewportFlags_NoAutoMerge;
            if(p.pin)cls.ViewportFlagsOverrideSet|=ImGuiViewportFlags_TopMost;
            I::SetNextWindowClass(&cls);
            auto origin=I::GetMainViewport()->Pos;
            I::SetNextWindowPos({origin.x+100,origin.y+100},ImGuiCond_Appearing);
            I::SetNextWindowSize({640,380},ImGuiCond_FirstUseEver);
            I::SetNextWindowSizeConstraints({340,230},{FLT_MAX,FLT_MAX});
            auto title=std::to_string(i+1)+"  "+p.keys.front()+"###detached"+std::to_string(p.id);
            if(I::Begin(title.c_str(),&p.out,ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoCollapse)) {
#ifdef LAB_PREVIEW
                testPopup=I::GetWindowViewport()->ID;
#endif
                if(I::Button("Dock"))p.out=false;
                I::SameLine();I::Checkbox("Always on top",&p.pin);
                if(I::GetContentRegionAvail().x>400)I::SameLine();
                if(I::Button("Auto Y"))p.manual=false;
                I::SameLine();if(I::Button("All"))fitTime();
                I::SameLine();if(I::Button("Live"))command("live");
                graph(p,-1,true);
            }
            I::End();
        }
    }
    void reviewWindow() {
        if(!review)return;
        auto& r=*review;
        auto* vp=I::GetMainViewport();
        I::SetNextWindowViewport(vp->ID);
        I::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Appearing,{.5,.5});
        I::SetNextWindowSize({std::min(960.f,vp->Size.x-48),std::min(570.f,vp->Size.y-60)},ImGuiCond_Appearing);
        if(I::Begin("Review trials###review",nullptr,ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoSavedSettings)){
            I::TextColored(mint,"EXPERIMENT  %d   /   %s",r.group,r.name.c_str());
            I::TextWrapped("Parameters and metrics are saved automatically. Check the trials whose full curves you want to keep.");
            if(I::Button("Select all"))for(auto& t:r.trials)t.keep=t.frames>0;
            I::SameLine();if(I::Button("None"))for(auto& t:r.trials)t.keep=false;
            if(I::BeginTable("results",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerV|ImGuiTableFlags_Resizable|ImGuiTableFlags_ScrollY,{0,-90})){
                I::TableSetupColumn("Keep",ImGuiTableColumnFlags_WidthFixed,56);
                I::TableSetupColumn("Trial",ImGuiTableColumnFlags_WidthFixed,140);
                I::TableSetupColumn("Duration",ImGuiTableColumnFlags_WidthFixed,105);
                I::TableSetupColumn("Last parameters");I::TableSetupColumn("Metrics");
                I::TableSetupScrollFreeze(0,1);I::TableHeadersRow();
                for(auto& t:r.trials) {
                    I::PushID(t.id);I::TableNextRow();I::TableNextColumn();
                    I::BeginDisabled(!t.frames);I::Checkbox("##keep",&t.keep);I::EndDisabled();
                    I::TableNextColumn();I::TextWrapped("#%d  %s",t.id,t.script.c_str());
                    I::TextWrapped("%s",t.reason.c_str());
                    I::TableNextColumn();I::Text("%.2f s",t.duration);I::TextDisabled("%d frames",t.frames);
                    for(auto list:{&t.params,&t.metrics}) {
                        I::TableNextColumn();
                        for(auto& [k,v]:*list) I::TextWrapped("%s  %.6g",k.c_str(),v);
                    }
                    I::PopID();
                }
                I::EndTable();
            }
            int drop=0;std::vector<int> selected;
            for(auto& t:r.trials) {if(t.keep)selected.push_back(t.id);else if(t.frames)++drop;}
            if(drop)I::TextColored(amber,"Saving will discard %d unchecked curve set(s).",drop);
            else I::TextDisabled("Keep all available curves");
            if(I::Button("Save selection")) {
                if(drop)I::OpenPopup("Confirm discard");else bus.confirm(r.group,selected);
            }
            if(I::BeginPopupModal("Confirm discard",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
                I::Text("Discard curves for %d unchecked trials?",drop);
                if(I::Button("Discard unchecked")){bus.confirm(r.group,selected);I::CloseCurrentPopup();}
                I::SameLine();if(I::Button("Cancel"))I::CloseCurrentPopup();
                I::EndPopup();
            }
            I::SameLine();if(I::Button("Later")) {review.reset();log("Pending on disk. Use exp review to reopen.");}
        }
        I::End();
    }
    void frame() {
        receive();
        auto size=I::GetIO().DisplaySize;
        auto* vp=I::GetMainViewport();
        I::SetNextWindowViewport(vp->ID);
        I::SetNextWindowPos(vp->Pos); I::SetNextWindowSize(size);
        I::Begin("KSPController",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
        bool online=!s.vessel.empty();
        I::TextColored(mint,"KSP  /  CONTROLLER"); I::SameLine(0,24);
        if(!online) {
            if(I::Button("Connect")) command("connect");
            I::SameLine(); if(I::Button("Offline demo")) command("demo");
        } else {
            I::TextColored(s.demo?amber:mint,"%s   %.1f Hz   T+%.1fs",s.paused?"PAUSED":s.demo?"DEMO":"LIVE",s.hz,s.s.elapsed);
            I::SameLine(); if(I::Button("Disconnect")) command("disconnect");
        }
        if(!s.task.empty()) {
            I::SameLine();
            I::PushClipRect(I::GetCursorScreenPos(),{vp->Pos.x+size.x-175,I::GetCursorScreenPos().y+I::GetFrameHeight()},true);
            I::Text("REC #%d  %s",s.run,s.task.c_str()); I::PopClipRect();
        }
        I::SameLine(std::max(655.f,size.x-170)); if(I::Button("Release")) command("release");
        I::SameLine(); I::PushStyleColor(ImGuiCol_Button,ImVec4(.69,.21,.25,1));
        if(I::Button("STOP",{66,0})) command("stop");
        I::PopStyleColor();
        if(s.busy || !s.loaded.empty() || s.groupId) {
            I::TextColored(muted,"%s",s.busy?"Loading ...":s.groupId?("Group "+std::to_string(s.groupId)+(s.group==s.loaded?"":" / "+s.group)).c_str():"Ready");
            if(!s.loaded.empty()){I::SameLine();I::TextColored(mint,"%s",s.loaded.c_str());}
            if(!s.busy && !s.armed && !s.loaded.empty()) {
                I::SameLine();if(I::SmallButton(s.waiting?"Reconnect + Retry":"Run / Retry"))command("retry");
            }
            if(s.armed && s.task.empty()){I::SameLine();I::TextColored(amber,"Waiting for next frame");}
            if(s.groupId){I::SameLine();if(I::SmallButton("End group"))command("exp end");}
        }
        auto area=I::GetContentRegionAvail();
        splitX=std::clamp(splitX,232.f,std::max(232.f,area.x-460));
        splitY=std::clamp(splitY,132.f,std::max(132.f,area.y-240));
        float main=std::max(200.f,area.y-splitY-20);
        I::BeginChild("plots",{area.x-splitX-20,main},ImGuiChildFlags_Borders); chart(); I::EndChild();
        I::SameLine(); I::InvisibleButton("x",{5,main});
        if(I::IsItemHovered()||I::IsItemActive()) I::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if(I::IsItemActive()) splitX-=I::GetIO().MouseDelta.x;
        I::SameLine(); I::BeginChild("instruments",{0,main},ImGuiChildFlags_Borders); sidebar(); I::EndChild();
        I::InvisibleButton("y",{-1,5});
        if(I::IsItemHovered()||I::IsItemActive()) I::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if(I::IsItemActive()) splitY-=I::GetIO().MouseDelta.y;
        I::BeginChild("console",{0,0},ImGuiChildFlags_Borders); console(); I::EndChild();
        I::End();
        popouts();reviewWindow();
    }
};
}
