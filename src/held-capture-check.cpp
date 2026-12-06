#include "image.hpp"
#include "recognizer.hpp"
#include <windows.h>
#include <objbase.h>
#include <obs.h>
#include <chrono>
#include <thread>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <atomic>
namespace {
std::atomic<int> posts{0};
void require(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
void logger(int level,const char* fmt,va_list args,void*){char text[8192];vsnprintf(text,sizeof(text),fmt,args);std::string line=text;if(line.find("dry-run ranks=")!=std::string::npos)++posts;if(level<=LOG_INFO||line.find("mk-rank-sender")!=std::string::npos)std::cout<<line<<'\n';}
const char* name(void*){return "Held PNG fixture";}
void* create(obs_data_t*,obs_source_t* s){return s;}
void destroy(void*){}
}
int main(int argc,char** argv){
 if(argc!=6){std::cerr<<"held-capture-check OBS_DIR DLL DATA IMAGE EMPTY_TEST_CONFIG\n";return 1;}
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);base_set_log_handler(logger,nullptr);
 try{
  auto config=std::filesystem::u8path(argv[5]);require(!std::filesystem::exists(config),"Test config must be new");std::filesystem::create_directories(config);
  auto fixture=mk::resize(mk::read_image(std::string(argv[4])),1920,1080);mk::Image blank(1920,1080);
  // Retain the rank/name screen, but remove + signs to force the actual held path.
  for(int y=70;y<1005;y++)for(int x=1580;x<1613;x++){auto p=fixture.at(x,y);p[0]=p[1]=p[2]=30;p[3]=255;}
  auto result=mk::Recognizer::load(std::string(argv[3])+"/templates.mkr").read(fixture);
  require(result.visible&&!result.valid&&!result.message(),"Fixture must hold without generating a message");
  require(obs_startup("en-US",argv[5],nullptr),"OBS startup");obs_add_data_path((std::string(argv[1])+"/data/libobs/").c_str());
  const std::string graphics=std::string(argv[1])+"/bin/64bit/libobs-d3d11.dll";
  obs_video_info v{};v.graphics_module=graphics.c_str();v.fps_num=30;v.fps_den=1;v.base_width=v.output_width=1920;v.base_height=v.output_height=1080;v.output_format=VIDEO_FORMAT_NV12;v.colorspace=VIDEO_CS_709;v.range=VIDEO_RANGE_PARTIAL;v.scale_type=OBS_SCALE_BILINEAR;require(obs_reset_video(&v)==OBS_VIDEO_SUCCESS,"D3D startup");
  for(const auto* dependency:{"obs-frontend-api.dll","Qt6Core.dll","Qt6Gui.dll","Qt6Widgets.dll"}){
   auto path=mk::wide(std::string(argv[1])+"/bin/64bit/"+dependency);
   if(!LoadLibraryExW(path.c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH))throw std::runtime_error(std::string("Test dependency ")+dependency+" error="+std::to_string(GetLastError()));
  }
  const auto dll=std::filesystem::u8path(argv[2]).generic_u8string(),data=std::filesystem::u8path(argv[3]).generic_u8string();
  obs_module_t* module=nullptr;require(obs_open_module(&module,dll.c_str(),data.c_str())==MODULE_SUCCESS&&obs_init_module(module),"Plugin load");
  auto handle=GetModuleHandleW(L"mk-rank-sender.dll");auto offline=reinterpret_cast<void(*)()>(GetProcAddress(handle,"mk_test_offline"));auto start=reinterpret_cast<void(*)(obs_source_t*)>(GetProcAddress(handle,"mk_test_start"));require(offline&&start,"Test exports");offline();
  obs_source_info info{};info.id="held_fixture";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=OBS_SOURCE_ASYNC_VIDEO;info.get_name=name;info.create=create;info.destroy=destroy;obs_register_source(&info);
  auto source=obs_source_create_private("held_fixture","Held fixture",nullptr);auto filter=obs_source_create_private("mk_rank_sender","Held ranks",nullptr);require(source&&filter,"Sources");obs_source_filter_add(source,filter);obs_set_output_source(0,source);start(filter);
  auto pump=[&](mk::Image& pixels,int milliseconds){auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(milliseconds);while(std::chrono::steady_clock::now()<end){obs_source_frame frame{};frame.data[0]=pixels.pixels.data();frame.linesize[0]=1920*4;frame.width=1920;frame.height=1080;frame.format=VIDEO_FORMAT_BGRA;frame.timestamp=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());obs_source_output_video(source,&frame);std::this_thread::sleep_for(std::chrono::milliseconds(20));}};
  auto count=[&]{int n=0;auto dir=config/"mk-rank-sender"/"captures";if(std::filesystem::exists(dir))for(auto& e:std::filesystem::directory_iterator(dir))if(e.path().filename().u8string().find("-held.png")!=std::string::npos){auto saved=mk::read_image(e.path().wstring());require(saved.w==1920&&saved.h==1080,"Saved dimensions");require(saved.pixels==fixture.pixels,"Saved PNG must equal the held fixture");++n;}return n;};
  pump(blank,4500);require(count()==0,"Blank must not be captured");pump(fixture,1700);require(count()==1,"First held PNG must be saved without manual capture");
  auto properties=obs_source_properties(filter);auto state=obs_properties_get(properties,"status");require(state&&std::string(obs_property_description(state)).find("判定保留")!=std::string::npos,"UI state must remain held");obs_properties_destroy(properties);
  pump(fixture,4300);require(count()==2,"Continuous held screen must be throttled to two PNGs in six seconds");require(posts==0,"Held frames must not generate a message");
  obs_set_output_source(0,nullptr);obs_source_filter_remove(source,filter);obs_source_release(filter);obs_source_release(source);obs_shutdown();std::cout<<"PASS: actual OBS worker held state, automatic held PNG, exact pixels, 5s throttle, no blank capture, no delivery\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
