  std::string automationPage,automationEdit,automationDraft,automationWeatherError;
  Json automationStatus=Json::object(),automationHistory=Json::object(),scheduleSettings=defaultSchedules(),ruleDraft,savedRuleDraft;
  Json automationPlayback=defaultPlaybackPolicy();
  std::vector<CurrentWallpaper> automationWallpapers;
  std::optional<float> batteryDrag;
  bool displayRefreshPending=false;
  bool fetchingAutomation=false,automationOnline=false,automationChecked=false;
  int automationTick=0;
  int ruleIndex=-1;
  void openSchedule(){
    automationPage.clear();automationEdit.clear();otherTimer.clear();openBuckets();schedulePage=true;refreshAutomationStatus();invalidate();
  }
  bool automationVisible() const { return (bucketsPage && schedulePage && automationPage.empty()) || automationPage=="rules" || automationPage=="screens"; }
  // Live state for the Automation tabs. Unlike Displays, this never starts the service.
  void refreshAutomationStatus() {
    if(fetchingAutomation)return;
    fetchingAutomation=true;automationTick=0;
    launch([this]{
      Json state=Json::object();
      try{state=request({{"command","status"}});}catch(const std::exception&){}
      if(!alive)return;
      DeferredCall::callLater([this,state]{
        if(!alive)return;
        fetchingAutomation=false;
        if(!automationVisible())return;
        const bool online=state.value("ok",false);
        const auto weather=online?state.value("weather_error",""):std::string{};
        if(std::exchange(automationChecked,true) && automationPage!="screens" && state.value("backgrounds",Json())==automationStatus.value("backgrounds",Json()) && online==automationOnline && weather==automationWeatherError && state.value("outputs",Json())==automationStatus.value("outputs",Json()))return;
        automationOnline=online;automationWeatherError=weather;automationStatus=state;invalidate();
      });
    });
  }
  void automationTabs(float left) {
    const bool rules=automationPage=="rules";
    button(left,80,112,"Rotation",[this,rules]{
      if(!rules)return;
      commitAutomationField();
      if(automationEdit.empty())openSchedule();
    },!rules);
    button(left+120,80,112,"Rules",[this,rules]{if(!rules && settleTimer())openAutomation("rules");},rules);
    button(left+240,80,118,"Lock & Login",[this,rules]{
      if(rules)commitAutomationField();
      if(automationEdit.empty() && (rules || settleTimer()))openAutomation("screens");
    });
  }
  void displayTabs(float left,float area) {
    const float cell=std::min(144.F,(area-226)/3);
    const std::array<std::string,4> labels=area<700?
        std::array<std::string,4>{"Current","Controls","Video","Lock & Login"}:
        std::array<std::string,4>{"Current Displays","Display Controls","Video Wallpaper","Lock & Login"};
    const std::array<std::string,4> pages{"","displays","video","backgrounds"};
    for(std::size_t i=0;i<labels.size();++i){
      const bool current=i==0?currentWallpapersPage:automationPage==pages[i];
      button(left+i*(cell+8),80,i==3?std::max(110.F,cell):cell,labels[i],[this,page=pages[i],current]{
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
    else if(page=="rules" || page=="screens")refreshAutomationStatus();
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
  static std::optional<int> wholeNumber(std::string_view text,int low,int high) {
    int value=0;
    const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
    if(error!=std::errc{} || end!=text.data()+text.size() || value<low || value>high)return {};
    return value;
  }
  static std::optional<int> wholePercent(std::string_view text) {
    if(text.ends_with('%'))text.remove_suffix(1);
    return wholeNumber(text,0,100);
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
      const auto value=wholePercent(automationDraft);
      if(!value)status="Enter a whole percentage from 0 to 100.";
      else if(savePlaybackSetting("pause_below_percent",*value))automationEdit.clear();
      invalidate();
      return;
    }
    if(automationEdit=="@opacity" || automationEdit=="@frosting"){
      const auto value=wholePercent(automationDraft);
      if(!value)appearanceStatus="Enter a whole percentage from 0 to 100.";
      else{(automationEdit=="@opacity"?appearance.opacity:appearance.frosting)=*value;automationEdit.clear();previewAppearance();}
      invalidate();
      return;
    }
    try {
      if(automationEdit=="@location") {
        if(automationDraft.empty() && !scheduleSettings.contains("location")){automationEdit.clear();invalidate();return;}
        const auto comma=automationDraft.find(',');if(comma==std::string::npos)throw std::runtime_error("Enter latitude, longitude in decimal degrees");
        auto number=[](std::string value){const auto end=value.find_last_not_of(" \t");if(end!=std::string::npos)value.erase(end+1);std::size_t used=0;const auto result=std::stod(value,&used);if(used!=value.size())throw std::runtime_error("Use decimal coordinates");return result;};
        auto next=scheduleSettings;next["location"]={{"latitude",number(automationDraft.substr(0,comma))},{"longitude",number(automationDraft.substr(comma+1))}};
        saveSchedules(next);scheduleSettings=next;automationEdit.clear();status="Location saved for solar times and weather rules.";invalidate();return;
      }
      commitRuleField();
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
    if((event.modifiers&KeyMod::Ctrl) && (event.sym==XKB_KEY_s || event.sym==XKB_KEY_S) && editingAppSettings()){saveAppAppearance();return;}
    if(event.sym==XKB_KEY_Escape)automationEdit.clear();
    else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_KP_Enter)commitAutomationField();
    else if(event.sym==XKB_KEY_Tab || event.sym==XKB_KEY_ISO_Left_Tab){
      if(automationPage=="rule")nextRuleField(event.sym==XKB_KEY_ISO_Left_Tab || (event.modifiers&KeyMod::Shift));else commitAutomationField();
    }
    else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)automationDraft.clear();else if(!automationDraft.empty()){auto n=automationDraft.size()-1;while(n && (static_cast<unsigned char>(automationDraft[n])&0xc0)==0x80)--n;automationDraft.erase(n);}replaceInput=false;}
    else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Ctrl|KeyMod::Alt|KeyMod::Super))){if(replaceInput){automationDraft.clear();replaceInput=false;}char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && automationDraft.size()<4096)automationDraft.append(encoded,n-1);}
    invalidate();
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
      onOffPair(right,y,on,[this,key](bool on){savePlaybackSetting(key,on);});
      y+=52;
    }
    surface(*root,left,322,area,94,rgbHex(appColours.palette.container),12);
    text(*root,x,333,"Pause below battery level",14,ink,area-32);
    const int saved=automationPlayback.value("pause_below_percent",0);
    const bool editing=automationEdit=="@battery";
    const float value=batteryDrag.value_or(editing?wholePercent(automationDraft).value_or(saved):saved);
    slider(x,354,area-110,value,0,100,0,[this](float percent){
      automationEdit.clear();
      batteryDrag=percent;
    });
    fieldButton(right-68,352,68,editing?automationDraft+"│":std::to_string(std::lround(value))+"%",
           [this,saved,editing]{
             if(editing)return;
             automationEdit="@battery";automationDraft=std::to_string(saved);replaceInput=true;invalidate();
           },editing,32);
    text(*root,x,392,editing?"Enter to save · 0 disables the limit":"0 disables the limit",11,muted,area-32);
    endScroll();
  }
  void renderAutomation(float left,float area,float h) {
    if(automationPage=="screens"){renderScreenSchedules(left,area,h);return;}
    if(automationPage=="backgrounds"){renderBackgroundSettings(left,area,h);return;}
    if(automationPage=="greeter-command"){renderGreeterCommand(left,area,h);return;}
    if(automationPage=="displays") {
      displayTabs(left,area);
      button(left+area-84,80,84,"Refresh",[this]{displayCommand(Json::object());});
      auto outputs=automationStatus.value("outputs",Json::array_t{});
      std::ranges::sort(outputs,[](const auto& a,const auto& b){return a.at("name")<b.at("name");});
      constexpr float stride=236;
      beginScroll(130,h-70,142+outputs.size()*stride);
      const float previewWidth=std::min(360.F,area*.43F);
      const float previewX=left+area-previewWidth-14,bodyX=left+14,bodyWidth=previewX-bodyX-16;
      const auto ids=targetBuckets();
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
      renderRules(left,area,h);return;
    }else {
      renderRuleEditor(left,area,h);return;
    }
    text(*root,left,h-44,status,12,muted,area);
  }
