#include "schedule.h"
#include "settings.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <cstdio>

namespace ballpaper {
namespace {
void require(bool value,const std::string& message){if(!value)throw std::runtime_error(message);}
bool integer(const Json& v,long long low,long long high){return v.is_number_integer() && v.get<long long>()>=low && v.get<long long>()<=high;}
bool text(const Json& v,std::size_t limit=256){return v.is_string() && !v.get_ref<const std::string&>().empty() && v.get_ref<const std::string&>().size()<=limit;}
int clockMinute(const std::string& value) {
  require(value.size()==5 && value[2]==':' && std::isdigit(value[0]) && std::isdigit(value[1]) && std::isdigit(value[3]) && std::isdigit(value[4]),"Use a time as HH:MM");
  const int hour=std::stoi(value.substr(0,2)),minute=std::stoi(value.substr(3));require(hour<24 && minute<60,"Invalid clock time");return hour*60+minute;
}
std::optional<int> endpoint(const std::string& value,const ScheduleContext* context=nullptr) {
  for(const auto* name:{"sunrise","sunset"})if(value.starts_with(name)) {
    const auto suffix=value.substr(std::string(name).size());int offset=0;
    if(!suffix.empty()) {require(suffix[0]=='+' || suffix[0]=='-',"Solar offset needs + or - minutes");std::size_t used=0;offset=std::stoi(suffix,&used);require(used==suffix.size() && offset>=-720 && offset<=720,"Solar offset must be within 720 minutes");}
    if(!context)return {};
    const auto at=value.starts_with("sunrise")?context->sunrise:context->sunset;
    return at?std::optional<int>{(*at+offset+1440)%1440}:std::nullopt;
  }
  return clockMinute(value);
}
bool validDate(const std::string& value) {
  if(value.size()!=5 && value.size()!=10)return false;
  for(std::size_t i=0;i<value.size();++i){const bool separator=value.size()==5?i==2:(i==4 || i==7);if(separator?value[i]!='-':value[i]<'0' || value[i]>'9')return false;}
  int year=2000,month=0,day=0;char extra=0;
  if(value.size()==10){if(std::sscanf(value.c_str(),"%d-%d-%d%c",&year,&month,&day,&extra)!=3)return false;}
  else if(value.size()==5){if(std::sscanf(value.c_str(),"%d-%d%c",&month,&day,&extra)!=2)return false;}
  else return false;
  if(year<1 || year>9999 || month<1 || month>12)return false;
  const int days[]={31,28+int(year%4==0 && (year%100!=0 || year%400==0)),31,30,31,30,31,31,30,31,30,31};
  return day>=1 && day<=days[month-1];
}
void condition(const Json& c,int depth,int& count) {
  require(c.is_object() && c.size()==1 && depth<=8 && ++count<=128,"Use one predicate per condition and at most 128 nodes / 8 groups");
  const auto key=c.begin().key();const auto& v=c.begin().value();
  if(key=="all" || key=="any") {require(v.is_array(),"Condition groups must be arrays");for(const auto& child:v)condition(child,depth+1,count);}
  else if(key=="not")condition(v,depth+1,count);
  else if(key=="time") {require(v.is_array() && v.size()==2,"Time needs start and end");for(const auto& at:v)endpoint(at.get<std::string>());}
  else if(key=="weekdays") {require(v.is_array() && !v.empty(),"Choose weekdays (Monday=1 through Sunday=7)");for(const auto& day:v)require(integer(day,1,7),"Weekday must be 1–7");}
  else if(key=="date") {require(v.is_array() && v.size()==2 && v[0].is_string() && v[1].is_string(),"Date needs start and end");const auto a=v[0].get<std::string>(),b=v[1].get<std::string>();require(a.size()==b.size() && validDate(a) && validDate(b),"Dates must be YYYY-MM-DD or annual MM-DD");if(a.size()==10)require(a<=b,"End date precedes start date");}
  else if(key=="battery" || key=="output_count" || key=="year") {
    const int low=key=="year"?1:0,high=key=="battery"?100:key=="year"?9999:64;
    require(v.is_array() && v.size()==2 && integer(v[0],low,high) && integer(v[1],low,high) && v[0]<=v[1],"Numeric condition needs inclusive [minimum, maximum]");
  }else if(key=="power")require(v=="battery" || v=="external","Power must be battery or external");
  else if(key=="output")require(text(v),"Output name cannot be empty");
  else if(key=="weather") {require(v.is_array() && !v.empty(),"Choose at least one weather type");for(const auto& weather:v)require(weather=="clear" || weather=="cloudy" || weather=="rainy" || weather=="snowy" || weather=="stormy" || weather=="foggy" || weather=="windy","Unknown weather condition");}
  else throw std::runtime_error("Unknown schedule condition: "+key);
}
std::optional<bool> match(const Json& c,const ScheduleContext& ctx) {
  const auto key=c.begin().key();const auto& v=c.begin().value();
  if(key=="all" || key=="any") {
    bool unknown=false;for(const auto& child:v){const auto result=match(child,ctx);if(!result)unknown=true;else if(key=="all" && !*result)return false;else if(key=="any" && *result)return true;}
    return unknown?std::nullopt:std::optional<bool>{key=="all"};
  }
  if(key=="not"){const auto result=match(v,ctx);return result?std::optional<bool>{!*result}:std::nullopt;}
  if(key=="time") {
    const auto a=endpoint(v[0],&ctx),b=endpoint(v[1],&ctx);if(!a || !b)return {};
    const int now=ctx.local.tm_hour*60+ctx.local.tm_min;
    return *a==*b || (*a<*b?(now>=*a && now<*b):(now>=*a || now<*b));
  }
  if(key=="weekdays")return std::find(v.begin(),v.end(),Json(ctx.local.tm_wday==0?7:ctx.local.tm_wday))!=v.end();
  if(key=="date") {
    char date[11];std::strftime(date,sizeof(date),v[0].get<std::string>().size()==10?"%Y-%m-%d":"%m-%d",&ctx.local);
    const auto a=v[0].get<std::string>(),b=v[1].get<std::string>();const std::string now=date;
    return a<=b?(now>=a && now<=b):(now>=a || now<=b);
  }
  if(key=="battery" || key=="output_count" || key=="year") {
    const auto value=key=="battery"?ctx.battery:std::optional<int>{key=="year"?ctx.local.tm_year+1900:static_cast<int>(ctx.outputs.size())};
    return value?std::optional<bool>{*value>=v[0].get<int>() && *value<=v[1].get<int>()}:std::nullopt;
  }
  if(key=="power")return ctx.externalPower?std::optional<bool>{*ctx.externalPower==(v=="external")}:std::nullopt;
  if(key=="output")return std::ranges::find(ctx.outputs,v.get<std::string>())!=ctx.outputs.end();
  if(key=="weather")return ctx.weather.empty()?std::nullopt:std::optional<bool>{std::find(v.begin(),v.end(),Json(ctx.weather))!=v.end()};
  return false;
}
std::string joined(const std::vector<std::string>& parts,const std::string& separator) {
  std::string result;
  for(const auto& part:parts)result+=(result.empty()?"":separator)+part;
  return result;
}
std::string timeText(const std::string& value) {
  for(const std::string name:{"sunrise","sunset"})if(value.starts_with(name)) {
    const int offset=value.size()==name.size()?0:std::stoi(value.substr(name.size()));
    return offset?std::to_string(std::abs(offset))+" min "+(offset<0?"before ":"after ")+name:name;
  }
  return value;
}
std::string dateText(const std::string& value) {
  static constexpr std::array months{"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
  const bool dated=value.size()==10;
  const auto day=dated?value.substr(5):value;
  return std::to_string(std::stoi(day.substr(3)))+" "+months[std::stoi(day.substr(0,2))-1]+(dated?" "+value.substr(0,4):"");
}
std::string weekdayText(const Json& value) {
  static constexpr std::array names{"Mon","Tue","Wed","Thu","Fri","Sat","Sun"};
  const auto days=value.get<std::set<int>>();
  if(days.size()==7)return "every day";
  if(days==std::set{1,2,3,4,5})return "weekdays";
  if(days==std::set{6,7})return "weekends";
  std::vector<std::string> parts;
  for(const int day:days)parts.push_back(names[day-1]);
  return joined(parts,", ");
}
std::string rangeText(const Json& value,const std::string& unit={}) {
  const auto low=value[0].dump(),high=value[1].dump();
  return (low==high?low:low+"–"+high)+unit;
}
// Nested groups with several parts need brackets to keep their meaning.
std::string conditionText(const Json& c,bool nested=false) {
  const auto key=c.begin().key();const auto& v=c.begin().value();
  if(key=="all" || key=="any") {
    if(v.empty())return key=="all"?"always":"never";
    if(v.size()==1)return conditionText(v[0],nested);
    std::vector<std::string> parts;
    for(const auto& child:v)parts.push_back(conditionText(child,true));
    const auto text=joined(parts,key=="all"?(nested?" and ":" · "):" or ");
    return nested?"("+text+")":text;
  }
  if(key=="not")return "not "+conditionText(v,true);
  if(key=="time")return v[0]==v[1]?"all day":timeText(v[0])+"–"+timeText(v[1]);
  if(key=="weekdays")return weekdayText(v);
  if(key=="date")return v[0]==v[1]?dateText(v[0]):dateText(v[0])+"–"+dateText(v[1]);
  if(key=="year")return rangeText(v);
  if(key=="power")return v=="battery"?"on battery":"plugged in";
  if(key=="battery")return "battery "+rangeText(v,"%");
  if(key=="output")return v.get<std::string>()+" connected";
  if(key=="output_count")return rangeText(v,v[1]==1?" display":" displays");
  return joined(v.get<std::vector<std::string>>()," or ")+" weather";
}
std::string read(const fs::path& path){std::ifstream input(path);std::string value;std::getline(input,value);return value;}
}
void validateScheduleCondition(const Json& c){int count=0;condition(c,0,count);}
bool matchesSchedule(const Json& c,const ScheduleContext& ctx){validateScheduleCondition(c);return match(c,ctx).value_or(false);}
std::string describeSchedule(const Json& c) {
  validateScheduleCondition(c);
  auto text=conditionText(c);
  text[0]=std::toupper(static_cast<unsigned char>(text[0]));
  return text;
}
std::string describeDuration(long long seconds) {
  std::vector<std::string> parts;
  for(const auto& [size,unit]:{std::pair{3600LL,"h"},std::pair{60LL,"m"},std::pair{1LL,"s"}}) {
    if(seconds>=size)parts.push_back(std::to_string(seconds/size)+unit);
    seconds%=size;
  }
  return parts.empty()?"0s":joined(parts," ");
}
std::string describeInterval(long long seconds) { return seconds?"every "+describeDuration(seconds):"once"; }
Json defaultSchedules(){return {{"version",1},{"enabled",true},{"rules",Json::array()}};}
void validateSchedules(const Json& config) {
  require(config.value("version",0)==1 && config.at("enabled").is_boolean() && config.at("rules").is_array() && config["rules"].size()<=128,"Invalid schedules");
  if(config.contains("location")) {
    const auto& loc=config["location"];require(loc.is_object(),"Invalid schedule location");
    for(const auto* key:{"latitude","longitude"}) {const auto& v=loc.at(key);const auto limit=std::string(key)=="latitude"?90.:180.;require(v.is_number() && std::isfinite(v.get<double>()) && std::abs(v.get<double>())<=limit,"Invalid latitude or longitude");}
  }
  std::set<std::string> ids;
  for(const auto& rule:config["rules"]) {
    require(rule.is_object() && text(rule.at("id"),128) && ids.insert(rule.at("id")).second,"Schedule IDs must be unique");
    require(rule.value("enabled",Json(true)).is_boolean(),"Rule enabled must be boolean");
    validateScheduleCondition(rule.at("when"));
    require(rule.contains("path")!=rule.contains("bucket"),"Rule needs exactly one wallpaper or bucket");
    if(rule.contains("path"))require(text(rule["path"],4096) && fs::path(rule["path"].get<std::string>()).is_absolute(),"Rule wallpaper must be absolute");
    if(rule.contains("bucket"))require(text(rule["bucket"],128),"Invalid rule bucket");
    require(integer(rule.value("interval_seconds",Json(0)),0,31536000),"Rule interval must be 0–31536000 seconds");
    require(validMode(rule.value("mode","cover")),"Invalid schedule fit mode");
    const auto outputs=rule.value("outputs",Json::array());require(outputs.is_array() && outputs.size()<=64,"Invalid schedule outputs");
    for(const auto& output:outputs)require(text(output),"Invalid schedule output");
    const auto target=rule.value("target","desktop");
    require(target=="desktop" || target=="lockscreen" || target=="greeter","Unknown rule target");
    if(target!="desktop") {
      require(outputs.empty(),"Lock and login rules cannot select individual displays");
      require(rule.value("bucket","")!="all","Reserve a named bucket for this screen");
    }
    if(rule.contains("cadence")) {
      const auto cadence=rule.at("cadence");
      require(target!="desktop" && rule.contains("bucket") && !rule.value("interval_seconds",0) &&
              (cadence=="daily" || cadence=="session" || (cadence=="unlock" && target=="lockscreen")),
              "Choose either a screen event or an interval for a screen bucket");
    }
  }
}
Json loadSchedules() {const auto path=settingsPath("schedules.toml");if(!fs::exists(path))return defaultSchedules();auto c=readSettings(path);validateSchedules(c);return c;}
void saveSchedules(const Json& config){validateSchedules(config);writeSettings(settingsPath("schedules.toml"),config);}
Json matchingSchedule(const Json& config,const ScheduleContext& ctx,const std::string& output,const std::string& target) {
  if(!config.value("enabled",true))return Json::object();
  for(const auto& rule:config["rules"]) {
    if(rule.value("target","desktop")!=target)continue;
    const auto outputs=rule.value("outputs",std::vector<std::string>{});
    if(rule.value("enabled",true) && (outputs.empty() || std::ranges::find(outputs,output)!=outputs.end()) && matchesSchedule(rule["when"],ctx))return rule;
  }
  return Json::object();
}
std::optional<int> solarMinute(const std::tm& date,double latitude,double longitude,bool sunrise) {
  // NOAA's sunrise equation, zenith 90.833 degrees (refraction + solar radius).
  constexpr double pi=3.14159265358979323846;const auto rad=[&](double x){return x*pi/180.;};const auto deg=[&](double x){return x*180./pi;};
  const auto norm=[](double x,double period){return std::fmod(std::fmod(x,period)+period,period);};
  const double lngHour=longitude/15.,t=date.tm_yday+1+((sunrise?6.:18.)-lngHour)/24.;
  const double mean=.9856*t-3.289,L=norm(mean+1.916*std::sin(rad(mean))+.020*std::sin(2*rad(mean))+282.634,360.);
  double ra=norm(deg(std::atan(.91764*std::tan(rad(L)))),360.);ra+=(std::floor(L/90.)*90.-std::floor(ra/90.)*90.);ra/=15.;
  const double sinDec=.39782*std::sin(rad(L)),cosDec=std::cos(std::asin(sinDec));
  const double cosine=(std::cos(rad(90.833))-sinDec*std::sin(rad(latitude)))/(cosDec*std::cos(rad(latitude)));
  if(!std::isfinite(cosine) || cosine>1 || cosine< -1)return {};
  const double angle=(sunrise?360.-deg(std::acos(cosine)):deg(std::acos(cosine)))/15.;
  const double utc=norm(angle+ra-.06571*t-6.622-lngHour,24.);
  return static_cast<int>(norm(std::round(utc*60.)+date.tm_gmtoff/60.,1440.));
}
ScheduleContext scheduleContext(const Json& config,const std::vector<std::string>& outputs,std::time_t now,const fs::path& powerRoot) {
  ScheduleContext ctx;localtime_r(&now,&ctx.local);ctx.outputs=outputs;
  if(config.contains("location")){const auto& loc=config["location"];ctx.sunrise=solarMinute(ctx.local,loc["latitude"],loc["longitude"],true);ctx.sunset=solarMinute(ctx.local,loc["latitude"],loc["longitude"],false);}
  std::error_code ec;int total=0,count=0;bool supply=false,external=false,batteryDischarging=false,batteryCharging=false;
  for(fs::directory_iterator it(powerRoot,ec),end;!ec && it!=end;it.increment(ec)) {
    const auto path=it->path();const auto type=read(path/"type");
    try {
      if(type=="Battery") {
        if(read(path/"present")=="0")continue;
        const auto capacity=std::stoi(read(path/"capacity"));if(capacity>=0 && capacity<=100){total+=capacity;++count;}
        const auto status=read(path/"status");batteryDischarging|=status=="Discharging";batteryCharging|=status=="Charging" || status=="Full";
      }else {const auto online=read(path/"online");if(online=="0" || online=="1"){supply=true;external|=online=="1";}}
    }catch(...){}
  }
  if(count)ctx.battery=total/count;
  if(supply)ctx.externalPower=external;else if(batteryDischarging || batteryCharging)ctx.externalPower=!batteryDischarging;
  // Weather snapshots are refreshed by the daemon or the explicit refresh command.
  try {
    const auto path=cachePath()/"weather.json";
    if(config.contains("location") && fs::exists(path) && fs::file_size(path)<65536) {
      const auto snapshot=Json::parse(std::ifstream(path));
      const auto age=now-snapshot.value("updated_at",0LL);
      if(snapshot.value("location",Json::object())==config["location"] && age>=0 && age<3600)ctx.weather=snapshot.value("weather","");
    }
  }catch(...){}
  return ctx;
}
}
