  // Rules tab and guided rule editor. Each condition keeps the saved schedule format;
  // automationEdit names the open field, as a JSON pointer into ruleDraft or an @ key.
  struct ConditionKind { const char *key, *label, *icon; };
  static constexpr std::array<ConditionKind,9> conditionKinds{{
    {"time","Time","clock"},{"weekdays","Days","calendar-week"},{"weather","Weather","cloud-rain"},
    {"power","Power source","plug"},{"battery","Battery level","battery"},
    {"output","Connected display","device-desktop"},{"output_count","Display count","device-desktop"},
    {"date","Dates","calendar"},{"year","Years","calendar"}
  }};
  struct RuleField { std::string id; float y; };
  std::vector<RuleField> ruleFields; // Tab order, rebuilt with the page.

  std::vector<std::string> connectedOutputs() const {
    std::vector<std::string> names;
    for(const auto& display:runtime.connection.outputs())if(!display.connectorName.empty())names.push_back(display.connectorName);
    std::ranges::sort(names);
    return names;
  }
  Json defaultCondition(const std::string& kind) const {
    const auto outputs=connectedOutputs();
    const int year=std::chrono::year_month_day{std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())}.year().operator int();
    Json value;
    if(kind=="time")value=Json::array({"09:00","17:00"});
    else if(kind=="weekdays")value=Json::array({1,2,3,4,5});
    else if(kind=="weather")value=Json::array({"rainy"});
    else if(kind=="power")value="battery";
    else if(kind=="battery")value=Json::array({0,30});
    else if(kind=="output")value=outputs.empty()?"DP-1":outputs.front();
    else if(kind=="output_count")value=Json::array({2,2});
    else if(kind=="date")value=Json::array({"01-01","12-31"});
    else value=Json::array({year,year});
    return Json::object({{kind,value}});
  }
  // Double negatives cancel out, so one "is not" choice can show every saved rule.
  static Json simplifyCondition(const Json& node) {
    const auto key=node.begin().key();const auto& value=node.begin().value();
    if(key=="not"){
      auto child=simplifyCondition(value);
      return child.begin().key()=="not"?Json(child["not"]):Json::object({{"not",child}});
    }
    if(key!="all" && key!="any")return node;
    Json children=Json::array();
    for(const auto& child:value)children.push_back(simplifyCondition(child));
    return Json::object({{key,children}});
  }
  static bool ruleNeedsLocation(const Json& node) {
    const auto key=node.begin().key();const auto& value=node.begin().value();
    if(key=="not")return ruleNeedsLocation(value);
    if(key=="all" || key=="any")return std::ranges::any_of(value,[](const auto& child){return ruleNeedsLocation(child);});
    return key=="weather" || (key=="time" && std::ranges::any_of(value,[](const auto& at){return at.template get<std::string>().starts_with("sun");}));
  }
  bool ruleFromScreens=false;
  static std::string screenName(const std::string& target) {
    return target=="greeter"?"Login screen":target=="lockscreen"?"Lock screen":"Desktop";
  }
  void setRuleTarget(Json& rule,const std::string& target) {
    rule["target"]=target;rule["outputs"]=Json::array();rule.erase("cadence");
    rule["interval_seconds"]=0;
    if(rule.contains("bucket")) {
      const auto ids=targetBuckets(target);
      if(target=="desktop")rule["bucket"]=bucketConfig.at("active_bucket");
      else {
        rule["bucket"]=ids.empty()?"":ids.front();
        rule["cadence"]=target=="greeter"?"session":"unlock";
      }
    }
  }
  void editRule(int index,const std::string& target="desktop") {
    ruleFromScreens=automationPage=="screens";
    ruleIndex=index;automationPage="rule";automationEdit.clear();status="Choose when the rule applies and what it shows.";
    if(index>=0)ruleDraft=scheduleSettings["rules"][index];
    else {
      std::set<std::string> names;
      for(const auto& rule:scheduleSettings["rules"])names.insert(rule.at("id"));
      const auto base=target=="desktop"?std::string("New rule"):screenName(target);
      std::string name=base;
      for(int n=2;names.contains(name);++n)name=base+" "+std::to_string(n);
      ruleDraft=Json{{"id",name},{"enabled",true},{"bucket",bucketConfig.at("active_bucket")},{"interval_seconds",1800},
        {"outputs",Json::array()},{"when",Json::object({{"all",Json::array({defaultCondition("time")})}})}};
      if(target!="desktop"){
        setRuleTarget(ruleDraft,target);
        ruleDraft["when"]["all"]=Json::array();
      }
    }
    if(!ruleDraft.contains("outputs"))ruleDraft["outputs"]=Json::array();
    if(!ruleDraft.contains("interval_seconds"))
      ruleDraft["interval_seconds"]=ruleDraft.value("target","desktop")=="desktop" && ruleDraft.contains("bucket")?
        bucketConfig["buckets"].value(ruleDraft["bucket"].get<std::string>(),Json::object()).value("interval_seconds",0):0;
    auto when=simplifyCondition(ruleDraft["when"]);
    if(const auto key=when.begin().key();key!="all" && key!="any")when=Json::object({{"all",Json::array({when})}});
    ruleDraft["when"]=std::move(when);savedRuleDraft=ruleDraft;
    pageScroll=0;invalidate();
  }
  static int ruleNumber(std::string_view text,int low,int high,const std::string& message) {
    if(text.starts_with('+'))text.remove_prefix(1);
    const auto number=wholeNumber(text,low,high);
    if(!number)throw std::runtime_error(message);
    return *number;
  }
  static std::string solarBase(const Json& value) {
    if(value.is_string())for(const std::string name:{"sunrise","sunset"})if(value.get_ref<const std::string&>().starts_with(name))return name;
    return {};
  }
  static std::string solarFieldBase(std::string_view id,const Json& value) {
    if(id.starts_with("/when/") && (id.ends_with("/time/0") || id.ends_with("/time/1")))return solarBase(value);
    return {};
  }
  std::string ruleFieldValue(const std::string& id) const {
    if(id=="@location"){
      const auto location=scheduleSettings.value("location",Json::object());
      return location.empty()?"":location["latitude"].dump()+", "+location["longitude"].dump();
    }
    const long long seconds=ruleDraft.value("interval_seconds",0LL);
    if(id=="@hours")return std::to_string(seconds/3600);
    if(id=="@minutes")return std::to_string(seconds/60%60);
    if(id=="@seconds")return std::to_string(seconds%60);
    const auto& value=ruleDraft.at(Json::json_pointer(id));
    if(const auto base=solarFieldBase(id,value);!base.empty()){
      const auto offset=value.get<std::string>().substr(base.size());
      return offset.empty()?"0":offset;
    }
    return value.is_string()?value.get<std::string>():value.dump();
  }
  void beginRuleField(const std::string& id) {
    if(automationEdit==id)return;
    commitAutomationField();
    if(!automationEdit.empty())return;
    automationEdit=id;automationDraft=ruleFieldValue(id);replaceInput=true;invalidate();
  }
  void nextRuleField(bool back) {
    const auto id=automationEdit;
    commitAutomationField();
    if(!automationEdit.empty() || ruleFields.size()<2)return;
    const auto at=std::ranges::find(ruleFields,id,&RuleField::id);
    if(at==ruleFields.end())return;
    const auto next=ruleFields[(at-ruleFields.begin()+(back?ruleFields.size()-1:1))%ruleFields.size()];
    if(next.y){
      if(next.y<scrollTop+pageScroll+8)pageScroll=std::max(0.F,next.y-scrollTop-60);
      else if(next.y+46>scrollBottom+pageScroll)pageScroll=next.y+60-scrollBottom;
    }
    beginRuleField(next.id);
  }
  static void validateRule(const Json& rule) {
    auto check=defaultSchedules();check["rules"].push_back(rule);
    // Allow editing the other fields before picking a source. Save requires a real source.
    if(rule.value("bucket","-").empty())check["rules"][0]["bucket"]="pending";
    if(rule.value("path","-").empty())check["rules"][0]["path"]="/pending";
    validateSchedules(check);
  }
  Json ruleWithField(const std::string& id,const std::string& draft) const {
    auto next=ruleDraft;
    if(id=="@hours" || id=="@minutes" || id=="@seconds"){
      const long long seconds=next.value("interval_seconds",0LL),unit=id=="@hours"?3600:id=="@minutes"?60:1;
      const auto value=ruleNumber(draft.empty()?"0":draft,0,id=="@hours"?8760:59,
        "Use whole hours (0–8760), minutes (0–59), and seconds (0–59).");
      const auto old=id=="@hours"?seconds/3600:seconds/unit%60;
      next["interval_seconds"]=seconds+(value-old)*unit;
      return next;
    }
    const Json::json_pointer pointer(id);
    auto& value=next[pointer];
    if(const auto base=solarFieldBase(id,value);!base.empty()){
      const auto offset=ruleNumber(draft,-720,720,"Use minutes before (-) or after "+base+", up to 720.");
      value=base+(offset?(offset>0?"+":"")+std::to_string(offset):"");
      return next;
    }
    if(value.is_number())value=ruleNumber(draft,0,9999,"Use a whole number.");
    else value=draft;
    // Keep ranges valid while their two ends are edited one at a time.
    const auto& range=next[pointer.parent_pointer()];
    if(range.is_array() && range.size()==2){
      const bool date=pointer.parent_pointer().back()=="date";
      auto& other=next[pointer.parent_pointer()][pointer.back()=="0"?1:0];
      if(date){
        auto text=other.get<std::string>();
        if(draft.size()!=5 && draft.size()!=10)throw std::runtime_error("Use MM-DD for every year, or YYYY-MM-DD.");
        if(draft.size()>text.size())text=draft.substr(0,5)+text;
        else if(draft.size()<text.size())text=text.substr(5);
        other=text;
      }
      if((date && draft.size()==10) || value.is_number())if(range[0]>range[1])other=Json(value);
    }
    return next;
  }
  void commitRuleField() {
    auto next=ruleWithField(automationEdit,automationDraft);
    validateRule(next);
    ruleDraft=std::move(next);automationEdit.clear();status="Unsaved rule. Choose Save rule to activate it.";
  }
  void changeRule(const std::function<void(Json&)>& change) {
    commitAutomationField();
    if(!automationEdit.empty())return;
    try{
      auto next=ruleDraft;change(next);validateRule(next);
      ruleDraft=std::move(next);status="Unsaved rule. Choose Save rule to activate it.";
    }catch(const std::exception& e){status=e.what();}
    invalidate();
  }
  void saveRule(std::function<void()> after={},bool confirmed=false) {
    commitAutomationField();
    if(!automationEdit.empty())return;
    try{
      const auto target=ruleDraft.value("target","desktop");
      if(target!="desktop" && ruleDraft.contains("bucket")) {
        const auto id=ruleDraft.value("bucket","");
        if(id.empty() || loadBuckets().at("buckets").value(id,Json::object()).value("reserved_for","")!=target)
          throw std::runtime_error("Reserve a bucket for this screen or choose a wallpaper file.");
      }
      if(target!="desktop" && ruleDraft.contains("path") && !fs::is_regular_file(ruleDraft.value("path","")))
        throw std::runtime_error("Choose an existing wallpaper file.");
      if(target=="greeter" && !confirmed) {
        openDialog({"Save a public login rule?","All users may see images from this file or bucket.",{
          {"Cancel",92,ButtonTone::Normal,{}},{"Save rule",114,ButtonTone::Primary,[this,after]{saveRule(after,true);}}},{}});
        return;
      }
      auto next=scheduleSettings;auto& rules=next["rules"];
      for(std::size_t i=0;i<rules.size();++i)if(static_cast<int>(i)!=ruleIndex && rules[i].at("id")==ruleDraft.at("id"))
        throw std::runtime_error("Another rule is already called “"+ruleDraft.at("id").get<std::string>()+"”.");
      if(ruleIndex<0)rules.push_back(ruleDraft);else rules[ruleIndex]=ruleDraft;
      saveSchedules(next);scheduleSettings=std::move(next);
      automationPage=ruleFromScreens && target!="desktop"?"screens":"rules";
      if(target!="desktop")backgroundTargetChoice=target=="greeter";
      startAutomation();status=target=="desktop"?"Rule saved.":"Rule saved. Manage automatic updates in Lock & Login.";
      if(after)after();
    }catch(const std::exception& e){status=e.what();}
    invalidate();
  }
  void changeSchedules(const std::function<void(Json&)>& change,const std::string& message) {
    try{auto next=scheduleSettings;change(next);saveSchedules(next);scheduleSettings=std::move(next);status=message;}
    catch(const std::exception& e){status=e.what();}
    invalidate();
  }
  void ruleField(float x,float y,float width,const std::string& id,const std::string& placeholder={},const std::string& unit={},bool fixed=false) {
    ruleFields.push_back({id,fixed?0:y});
    const bool editing=automationEdit==id;
    const auto value=editing?automationDraft:ruleFieldValue(id);
    textField(x,y,width,value.empty() || editing?value:value+unit,placeholder,editing,[this,id]{beginRuleField(id);});
  }
  std::string ruleResult(const Json& rule) const {
    std::string target;
    if(rule.contains("path"))target=fs::path(rule["path"].get<std::string>()).filename().string();
    else {
      const auto id=rule.at("bucket").get<std::string>();
      target=bucketConfig["buckets"].value(id,Json::object()).value("name",id);
      if(id.empty())target="Choose a reserved bucket";
      if(rule.contains("cadence")){
        const auto cadence=rule.value("cadence","");
        target+=cadence=="unlock"?" · after unlock":cadence=="session"?" · once per session":" · daily";
      }else if(rule.contains("interval_seconds")){
        const auto seconds=rule["interval_seconds"].get<long long>();
        target+=seconds?" · changes "+describeInterval(seconds):" · changes once, when the rule starts";
      }
    }
    if(rule.value("target","desktop")!="desktop")return screenName(rule.value("target",""))+" · "+target;
    std::string displays;
    for(const auto& name:rule.value("outputs",std::vector<std::string>{}))displays+=(displays.empty()?"":", ")+name;
    return "Shows "+target+" · "+(displays.empty()?"all displays":displays);
  }
  void renderRules(float left,float area,float h) {
    ruleFields.clear();
    automationTabs(left);
    primaryButton(left+area-108,80,108,"New rule",[this]{
      commitAutomationField();
      if(automationEdit.empty())editRule(-1);
    });
    const auto& rules=scheduleSettings["rules"];
    constexpr float stride=126;
    beginScroll(130,h-54,rules.empty()?400:302+rules.size()*stride);
    const float x=left+16,right=left+area-16,inner=area-32;
    surface(*root,left,140,area,150,rgbHex(appColours.palette.container),12);
    const bool enabled=scheduleSettings.value("enabled",true);
    text(*root,x,153,"Use rules",16,ink,inner-124,TextEllipsize::End,FontWeight::SemiBold);
    text(*root,x,178,"First match wins for each screen or display.",12,muted,inner-124);
    onOffPair(right,154,enabled,[this](bool on){
      changeSchedules([on](auto& next){next["enabled"]=on;},on?"Rules are on.":"Rules are off. Displays follow their buckets.");
      if(on)startAutomation();
    });
    const bool located=scheduleSettings.contains("location");
    text(*root,x,217,"Location",14,ink,84);
    ruleField(x+88,208,inner-88-(located?84:0),"@location","Latitude, longitude, such as 51.5, -0.12");
    if(located)button(right-76,208,76,"Clear",[this]{
      automationEdit.clear();
      changeSchedules([](auto& next){next.erase("location");},"Location cleared.");
    });
    text(*root,x+88,257,automationWeatherError.empty()?"For sunrise, sunset and weather from Open-Meteo.":automationWeatherError,
         12,automationWeatherError.empty()?muted:rgbHex(appColours.palette.error),inner-88);
    if(rules.empty()){
      text(*root,left,316,"No rules yet",16,ink,area,TextEllipsize::End,FontWeight::SemiBold);
      paragraph(left,342,"A rule shows a bucket or wallpaper while its conditions match, such as weekdays from 09:00 to 17:00.",area,13,2);
    }
    for(std::size_t i=0;i<rules.size();++i) {
      const float y=302+i*stride;
      if(y+stride<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
      const auto& rule=rules[i];
      const auto id=rule.at("id").get<std::string>();
      const bool on=rule.value("enabled",true);
      const bool active=enabled && on && (automationStatus.value("backgrounds",Json::object()).value(rule.value("target","desktop"),Json::object()).value("schedule_rule","")==id ||
        std::ranges::any_of(automationStatus.value("outputs",Json::array_t{}),
        [&](const auto& row){return row.value("schedule_rule","")==id;}));
      surface(*root,left,y,area,114,rgbHex(appColours.palette.container),12);
      const float badgeWidth=active?badge(right-124,y+17,"Active now",rgbHex(appColours.palette.tertiary))+10:0;
      text(*root,x,y+16,id,16,on?ink:muted,inner-124-badgeWidth,TextEllipsize::End,FontWeight::SemiBold);
      onOffPair(right,y+12,on,[this,i](bool on){
        changeSchedules([i,on](auto& next){next["rules"][i]["enabled"]=on;},on?"Rule is on.":"Rule is off.");
        if(on)startAutomation();
      });
      text(*root,x,y+47,describeSchedule(rule.at("when")),13,on?ink:muted,inner);
      paragraph(x,y+71,ruleResult(rule),inner-216,12,2);
      if(i)squareIconButton(right-208,y+66,"arrow-up","Move up",[this,i]{
        changeSchedules([i](auto& next){std::swap(next["rules"][i],next["rules"][i-1]);},"Rule order saved.");
      });
      if(i+1<rules.size())squareIconButton(right-162,y+66,"arrow-down","Move down",[this,i]{
        changeSchedules([i](auto& next){std::swap(next["rules"][i],next["rules"][i+1]);},"Rule order saved.");
      });
      button(right-116,y+66,70,"Edit",[this,i]{
        commitAutomationField();
        if(automationEdit.empty())editRule(i);
      },false,40);
      squareIconButton(right-40,y+66,"trash","Delete rule",[this,i,id]{
        openDialog({"Delete this rule?","“"+id+"” will be removed. This can't be undone.",{
          {"Cancel",92,ButtonTone::Normal,{}},
          {"Delete",92,ButtonTone::Danger,[this,i,id]{
            changeSchedules([i](auto& next){next["rules"].erase(i);},"Deleted “"+id+"”.");
          }}},{}});
      });
    }
    endScroll();
    text(*root,left,h-38,status,12,muted,area);
  }

  static int chipColumns(std::size_t count,float width,float minimum) {
    return std::clamp(static_cast<int>((width+6)/(minimum+6)),1,static_cast<int>(std::max<std::size_t>(count,1)));
  }
  static float chipHeight(std::size_t count,float width,float minimum) {
    const int columns=chipColumns(count,width,minimum);
    return (count+columns-1)/columns*40-4;
  }
  void chips(float x,float y,float width,float minimum,float maximum,const std::vector<std::string>& labels,
             const std::function<bool(int)>& selected,const std::function<void(int)>& choose) {
    const int columns=chipColumns(labels.size(),width,minimum);
    const float cell=std::min(maximum,(width-(columns-1)*6)/columns);
    for(std::size_t i=0;i<labels.size();++i)
      button(x+(i%columns)*(cell+6),y+(i/columns)*40,cell,labels[i],[choose,i]{choose(i);},selected(i),36);
  }
  std::vector<std::string> ruleOutputs(const Json& saved) const {
    auto names=connectedOutputs();
    for(const auto& value:saved)if(const auto name=value.get<std::string>();std::ranges::find(names,name)==names.end())names.push_back(name);
    return names;
  }
  static constexpr std::array<const char*,7> weatherKinds{"clear","cloudy","rainy","snowy","stormy","foggy","windy"};
  static constexpr float weatherChip=60,outputChip=96;
  static constexpr float inlineCondition=776; // Wide rows keep the value beside its condition.
  float conditionBodyHeight(const std::string& kind,const Json& value,float width) const {
    if(kind=="weather")return chipHeight(weatherKinds.size(),width,weatherChip);
    if(kind=="output")return chipHeight(ruleOutputs(Json::array({value})).size(),width,outputChip);
    return 38;
  }
  float conditionHeight(const Json& node,float width,bool root=false) const {
    const auto& inner=node.begin().key()=="not"?node["not"]:node;
    const auto kind=inner.begin().key();const auto& value=inner.begin().value();
    if(kind=="all" || kind=="any"){
      float height=root?48+36:60+36+12;
      for(const auto& child:value)height+=conditionHeight(child,root?width:width-24)+8;
      return height;
    }
    if(width>=inlineCondition)return 22+conditionBodyHeight(kind,value,width-346);
    return 70+conditionBodyHeight(kind,value,width-24);
  }
  void renderConditionBody(const std::string& kind,const std::string& pointer,float x,float y,float width) {
    const auto& value=ruleDraft.at(Json::json_pointer(pointer));
    auto toggle=[this,pointer](const Json& item,const std::string& message){
      changeRule([&](auto& rule){
        auto& values=rule[Json::json_pointer(pointer)];
        const auto at=std::ranges::find(values,item);
        if(at==values.end())values.push_back(item);
        else if(values.size()==1)throw std::runtime_error(message);
        else values.erase(at);
        std::sort(values.begin(),values.end());
      });
    };
    if(kind=="weekdays"){
      chips(x,y,width,36,60,{"Mon","Tue","Wed","Thu","Fri","Sat","Sun"},[&](int i){return std::ranges::find(value,Json(i+1))!=value.end();},
            [toggle](int i){toggle(i+1,"Keep at least one day.");});
      return;
    }
    if(kind=="weather"){
      std::vector<std::string> labels;
      for(const std::string name:weatherKinds){labels.push_back(name);labels.back()[0]=std::toupper(labels.back()[0]);}
      chips(x,y,width,weatherChip,90,labels,[&](int i){return std::ranges::find(value,Json(weatherKinds[i]))!=value.end();},
            [toggle](int i){toggle(weatherKinds[i],"Keep at least one kind of weather.");});
      return;
    }
    if(kind=="power" || kind=="output"){
      const bool power=kind=="power";
      const auto values=power?std::vector<std::string>{"battery","external"}:ruleOutputs(Json::array({value}));
      chips(x,y,width,outputChip,130,power?std::vector<std::string>{"On battery","Plugged in"}:values,[&](int i){return value==values[i];},
            [this,pointer,values](int i){changeRule([&](auto& rule){rule[Json::json_pointer(pointer)]=values[i];});});
      return;
    }
    const float half=(width-28)/2;
    const bool timed=kind=="time";
    const float choice=timed?std::min(108.F,half*.55F):0;
    const float field=std::min(timed?92.F:kind=="date"?124.F:84.F,half-(timed?choice+6:0));
    const float second=x+(timed?choice+6:0)+field+28;
    centeredText(second-28,y,28,38,"to",13,muted);
    for(int i=0;i<2;++i){
      const float start=i?second:x;
      const auto at=pointer+"/"+std::to_string(i);
      if(!timed){ruleField(start,y,field,at,{},kind=="battery"?"%":"");continue;}
      const auto base=solarBase(value[i]);
      dropdownButton(start,y,choice,{"At","Sunrise","Sunset"},base=="sunrise"?1:base=="sunset"?2:0,[this,at,i](int option){
        changeRule([&](auto& rule){rule[Json::json_pointer(at)]=option==1?"sunrise":option==2?"sunset":i?"17:00":"09:00";});
      });
      ruleField(start+choice+6,y,field,at,{},base.empty()?"":" min");
    }
    const float after=second+(timed?choice+6:0)+field+14;
    const std::string hint=kind=="date"?"MM-DD, or YYYY-MM-DD":timed && (!solarBase(value[0]).empty() || !solarBase(value[1]).empty())?"Minus is before":"";
    if(!hint.empty() && x+width-after>100)text(*root,after,y+12,hint,12,muted,x+width-after);
  }
  void renderCondition(const std::string& pointer,float x,float y,float width,int depth=0) {
    const auto& node=ruleDraft.at(Json::json_pointer(pointer));
    const bool root=depth==0,negated=node.begin().key()=="not";
    const auto target=negated?pointer+"/not":pointer;
    const auto& inner=negated?node["not"]:node;
    const auto kind=inner.begin().key();
    const bool group=kind=="all" || kind=="any";
    const float height=conditionHeight(node,width,root);
    float line=y,content=x;
    if(!root){
      surface(*this->root,x,y,width,height,rgbHex(depth%2?appColours.palette.surface:appColours.palette.container),9);
      line+=11;content+=12;
      squareIconButton(x+width-50,y+10,"trash",group?"Remove group":"Remove condition",[this,pointer]{
        changeRule([&](auto& rule){
          const Json::json_pointer at(pointer);
          rule[at.parent_pointer()].erase(std::stoul(at.back()));
        });
      });
    }
    auto negate=[this,pointer](int choice){
      changeRule([&](auto& rule){
        auto& node=rule[Json::json_pointer(pointer)];
        const bool current=node.begin().key()=="not";
        if(current==(choice==1))return;
        Json next=current?Json(node["not"]):Json::object({{"not",node}});
        node=std::move(next);
      });
    };
    if(group){
      text(*this->root,content,line+10,"Match",13,muted,44);
      const std::vector<std::string> labels=negated?std::vector<std::string>{"not all of these","none of these"}:std::vector<std::string>{"all of these","any of these"};
      dropdownButton(content+48,line,148,labels,kind=="any",[this,target](int i){
        changeRule([&](auto& rule){
          auto& node=rule[Json::json_pointer(target)];
          Json children=node.begin().value();
          node=Json::object({{i?"any":"all",children}});
        });
      });
      if(!root)button(content+204,line,66,"Invert",[negate,negated]{negate(!negated);},negated);
      float child=line+(root?48:49);
      const float childWidth=root?width:width-24;
      const auto& children=inner.begin().value();
      for(std::size_t i=0;i<children.size();++i){
        renderCondition(target+"/"+kind+"/"+std::to_string(i),content,child,childWidth,depth+1);
        child+=conditionHeight(children[i],childWidth)+8;
      }
      std::vector<std::string> options;
      for(const auto& option:conditionKinds)options.push_back(option.label);
      menuButton(content,child,132,"Add condition",options,[this,target,kind](int i){
        changeRule([&](auto& rule){rule[Json::json_pointer(target)][kind].push_back(defaultCondition(conditionKinds[i].key));});
      },36);
      if(depth<3)button(content+140,child,100,"Add group",[this,target,kind]{
        changeRule([&](auto& rule){
          rule[Json::json_pointer(target)][kind].push_back(
            Json::object({{kind=="all"?"any":"all",Json::array({defaultCondition("time")})}}));
        });
      },false,36);
      return;
    }
    const auto at=std::ranges::find_if(conditionKinds,[&](const auto& option){return kind==option.key;});
    icon(x+13,y+21,at->icon,18,accent);
    std::vector<std::string> labels;
    for(const auto& option:conditionKinds)labels.push_back(option.label);
    dropdownButton(x+40,line,154,labels,at-conditionKinds.begin(),[this,target,kind](int i){
      if(kind!=conditionKinds[i].key)changeRule([&](auto& rule){rule[Json::json_pointer(target)]=defaultCondition(conditionKinds[i].key);});
    });
    dropdownButton(x+200,line,78,{"is","is not"},negated,negate);
    if(width>=inlineCondition)renderConditionBody(kind,target+"/"+kind,x+288,line,width-346);
    else renderConditionBody(kind,target+"/"+kind,x+12,y+58,width-24);
  }
  void chooseRuleFile() {
    choose("Choose a wallpaper for this rule",false,false,[this](const auto& paths){
      if(automationPage=="rule")changeRule([&](auto& rule){if(rule.contains("path"))rule["path"]=paths.front().string();});
    });
  }
  void renderRuleEditor(float left,float area,float h) {
    ruleFields.clear();
    const float x=left+16,inner=area-32;
    const bool wide=area>=640,bucket=ruleDraft.contains("bucket");
    ruleField(left,80,area-250,"/id","Rule name",{},true);
    onOffPair(left+area-122,82,ruleDraft.value("enabled",true),[this](bool on){changeRule([on](auto& rule){rule["enabled"]=on;});});
    primaryButton(left+area-110,80,110,"Save rule",[this]{saveRule();});
    const auto destination=ruleDraft.value("target","desktop");
    const bool desktop=destination=="desktop";
    dropdownButton(left,126,154,{"Desktop","Lock screen","Login screen"},desktop?0:destination=="lockscreen"?1:2,[this,destination](int i){
      const std::string target=i==0?"desktop":i==1?"lockscreen":"greeter";
      if(target!=destination)changeRule([&](auto& rule){setRuleTarget(rule,target);});
    });
    text(*root,left+166,126,describeSchedule(ruleDraft["when"]),13,accent,area-166);
    text(*root,left+166,146,ruleResult(ruleDraft),12,muted,area-166);

    const bool needsLocation=!scheduleSettings.contains("location") && ruleNeedsLocation(ruleDraft["when"]);
    const float whenTop=182,whenHeight=48+conditionHeight(ruleDraft["when"],inner,true)+(needsLocation?26:0)+14;
    const float showTop=whenTop+whenHeight+12,showHeight=48+38+(wide?0:46)+(bucket?48:0)+14;
    const auto displays=ruleOutputs(ruleDraft["outputs"]);
    const float displaysTop=showTop+showHeight+12,displaysHeight=48+chipHeight(displays.size()+1,inner,outputChip)+14;
    beginScroll(172,h-54,displaysTop+displaysHeight+8);

    sectionCard(left,whenTop,area,whenHeight,"When");
    renderCondition("/when",x,whenTop+46,inner);
    if(needsLocation)text(*root,x,whenTop+whenHeight-34,"Sunrise, sunset and weather need a location. Set one on the Rules tab.",12,rgbHex(appColours.palette.error),inner);

    sectionCard(left,showTop,area,showHeight,"Show");
    float y=showTop+46;
    button(x,y,84,"Bucket",[this,bucket]{
      if(!bucket)changeRule([this](auto& rule){
        rule.erase("path");rule["bucket"]=bucketConfig.at("active_bucket");
        if(rule.value("target","desktop")!="desktop")setRuleTarget(rule,rule.value("target",""));
      });
    },bucket);
    button(x+92,y,120,desktop?"Wallpaper file":"One image",[this,bucket]{
      if(bucket)changeRule([this](auto& rule){
        rule.erase("bucket");rule.erase("cadence");
        if(rule.value("target","desktop")=="desktop")rule["path"]=filtered.empty()?directory.string():items[filtered[selected]].path;
        else {rule["path"]="";rule["interval_seconds"]=0;}
      });
    },!bucket);
    const float target=wide?x+220:x,targetWidth=wide?inner-220:inner;
    if(!wide)y+=46;
    if(bucket){
      const auto ids=targetBuckets(destination);std::vector<std::string> names;
      for(const auto& id:ids)names.push_back(bucketConfig["buckets"][id]["name"]);
      const auto at=std::ranges::find(ids,ruleDraft["bucket"].get<std::string>());
      const bool missing=at==ids.end();
      if(ids.empty())text(*root,target,y+11,"Reserve a bucket in Lock & Login first",12,muted,targetWidth);
      else dropdownButton(target,y,targetWidth,names,missing?0:at-ids.begin(),[this,ids](int i){
        changeRule([&](auto& rule){rule["bucket"]=ids[i];});
      },missing?"Missing bucket. Choose another.":"");
      y+=48;
      // The total can pass through zero while its three fields are edited one at a time.
      const bool timing=automationEdit=="@hours" || automationEdit=="@minutes" || automationEdit=="@seconds";
      const bool repeats=timing || ruleDraft.value("interval_seconds",0)>0;
      if(!desktop) {
        const auto cadence=ruleDraft.value("cadence","");
        std::vector<std::string> options{"When rule starts","Daily","Once per session","Repeat"};
        if(destination=="lockscreen")options.push_back("After unlock");
        dropdownButton(x,y,212,options,repeats?3:cadence=="unlock"?4:cadence=="daily"?1:cadence=="session"?2:0,[this](int i){
          changeRule([i](auto& rule){
            rule.erase("cadence");
            rule["interval_seconds"]=i==3?1800:0;
            if(i==1 || i==2 || i==4)rule["cadence"]=i==1?"daily":i==2?"session":"unlock";
          });
        });
      }else {
        button(x,y,84,"Repeat",[this,repeats]{if(!repeats)changeRule([](auto& rule){rule["interval_seconds"]=1800;});},repeats);
        button(x+92,y,120,"Change once",[this,repeats]{if(repeats)changeRule([](auto& rule){rule["interval_seconds"]=0;});},!repeats);
      }
      if(repeats){
        text(*root,x+226,y+11,"Every",13,muted,42);
        ruleField(x+268,y,54,"@hours",{}," h");ruleField(x+328,y,54,"@minutes",{}," m");ruleField(x+388,y,54,"@seconds",{}," s");
      }else if(desktop)text(*root,x+226,y+11,"When the rule starts",13,muted,inner-226);
    }else {
      const float libraryWidth=desktop?0:106;
      ruleField(target,y,targetWidth-92-libraryWidth,"/path","Wallpaper path");
      if(!desktop)primaryButton(target+targetWidth-190,y,98,"Library…",[this,destination]{openScreenLibrary(destination);});
      button(target+targetWidth-84,y,84,desktop?"Browse…":"File…",[this]{chooseRuleFile();});
    }

    if(!desktop) {
      sectionCard(left,displaysTop,area,displaysHeight,screenName(destination));
      paragraph(x,displaysTop+40,destination=="greeter"?"Images are public. Ballpaper prepares the next login while you are signed in.":"After unlock needs a locker that reports its state to logind. The next image is prepared in advance.",inner,12,3);
      endScroll();text(*root,left,h-38,status,12,muted,area);return;
    }
    sectionCard(left,displaysTop,area,displaysHeight,"On displays");
    std::vector<std::string> labels{"All displays"};labels.insert(labels.end(),displays.begin(),displays.end());
    const auto& outputs=ruleDraft["outputs"];
    chips(x,displaysTop+46,inner,outputChip,130,labels,[&](int i){return i?std::ranges::find(outputs,Json(labels[i]))!=outputs.end():outputs.empty();},
          [this,labels](int i){
      changeRule([&](auto& rule){
        auto& values=rule["outputs"];
        const auto at=std::ranges::find(values,Json(labels[i]));
        if(!i)values=Json::array();
        else if(at==values.end())values.push_back(labels[i]);
        else values.erase(at);
      });
    });
    endScroll();
    text(*root,left,h-38,status,12,muted,area);
  }
