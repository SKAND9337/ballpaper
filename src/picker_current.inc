  bool currentWallpapersPage=false,currentWallpapersLoading=false;
  std::uint64_t currentGeneration=0;
  std::vector<CurrentWallpaper> currentRows;
  void refreshCurrentWallpapers() {
    if(currentWallpapersLoading)return;
    currentWallpapersLoading=true;const auto generation=++currentGeneration;
    status="Reading current wallpapers…";invalidate();
    launch([this,generation]{
      std::vector<CurrentWallpaper> rows;std::string error;
      try{
        rows=currentWallpapers(request({{"command","status"}}));
        const auto annotations=loadLibraryAnnotations(),config=loadBuckets(),settings=loadWallhavenSettings();
        for(auto& row:rows) {
          row.item.metadata.update(libraryAnnotation(annotations,row.item.path));
          if(isCachedWallhaven(row.item.path))try {
            const auto kept=wallhavenDownloadDirectory(config,row.bucket,settings,config.value("directory",defaultLibrary().string()))/fs::path(row.item.path).filename();
            if(fs::is_regular_file(kept) && libraryAnnotation(annotations,kept).value("favorite",false))row.item.metadata["favorite"]=true;
          }catch(...){} // Ambiguous save destinations do not hide displayed wallpapers.
        }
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
  void keepCurrentWallpaper(CurrentWallpaper row,bool favorite) {
    const auto library=directory;
    work([this,row,favorite,library]{
      const auto path=keepWallpaper(row.item,row.bucket,favorite,library,&alive);
      const auto config=loadBuckets();
      DeferredCall::callLater([this,row,favorite,config]{
        if(!alive)return;
        bucketConfig=config;
        for(auto& shown:currentRows)if(shown.output==row.output && shown.item.path==row.item.path && favorite)shown.item.metadata["favorite"]=true;
        invalidate();
      });
      return std::string(favorite?"Favourite saved: ":"Saved: ")+path.string();
    });
  }
  void wallpaperDetails(Item item,bool fromCurrent=false,const std::string& bucket={}) {
    try {
      item=restoreWallhavenItem(std::move(item));
      if(item.metadata.value("provider","")=="Wallhaven")openWallhavenDetails(item,fromCurrent,bucket);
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
    dropdown=Dropdown{{x,y,240,0,{}},labels,[this,item,bucket,wallhaven,annotation](int at){
      if(at==0){wallpaperDetails(item,false,bucket);return;}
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
    displayTabs(left,true);
    button(left+area-138,80,138,currentWallpapersLoading?"Refreshing…":"Refresh",[this]{refreshCurrentWallpapers();});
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
      text(*root,left+154,y+14,row.output+(row.workspace.empty()?"":" · "+row.workspace),16,ink,area-166);
      text(*root,left+154,y+44,item.name,12,ink,area-166);
      const auto bucket=bucketConfig.at("buckets").value(row.bucket,Json::object()).value("name",row.bucket);
      text(*root,left+154,y+68,"Bucket: "+bucket,11,muted,area-166);
      const bool wallhaven=item.metadata.value("provider","")=="Wallhaven" || isCachedWallhaven(item.path);
      const int actions=wallhaven?3:2;
      const float cell=(area-24-(actions-1)*8)/actions;
      button(left+12,y+122,cell,"Details",[this,row]{wallpaperDetails(row.item,true,row.bucket);});
      if(wallhaven)button(left+20+cell,y+122,cell,"Download",[this,row]{keepCurrentWallpaper(row,false);});
      button(left+area-12-cell,y+122,cell,item.metadata.value("favorite",false)?"Favourite ✓":isCachedWallhaven(item.path)?"Favourite & keep":"Favourite",[this,row]{keepCurrentWallpaper(row,true);});
    }
    endScroll();text(*root,left,h-38,status,11,muted,area);
  }
