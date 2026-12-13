  bool libraryTools=false;
  Json libraryFilters=Json::object();
  std::optional<Item> libraryItem;
  std::string libraryEdit,libraryDraft;
  void openLibraryTools(std::optional<Item> item={}) {
    libraryItem=item?item:filtered.empty()?std::optional<Item>{}:items[filtered[selected]];
    libraryTools=true;editingSearch=editingPath=false;libraryEdit.clear();pageScroll=0;invalidate();
    if(libraryItem) {
      const auto path=libraryItem->path;
      launch([this,path]{
        Json facts;std::string error;
        try{facts=mediaFacts(path,false,&alive);}catch(const std::exception& e){error=e.what();}
        if(!alive)return;
        DeferredCall::callLater([this,path,facts,error]{if(!alive || !libraryItem || libraryItem->path!=path)return;if(facts.is_object())libraryItem->metadata.update(facts);if(!error.empty())status=error;invalidate();});
      });
    }
  }
  void saveLibraryFilters() {
    try{validateLibraryFilter(libraryFilters);writeSettings(settingsPath("library-view.toml"),libraryFilters);rescan();}
    catch(const std::exception& e){status=e.what();}invalidate();
  }
  void annotateSelected(const std::string& field) {
    if(filtered.empty())return;
    try {
      auto& item=items[filtered[selected]];
      if(field=="favorite" && isCachedWallhaven(item.path)){keepWallhaven(item,true);return;}
      const auto entry=libraryAnnotation(loadLibraryAnnotations(),item.path);
      const auto result=editLibraryAnnotation(item.path,{{field,!entry.value(field,false)}});
      item.metadata.update(result);status=field=="favorite"?"Favourite saved.":"Wallpaper hidden. Use Show hidden in Filters to restore it.";
      if(field=="hidden" || libraryFilters.value("favorites",false))rescan();else invalidate();
    }catch(const std::exception& e){status=e.what();invalidate();}
  }
  std::string libraryField(const std::string& field) {
    if(field=="item_tags" || field=="tags") {
      const auto tags=field=="item_tags"?(libraryItem?libraryItem->metadata:Json::object()):libraryFilters;
      std::string result;for(const auto& tag:tags.value("tags",Json::array())){if(!result.empty())result+=", ";result+=tag.get<std::string>();}return result;
    }
    if(field=="notes")return libraryItem?libraryItem->metadata.value("notes",""):"";
    if(!libraryFilters.contains(field))return {};
    return libraryFilters[field].is_string()?libraryFilters[field].get<std::string>():libraryFilters[field].dump();
  }
  void commitLibraryField() {
    if(libraryEdit.empty())return;
    try {
      const auto field=libraryEdit;Json value=libraryDraft;
      if(field=="tags" || field=="item_tags") {
        value=Json::array();std::istringstream stream(libraryDraft);std::string tag;
        while(std::getline(stream,tag,',')){const auto first=tag.find_first_not_of(" \t"),last=tag.find_last_not_of(" \t");if(first!=std::string::npos)value.push_back(tag.substr(first,last-first+1));}
      }else if(field.starts_with("min_") || field.starts_with("max_")) {
        if(!libraryDraft.empty()){std::size_t used=0;const auto number=std::stoll(libraryDraft,&used);if(used!=libraryDraft.size() || number<0)throw std::runtime_error("Enter a positive whole number, or leave blank.");value=number;}
      }
      if(field=="item_tags" || field=="notes") {
        if(libraryItem)libraryItem->metadata.update(editLibraryAnnotation(libraryItem->path,{{field=="item_tags"?"tags":"notes",value}}));
        rescan();
      }else {
        auto next=libraryFilters;if(libraryDraft.empty())next.erase(field);else next[field]=value;
        validateLibraryFilter(next);libraryFilters=next;saveLibraryFilters();
      }
      libraryEdit.clear();libraryDraft.clear();status="Saved.";
    }catch(const std::exception& e){status=e.what();}invalidate();
  }
  void libraryKeyboard(const KeyboardEvent& event) {
    if(libraryEdit.empty()) {
      if(event.sym==XKB_KEY_Escape){libraryTools=false;invalidate();}
      else if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Down)scrollBy(180);
      else if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Up)scrollBy(-180);
      return;
    }
    if((event.modifiers&KeyMod::Ctrl) && event.sym==XKB_KEY_v){paste();return;}
    if((event.modifiers&KeyMod::Ctrl) && event.sym==XKB_KEY_a){replaceInput=true;return;}
    if(event.sym==XKB_KEY_Escape){libraryEdit.clear();libraryDraft.clear();}
    else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_Tab)commitLibraryField();
    else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)libraryDraft.clear();else if(!libraryDraft.empty()){auto n=libraryDraft.size()-1;while(n && (static_cast<unsigned char>(libraryDraft[n])&0xc0)==0x80)--n;libraryDraft.erase(n);}replaceInput=false;}
    else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Ctrl|KeyMod::Alt|KeyMod::Super))) {
      if(replaceInput){libraryDraft.clear();replaceInput=false;}char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && libraryDraft.size()<4096)libraryDraft.append(encoded,n-1);
    }
    invalidate();
  }
  void renderLibraryTools(float left,float area,float h) {
    button(left,80,130,"Back to library",[this]{commitLibraryField();if(libraryEdit.empty())libraryTools=false;invalidate();});
    button(left+140,80,110,"Reset filters",[this]{libraryEdit.clear();libraryFilters=Json::object();saveLibraryFilters();});
    button(left+260,80,area-260,"Displays / history",[this]{openAutomation("displays");});
    beginScroll(128,h-100,1100);
    const float half=(area-12)/2;
    auto choice=[&](float x,float y,const std::string& field,const std::vector<std::string>& values,const std::vector<std::string>& labels){
      const auto at=std::ranges::find(values,libraryFilters.value(field,values.front()));
      dropdownButton(x,y,half,labels,at==values.end()?0:at-values.begin(),[this,field,values](int i){libraryFilters[field]=values[i];saveLibraryFilters();});
    };
    choice(left,140,"type",{"all","image","video"},{"All media","Images","Videos"});
    choice(left+half+12,140,"orientation",{"all","landscape","portrait","square","ultrawide"},{"All shapes","Landscape","Portrait","Square","Ultrawide"});
    choice(left,188,"sort",{"manual","name","name-desc","newest","oldest","largest","smallest"},{"Bucket order","Name A–Z","Name Z–A","Newest","Oldest","Largest file","Smallest file"});
    button(left+half+12,188,half,libraryFilters.value("favorites",false)?"Favourites only ✓":"Favourites only",[this]{libraryFilters["favorites"]=!libraryFilters.value("favorites",false);saveLibraryFilters();},libraryFilters.value("favorites",false));
    button(left,236,half,libraryFilters.value("show_hidden",false)?"Show hidden ✓":"Show hidden",[this]{libraryFilters["show_hidden"]=!libraryFilters.value("show_hidden",false);saveLibraryFilters();});
    button(left+half+12,236,half,libraryFilters.value("tags_any",false)?"Match any tag":"Match all tags",[this]{libraryFilters["tags_any"]=!libraryFilters.value("tags_any",false);saveLibraryFilters();});
    auto input=[&](float x,float y,float width,const std::string& field,const std::string& label){
      text(*root,x,y,label,12,muted,width);button(x,y+22,width,(libraryEdit==field?libraryDraft+"│":libraryField(field)),[this,field]{commitLibraryField();if(!libraryEdit.empty())return;libraryEdit=field;libraryDraft=libraryField(field);replaceInput=true;invalidate();},libraryEdit==field);
    };
    input(left,292,area,"tags","Tags, separated by commas");
    input(left,362,area,"folder","Within folder (including subfolders)");
    input(left,432,half,"min_width","Minimum width");input(left+half+12,432,half,"min_height","Minimum height");
    input(left,502,half,"max_width","Maximum width");input(left+half+12,502,half,"max_height","Maximum height");
    input(left,572,half,"colour","Average colour (#RRGGBB)");
    button(left+half+12,594,half,"Use for this bucket",[this]{
      auto f=libraryFilters;if(!query.empty())f["q"]=query;
      try{bucketConfig=changeBuckets({{"action","filter"},{"bucket",bucketConfig.at("active_bucket")},{"filter",f}});status="Bucket filter saved; schedules use it too.";}catch(const std::exception& e){status=e.what();}invalidate();
    });
    if(libraryItem) {
      text(*root,left,660,libraryItem->name,18,ink,area);
      const auto& m=libraryItem->metadata;
      text(*root,left,692,std::to_string(m.value("width",0))+" × "+std::to_string(m.value("height",0))+" · "+std::to_string(m.value("bytes",0ULL)/1024)+" KiB",12,muted,area);
      text(*root,left,718,libraryItem->path,11,muted,area);
      for(int i=0;i<2;++i) {
        const std::string field=i?"hidden":"favorite";
        button(left+i*(half+12),750,half,(i?"Hidden":"Favourite")+std::string(m.value(field,false)?" ✓":""),[this,field]{if(field=="favorite" && isCachedWallhaven(libraryItem->path)){keepWallhaven(*libraryItem,true);return;}try{libraryItem->metadata.update(editLibraryAnnotation(libraryItem->path,{{field,!libraryItem->metadata.value(field,false)}}));rescan();}catch(const std::exception& e){status=e.what();}invalidate();},m.value(field,false));
      }
      input(left,808,area,"item_tags","Wallpaper tags");input(left,884,area,"notes","Wallpaper notes");
      text(*root,left,966,"F toggles favourite. H hides the selected wallpaper. Files stay on disk.",12,muted,area);
    }
    endScroll();text(*root,left,h-78,status,12,muted,area);
    button(left,h-50,120,libraryEdit.empty()?"Done":"Save field",[this]{if(libraryEdit.empty())libraryTools=false;else commitLibraryField();invalidate();});
  }
