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
    dropdown=Dropdown{{x,y,240,0,{}},labels,[this,item,bucket,wallhaven,annotation](int at){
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
