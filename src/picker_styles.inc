  // Picker Styles: the style library, and an editor with a preview that stays beside its settings.
  enum StyleTab { StyleLayout, StyleAppearance, StyleAnimation };
  struct StylePane { float previewWidth=0,previewHeight=0,height=0;int columns=2; };
  static constexpr float styleTabsTop=132,styleScrollTop=174,styleFooter=104;

  bool editingPickerStyle() const { return layerSettings && !appearanceTab && (!effectsTab || effectAssignment.has_value()); }
  bool pickerStyleChanged() const {
    auto draft=layerConfig;draft.view=savedLayerConfig.view;draft.directory=savedLayerConfig.directory;
    const auto style=editorStyle(layerConfig,selectorIndex());
    const bool colour=editingBorder && validHex(hexDraft) &&
        (borderRoleDraft!=style.borderThemeRole || lower(hexDraft)!=lower(style.borderColor));
    return colour || draft!=savedLayerConfig;
  }
  bool pickerStyleCustomised() const {
    const int index=selectorIndex();
    return editorStyle(layerConfig,index)!=editorStyle(LayerConfig{},index);
  }
  bool animationPreviewActive() const {
    return layerSettings && !effectsTab && !appearanceTab && !selectorLibrary && !editingBorder && styleTab==StyleAnimation;
  }
  void openStyleTab(int tab) {
    styleTab=tab;pageScroll=0;
    const auto rows=selectorRows();
    const auto first=std::ranges::find(rows,tab,&SelectorRow::tab);
    settingsRow=first==rows.end()?0:first-rows.begin();
    invalidate();
  }
  // The bucket shown by the fullscreen picker can have its own style, which wins over the saved one.
  std::string currentPickerStyle() const {
    const auto buckets=bucketConfig.value("buckets",Json::object());
    return buckets.contains(pickerBucket)?bucketPickerView(bucketConfig,pickerBucket,savedLayerConfig.view):savedLayerConfig.view;
  }
  bool styleLibraryOpen() const { return layerSettings && selectorLibrary && !appearanceTab && !effectsTab && !editingBorder; }
  // Number keys in the fullscreen picker change a bucket's style from another process.
  void refreshPickerBucket() {
    try {
      bucketConfig=loadBuckets();
      if(!bucketConfig["buckets"].contains(selectedBucket))selectedBucket="all";
      pickerBucket=layerBucket(bucketConfig,"");
    } catch(const std::exception& e) { settingsStatus=e.what(); }
  }
  // Saves config. With use, its style becomes the one shown by the fullscreen picker and the Library;
  // otherwise the saved default stays, since every bucket without a style of its own follows it.
  void applyPickerStyle(LayerConfig config,bool use) {
    // Saving now would replace every style in the unreadable file with its defaults.
    if(!layerConfigError.empty())throw std::runtime_error(layerConfigError);
    config.directory=directory.string();
    if(!use)config.view=savedLayerConfig.view;
    saveLayerConfig(config);
    if(use) {
      const auto view=static_cast<GalleryView>(std::ranges::find(galleryIds,config.view)-galleryIds.begin());
      saveLibraryView(view);
      if(bucketPickerView(bucketConfig,pickerBucket,config.view)!=config.view)
        bucketConfig=changeBuckets({{"action","picker"},{"bucket",pickerBucket},{"view","default"}});
      if(selectionMode)selectionView=view;else gallery.setView(view);
    }
    // Last, so a failure above leaves the changes unsaved and the save can be repeated.
    savedLayerConfig=std::move(config);
  }
  void usePickerStyle(int index) {
    if(busy){settingsStatus="Still working. Try again in a moment.";invalidate();return;}
    try {
      refreshPickerBucket();
      auto next=savedLayerConfig;next.view=galleryIds[index];
      applyPickerStyle(std::move(next),true);layerConfig=savedLayerConfig;
      settingsStatus=std::string(galleryNames[index])+" is now used in the fullscreen picker and Library.";
    } catch(const std::exception& e){settingsStatus=e.what();}
    invalidate();
  }
  int bucketsUsingStyle(int index) const {
    if(!bucketConfig.contains("buckets"))return 0;
    int count=0;
    for(const auto& bucket:bucketConfig["buckets"])count+=bucket.value("picker_view","default")==galleryIds[index];
    return count;
  }
  void renderPickerLibrary(float left,float area,float h) {
    const int columns=area>=760?3:2;
    const float cell=(area-(columns-1)*16)/columns,inner=cell-24;
    constexpr float art=132,cardHeight=244,pitch=cardHeight+16,first=96;
    const int rows=(static_cast<int>(galleryIds.size())+columns-1)/columns;
    text(*root,left,59,"Choose a look for the fullscreen picker and Library.",12,muted,area);
    beginScroll(84,h-52,first+rows*pitch);
    const auto [displayWidth,displayHeight]=editorDisplay();
    const auto inUse=currentPickerStyle();
    for(int i=0;i<static_cast<int>(galleryIds.size());++i) {
      const float x=left+(i%columns)*(cell+16),y=first+(i/columns)*pitch;
      if(y+cardHeight<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
      const bool current=inUse==galleryIds[i];
      styleCards.push_back(visibleBounds(x,y,cell,cardHeight));
      const bool hovered=pointerInside && inside(styleCards.back(),px,py);
      if(current)rect(*root,x-2,y-2,cell+4,cardHeight+4,accent,14);
      rect(*root,x,y,cell,cardHeight,rgbHex(hovered?appColours.palette.hover:appColours.palette.container),12);
      // Keep the display's proportions, so round layouts look round.
      const float width=std::min(inner,art*displayWidth/displayHeight),height=width*displayHeight/displayWidth;
      rect(*root,x+12,y+12,inner,art,rgbHex(appColours.palette.sidebar),6);
      diagram(x+12+(inner-width)/2,y+12+(art-height)/2,width,height,i);
      const int buckets=bucketsUsingStyle(i);
      const std::string usage=buckets?std::to_string(buckets)+(buckets==1?" bucket":" buckets"):"";
      text(*root,x+12,y+150,std::string(galleryNames[i]),16,ink,inner-(buckets?86:0),TextEllipsize::End,FontWeight::SemiBold);
      if(buckets) {
        const float usageWidth=window.renderTarget().renderer().measureText(usage,11).width;
        icon(x+cell-12-usageWidth-18,y+153,"folders",13,muted);
        text(*root,x+cell-12-usageWidth,y+153,usage,11,muted,usageWidth+2);
      }
      text(*root,x+12,y+174,std::string(layoutDescription(i)),11,muted,inner);
      // Buttons come first: the card underneath opens the editor too.
      const float edit=std::max(98.F,(inner-8)/2),use=inner-8-edit;
      const auto customise=[this,i]{chooseSelectorLayout(i);};
      const auto choose=[this,i]{usePickerStyle(i);};
      if(use>=100) {
        iconButton(x+12,y+196,use,current?"circle-check":"circle",current?"In use":"Use",choose,current);
        iconButton(x+20+use,y+196,edit,"adjustments","Customise",customise);
      } else {
        button(x+12,y+196,use,current?"In use":"Use",choose,current);
        button(x+20+use,y+196,edit,"Customise",customise);
      }
      hit(x,y,cell,cardHeight,customise);
    }
    endScroll();
    text(*root,left,h-38,!settingsStatus.empty()?settingsStatus:!layerConfigError.empty()?layerConfigError:"Press 1–9 to customise a style. Buckets can use a style of their own.",12,muted,area);
  }

  struct PlacementMode { PlacementTool tool;std::string label,symbol; };
  std::vector<PlacementMode> placementModes() const {
    const int index=selectorIndex();
    std::vector<PlacementMode> modes;
    if(index==7) {
      modes.push_back({PlacementTool::Move,"Fan centre","crosshair"});
      modes.push_back({PlacementTool::Aim,"Aim","compass"});
    } else modes.push_back({PlacementTool::Move,"Position","arrows-move-vertical"});
    modes.push_back({PlacementTool::Height,"Height","arrow-autofit-height"});
    if(index==1 || index==4 || index==5 || index==6)modes.push_back({PlacementTool::Cards,"Card size","resize"});
    if(index!=2 && index!=3 && index!=8)modes.push_back({PlacementTool::Angle,index==7?"Fan opening":"Angle",index==7?"chart-arcs":"angle"});
    if(index==4)modes.push_back({PlacementTool::Ring,"Ring size","circle-dashed"});
    return modes;
  }
  // A full-height picker has nowhere to move, so start with its height.
  PlacementTool startingTool() const {
    const int index=selectorIndex();
    return index!=7 && editorStyle(layerConfig,index).height>=99.99F?PlacementTool::Height:PlacementTool::Move;
  }
  std::string placementCaption() const {
    const int index=selectorIndex();const auto style=editorStyle(layerConfig,index);
    if(placementTool==PlacementTool::Move && index!=7 && style.height>=99.99F)
      return "The picker fills your screen. Choose Height and make it shorter to move it.";
    std::string value;
    if(placementTool==PlacementTool::Angle || placementTool==PlacementTool::Aim) {
      const float degrees=placementTool==PlacementTool::Aim?fanDirectionDegrees(style):index==7?style.fanSpread:style.angle;
      value=std::to_string(static_cast<int>(std::round(degrees)))+"° · ";
    }
    return value+std::string(placementHelp(index,placementTool));
  }
  // The preview keeps one size on every tab of a wide window.
  StylePane stylePane(float width,float room,bool wide) const {
    const auto [displayWidth,displayHeight]=editorDisplay();
    StylePane pane;pane.columns=wide?2:3;
    const int toolRows=(static_cast<int>(placementModes().size())+pane.columns-1)/pane.columns;
    const float tools=(wide?24:0)+toolRows*44+40;
    const bool layout=styleTab==StyleLayout;
    const float most=wide?std::max(100.F,room-50-tools):130.F;
    pane.previewHeight=std::min(most,(width-24)*displayHeight/displayWidth);
    pane.previewWidth=pane.previewHeight*displayWidth/displayHeight;
    pane.height=50+pane.previewHeight+(layout?tools:styleTab==StyleAnimation?84:0);
    return pane;
  }
  void renderStylePane(float left,float top,float width,const StylePane& pane) {
    const float x=left+12,inner=width-24,previewLeft=left+(width-pane.previewWidth)/2;
    const bool animation=styleTab==StyleAnimation;
    surface(*root,left,top,width,pane.height,rgbHex(appColours.palette.container),12);
    text(*root,x,top+11,"Live preview",14,ink,inner-130,TextEllipsize::End,FontWeight::SemiBold);
    if(!animation) {
      const std::string selected="Selected wallpaper";
      const float keyWidth=window.renderTarget().renderer().measureText(selected,11).width;
      rect(*root,left+width-30-keyWidth,top+15,10,10,rgba(.82,.64,.43,1),3);
      text(*root,left+width-12-keyWidth,top+12,selected,11,muted,keyWidth+2);
    }
    float y=top+38;
    if(animation)renderAnimationPreview(previewLeft,y,pane.previewWidth,pane.previewHeight);
    else diagram(previewLeft,y,pane.previewWidth,pane.previewHeight,selectorIndex(),styleTab==StyleLayout);
    if(styleTab==StyleLayout) {
      placementBounds=visibleBounds(previewLeft,y,pane.previewWidth,pane.previewHeight);
      // Keep the original canvas dimensions for pointer mapping even when partly clipped.
      placementCanvas={previewLeft,y,pane.previewWidth,pane.previewHeight,{}};
      placementScrolls=scrollContent!=nullptr;
    }
    y+=pane.previewHeight+10;
    if(animation) {
      const auto& style=layerConfig.layouts[selectorIndex()];
      const int time=std::max(style.departureDuration,style.expansionDuration)+style.fullscreenHold;
      paragraph(x,y,"Your desktop isn't changed. Takes "+secondsLabel(time)+" before your windows return.",inner,11,2);
      iconButton(x,y+36,inner,"refresh","Replay",[this]{restartSelectionPreview();invalidate();});
      return;
    }
    if(styleTab!=StyleLayout)return;
    // Two columns means a wide window, with room for a heading.
    if(pane.columns==2) {
      text(*root,x,y,"Drag the preview to change",12,ink,inner,TextEllipsize::End,FontWeight::Medium);
      y+=24;
    }
    const auto modes=placementModes();
    const float cell=(inner-(pane.columns-1)*8)/pane.columns;
    for(std::size_t i=0;i<modes.size();++i)
      iconButton(x+(i%pane.columns)*(cell+8),y+(i/pane.columns)*44,cell,modes[i].symbol,modes[i].label,
        [this,tool=modes[i].tool]{placementTool=tool;invalidate();},placementTool==modes[i].tool);
    y+=((modes.size()+pane.columns-1)/pane.columns)*44+2;
    paragraph(x,y,placementCaption(),inner,11,2);
  }
  void updatePlacement() {
    if(placementCanvas.w<=0 || placementCanvas.h<=0)return;
    const float x=(px-placementCanvas.x)/placementCanvas.w;
    const float y=(py+(placementScrolls?pageScroll:0)-placementCanvas.y)/placementCanvas.h;
    const auto [dw,dh]=editorDisplay();placeLayout(layerConfig,selectorIndex(),placementTool,x,y,dw,dh);
    settingsStatus.clear();invalidate();
  }

  static std::string secondsLabel(float milliseconds) {
    std::array<char,24> label{};
    std::snprintf(label.data(),label.size(),"%.1f s",milliseconds/1000);
    return label.data();
  }
  static float styleRowHeight(const SelectorRow& row) { return row.options.empty() && !row.color?78:94; }
  // Row tops for the open tab. Rows on other tabs have no position.
  std::pair<std::vector<std::optional<float>>,float> styleRowPositions(const std::vector<SelectorRow>& rows,float top) const {
    std::vector<std::optional<float>> positions(rows.size());
    bool open=false;
    for(std::size_t i=0;i<rows.size();++i) {
      if(rows[i].tab!=styleTab)continue;
      if(!rows[i].section.empty()){if(open)top+=12;top+=46;open=true;}
      positions[i]=top;top+=styleRowHeight(rows[i]);
    }
    return {std::move(positions),top};
  }
  bool styleWide() const { return window.width()-contentLeft-30>=700 && window.height()>=660; }
  float styleRowsTop() const {
    if(styleWide())return styleScrollTop+4;
    return styleScrollTop+4+stylePane(window.width()-contentLeft-30,0,false).height+12;
  }
  void selectStyleRow(int row) {
    const auto rows=selectorRows();
    settingsRow=(row+static_cast<int>(rows.size()))%static_cast<int>(rows.size());
    if(styleTab!=rows[settingsRow].tab){styleTab=rows[settingsRow].tab;pageScroll=0;}
    scrollPage=pageId();
    const float y=styleRowPositions(rows,styleRowsTop()).first[settingsRow].value_or(0);
    const float bottom=window.height()-styleFooter,height=styleRowHeight(rows[settingsRow]);
    if(y-46<styleScrollTop+pageScroll)pageScroll=std::max(0.F,y-46-styleScrollTop);
    else if(y+height>bottom+pageScroll)pageScroll=y+height-bottom;
    invalidate();
  }
  // What each control would be on an untouched style. Rows write through pointers into layerConfig,
  // so only their values are used.
  std::vector<SelectorRow> defaultSelectorRows(const std::vector<SelectorRow>& rows) {
    auto draft=std::exchange(layerConfig,LayerConfig{});
    layerConfig.view=draft.view;
    // These choices add rows, or turn the fan. Repeat them to find the defaults of what they affect.
    std::vector<SelectorRow> choices;
    for(const auto* label:{"Card sizing","Selected size","Screen edge","Expansion effect"}) {
      const auto untouched=selectorRows();
      const auto from=std::ranges::find(untouched,label,&SelectorRow::label),chosen=std::ranges::find(rows,label,&SelectorRow::label);
      if(from==untouched.end() || chosen==rows.end())continue;
      choices.push_back(*from);from->choose(chosen->choice);
    }
    auto defaults=selectorRows();
    for(const auto& choice:choices)*std::ranges::find(defaults,choice.label,&SelectorRow::label)=choice;
    layerConfig=std::move(draft);
    return defaults;
  }
  std::function<void()> styleRowReset(const SelectorRow& row,const std::vector<SelectorRow>& defaults) {
    // One slider for two dimensions: its percentage alone can't tell whether their proportions changed.
    const bool card=row.label=="Card size";
    if(card || row.label=="Selected scale") {
      const auto original=defaultLayoutStyle(static_cast<GalleryView>(selectorIndex()));
      const auto width=card?&LayoutStyle::cardWidth:&LayoutStyle::previewWidth,height=card?&LayoutStyle::cardHeight:&LayoutStyle::previewHeight;
      const auto& style=layerConfig.layouts[selectorIndex()];
      if(std::abs(style.*width-original.*width)<.5F && std::abs(style.*height-original.*height)<.5F)return {};
      return [this,width,height,original]{
        auto& edited=layerConfig.layouts[selectorIndex()];edited.*width=original.*width;edited.*height=original.*height;
      };
    }
    const auto original=std::ranges::find(defaults,row.label,&SelectorRow::label);
    if(original==defaults.end() || original->value==row.value)return {};
    if(row.color)return [this]{
      const auto style=editorStyle(LayerConfig{},selectorIndex());
      selectorBorderColor()=style.borderColor;selectorBorderRole()=style.borderThemeRole;
    };
    if(row.set)return [set=row.set,number=original->number]{set(number);};
    const auto option=std::ranges::find(row.options,original->value);
    if(option==row.options.end())return {};
    return [choose=row.choose,at=static_cast<int>(option-row.options.begin())]{choose(at);};
  }
  void styleEdited(int row) {
    settingsRow=row;settingsStatus.clear();invalidate();
  }
  void revertPickerStyle() {
    const auto view=layerConfig.view;layerConfig=savedLayerConfig;layerConfig.view=view;
    animationPreviewReady=false;
  }
  // Changing several settings at once can add or remove rows above the highlighted one.
  void keepStyleRowOnTab(const std::vector<SelectorRow>& rows) {
    settingsRow=std::clamp(settingsRow,0,static_cast<int>(rows.size())-1);
    if(rows[settingsRow].tab==styleTab)return;
    const auto first=std::ranges::find(rows,styleTab,&SelectorRow::tab);
    if(first!=rows.end())settingsRow=first-rows.begin();
  }
  void renderStyleRow(const SelectorRow& row,int index,float x,float y,float inner,const std::function<void()>& reset) {
    const float right=x+inner;
    const bool slides=row.options.empty() && !row.color;
    text(*root,x,y,row.label,13,settingsRow==index?accent:ink,inner-104,TextEllipsize::End,FontWeight::Medium);
    if(slides) {
      const float width=window.renderTarget().renderer().measureText(row.value,13,TextFont{.weight=FontWeight::Medium}).width;
      text(*root,right-width,y,row.value,13,ink,width+2,TextEllipsize::End,FontWeight::Medium);
    }
    if(reset) {
      const float resetX=right-(slides?98:28);
      button(resetX,y-5,28,"",[this,reset,index]{reset();replayStyleAnimation(index);styleEdited(index);},false,28);
      icon(resetX+7,y+2,"arrow-back-up",14,ink);
      const auto bounds=visibleBounds(resetX,y-5,28,28);
      if(bounds.h>0)squareHints.emplace_back(bounds,"Reset to default");
    }
    text(*root,x,y+20,std::string(settingHelp(row.label)),11,muted,inner-(reset && !slides?36:0));
    if(slides) {
      slider(x,y+34,inner,row.number,row.low,row.high,row.step,
        [this,set=row.set,index](float value){set(value);styleEdited(index);},
        [this,index](float){replayStyleAnimation(index);invalidate();});
      return;
    }
    if(row.color) {
      button(x,y+42,inner,"",[this,index]{settingsRow=index;openBorderPicker();});
      rect(*root,x+10,y+51,20,20,rgbHex(std::stoul(resolvedBorderColour(selectorBorderColor(),selectorBorderRole()).substr(1,6),nullptr,16)),5);
      text(*root,x+40,centeredBaseline(y+42,38,13,FontWeight::Normal)-13,row.value,13,ink,inner-80);
      icon(right-28,y+53,"palette",16,muted);
      return;
    }
    const float browse=row.role?108:0;
    dropdownButton(x,y+42,inner-(browse?browse+8:0),row.options,row.choice,[this,set=row.choose,index](int at){
      set(at);replayStyleAnimation(index);styleEdited(index);
    });
    if(row.role)iconButton(right-browse,y+42,browse,"sparkles","Browse",[this,index,role=*row.role]{settingsRow=index;browsePickerEffects(role);});
  }
  void styleTabButton(float x,float y,float width,const std::string& symbol,const std::string& label,int at) {
    const bool active=styleTab==at;
    const float labelWidth=std::ceil(window.renderTarget().renderer().measureText(label,13,TextFont{.weight=FontWeight::SemiBold}).width);
    const float start=x+(width-labelWidth-24)/2;
    tab(x,y,width,"",active,[this,at]{openStyleTab(at);});
    icon(start,y+9,symbol,16,active?accent:muted);
    text(*root,start+24,centeredBaseline(y,34,13,FontWeight::SemiBold)-13,label,13,active?ink:muted,labelWidth+2,
         TextEllipsize::End,active?FontWeight::SemiBold:FontWeight::Medium);
  }
  void renderPickerStyle(float left,float area,float w,float h) {
    const int index=selectorIndex();
    const bool wide=styleWide(),current=currentPickerStyle()==layerConfig.view,changed=pickerStyleChanged();
    text(*root,left,59,std::string(layoutDescription(index))+".",12,muted,w-218-left);
    std::vector<std::string> names(galleryNames.begin(),galleryNames.end());
    dropdownButton(left,84,200,names,index,[this](int at){chooseSelectorLayout(at);});
    if(current)badge(left+266,91,"In use",accent);

    const auto rows=selectorRows();const auto defaults=defaultSelectorRows(rows);
    keepStyleRowOnTab(rows);
    // Not every style has every tool.
    if(!std::ranges::contains(placementModes(),placementTool,&PlacementMode::tool))placementTool=startingTool();
    const float bottom=h-styleFooter;
    const float side=wide?std::floor(area*.46F):0,column=wide?left+side+16:left,columnWidth=wide?area-side-16:area;
    if(wide)renderStylePane(left,styleTabsTop,side,stylePane(side,bottom-styleTabsTop,true));
    const float tabWidth=(columnWidth-12)/3;
    styleTabButton(column,styleTabsTop,tabWidth,"layout-board","Layout",StyleLayout);
    styleTabButton(column+tabWidth+6,styleTabsTop,tabWidth,"border-corner-rounded","Appearance",StyleAppearance);
    styleTabButton(column+2*(tabWidth+6),styleTabsTop,tabWidth,"player-play","Animation",StyleAnimation);

    const auto [positions,end]=styleRowPositions(rows,styleRowsTop());
    beginScroll(styleScrollTop,bottom,end+12);
    if(!wide)renderStylePane(left,styleScrollTop+4,area,stylePane(area,0,false));
    for(std::size_t i=0;i<rows.size();++i) {
      if(!positions[i])continue;
      const float y=*positions[i];
      if(!rows[i].section.empty()) {
        float height=46;
        for(std::size_t next=i;next<rows.size() && (next==i || rows[next].section.empty());++next)height+=styleRowHeight(rows[next]);
        sectionCard(column,y-46,columnWidth,height,rows[i].section);
      }
      if(y+styleRowHeight(rows[i])<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
      renderStyleRow(rows[i],static_cast<int>(i),column+16,y,columnWidth-32,styleRowReset(rows[i],defaults));
    }
    endScroll();

    const auto note=!settingsStatus.empty()?settingsStatus:!layerConfigError.empty()?layerConfigError:changed?"Save to keep your changes.":"Press 1–9 to open another style.";
    text(*root,left,h-92,note,12,muted,area-(changed?90:0));
    if(changed)badge(left+area,h-97,"Unsaved",accent);
    float x=left;
    if(pickerStyleCustomised()){iconButton(x,h-60,92,"restore","Reset",[this]{resetSelector();});x+=100;}
    if(changed)iconButton(x,h-60,98,"arrow-back-up","Revert",[this]{revertPickerStyle();settingsStatus="Back to your saved settings.";invalidate();});
    iconButton(w-30-130-8-126,h-60,126,"player-play",busy?"Working…":"Save & try",[this]{saveLayerSettings(true,false);});
    iconButton(w-30-130,h-60,130,changed || current?"device-floppy":"circle-check",current?"Save":changed?"Save & use":"Use this",[this]{saveLayerSettings(false,true);},false,ButtonTone::Primary);
  }

  void restartSelectionPreview() {
    selectionPreview.cancelDeparture();selectionPreviewStarted=false;selectionPreviewElapsed=0;
    const int index=selectorIndex();selectionPreview.layer=true;
    selectionPreview.setView(static_cast<GalleryView>(index));
    // Sizes in display pixels shrink with the preview, so it keeps the picker's proportions.
    auto style=editorStyle(layerConfig,index);
    for(float* size:{&style.gap,&style.radius,&style.borderWidth,&style.falloff,&style.fanGap})*size*=selectionPreviewScale;
    selectionPreview.style=std::move(style);
    std::vector<Item> samples;
    for(int i=0;i<12;++i) {
      const auto path=pickerAsset(i==5?"previews/cool.png":"previews/warm.png").string();
      samples.push_back({path,"Sample",path});
    }
    selectionPreview.setItems(std::move(samples));selectionPreview.select(5,false);
    prepareEffectSamples();animationPreviewReady=true;window.requestFrameTick();
  }
  // Dragging a duration updates the running preview; replay once the new value is settled.
  void replayStyleAnimation(int row) {
    const auto rows=selectorRows();
    if(row<static_cast<int>(rows.size()) && rows[row].tab==StyleAnimation)animationPreviewReady=false;
  }
  SelectionTiming selectionPreviewTiming() const {
    const auto& style=layerConfig.layouts[selectorIndex()];
    return {float(style.departureDuration),float(style.expansionDuration),float(style.fullscreenHold),float(savedTransition.revealDuration)};
  }
  float selectionPreviewOpacity() const {
    if(!selectionPreviewStarted)return 1;
    const float finish=selectionPreviewTiming().revealProgress(selectionPreviewElapsed);
    return 1-finish*finish*(3-2*finish);
  }
  void advanceSelectionPreview(float dt) {
    const auto& style=layerConfig.layouts[selectorIndex()];
    if(!selectionPreviewStarted) {
      TransitionNode sample;sampleB.paint(sample);
      if(!selectionPreview.ready() || !sample.current.valid()){window.requestFrameTick();return;}
      selectionPreviewStarted=selectionPreview.beginDeparture(0,selectionPreviewHeight,sample.current);
      selectionPreviewElapsed=0;
    } else selectionPreviewElapsed+=std::min(dt,50.F);
    const auto timing=selectionPreviewTiming();
    selectionPreview.setDepartureProgress(std::min(1.F,selectionPreviewElapsed/style.departureDuration),std::min(1.F,selectionPreviewElapsed/style.expansionDuration));
    if(selectionPreviewNode)selectionPreviewNode->setOpacity(selectionPreviewOpacity());
    if(selectionPreviewDesktop) {
      selectionPreviewDesktop->progress=float(selectionPreviewElapsed>=std::max(style.departureDuration,style.expansionDuration));
      selectionPreviewDesktop->markPaintDirty();
    }
    if(selectionPreviewElapsed<timing.revealStart()+timing.reveal+500)window.requestFrameTick();
    window.requestRedraw();
  }
  void renderAnimationPreview(float x,float y,float width,float height) {
    const float scale=width/editorDisplay().first;
    if(scale!=selectionPreviewScale)animationPreviewReady=false;
    selectionPreviewHeight=height;selectionPreviewScale=scale;
    if(!animationPreviewReady)restartSelectionPreview();
    const auto& style=layerConfig.layouts[selectorIndex()];
    auto clip=std::make_unique<RectNode>();auto* stage=clip.get();
    clip->setPosition(x,y);clip->setSize(width,height);
    clip->setStyle({.fill=rgbHex(appColours.palette.sidebar),.radius=6});clip->setClipChildren(true);
    contentParent().addChild(std::move(clip));
    // A mock desktop under the animation makes actual transparency visible.
    auto desktop=std::make_unique<TransitionNode>();TransitionNode oldDesktop;sampleA.paint(oldDesktop);sampleB.paint(*desktop);
    desktop->previous=oldDesktop.current;desktop->config.effect="crossfade";
    desktop->progress=float(selectionPreviewElapsed>=std::max(style.departureDuration,style.expansionDuration));
    selectionPreviewDesktop=desktop.get();desktop->setSize(width,height);stage->addChild(std::move(desktop));
    rect(*stage,width*.12F,height*.2F,width*.48F,height*.5F,rgbHex(appColours.palette.container),8);
    text(*stage,width*.12F+12,height*.2F+10,"Your windows",12,ink,width*.48F-24);
    selectionPreview.setSize(width,height,layerConfig.angle,window.effectiveBufferScale());
    auto node=std::make_unique<GalleryNode>(selectionPreview);selectionPreviewNode=node.get();
    node->setSize(width,height);node->setOpacity(selectionPreviewOpacity());stage->addChild(std::move(node));
    window.requestFrameTick();
  }
  void renderLayerSettings(float left,float area,float w,float h) {
    if(editingBorder)renderBorderPicker(left,area,w,h);
    else if(selectorLibrary)renderPickerLibrary(left,area,h);
    else renderPickerStyle(left,area,w,h);
  }
