#include "schedule.h"
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
template<class F>void rejects(F fn){bool rejected=false;try{fn();}catch(...){rejected=true;}check(rejected,"Invalid schedule accepted");}
int main() {
  char pattern[]="/tmp/ballpaper-schedule-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    setenv("XDG_CONFIG_HOME",(root/"config").c_str(),1);setenv("XDG_CACHE_HOME",(root/"cache").c_str(),1);setenv("TZ","UTC",1);tzset();
    ScheduleContext ctx;ctx.local.tm_year=126;ctx.local.tm_mon=11;ctx.local.tm_mday=12;ctx.local.tm_yday=345;ctx.local.tm_wday=6;ctx.local.tm_hour=23;ctx.local.tm_min=30;ctx.outputs={"DP-1","DP-2"};ctx.battery=25;ctx.externalPower=false;
    check(matchesSchedule({{"time",{"22:00","06:00"}}},ctx),"Overnight time failed");
    check(!matchesSchedule({{"time",{"06:00","22:00"}}},ctx),"Daytime window matched night");
    check(matchesSchedule({{"all",Json::array({Json{{"weekdays",{6,7}}},Json{{"battery",{0,25}}},Json{{"power","battery"}},Json{{"output_count",{2,3}}},Json{{"output","DP-2"}}})}},ctx),"Nested condition failed");
    check(matchesSchedule({{"date",{"12-01","01-31"}}},ctx),"Annual date wrap failed");
    check(!matchesSchedule({{"date",{"2026-01-01","2026-03-01"}}},ctx),"Date range ignored");
    check(matchesSchedule({{"year",{2026,2027}}},ctx),"Year comparison failed");
    check(!matchesSchedule({{"not",{{"weather",{"rainy"}}}}},ctx),"Unknown negated weather activated a rule");
    ctx.weather="clear";check(matchesSchedule({{"not",{{"weather",{"rainy"}}}}},ctx),"Negation failed");
    ctx.battery.reset();check(!matchesSchedule({{"not",{{"battery",{0,30}}}}},ctx),"Unknown negated battery activated a rule");
    ctx.sunrise=360;ctx.sunset=1080;ctx.local.tm_hour=5;ctx.local.tm_min=45;
    check(matchesSchedule({{"time",{"sunrise-30","sunset+30"}}},ctx),"Solar offset failed");
    ctx.sunrise.reset();check(!matchesSchedule({{"time",{"sunrise","sunset"}}},ctx),"Polar missing sunrise matched");
    const auto describes=[](const Json& condition,const std::string& expected) {
      const auto text=describeSchedule(condition);
      if(text!=expected)throw std::runtime_error("Expected \""+expected+"\", got \""+text+"\"");
    };
    describes({{"all",Json::array({Json{{"weekdays",{5,1,2,3,4}}},Json{{"time",{"09:00","17:00"}}}})}},"Weekdays · 09:00–17:00");
    describes({{"all",Json::array({Json{{"weather",{"rainy","snowy"}}},Json{{"any",Json::array({Json{{"time",{"sunset-30","sunrise+15"}}},Json{{"power","battery"}}})}}})}},
              "Rainy or snowy weather · (30 min before sunset–15 min after sunrise or on battery)");
    describes({{"any",Json::array({Json{{"weekdays",{1,3}}},Json{{"not",{{"output","DP-1"}}}}})}},"Mon, Wed or not DP-1 connected");
    describes({{"date",{"12-01","01-31"}}},"1 Dec–31 Jan");
    describes({{"date",{"2026-12-25","2026-12-25"}}},"25 Dec 2026");
    describes({{"battery",{0,30}}},"Battery 0–30%");
    describes({{"output_count",{1,1}}},"1 display");
    describes({{"time",{"00:00","00:00"}}},"All day");
    describes({{"all",Json::array()}},"Always");
    check(describeInterval(0)=="once" && describeInterval(1800)=="every 30m" && describeInterval(5405)=="every 1h 30m 5s" && describeDuration(80)=="1m 20s" && describeDuration(0)=="0s","Interval summary failed");
    rejects([]{describeSchedule({{"weekdays",Json::array()}});});
    rejects([]{validateScheduleCondition({{"time",{"24:00","25:01"}}});});
    rejects([]{validateScheduleCondition({{"battery",{101,200}}});});
    rejects([]{validateScheduleCondition({{"date",{"2026-02-29","2026-03-01"}}});});
    rejects([]{validateScheduleCondition({{"time",{"sunrise+721","sunset"}}});});
    rejects([]{validateScheduleCondition({{"all",true}});});
    Json deep{{"power","external"}};for(int i=0;i<10;++i)deep=Json{{"not",deep}};rejects([&]{validateScheduleCondition(deep);});
    auto config=defaultSchedules();config["rules"]={{{"id","first"},{"path","/a.png"},{"when",{{"all",Json::array()}}},{"outputs",{"DP-1"}}},{{"id","second"},{"bucket","all"},{"when",{{"all",Json::array()}}}}};
    saveSchedules(config);check(loadSchedules()==config,"Schedule TOML roundtrip failed");
    check(matchingSchedule(config,ctx,"DP-1")["id"]=="first" && matchingSchedule(config,ctx,"DP-2")["id"]=="second","Rule priority/output scope failed");
    auto screens=config;
    auto lock=Json{{"id","Lock"},{"target","lockscreen"},{"bucket","bucket-1"},{"cadence","unlock"},{"when",{{"all",Json::array()}}}};
    auto login=lock;login["id"]="Login";login["target"]="greeter";login["cadence"]="session";
    screens["rules"].insert(screens["rules"].begin(),lock);screens["rules"].push_back(login);
    saveSchedules(screens);
    check(loadSchedules()==screens,"Screen settings lost during TOML roundtrip");
    check(matchingSchedule(screens,ctx,"DP-1")["id"]=="first" &&
          matchingSchedule(screens,ctx,"","lockscreen")==lock && matchingSchedule(screens,ctx,"","greeter")==login,
          "First match must be independent per destination");
    for(const auto& patch:{Json{{"target","other"}},Json{{"target","desktop"}},Json{{"target","greeter"}},
                          Json{{"bucket","all"}},Json{{"outputs",{"DP-1"}}},Json{{"interval_seconds",30}},Json{{"cadence","unknown"}}}){
      auto invalid=screens;invalid["rules"][0].update(patch);rejects([&]{validateSchedules(invalid);});
    }
    screens["enabled"]=false;check(matchingSchedule(screens,ctx,"","lockscreen").empty(),"Disabled screen rule matched");
    config["enabled"]=false;check(matchingSchedule(config,ctx,"DP-1").empty(),"Disabled rules matched");
    config["rules"][1]["id"]="first";rejects([&]{validateSchedules(config);});
    std::tm date{};date.tm_year=126;date.tm_mon=5;date.tm_mday=21;date.tm_yday=171;
    const auto sunrise=solarMinute(date,51.5,0,true),sunset=solarMinute(date,51.5,0,false);
    check(sunrise && *sunrise>215 && *sunrise<240 && sunset && *sunset>1190 && *sunset<1240,"London midsummer solar times incorrect");
    check(!solarMinute(date,89,0,true),"Polar day reported sunrise");
    const auto power=root/"power";fs::create_directories(power/"BAT0");fs::create_directories(power/"AC");
    std::ofstream(power/"BAT0/type")<<"Battery";std::ofstream(power/"BAT0/capacity")<<"42";std::ofstream(power/"BAT0/status")<<"Discharging";std::ofstream(power/"AC/type")<<"Mains";std::ofstream(power/"AC/online")<<"0";
    auto actual=scheduleContext(defaultSchedules(),{"DP-1"},0,power);check(actual.battery==42 && actual.externalPower==false,"Power supply discovery failed");
    std::ofstream(power/"AC/online")<<"1";actual=scheduleContext(defaultSchedules(),{},0,power);check(actual.externalPower==true,"External power not detected");
    fs::remove_all(root);std::cout<<"Schedule checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';fs::remove_all(root);return 1;}
}
