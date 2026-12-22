#include "recognizer.hpp"
#include "finish_notice.hpp"
#include "course.hpp"
#include "discord.hpp"
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#else
#include <unistd.h>
#include <cstring>
#endif
#include <chrono>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <random>
#include <algorithm>
#include <filesystem>
using namespace mk;
static void require(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
static void course_test(){
 require(course_discord_name("3DSレインボーロード")=="3ds虹","3DS Rainbow Road Discord alias");
 require(course_discord_name("ウォーターパーク")=="ウォタパ","Water Park Discord alias");
 require(course_discord_name("ドーナツへいや3")=="へいや","Donut Plains 3 Discord alias");
 require(course_discord_name("ムーンリッジ&ハイウェイ")=="ムーンリッジ","Moonview Highway Discord alias");
 require(course_discord_name("Wiiレインボーロード")=="Wiiレインボーロード","Other course Discord name unchanged");
 for(const auto& course:COURSE_NAMES)require(course_from_ocr(course).value_or("")==course,"Canonical course round trip");
 size_t deletion_cases=0;
 for(const auto& course:COURSE_NAMES){
  size_t start=0;
  for(const char* prefix:{"3DS","64","GBA","Wii","SFC","DS"})if(course.rfind(prefix,0)==0){start=std::string(prefix).size();break;}
  for(size_t i=start;i<course.size();){
   unsigned char c=static_cast<unsigned char>(course[i]);size_t n=c<0x80?1:(c<0xe0?2:(c<0xf0?3:4));
   auto damaged=course;damaged.erase(i,n);auto found=course_from_ocr(damaged);
   if(found&&*found!=course){std::cerr<<"Wrong course after deletion: "<<course<<" -> "<<damaged<<" -> "<<*found<<'\n';throw std::runtime_error("Course deletion must recover or hold, never select another course");}
   ++deletion_cases;i+=n;
  }
 }
 std::cout<<"PASS: "<<deletion_cases<<" single-character deletion cases recover or hold\n";
 require(course_from_ocr("スカイガーデン").value_or("")=="スカイガーデン","Normal Sky Garden must not become GBA");
 require(course_from_ocr("GBA スカイガーデン").value_or("")=="GBAスカイガーデン","GBA Sky Garden with hardware prefix");
 require(course_from_ocr("スカイ\nガーデン").value_or("")=="スカイガーデン","Normal Sky Garden with OCR whitespace");
 require(course_from_ocr("GBA　スカイガーデソ").value_or("")=="GBAスカイガーデン","Noisy GBA title must not become normal");
 require(course_from_ocr("スカイガーデソ").value_or("")=="スカイガーデン","Noisy normal title must not become GBA");
 require(!course_from_ocr(""),"Empty OCR cannot select a course");
 for(const auto& text:{"ベビィパーク","GCベビィパーク","GC ベビーパーク","GCベビイパーク","GCベビイバーク","ベビーパーク","ベビイバーク","ＧＣ　ベビィパーク"}){
  require(course_from_ocr(text).value_or("")=="ベビィパーク","Baby Park OCR variants must not become Daisy Cruiser");
 }
 for(const auto& text:{"GCビーク","GCベーク","GCクー","GC","パーク","クーザー","ーーー","GBAデイジークルーザー"}){
  require(!course_from_ocr(text),"Insufficient or conflicting course text must hold");
 }
 require(course_from_ocr("GC デイジークルーザー").value_or("")=="デイジークルーザー","Actual Daisy Cruiser remains valid");
 require(course_from_ocr("GCデイジークルーザ一").value_or("")=="デイジークルーザー","Daisy Cruiser OCR variant");
 require(course_from_ocr("マリオサーキット3").value_or("")=="SFCマリオサーキット3","SFC Mario Circuit 3 without prefix");
 require(course_from_ocr("SFC マリオサーキット3").value_or("")=="SFCマリオサーキット3","SFC Mario Circuit 3 with prefix");
 require(course_from_ocr("5FCマリオサーキット3").value_or("")=="SFCマリオサーキット3","SFC Mario Circuit 3 with misread prefix");
 require(course_from_ocr("マリオサーキット").value_or("")=="マリオサーキット","Normal Mario Circuit remains valid");
 require(!course_from_ocr("デイジークルキット"),"Ambiguous course hybrid must hold");
 CourseGate cg;
 require(!cg.observe(std::nullopt,100),"Null course cannot send");
 require(!cg.observe(std::string("ワリオスタジアム"),200),"Single frame cannot send");
 auto sent=cg.observe(std::string("ワリオスタジアム"),300);
 require(sent.has_value()&&*sent=="ワリオスタジアム","Stable course must send");
 require(!cg.observe(std::string("ワリオスタジアム"),400),"Duplicate course cannot send");
 require(!cg.observe(std::string("ニンニンドージョー"),500),"Changed course needs a stable frame");
 sent=cg.observe(std::string("ニンニンドージョー"),600);
 require(sent.has_value()&&*sent=="ニンニンドージョー","Changed course after disconnect must send");
 require(!cg.observe(std::string("ニンニンドージョー"),700),"Changed course must only send once");
 CourseRecognizer cr;
 std::vector<std::pair<std::string,std::string>> tests={
  {"C:\\Users\\koto\\Downloads\\Screenshot 2026-09-05 22-36-24.png","ワリオスタジアム"},
  {"C:\\Users\\koto\\Downloads\\Screenshot 2026-09-05 22-38-27.png","ニンニンドージョー"},
  {"C:\\Users\\koto\\Downloads\\Screenshot 2026-09-05 22-38-49.png","カラカラさばく"},
  {"C:\\Users\\koto\\Downloads\\Screenshot 2026-09-06 15-05-28.png","シャーベットランド"},
  {"C:\\Users\\koto\\Downloads\\Screenshot 2026-09-06 15-05-39.png","ツルツルツイスター"},
  {"C:\\Users\\koto\\Downloads\\Screenshot 2026-09-06 15-05-49.png","ネオクッパシティ"}
 };
 for(auto& t:tests){
  if(std::filesystem::exists(std::filesystem::u8path(t.first))){
   auto im=read_image(t.first);
   require(cr.is_course_screen(im),"Must detect course screen");
   auto res=cr.recognize(im);
   if(!res.has_value()||*res!=t.second){
    std::cerr<<"FAIL: "<<t.first<<"\n  expected="<<t.second<<"\n  got="<<(res.has_value()?*res:"<nullopt>")<<"\n";
   }
   require(res.has_value()&&*res==t.second,"Course name match");
  }
 }
 std::cout<<"PASS: 96 course names, Baby Park OCR variants, unknown hold, Sky Garden distinction, Discord aliases, course gate and real-image OCR\n";
}
static void self_test(){
 require(is_twelfth_finish_notice_text("順位が確定したので レースを終了しました"),"Exact 12th finish notice");
 require(is_twelfth_finish_notice_text("順位が確定したので\nレースを終了しました"),"OCR newline in 12th finish notice");
 require(!is_twelfth_finish_notice_text("順位が確定したので レースを終了しましたか"),"Reject non-notice text");
 Result no,r;r.visible=r.valid=true;r.ranks={2,4,5,6,11,12};
 require(r.text()=="24561112","Multi-digit ranks");
 Gate g;require(!g.observe(r,100),"Startup cannot send");
 for(uint64_t t=200;t<=3500;t+=100)require(!g.observe(no,t),"Blank cannot send");
 require(g.armed(),"Arm after absent screen");
 require(!g.observe(r,3600)&&!g.observe(r,3630),"Wait for 2 stable frames >= 50ms");
 require(g.observe(r,3660).value_or("")=="24561112","Stable result");
 for(uint64_t t=4000;t<10000;t+=125)require(!g.observe(r,t),"Duplicate result");
 auto different=r;different.ranks={1,2,3,4,5,6};
 for(uint64_t t=10000;t<12000;t+=125)require(!g.observe(different,t),"Reordered total cannot send");
 for(uint64_t t=12000;t<=15300;t+=100)g.observe(no,t);
 g.observe(r,15400);require(bool(g.observe(r,15460)),"Identical ranks in next race must send");
 g.reset();for(uint64_t t=100;t<=3400;t+=100)g.observe(no,t);
 auto clustered=r;clustered.deduced_by_enemy_cluster=true;
 require(!g.observe(clustered,3500)&&!g.observe(clustered,3560),"Clustered deduction waits >= 120ms");
 require(g.observe(clustered,3630).value_or("")=="24561112","Clustered deduction sends after 120ms");
 g.reset();for(uint64_t t=100;t<=3400;t+=100)g.observe(no,t);
 auto invalid=r;invalid.valid=false;
 for(uint64_t t=3500;t<4500;t+=125)require(!g.observe(invalid,t),"Ambiguous frame");
 g.observe(r,4600);g.observe(different,4725);require(!g.observe(r,4850),"Unstable candidate");
 require(!g.observe(r,10000),"Long frame gap cannot prove stability");
 require(valid_webhook(L"https://discord.com/api/webhooks/123/abc_DEF-123"),"Valid URL");
 require(valid_webhook(L"itf:https://example.com/api/v1/sokuji/ingest|778262385021550652|0123456789abcdef"),"Valid ITF direct destination");
 require(!valid_webhook(L"itf:http://example.com/api/v1/sokuji/ingest|778262385021550652|0123456789abcdef"),"ITF direct endpoint requires HTTPS");
 require(!valid_webhook(L"https://discord.com.evil.example/api/webhooks/123/abc"),"Host validation");
 require(!valid_webhook(L"http://discord.com/api/webhooks/123/abc"),"HTTPS required");
 Gate missing_gate;Result missing;missing.visible=true;missing.anchors=missing.pluses=12;missing.ranks={1,2,3,4,5};
 for(uint64_t t=100;t<=3400;t+=100)missing_gate.observe(no,t);
 require(!missing_gate.observe(missing,3500)&&!missing_gate.observe(missing,3750)&&!missing_gate.observe(missing,4000),"Wait before missing-member notification");
 require(missing_gate.observe(missing,4250).value_or("")=="6人見つかりません","Missing-member notification");
 require(!missing_gate.observe(missing,4500)&&!missing_gate.manual(missing),"No duplicate errors");
 Gate manual;require(manual.manual(r).value_or("")=="24561112","Manual snapshot bypasses startup wait");manual.pause();require(!manual.manual(r),"Stop/start preserves lock");
 Gate quick_finish; for(uint64_t t=100;t<=3400;t+=100)quick_finish.observe(no,t);
 auto twelfth=r;twelfth.twelfth_finished=true;
 require(quick_finish.observe(twelfth,3500).value_or("")=="24561112","12th finish notice sends on first frame");
 course_test();
 std::cout<<"PASS: rank encoding, startup guard, stability, duplicate lock, totals, rearm, ambiguity, frame gaps, URL validation, course detection\n";
}
static void image_tests(const Recognizer& recognizer,const Image& original){
 auto im=resize(original,width,height);
 require(recognizer.read(im).valid,"Reference not recognized");
 auto start=std::chrono::steady_clock::now();
 auto expected=recognizer.read(im);
 std::cout<<"Normalized frame analysis ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count()<<'\n';
 for(auto size:std::vector<std::pair<int,int>>{{1280,720},{1920,1080},{2560,1440},{3840,2160}}){
  auto r=recognizer.read(resize(original,size.first,size.second));require(r.valid&&r.text()=="24561112","Resolution variant");
 }
 auto counting=im;
 std::mt19937 rng(42);
 for(int y=70;y<1005;y++)for(int x=1615;x<1840;x++)for(int c=0;c<3;c++)counting.at(x,y)[c]=uint8_t(rng()%256);
 require(recognizer.read(counting).valid,"Changing point counters should be ignored");
 auto totals=im;
 for(int y=70;y<1005;y++)for(int x=1580;x<1613;x++)for(int c=0;c<3;c++)totals.at(x,y)[c]=30;
 require(!recognizer.read(totals).valid,"Totals without plus signs must not send");
 require(!recognizer.read(Image(width,height)).visible,"Blank screen must not be a result");
 auto dull=im;
 for(size_t i=0;i<dull.pixels.size();i+=4)for(int c=0;c<3;c++)dull.pixels[i+c]=uint8_t(im.pixels[i+c]*.82+12);
 require(recognizer.read(dull).valid,"Brightness variant");
 // Deliberately contradictory registration must hold rather than pick six.
 auto contested=recognizer;
 contested.add_opponent(im,4);
 require(!contested.read(im).valid,"Opponent tie must prevent rank delivery");
 // Remove each letter separately; a neighbouring stem must not replace it.
 for(auto range:std::vector<std::pair<int,int>>{{1024,1032},{1032,1061},{1061,1082}}){
  auto damaged=im;
  for(int y=333;y<360;y++)for(int x=range.first;x<range.second;x++)std::copy_n(im.at(1118,y),4,damaged.at(x,y));
  auto r=recognizer.read(damaged);
  require(std::find(r.ranks.begin(),r.ranks.end(),4)==r.ranks.end(),"Missing I/T/F must not be replaced by another alignment");
  require(!r.valid,"Missing tag letter must prevent delivery");
 }
 auto paste=[](Image& to,const Image& from,int sx,int sy,int dx,int dy,int w,int h){for(int y=0;y<h;y++)for(int x=0;x<w;x++)std::copy_n(from.at(sx+x,sy+y),4,to.at(dx+x,dy+y));};
 // Synthetic fixtures exercise rank/tag independence, not unseen real-world footage.
 // Clear the local-player inversion before moving tags or changing selection.
 auto neutral=im;
 for(int y=112+78*5-34;y<112+78*5+34;y++)for(int x=830;x<1613;x++){
  auto p=im.at(x,y);auto q=neutral.at(x,y);auto v=uint8_t(255-(.114*p[0]+.587*p[1]+.299*p[2]));q[0]=q[1]=q[2]=v;
 }
 std::vector<int> order{1,2,3,4,5,6,7,8,9,10,11,12};
 for(int trial=0;trial<24;trial++){
  std::shuffle(order.begin(),order.end(),rng);std::vector<int> selected(order.begin(),order.begin()+6);std::sort(selected.begin(),selected.end());
  auto fixture=neutral;
  for(int row=0;row<12;row++){
   bool team=std::find(selected.begin(),selected.end(),row+1)!=selected.end();int sr=team?3:0;
   paste(fixture,im,1020,112+78*sr-22,1020,112+78*row-22,72,40);
  }
  int highlight=trial%12;
  for(int y=112+78*highlight-34;y<112+78*highlight+34;y++)for(int x=830;x<1613;x++){
   auto p=fixture.at(x,y);int v=int(.114*p[0]+.587*p[1]+.299*p[2]);p[0]=0;p[1]=p[2]=uint8_t(255-v);
  }
  auto result=recognizer.read(fixture);
  if(!result.valid||result.ranks!=selected){
   std::cerr<<"Synthetic trial="<<trial<<" highlight="<<highlight+1<<" ranks="<<result.text()<<" anchors="<<result.anchors<<" pluses="<<result.pluses<<'\n';
   for(int i=0;i<12;i++)std::cerr<<i+1<<" tag="<<result.tag[i]<<" initial="<<result.tag_initial[i]<<" rank="<<result.anchor[i]<<" plus="<<result.plus[i]<<'\n';
   throw std::runtime_error("Rank/highlight variant");
  }
 }
 for(int teamcount:{5,7}){
  auto fixture=neutral;
  for(int row=0;row<12;row++){int sr=row<teamcount?3:0;paste(fixture,im,1020,112+78*sr-22,1020,112+78*row-22,72,40);}
  require(!recognizer.read(fixture).valid,"Five or seven team members must not send");
 }
 std::cout<<"PASS: 4 resolutions, changing counters, no-plus totals, blank, brightness, 24 rank/highlight fixtures, 5/7-member rejection, opponent tie, aligned I/T/F rejection\n";
}
static void cluster_tests(const Recognizer& recognizer, const Image& original){
 auto im=resize(original,width,height);
 auto base=recognizer.read(im);
 require(base.valid && base.ranks.size()==6, "Cluster test reference image must be valid");
 int itf_row=-1, enemy_row=-1;
 for(int i=0;i<12;i++){
  if(std::find(base.ranks.begin(),base.ranks.end(),i+1)!=base.ranks.end()){
   if(itf_row<0 && base.tag[i]>=.78) itf_row=i;
  } else {
   if(enemy_row<0) enemy_row=i;
  }
 }
 require(itf_row>=0 && enemy_row>=0, "Need both ITF and enemy rows in reference image");

 auto paste=[](Image& to,const Image& from,int sx,int sy,int dx,int dy,int w,int h){
  for(int y=0;y<h;y++)for(int x=0;x<w;x++)std::copy_n(from.at(sx+x,sy+y),4,to.at(dx+x,dy+y));
 };
 auto make_neutral=[&](const Image& src){
  Image out=src;
  for(int row=0;row<12;row++){
   bool is_yel=false;
   int n=0;
   for(int y=112+78*row-25;y<112+78*row+25;y+=5){auto p=out.at(1130,y);if(p[2]>160&&p[1]>150&&p[0]<100)n++;}
   is_yel=(n>=6);
   if(is_yel){
    for(int y=112+78*row-34;y<112+78*row+34;y++)for(int x=830;x<1613;x++){
     auto p=out.at(x,y);auto v=uint8_t(255-(.114*p[0]+.587*p[1]+.299*p[2]));p[0]=p[1]=p[2]=v;
    }
   }
  }
  return out;
 };
 auto draw_outlier=[](Image& img,int row){
  const int cy=int(std::lround(112.0+78.0*row));
  for(int y=cy-16;y<=cy+16;y++)for(int x=1018;x<1160;x++){
   auto p=img.at(x,y);p[0]=p[1]=p[2]=35;p[3]=255;
  }
  for(int y=cy-11;y<=cy+11;y++){
   for(int x=1025;x<1065;x++){
    bool stripe=((x-1025)/6 + (y-(cy-11))/6)%2==0;
    uint8_t v=stripe?240:35;
    auto p=img.at(x,y);p[0]=p[1]=p[2]=v;
   }
  }
 };
 auto highlight_row=[](Image& img,int row){
  const int cy=int(std::lround(112.0+78.0*row));
  for(int y=cy-34;y<cy+34;y++)for(int x=830;x<1613;x++){
   auto p=img.at(x,y);int v=int(.114*p[0]+.587*p[1]+.299*p[2]);p[0]=0;p[1]=p[2]=uint8_t(255-v);
  }
 };

 auto neutral=make_neutral(im);
 auto build_fixture=[&](const std::vector<int>& itf_rows,const std::vector<int>& enemy_rows,const std::vector<int>& outlier_rows,int hl_row=-1){
  auto f=neutral;
  for(int r:itf_rows) paste(f,neutral,1015,int(std::lround(112.0+78.0*itf_row))-22,1015,int(std::lround(112.0+78.0*r))-22,150,44);
  for(int r:enemy_rows) paste(f,neutral,1015,int(std::lround(112.0+78.0*enemy_row))-22,1015,int(std::lround(112.0+78.0*r))-22,150,44);
  for(int r:outlier_rows) draw_outlier(f,r);
  if(hl_row>=0) highlight_row(f,hl_row);
  return f;
 };

 // 1) 5 ITF + 6 identical enemies + 1 distinct outlier -> deduced to 6 ranks
 {
  auto f=build_fixture({0,1,2,3,4},{5,6,7,8,9,10},{11});
  auto res=recognizer.read(f);
  require(res.valid && res.deduced_by_enemy_cluster && res.ranks==std::vector<int>({1,2,3,4,5,12}),
          "5 ITF + 6 enemies + 1 outlier must deduce 6 ranks");
 }
 // 2) 4 ITF + 6 identical enemies + 2 distinct outliers -> deduced to 6 ranks
 {
  auto f=build_fixture({0,2,4,6},{1,3,5,7,8,9},{10,11});
  auto res=recognizer.read(f);
  require(res.valid && res.deduced_by_enemy_cluster && res.ranks==std::vector<int>({1,3,5,7,11,12}),
          "4 ITF + 6 enemies + 2 outliers must deduce 6 ranks");
 }
 // 3) 5 ITF + 7 identical enemies -> must reject
 {
  auto f=build_fixture({0,1,2,3,4},{5,6,7,8,9,10,11},{});
  auto res=recognizer.read(f);
  require(!res.valid && !res.deduced_by_enemy_cluster, "5 ITF + 7 identical enemies must reject");
 }
 // 4) 5 ITF + 5 identical enemies + 2 distinct outliers -> must reject (no 6-enemy clique)
 {
  auto f=build_fixture({0,1,2,3,4},{5,6,7,8,9},{10,11});
  auto res=recognizer.read(f);
  require(!res.valid && !res.deduced_by_enemy_cluster, "5 ITF + 5 enemies + 2 outliers must reject");
 }
 // 5) 5 ITF + 6 identical enemies + 1 yellow-highlighted outlier -> must deduce 6 ranks
 {
  auto f=build_fixture({0,1,2,3,4},{5,6,7,8,9,10},{11},11);
  auto res=recognizer.read(f);
  require(res.valid && res.deduced_by_enemy_cluster && res.ranks==std::vector<int>({1,2,3,4,5,12}),
          "5 ITF + 6 enemies + 1 yellow outlier must deduce 6 ranks");
 }
 std::cout<<"PASS: enemy-6 clustering deduction (5+6+1, 4+6+2, 5+7 reject, 5+5+2 reject, yellow outlier)\n";
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
 CoInitializeEx(nullptr,COINIT_MULTITHREADED);
 std::vector<std::string> args;
 for(int i=0;i<argc;++i){
  int n=WideCharToMultiByte(CP_UTF8,0,argv[i],-1,nullptr,0,nullptr,nullptr);
  std::string s(n-1,0);WideCharToMultiByte(CP_UTF8,0,argv[i],-1,s.data(),n,nullptr,nullptr);
  args.push_back(s);
 }
#else
int main(int argc,char** argv){
 std::vector<std::string> args;
 for(int i=0;i<argc;++i)args.push_back(argv[i]);
#endif
 try {
  if(argc==2&&args[1]=="--self-test"){self_test();return 0;}
  if(argc==2&&args[1]=="--set-webhook-stdin"){
   std::string s;std::getline(std::cin,s);if(!s.empty()&&s.back()=='\r')s.pop_back();store_webhook(s);
#ifdef _WIN32
   SecureZeroMemory(s.data(),s.size());
#else
   memset(s.data(),0,s.size());
#endif
   std::cout<<"Webhook saved.\n";return 0;
  }
  if(argc==2&&args[1]=="--credential-check"){auto s=load_webhook_utf8();
#ifdef _WIN32
   SecureZeroMemory(s.data(),s.size());
#else
   memset(s.data(),0,s.size());
#endif
   std::cout<<"Webhook configured (URL hidden).\n";return 0;}
  if(argc>=4&&args[1]=="--calibrate"){
   auto src=read_image(args[2]);auto r=Recognizer::calibrate(src);r.save(args[3]);
   auto im=resize(src,width,height);auto atlas=crop(im,1015,150,130,65);save_image(atlas,args[3]+".tag.png");
   save_image(crop(im,1570,90,110,60),args[3]+".points.png");
   std::cout<<"Templates generated.\n";return 0;
  }
  if(argc==3&&args[1]=="--course-text"){
   auto course=course_from_ocr(args[2]);std::cout<<course.value_or("<hold>")<<'\n';return 0;
  }
  if(argc==3&&args[1]=="--course-image"){
   CourseRecognizer cr;auto im=read_image(args[2]);
   std::cout<<"is_course_screen="<<cr.is_course_screen(im)<<" raw=\""<<cr.ocr_raw(im)<<"\" course="<<cr.recognize(im).value_or("<hold>")<<'\n';
   return 0;
  }
  if(argc==6&&args[1]=="--add-opponent"){
   auto r=Recognizer::load(args[2]);r.add_opponent(read_image(args[3]),std::stoi(args[4]));r.save(args[5]);return 0;
  }
  if(argc>=4&&args[1]=="--read"){
   auto r=Recognizer::load(args[2]);auto im=read_image(args[3]);auto start=std::chrono::steady_clock::now();auto result=r.read(im);
   for(int i=0;i<12;i++)std::cout<<std::setw(2)<<i+1<<" tag="<<std::fixed<<std::setprecision(3)<<result.tag[i]<<" I="<<result.tag_initial[i]<<" T="<<result.tag_middle[i]<<" F="<<result.tag_final[i]<<" opponent="<<result.opponent[i]<<" rank="<<result.anchor[i]<<" plus="<<result.plus[i]<<'\n';
   std::cout<<"ranks="<<result.text()<<" valid="<<result.valid<<" anchors="<<result.anchors<<" pluses="<<result.pluses<<" ambiguous="<<result.ambiguous<<" deduced="<<result.deduced_by_enemy_cluster<<" ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count()<<'\n';
   if(argc==5&&args[4]=="--send"){
    require(result.valid,"Refusing to send invalid result");auto d=post_ranks(result.text());std::cout<<d.detail<<'\n';return d.ok?0:3;
   } return result.valid?0:2;
  }
  if(argc==4&&args[1]=="--image-tests"){image_tests(Recognizer::load(args[2]),read_image(args[3]));return 0;}
  if(argc==4&&args[1]=="--cluster-test"){cluster_tests(Recognizer::load(args[2]),read_image(args[3]));return 0;}
  std::cout<<"rank-tool --self-test | --calibrate IMAGE TEMPLATE | --read TEMPLATE IMAGE [--send] | --cluster-test TEMPLATE IMAGE | --set-webhook-stdin | --credential-check\n";
  return 1;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
