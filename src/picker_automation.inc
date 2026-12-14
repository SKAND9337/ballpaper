  std::string automationPage,automationEdit,automationDraft,conditionKind;
  Json automationStatus=Json::object(),automationHistory=Json::object(),scheduleSettings=defaultSchedules(),ruleDraft;
  Json automationPlayback=defaultPlaybackPolicy();
  std::vector<CurrentWallpaper> automationWallpapers;
  std::optional<float> batteryDrag;
  bool displayRefreshPending=false;
  int ruleIndex=-1;
  void openSchedule(){
    automationPage.clear();automationEdit.clear();openBuckets();schedulePage=true;invalidate();
  }
  void displayTabs(float left,float area) {
    const float cell=std::min(144.F,(area-108)/3);
    const std::array<std::string,3> labels{"Current Displays","Display Controls","Video Wallpaper"};
    const std::array<std::string,3> pages{"","displays","video"};
    for(std::size_t i=0;i<labels.size();++i){
      const bool current=i==0?currentWallpapersPage:automationPage==pages[i];
      button(left+i*(cell+8),80,cell,labels[i],[this,page=pages[i],current]{
        if(current)return;
        if(automationPage=="video"){
          commitAutomationField();
          if(!automationEdit.empty())return;
        }
        if(page.empty())openCurrentWallpapers();else openAutomation(page);
      },current);
    }
  }
  void openAutomation(const std::string& page) {
    currentWallpapersPage=false;
    status.clear();
    automationPage=page;libraryTools=false;libraryEdit.clear();automationEdit.clear();pageScroll=0;
    bucketsPage=colors=layerSettings=about=false;editingSearch=editingPath=false;
    try{bucketConfig=loadBuckets();scheduleSettings=loadSchedules();automationPlayback=loadPlaybackPolicy();}catch(const std::exception& e){status=e.what();}
    if(page=="displays")displayCommand(Json::object());
    invalidate();
  }
  void displayCommand(Json command) {
    if(busy && command.empty()){displayRefreshPending=true;return;}
    work([this,command,library=directory]{
      ensureDaemon(alive);
      if(!command.empty()){const auto result=request(command);if(!result.value("ok",false))throw std::runtime_error(result.value("error","Display command failed"));}
      auto state=request({{"command","status"}});
      if(command.value("command","")=="history"){
        const auto target=command.value("output","");
        const auto pending=[&]{
          return std::ranges::any_of(state.at("outputs"),[&](const auto& row){
            return row.value("name","")==target && !row.value("pending",Json()).is_null();
          });
        };
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        while(alive && pending() && std::chrono::steady_clock::now()<deadline){
          std::this_thread::sleep_for(std::chrono::milliseconds(80));
          state=request({{"command","status"}});
        }
      }
      auto wallpapers=currentWallpapers(state);
      try{loadDisplayAnnotations(wallpapers,library);}catch(const std::exception& e){std::cerr<<"Cannot read display favourites: "<<e.what()<<'\n';}
      const auto history=request({{"command","history"}});
      DeferredCall::callLater([this,state,history,wallpapers=std::move(wallpapers)]() mutable {
        if(!alive)return;
        automationStatus=state;automationHistory=history.value("history",Json::object());
        automationWallpapers=std::move(wallpapers);invalidate();
      });
      return std::string("Display controls updated.");
    });
  }
  void editRule(int index) {
    ruleIndex=index;automationPage="rule";automationEdit.clear();status="Edit conditions, then Save rule to activate it.";
    ruleDraft=index>=0?scheduleSettings["rules"][index]:Json{{"id","rule-"+std::to_string(std::time(nullptr))},{"enabled",true},{"bucket",bucketConfig.at("active_bucket")},{"interval_seconds",1800},{"outputs",Json::array()},{"when",{{"all",Json::array({Json{{"time",{"09:00","17:00"}}}})}}}};
    if(!ruleDraft.contains("outputs"))ruleDraft["outputs"]=Json::array();
    if(!ruleDraft.contains("interval_seconds"))ruleDraft["interval_seconds"]=ruleDraft.contains("bucket")?bucketConfig["buckets"].value(ruleDraft["bucket"].get<std::string>(),Json::object()).value("interval_seconds",0):0;
    pageScroll=0;invalidate();
  }
  bool savePlaybackSetting(const std::string& key,const Json& value) {
    try{
      auto next=loadPlaybackPolicy();
      next[key]=value;
      savePlaybackPolicy(next);
      automationPlayback=std::move(next);
      status="Playback policy saved.";
      invalidate();
      return true;
    }catch(const std::exception& e){status=e.what();invalidate();return false;}
  }
  static std::optional<int> batteryPercent(std::string_view text) {
    if(text.ends_with('%'))text.remove_suffix(1);
    if(text.empty())return {};
    int value=0;
    const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
    if(error!=std::errc{} || end!=text.data()+text.size() || value<0 || value>100)return {};
    return value;
  }
  void finishPlaybackSlider() {
    if(!batteryDrag)return;
    const int percent=std::lround(*batteryDrag);
    batteryDrag.reset();
    if(percent!=automationPlayback.value("pause_below_percent",0))
      savePlaybackSetting("pause_below_percent",percent);
    invalidate();
  }
  void commitAutomationField() {
    if(automationEdit.empty())return;
    if(automationEdit=="@battery"){
      const auto value=batteryPercent(automationDraft);
      if(!value)status="Enter a whole percentage from 0 to 100.";
      else if(savePlaybackSetting("pause_below_percent",*value))automationEdit.clear();
      invalidate();
      return;
    }
    try {
      if(automationEdit=="@location") {
        const auto comma=automationDraft.find(',');if(comma==std::string::npos)throw std::runtime_error("Enter latitude, longitude in decimal degrees");
        auto number=[](std::string value){const auto end=value.find_last_not_of(" \t");if(end!=std::string::npos)value.erase(end+1);std::size_t used=0;const auto result=std::stod(value,&used);if(used!=value.size())throw std::runtime_error("Use decimal coordinates");return result;};
        auto next=scheduleSettings;next["location"]={{"latitude",number(automationDraft.substr(0,comma))},{"longitude",number(automationDraft.substr(comma+1))}};
        saveSchedules(next);scheduleSettings=next;automationEdit.clear();status="Location saved for solar times and weather rules.";invalidate();return;
      }
      Json value=automationDraft;
      if(automationEdit=="/interval_seconds") {std::size_t n=0;const auto seconds=std::stoll(automationDraft,&n);if(n!=automationDraft.size())throw std::runtime_error("Use whole seconds");value=seconds;}
      else if(automationEdit=="/outputs" || conditionKind=="time" || conditionKind=="date" || conditionKind=="weather" || conditionKind=="weekdays" || conditionKind=="battery" || conditionKind=="year" || conditionKind=="output_count") {
        value=Json::array();std::istringstream input(automationDraft);std::string part;
        while(std::getline(input,part,',')) {
          const auto begin=part.find_first_not_of(" \t"),end=part.find_last_not_of(" \t");if(begin==std::string::npos)continue;part=part.substr(begin,end-begin+1);
          if(conditionKind=="weekdays" || conditionKind=="battery" || conditionKind=="year" || conditionKind=="output_count"){std::size_t n=0;const auto number=std::stoll(part,&n);if(n!=part.size())throw std::runtime_error("Use comma-separated numbers");value.push_back(number);}else value.push_back(part);
        }
      }
      auto next=ruleDraft;next[Json::json_pointer(automationEdit)]=value;
      auto check=defaultSchedules();check["rules"].push_back(next);validateSchedules(check);
      ruleDraft=next;automationEdit.clear();conditionKind.clear();status="Unsaved rule. Choose Save rule to activate it.";
    }catch(const std::exception& e){status=e.what();}invalidate();
  }
  void automationKeyboard(const KeyboardEvent& event) {
    if(automationEdit.empty()) {
      if(event.sym==XKB_KEY_Escape)goBack();
      else if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Down)scrollBy(180);
      else if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Up)scrollBy(-180);
      return;
    }
    if((event.modifiers&KeyMod::Ctrl) && event.sym==XKB_KEY_v){paste();return;}
    if((event.modifiers&KeyMod::Ctrl) && event.sym==XKB_KEY_a){replaceInput=true;return;}
    if(event.sym==XKB_KEY_Escape){automationEdit.clear();conditionKind.clear();}
    else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_Tab)commitAutomationField();
    else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)automationDraft.clear();else if(!automationDraft.empty()){auto n=automationDraft.size()-1;while(n && (static_cast<unsigned char>(automationDraft[n])&0xc0)==0x80)--n;automationDraft.erase(n);}replaceInput=false;}
    else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Ctrl|KeyMod::Alt|KeyMod::Super))){if(replaceInput){automationDraft.clear();replaceInput=false;}char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && automationDraft.size()<4096)automationDraft.append(encoded,n-1);}
    invalidate();
  }
  void automationInput(float x,float y,float width,const std::string& pointer,const std::string& label,const std::string& kind={}) {
    const auto& value=ruleDraft.at(Json::json_pointer(pointer));std::string display;
    if(value.is_array()){for(const auto& v:value){if(!display.empty())display+=", ";display+=v.is_string()?v.get<std::string>():v.dump();}}
    else display=value.is_string()?value.get<std::string>():value.dump();
    text(*root,x,y,label,12,muted,width);
    button(x,y+22,width,automationEdit==pointer?automationDraft+"│":display,[this,pointer,display,kind]{commitAutomationField();if(!automationEdit.empty())return;automationEdit=pointer;automationDraft=display;conditionKind=kind;replaceInput=true;invalidate();},automationEdit==pointer);
  }
  void renderVideoWallpaper(float left,float area,float h) {
    displayTabs(left,area);
    beginScroll(132,h-66,420);
    const float x=left+16,right=left+area-16;
    surface(*root,left,140,area,166,rgbHex(appColours.palette.container),12);
    const std::array<std::pair<const char*,const char*>,3> rows{{
      {"deduplicate_audio","Audio plays from only one source"},
      {"pause_on_battery","Pause wallpaper video when on battery"},
      {"mute_on_battery","Mute wallpaper audio when on battery"}
    }};
    float y=152;
    for(const auto& [key,label]:rows){
      const bool on=automationPlayback.value(key,false);
      text(*root,x,y+10,label,14,ink,area-156);
      button(right-112,y,52,"On",[this,key]{savePlaybackSetting(key,true);},on,34);
      button(right-52,y,52,"Off",[this,key]{savePlaybackSetting(key,false);},!on,34);
      y+=52;
    }
    surface(*root,left,322,area,94,rgbHex(appColours.palette.container),12);
    text(*root,x,333,"Pause below battery level",14,ink,area-32);
    const int saved=automationPlayback.value("pause_below_percent",0);
    const bool editing=automationEdit=="@battery";
    const float value=batteryDrag.value_or(editing?batteryPercent(automationDraft).value_or(saved):saved);
    slider(x,354,area-110,value,0,100,0,[this](float percent){
      automationEdit.clear();
      batteryDrag=percent;
    });
    button(right-68,352,68,editing?automationDraft+"│":std::to_string(std::lround(value))+"%",
           [this,saved,editing]{
             if(editing)return;
             automationEdit="@battery";automationDraft=std::to_string(saved);replaceInput=true;invalidate();
           },editing,32);
    text(*root,x,392,editing?"Enter to save · 0 disables the limit":"0 disables the limit",11,muted,area-32);
    endScroll();
  }
  void renderAutomation(float left,float area,float h) {
    if(automationPage=="displays") {
      displayTabs(left,area);
      button(left+area-84,80,84,"Refresh",[this]{displayCommand(Json::object());});
      auto outputs=automationStatus.value("outputs",Json::array_t{});
      std::ranges::sort(outputs,[](const auto& a,const auto& b){return a.at("name")<b.at("name");});
      constexpr float stride=236;
      beginScroll(130,h-70,142+outputs.size()*stride);
      const float previewWidth=std::min(360.F,area*.43F);
      const float previewX=left+area-previewWidth-14,bodyX=left+14,bodyWidth=previewX-bodyX-16;
      const auto ids=bucketIds();
      std::vector<std::string> names{"Use active bucket"};
      for(const auto& id:ids)names.push_back(bucketConfig["buckets"][id]["name"]);
      float y=142;
      for(const auto& row:outputs) {
        const float top=y;
        y+=stride;
        if(top+224<scrollTop+pageScroll || top>scrollBottom+pageScroll)continue;
        const auto name=row.at("name").get<std::string>();
        const bool locked=row.value("locked",false);
        const auto current=row.value("current",Json());
        const auto path=current.is_object()?current.value("path",""):std::string{};
        const auto item=std::ranges::find_if(automationWallpapers,[&](const auto& image){return image.output==name;});
        surface(*root,left,top,area,224,rgbHex(appColours.palette.container),12);
        text(*root,bodyX,top+13,name,23,ink,bodyWidth,TextEllipsize::End,FontWeight::SemiBold);
        const auto assigned=bucketConfig.value("outputs",Json::object()).value(name,"");
        const auto at=std::ranges::find(ids,assigned);
        dropdownButton(bodyX,top+49,bodyWidth,names,at==ids.end()?0:1+at-ids.begin(),[this,name,ids](int i){
          try{
            bucketConfig=changeBuckets(i?Json{{"action","assign-output"},{"bucket",ids[i-1]},{"output",name}}:
                Json{{"action","unassign-output"},{"output",name}});
            status="Display bucket saved.";
          }catch(const std::exception& e){status=e.what();}
          invalidate();
        },{},true);
        text(*root,bodyX,top+89,std::to_string(row.value("width",0))+" × "+std::to_string(row.value("height",0)),
             13,muted,bodyWidth);
        text(*root,bodyX,top+111,path.empty()?"No wallpaper":fs::path(path).filename().string(),13,ink,bodyWidth);
        const auto historyCount=automationHistory.value(name,Json::object()).value("entries",Json::array()).size();
        const auto rule=row.value("schedule_rule",std::string{});
        const auto error=row.value("error",std::string{});
        text(*root,bodyX,top+137,error.empty()?std::to_string(historyCount)+" in history"+(rule.empty()?"":" · Rule: "+rule):error,
             12,error.empty()?muted:accent,bodyWidth);

        surface(*root,previewX,top+14,previewWidth,146,rgbHex(appColours.palette.surface),9);
        if(path.empty() || !thumbnail(path,previewX,top+14,previewWidth,146,9,512,true))
          icon(previewX+(previewWidth-28)/2,top+73,path.empty() || !isVideo(path)?"photo":"player-play",28,muted);
        const float controlsX=previewX+(previewWidth-136)/2;
        squareIconButton(controlsX,top+171,"player-skip-back","Previous wallpaper",[this,name]{
          displayCommand({{"command","history"},{"action","previous"},{"output",name}});
        });
        squareIconButton(controlsX+48,top+171,"player-skip-forward","Next wallpaper",[this,name]{
          displayCommand({{"command","history"},{"action","next"},{"output",name}});
        });
        squareIconButton(controlsX+96,top+171,locked?"lock":"lock-open",locked?"Allow rotation":"Lock rotation",[this,name,locked]{
          displayCommand({{"command",locked?"unlock":"lock"},{"output",name}});
        },locked);
        if(isVideo(path)) {
          button(bodyX,top+172,66,current.value("paused",false)?"Resume":"Pause",[this,name,current]{displayCommand({{"command","playback"},{"output",name},{"property","pause"},{"value",!current.value("paused",false)}});},false,36);
          button(bodyX+74,top+172,68,current.value("muted",true)?"Unmute":"Mute",[this,name,current]{displayCommand({{"command","playback"},{"output",name},{"property","mute"},{"value",!current.value("muted",true)}});},false,36);
          slider(bodyX+152,top+176,bodyWidth-152,current.value("volume",50),0,100,1,[this,name](float value){
            if(busy)return;
            for(auto& output:automationStatus.at("outputs"))if(output.at("name")==name)
              output["current"]["volume"]=static_cast<int>(value);
          },[this,name](float value){
            displayCommand({{"command","playback"},{"output",name},{"property","volume"},{"value",static_cast<int>(value)}});
          });
        }else if(item!=automationWallpapers.end() && item->item.metadata.value("provider","")=="Wallhaven"){
          button(bodyX,top+172,bodyWidth-48,"Download",[this,row=*item]{keepCurrentWallpaper(row);},false,38);
          displayFavouriteButton(bodyX+bodyWidth-40,top+171,*item);
        }else if(item!=automationWallpapers.end()){
          displayFavouriteButton(bodyX,top+171,*item);
        }
      }
      endScroll();
    }else if(automationPage=="video") {
      renderVideoWallpaper(left,area,h);
    }else if(automationPage=="rules") {
      button(left+300,80,area-300,"New rule",[this]{editRule(-1);});
      const auto ruleCount=scheduleSettings["rules"].size();
      beginScroll(130,h-70,350+ruleCount*130);
      text(*root,left,144,"First matching rule wins for each display. Locks and pauses take priority.",12,muted,area);
      button(left,172,area,scheduleSettings.value("enabled",true)?"Conditional schedules enabled":"Conditional schedules disabled",[this]{try{scheduleSettings["enabled"]=!scheduleSettings.value("enabled",true);saveSchedules(scheduleSettings);}catch(const std::exception& e){status=e.what();}invalidate();});
      const auto location=scheduleSettings.value("location",Json::object());
      const auto locationText=location.empty()?std::string("Set location for sunrise and weather"):"Location: "+location["latitude"].dump()+", "+location["longitude"].dump();
      button(left,220,area-98,automationEdit=="@location"?automationDraft+"│":locationText,[this,location]{automationEdit="@location";automationDraft=location.empty()?"":location["latitude"].dump()+", "+location["longitude"].dump();conditionKind.clear();replaceInput=true;invalidate();});
      button(left+area-90,220,90,"Clear",[this]{try{auto next=scheduleSettings;next.erase("location");saveSchedules(next);scheduleSettings=next;automationEdit.clear();}catch(const std::exception& e){status=e.what();}invalidate();});
      text(*root,left,270,"Decimal latitude, longitude · Enter to save. Weather rules use Open-Meteo.",12,muted,area);
      if(!ruleCount)text(*root,left,320,"No rules yet. Choose New rule to add one.",14,muted,area);
      float y=320;for(std::size_t i=0;i<ruleCount;++i) {
        const auto& rule=scheduleSettings["rules"][i];
        button(left,y,area-108,rule.at("id").get<std::string>()+(rule.value("enabled",true)?"":" · disabled"),[this,i]{editRule(i);});
        button(left+area-98,y,98,"Remove",[this,i]{try{auto next=scheduleSettings;next["rules"].erase(i);saveSchedules(next);scheduleSettings=next;}catch(const std::exception& e){status=e.what();}invalidate();});
        text(*root,left,y+48,rule.contains("path")?rule.at("path").get<std::string>():"Bucket: "+rule.at("bucket").get<std::string>(),12,muted,area-100);
        button(left+area-98,y+44,98,"Move up",[this,i]{if(!i)return;try{auto next=scheduleSettings;std::swap(next["rules"][i],next["rules"][i-1]);saveSchedules(next);scheduleSettings=next;}catch(const std::exception& e){status=e.what();}invalidate();});
        y+=130;
      }
      endScroll();
    }else {
      primaryButton(left+300,80,area-300,"Save rule",[this]{commitAutomationField();if(!automationEdit.empty())return;try{auto next=scheduleSettings;if(ruleIndex<0)next["rules"].push_back(ruleDraft);else next["rules"][ruleIndex]=ruleDraft;saveSchedules(next);scheduleSettings=next;automationPage="rules";startAutomation();status="Rule saved.";}catch(const std::exception& e){status=e.what();}invalidate();});
      int nodes=0;std::function<void(const Json&)> count=[&](const Json& node){++nodes;const auto key=node.begin().key();if(key=="all" || key=="any")for(const auto& child:node.begin().value())count(child);else if(key=="not")count(node.begin().value());};count(ruleDraft["when"]);
      beginScroll(130,h-70,500+nodes*120);
      automationInput(left,140,area,"/id","Rule name");
      const float half=(area-12)/2;
      automationInput(left,212,half,"/outputs","Displays (comma-separated; blank = all)");automationInput(left+half+12,212,half,"/interval_seconds","Change every seconds (0 = on entry)");
      button(left,288,half,ruleDraft.contains("bucket")?"Bucket":"Wallpaper file",[this]{if(ruleDraft.contains("bucket")){ruleDraft.erase("bucket");ruleDraft["path"]=filtered.empty()?directory.string():items[filtered[selected]].path;}else{ruleDraft.erase("path");ruleDraft["bucket"]=bucketConfig.at("active_bucket");}invalidate();});
      button(left+half+12,288,half,ruleDraft.value("enabled",true)?"Enabled":"Disabled",[this]{ruleDraft["enabled"]=!ruleDraft.value("enabled",true);invalidate();});
      if(ruleDraft.contains("path"))automationInput(left,338,area,"/path","Wallpaper path");
      else {
        const auto ids=bucketIds();std::vector<std::string> labels;for(const auto& id:ids)labels.push_back(bucketConfig["buckets"][id]["name"]);
        const auto at=std::ranges::find(ids,ruleDraft["bucket"].get<std::string>());
        dropdownButton(left,354,area,labels,at==ids.end()?0:at-ids.begin(),[this,ids](int i){ruleDraft["bucket"]=ids[i];invalidate();});
      }
      float y=424;const std::vector<std::string> kinds{"all","any","not","time","weekdays","date","year","power","battery","output","output_count","weather"};
      const std::vector<std::string> labels{"All conditions","Any condition","Not","Time window","Weekdays","Date range","Year range","Power source","Battery range","Connected display","Display count","Weather"};
      std::function<void(const std::string&,int)> render=[&](const std::string& pointer,int depth){
        const auto node=ruleDraft.at(Json::json_pointer(pointer));const auto kind=node.begin().key();const float x=left+std::min(depth,5)*14,width=area-(x-left);
        const auto at=std::ranges::find(kinds,kind);
        dropdownButton(x,y,width-90,labels,at-kinds.begin(),[this,pointer,kinds](int i){
          const auto& key=kinds[i];Json value;
          if(key=="all" || key=="any")value=Json::array({Json{{"time",{"09:00","17:00"}}}});
          else if(key=="not")value={{"power","battery"}};
          else if(key=="time")value={"09:00","17:00"};else if(key=="weekdays")value={1,2,3,4,5};else if(key=="date")value={"01-01","12-31"};else if(key=="year")value={2026,2099};else if(key=="battery")value={0,30};else if(key=="output_count")value={1,2};else if(key=="weather")value={"rainy"};else value=key=="power"?"battery":"DP-1";
          ruleDraft[Json::json_pointer(pointer)]=Json{{key,value}};automationEdit.clear();invalidate();
        });
        if(kind=="all" || kind=="any")button(x+width-82,y,82,"Add",[this,pointer,kind]{ruleDraft[Json::json_pointer(pointer)][kind].push_back({{"power","external"}});invalidate();});
        else if(pointer!="/when")button(x+width-82,y,82,"Remove",[this,pointer]{const auto cut=pointer.rfind('/');const auto parent=pointer.substr(0,cut);auto& node=ruleDraft[Json::json_pointer(parent)];if(node.is_array())node.erase(std::stoul(pointer.substr(cut+1)));else node["not"]={{"all",Json::array()}};automationEdit.clear();invalidate();});
        y+=48;
        if(kind=="all" || kind=="any"){for(std::size_t i=0;i<node[kind].size();++i)render(pointer+"/"+kind+"/"+std::to_string(i),depth+1);}
        else if(kind=="not")render(pointer+"/not",depth+1);
        else {
          const auto hint=kind=="time"?"Start, end · HH:MM or sunrise/sunset±minutes":kind=="weekdays"?"Days 1–7 · Monday = 1":kind=="date"?"Start, end · YYYY-MM-DD or MM-DD":kind=="battery" || kind=="year" || kind=="output_count"?"Minimum, maximum (inclusive)":kind=="power"?"battery or external":kind=="weather"?"clear, cloudy, rainy, snowy, stormy, foggy, windy":"Display connector name";
          automationInput(x,y,width,pointer+"/"+kind,hint,kind);y+=76;
        }
      };render("/when",0);endScroll();
    }
    text(*root,left,h-44,status,12,muted,area);
  }
