    if(command=="library") {
      if(argc<3)throw std::runtime_error(help);
      const std::string action=argv[2];
      if(action=="list" && argc<=5) {
        const auto config=loadBuckets();
        const auto directory=argc>=4?fs::absolute(argv[3]):fs::path(config.value("directory",defaultLibrary().string()));
        const auto filter=argc==5?readSettings(fs::absolute(argv[4])):Json::object();
        Json result=Json::array();for(const auto& item:filterLibrary(scanLibrary(directory),filter))result.push_back({{"path",item.path},{"name",item.name},{"metadata",item.metadata}});
        std::cout<<result.dump(2)<<'\n';return 0;
      }
      if(action=="info" && argc==4) {
        auto info=mediaFacts(fs::absolute(argv[3]),true);info.update(libraryAnnotation(loadLibraryAnnotations(),argv[3]));
        std::cout<<info.dump(2)<<'\n';return 0;
      }
      Json changes;
      if((action=="favorite" || action=="hide") && argc==5 && (std::string(argv[4])=="on" || std::string(argv[4])=="off"))changes={{action=="hide"?"hidden":"favorite",std::string(argv[4])=="on"}};
      else if(action=="tags" && argc>=4){changes={{"tags",Json::array()}};for(int i=4;i<argc;++i)changes["tags"].push_back(argv[i]);}
      else if(action=="notes" && argc==5)changes={{"notes",argv[4]}};
      else throw std::runtime_error(help);
      fs::path path=fs::absolute(argv[3]);
      if(changes.value("favorite",false) && isCachedWallhaven(path)) {
        const auto config=loadBuckets();const auto id=config.at("active_bucket").get<std::string>();
        path=saveWallhavenItem({path.string()},wallhavenDownloadDirectory(config,id,loadWallhavenSettings(),config.value("directory",defaultLibrary().string())));
        if(id!="all")changeBuckets({{"action","add"},{"bucket",id},{"paths",Json::array({path.string()})}});
      }
      auto result=editLibraryAnnotation(path,changes);result["path"]=path.string();
      std::cout<<result.dump(2)<<'\n';return 0;
    }
