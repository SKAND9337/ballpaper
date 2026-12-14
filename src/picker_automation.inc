  std::string automationPage,automationEdit,automationDraft,conditionKind;
  Json automationStatus=Json::object(),automationHistory=Json::object(),scheduleSettings=defaultSchedules(),ruleDraft;
  Json automationPlayback=defaultPlaybackPolicy();
  int ruleIndex=-1;
  void openSchedule(){
    automationPage.clear();automationEdit.clear();openBuckets();schedulePage=true;invalidate();
  }
  void displayTabs(float left,bool current){
    button(left,80,140,"Now showing",[this]{if(!currentWallpapersPage)openCurrentWallpapers();},current);
    button(left+150,80,140,"Display controls",[this]{if(automationPage!="displays")openAutomation("displays");},!current);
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
    work([this,command]{
      ensureDaemon(alive);
      if(!command.empty()){const auto result=request(command);if(!result.value("ok",false))throw std::runtime_error(result.value("error","Display command failed"));}
      const auto state=request({{"command","status"}}),history=request({{"command","history"}});
      DeferredCall::callLater([this,state,history]{if(!alive)return;automationStatus=state;automationHistory=history.value("history",Json::object());invalidate();});
      return std::string("Display controls updated. Refresh after a wallpaper finishes loading.");
    });
  }
  void editRule(int index) {
    ruleIndex=index;automationPage="rule";automationEdit.clear();status="Edit conditions, then Save rule to activate it.";
    ruleDraft=index>=0?scheduleSettings["rules"][index]:Json{{"id","rule-"+std::to_string(std::time(nullptr))},{"enabled",true},{"bucket",bucketConfig.at("active_bucket")},{"interval_seconds",1800},{"outputs",Json::array()},{"when",{{"all",Json::array({Json{{"time",{"09:00","17:00"}}}})}}}};
    if(!ruleDraft.contains("outputs"))ruleDraft["outputs"]=Json::array();
    if(!ruleDraft.contains("interval_seconds"))ruleDraft["interval_seconds"]=ruleDraft.contains("bucket")?bucketConfig["buckets"].value(ruleDraft["bucket"].get<std::string>(),Json::object()).value("interval_seconds",0):0;
    pageScroll=0;invalidate();
  }
  void commitAutomationField() {
    if(automationEdit.empty())return;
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
  void renderAutomation(float left,float area,float h) {
    if(automationPage=="displays") {
      displayTabs(left,false);
      button(left+300,80,area-300,"Refresh",[this]{displayCommand(Json::object());});
      const auto outputs=automationStatus.value("outputs",Json::array());
      beginScroll(130,h-70,470+outputs.size()*320);
      float y=142;for(const auto& row:outputs) {
        const auto name=row.at("name").get<std::string>();const bool locked=row.value("locked",false);
        const auto current=row.value("current",Json());
        text(*root,left,y,name+" · "+std::to_string(row.value("width",0))+" × "+std::to_string(row.value("height",0)),18,ink,area);
        text(*root,left,y+32,current.is_object()?current.value("path",""):"No wallpaper",11,muted,area);
        const float third=(area-16)/3;
        button(left,y+60,third,locked?"Allow rotation":"Lock rotation",[this,name,locked]{displayCommand({{"command",locked?"unlock":"lock"},{"output",name}});},locked);
        button(left+third+8,y+60,third,"Previous wallpaper",[this,name]{displayCommand({{"command","history"},{"action","previous"},{"output",name}});});
        button(left+2*(third+8),y+60,third,"Next in history",[this,name]{displayCommand({{"command","history"},{"action","next"},{"output",name}});});
        const auto ids=bucketIds();std::vector<std::string> names{"Use active bucket"};for(const auto& id:ids)names.push_back(bucketConfig["buckets"][id]["name"]);
        const auto assigned=bucketConfig.value("outputs",Json::object()).value(name,"");const auto at=std::ranges::find(ids,assigned);
        dropdownButton(left,y+108,area,names,at==ids.end()?0:1+at-ids.begin(),[this,name,ids](int i){try{bucketConfig=changeBuckets(i?Json{{"action","assign-output"},{"bucket",ids[i-1]},{"output",name}}:Json{{"action","unassign-output"},{"output",name}});status="Display bucket saved.";}catch(const std::exception& e){status=e.what();}invalidate();});
        text(*root,left,y+154,locked?"Automatic changes are locked. Manual choices still work.":"Automatic changes are allowed.",12,muted,area);
        if(current.is_object() && isVideo(current.value("path",""))) {
          button(left,y+184,110,current.value("paused",false)?"Resume":"Pause",[this,name,current]{displayCommand({{"command","playback"},{"output",name},{"property","pause"},{"value",!current.value("paused",false)}});});
          button(left+120,y+184,110,current.value("muted",true)?"Unmute":"Mute",[this,name,current]{displayCommand({{"command","playback"},{"output",name},{"property","mute"},{"value",!current.value("muted",true)}});});
          slider(left+245,y+202,area-245,current.value("volume",50),0,100,1,[this,name](float value){displayCommand({{"command","playback"},{"output",name},{"property","volume"},{"value",static_cast<int>(value)}});});
        }
        if(current.is_object() && isCachedWallhaven(current.value("path",""))) {
          Item item;item.path=current.at("path");item.name=fs::path(item.path).stem().string();
          const auto bucket=current.value("bucket",row.value("bucket",bucketConfig.at("active_bucket").get<std::string>()));
          button(left,y+184,(area-8)/2,"Download current wallpaper",[this,item,bucket]{keepWallhaven(item,false,bucket);});
          button(left+(area+8)/2,y+184,(area-8)/2,"Favourite & keep",[this,item,bucket]{keepWallhaven(item,true,bucket);});
        }
        const auto history=automationHistory.value(name,Json::object());
        const auto historyCount=history.value("entries",Json::array()).size();
        const auto rule=row.value("schedule_rule",std::string{});
        text(*root,left,y+236,std::to_string(historyCount)+(historyCount==1?" wallpaper in history":" wallpapers in history")+
             (rule.empty()?"":" · Rule: "+rule),12,muted,area);
        text(*root,left,y+266,row.value("error",""),12,accent,area);y+=320;
      }
      text(*root,left,y,"Video playback policy",18,ink,area);y+=36;
      const std::vector<std::pair<std::string,std::string>> switches{{"deduplicate_audio","One audio source for duplicate videos"},{"pause_on_battery","Pause videos on battery"},{"mute_on_battery","Mute videos on battery"}};
      for(const auto& [key,label]:switches){const bool on=automationPlayback.value(key,false);
        button(left,y,area,label+(on?": On":": Off"),[this,key]{try{auto next=automationPlayback;next[key]=!next.value(key,false);savePlaybackPolicy(next);automationPlayback=next;status="Playback policy saved.";}catch(const std::exception& e){status=e.what();}invalidate();},on);y+=48;}
      text(*root,left,y,"Pause below battery level (0 = off): "+std::to_string(automationPlayback.value("pause_below_percent",0))+"%",13,ink,area);
      slider(left,y+36,area,automationPlayback.value("pause_below_percent",0),0,100,1,[this](float value){try{auto next=automationPlayback;next["pause_below_percent"]=static_cast<int>(value);savePlaybackPolicy(next);automationPlayback=next;}catch(const std::exception& e){status=e.what();}});
      endScroll();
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
