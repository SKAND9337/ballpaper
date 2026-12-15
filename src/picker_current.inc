  fs::path displayFavouritePath(const CurrentWallpaper& row,const Json& config,const Json& settings,
                               const fs::path& library) {
    if(!isCachedWallhaven(row.item.path))return row.item.path;
    return wallhavenDownloadDirectory(config,row.bucket,settings,library)/
        fs::path(row.item.path).filename();
  }
  void loadDisplayAnnotations(std::vector<CurrentWallpaper>& rows,const fs::path& library) {
    const auto annotations=loadLibraryAnnotations(),config=loadBuckets(),settings=loadWallhavenSettings();
    for(auto& row:rows) {
      row.item.metadata.update(libraryAnnotation(annotations,row.item.path));
      if(!isCachedWallhaven(row.item.path))continue;
      try {
        const auto kept=displayFavouritePath(row,config,settings,library);
        row.item.metadata["favorite"]=fs::is_regular_file(kept) &&
            libraryAnnotation(annotations,kept).value("favorite",false);
      }catch(...){} // A display can still be shown when its download destination is ambiguous.
    }
  }
  bool currentWallpapersPage=false,currentWallpapersLoading=false;
  std::string greeterCommand;
  int backgroundSetupChoice=0;
  void openBackgroundSettings() {
    openAutomation("backgrounds");
  }
  void renderBackgroundSettings(float left,float area,float h) {
    displayTabs(left,area);
    text(*root,left,138,"Lock screen and login backgrounds",18,ink,area);
    beginScroll(172,h-64,900);
    paragraph(left,184,"Connect your locker or greeter once using the settings below, then enable its target. Library image menus can set each background independently.",area,13,4);
    Json state;
    try{state=backgroundTargetsStatus();}catch(const std::exception& e){status=e.what();}
    for(int i=0;i<2;++i) {
      const std::string target=i?"greeter":"lockscreen";
      const float y=278+i*132;
      const bool enabled=state.value(target,Json::object()).value("enabled",false);
      text(*root,left,y,i?"Login screen · shared by all users":"Lock screen · your account",15,ink,area);
      button(left,y+32,area,enabled?"Connected · disable":"I configured this target · enable",[this,target,enabled]{
        try{configureBackgroundTarget(target,!enabled);status=enabled?"Background target disabled.":"Background target enabled.";}
        catch(const std::exception& e){status=e.what();}invalidate();
      },enabled);
      paragraph(left,y+80,i?"Ballpaper prepares a command for you to run in a terminal.":"Changes appear when your locker next loads its background.",area,11,2);
    }
    const std::vector<std::string> names{"swaylock","hyprlock","ReGreet","SDDM","Noctalia","Noctalia Greeter"};
    const std::vector<std::string> ids{"swaylock","hyprlock","regreet","sddm","noctalia","noctalia-greeter"};
    dropdownButton(left,556,area,names,backgroundSetupChoice,[this](int at){backgroundSetupChoice=at;invalidate();});
    const bool refreshConfigured=!state.value("lockscreen",Json::object()).value("refresh_argv",Json::array()).empty();
    if(refreshConfigured)button(left,800,area,"Disconnect optional refresh command",[this]{
      try{configureBackgroundRefresh({});status="Optional refresh disconnected. File exports remain available.";}
      catch(const std::exception& e){status=e.what();}invalidate();
    });
    else if(backgroundSetupChoice==4)button(left,800,area,"Refresh Noctalia when the image changes",[this]{
      try{configureBackgroundRefresh({"noctalia","msg","config-set","lockscreen.wallpaper","{image:toml}"});status="Optional Noctalia refresh connected.";}
      catch(const std::exception& e){status=e.what();}invalidate();
    });
    try {
      std::istringstream lines(backgroundSetup(ids[backgroundSetupChoice]));std::string line;float y=614;
      while(std::getline(lines,line)){text(*root,left,y,line,12,muted,area);y+=24;}
    }catch(const std::exception& e){status=e.what();}
    if(!greeterCommand.empty())button(left,850,area,"Show prepared login command…",[this]{openAutomation("greeter-command");});
    endScroll();text(*root,left,h-38,status,11,muted,area);
  }
  void renderGreeterCommand(float left,float area,float h) {
    displayTabs(left,area);
    beginScroll(134,h-64,700);
    text(*root,left,146,"Run this in a terminal",20,ink,area);
    paragraph(left,184,"Your login image is prepared. Copy the command, review it, and paste it into a terminal. sudo may ask for your password there.",area,13,4);
    button(left,280,area,"Copy command",[this]{
      work([this,command=greeterCommand]{
        const auto result=runTool({"wl-copy","--type","text/plain","--",command},std::chrono::seconds(3),&alive);
        if(result.code)throw std::runtime_error("Could not copy the command: "+result.error.substr(0,180));
        return std::string("Command copied. Paste it into your terminal and press Enter.");
      });
    });
    paragraph(left,338,greeterCommand,area,12,12);
    paragraph(left,590,"This publishes the selected image to /var/lib/ballpaper/greeter.png for all users. The login background changes only after the command succeeds.",area,12,4);
    endScroll();text(*root,left,h-38,status,11,muted,area);
  }
  void setExternalBackground(Item item,const std::string& target) {
    work([this,item,target]{
      requireBackgroundTarget(target);
      const auto path=downloadOnlineItem(item,&alive);
      const auto result=setBackgroundImage(path,target,alive);
      if(target=="greeter")DeferredCall::callLater([this,command=result.at("command").get<std::string>()]{
        if(!alive)return;greeterCommand=command;openAutomation("greeter-command");
      });
      return target=="greeter"?std::string("Login image prepared. Run the command in a terminal to publish it.")
                             :std::string("Lock screen background saved for the next background reload.");
    });
  }
  std::uint64_t currentGeneration=0;
  std::vector<CurrentWallpaper> currentRows;
  void refreshCurrentWallpapers() {
    if(currentWallpapersLoading)return;
    currentWallpapersLoading=true;const auto generation=++currentGeneration;
    status="Reading current wallpapers…";invalidate();
    launch([this,generation,library=directory]{
      std::vector<CurrentWallpaper> rows;std::string error;
      try{
        rows=currentWallpapers(request({{"command","status"}}));
        loadDisplayAnnotations(rows,library);
      }catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,generation,rows=std::move(rows),error]() mutable {
        if(!alive || generation!=currentGeneration)return;
        currentWallpapersLoading=false;currentRows=std::move(rows);
        if(currentWallpapersPage)status=error;
        invalidate();
      });
    });
  }
  void openCurrentWallpapers() {
    if(selectionMode)toggleSelection();
    bucketsPage=layerSettings=colors=about=libraryTools=false;
    automationPage.clear();libraryEdit.clear();whEdit.clear();
    editingPath=editingSearch=libraryReveal=false;closeDropdown();
    currentWallpapersPage=true;pageScroll=0;refreshCurrentWallpapers();invalidate();
  }
  void keepCurrentWallpaper(CurrentWallpaper row) {
    const auto library=directory;
    work([this,row,library]{
      const auto path=keepWallpaper(row.item,row.bucket,false,library,&alive);
      const auto config=loadBuckets();
      DeferredCall::callLater([this,config]{if(alive){bucketConfig=config;if(!remote)rescan();invalidate();}});
      return "Saved: "+path.string();
    });
  }
  void toggleDisplayFavourite(CurrentWallpaper row) {
    const auto library=directory;
    work([this,row,library]{
      const auto target=displayFavouritePath(row,loadBuckets(),loadWallhavenSettings(),library);
      const bool favorite=!(fs::is_regular_file(target) &&
          libraryAnnotation(loadLibraryAnnotations(),target).value("favorite",false));
      if(favorite)keepWallpaper(row.item,row.bucket,true,library,&alive);
      else editLibraryAnnotation(target,{{"favorite",false}});
      const auto config=loadBuckets();
      DeferredCall::callLater([this,row,favorite,config]{
        if(!alive)return;
        bucketConfig=config;
        for(auto* rows:{&currentRows,&automationWallpapers})for(auto& shown:*rows)
          if(shown.item.path==row.item.path && (!isCachedWallhaven(shown.item.path) || shown.bucket==row.bucket))
            shown.item.metadata["favorite"]=favorite;
        if(libraryDisplay && libraryDisplay->item.path==row.item.path && libraryDisplay->bucket==row.bucket) {
          libraryDisplay->item.metadata["favorite"]=favorite;
          if(libraryItem && libraryItem->path==row.item.path)libraryItem->metadata["favorite"]=favorite;
        }
        if(!remote)rescan();
        invalidate();
      });
      return std::string(favorite?"Favourite saved.":"Favourite removed.");
    });
  }
  void displayFavouriteButton(float x,float y,const CurrentWallpaper& row) {
    const bool active=row.item.metadata.value("favorite",false);
    const auto hint=active?"Remove favourite":isCachedWallhaven(row.item.path)?"Favourite and keep":"Add to favourites";
    squareIconButton(x,y,active?"heart-filled":"heart",hint,[this,row]{toggleDisplayFavourite(row);},
                     active,ButtonTone::Secondary);
  }
  void wallpaperDetails(Item item,const std::string& bucket={}) {
    try {
      item=restoreWallhavenItem(std::move(item));
      if(item.metadata.value("provider","")=="Wallhaven")openWallhavenDetails(item,false,bucket);
      else openLibraryTools(item);
    }catch(const std::exception& e){status=e.what();invalidate();}
  }
  void wallpaperMenu(std::size_t index,float x,float y) {
    if(index>=filtered.size() || busy)return;
    selectFromPointer(index);
    Item item=items[filtered[index]];
    try{item=restoreWallhavenItem(std::move(item));}catch(const std::exception& e){status=e.what();invalidate();return;}
    const auto bucket=bucketConfig.at("active_bucket").get<std::string>();
    const bool wallhaven=item.metadata.value("provider","")=="Wallhaven";
    Json annotation;
    try{annotation=libraryAnnotation(loadLibraryAnnotations(),item.path);}
    catch(const std::exception& e){status=e.what();invalidate();return;}
    std::vector<std::string> labels{"Details"};
    if(wallhaven)labels.push_back("Download");
    if(wallhaven || fs::is_regular_file(item.path))labels.push_back(isCachedWallhaven(item.path)?"Favourite & keep":annotation.value("favorite",false)?"Remove favourite":"Favourite");
    const int portalAt=labels.size();
    const bool portalAvailable=!isVideo(item.path) && item.metadata.value("provider","")!="YouTube";
    if(portalAvailable)labels.push_back("Set via desktop portal…");
    const int backgroundsAt=labels.size();labels.push_back("Lock screen / login background…");
    dropdown=Dropdown{{x,y,280,0,{}},labels,[this,item,bucket,wallhaven,annotation,portalAt,portalAvailable,backgroundsAt,x,y](int at){
      if(at==backgroundsAt) {
        dropdown=Dropdown{{x,y,280,0,{}},{"Set lock screen background","Set login background…","Configure backgrounds…"},[this,item](int target){
          if(target==2)openBackgroundSettings();else setExternalBackground(item,target?"greeter":"lockscreen");
        }};dropdown->actions=true;invalidate();return;
      }
      if(portalAvailable && at==portalAt){
        dropdown=Dropdown{{x,y,240,0,{}},{"Desktop background","Lock screen","Both"},[this,item](int target){
          const std::string destination=target==0?"background":target==1?"lockscreen":"both";
          work([this,item,destination]{
            const auto path=downloadOnlineItem(item,&alive);
            return std::string(setPortalWallpaper(path,destination,alive)?"Wallpaper set through the desktop portal.":"Portal request cancelled.");
          });
        }};dropdown->actions=true;invalidate();return;
      }
      if(at==0){wallpaperDetails(item,bucket);return;}
      if(wallhaven && at==1){keepWallhaven(item,false,bucket);return;}
      if(isCachedWallhaven(item.path)){keepWallhaven(item,true,bucket);return;}
      try{editLibraryAnnotation(item.path,{{"favorite",!annotation.value("favorite",false)}});status="Favourite updated.";if(!remote)rescan();}
      catch(const std::exception& e){status=e.what();}invalidate();
    }};
    dropdown->actions=true;
    gallery.setHover({});invalidate();
  }
  void renderCurrentWallpapers(float left,float area,float h) {
    text(*root,left,59,"View and save the wallpaper currently shown on each display.",12,muted,area);
    displayTabs(left,area);
    button(left+area-84,80,84,currentWallpapersLoading?"Reading…":"Refresh",[this]{refreshCurrentWallpapers();});
    beginScroll(134,h-70,150+currentRows.size()*192);
    if(currentRows.empty()){
      paragraph(left,150,currentWallpapersLoading?"Reading your displays…":"No wallpapers to show. Set a wallpaper or start a schedule, then refresh.",area,15,3);
      if(!currentWallpapersLoading)button(left,220,152,"Browse wallpapers",[this]{showLibrary();},true);
    }
    for(std::size_t i=0;i<currentRows.size();++i) {
      const auto row=currentRows[i];const auto& item=row.item;const float y=144+i*192;
      if(y+180<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
      surface(*root,left,y,area,180,rgbHex(appColours.palette.container),10);
      if(!thumbnail(item.path,left+12,y+12,128,88,8,256,true))icon(left+60,y+40,isVideo(item.path)?"player-play":"photo",24,muted);
      text(*root,left+154,y+14,row.output+(row.workspace.empty()?"":" · "+row.workspace),21,ink,area-166,TextEllipsize::End,FontWeight::SemiBold);
      text(*root,left+154,y+49,item.name,16,ink,area-166);
      const auto bucket=bucketConfig.at("buckets").value(row.bucket,Json::object()).value("name",row.bucket);
      text(*root,left+154,y+76,"Bucket: "+bucket,13,muted,area-166);
      const bool wallhaven=item.metadata.value("provider","")=="Wallhaven" || isCachedWallhaven(item.path);
      const float width=area-72,cell=wallhaven?(width-8)/2:width;
      button(left+12,y+122,cell,"Additional Settings",[this,row]{openLibraryTools(row.item,row);});
      if(wallhaven)button(left+20+cell,y+122,cell,"Download",[this,row]{keepCurrentWallpaper(row);});
      displayFavouriteButton(left+area-52,y+121,row);
    }
    endScroll();text(*root,left,h-38,status,11,muted,area);
  }
