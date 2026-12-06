#include "image.hpp"
#include "recognizer.hpp"
#include <windows.h>
#include <objbase.h>
#include <obs.h>
#include <graphics/vec4.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <iostream>
#include <cstdarg>
static mk::Image sample;
static gs_texture_t* texture=nullptr;
static std::atomic<bool> show{false};
static std::atomic<int> detected{0};
static void logger(int level,const char* fmt,va_list args,void*) {
 char text[8192];vsnprintf(text,sizeof(text),fmt,args);
 if(std::string(text).find("dry-run ranks=24561112")!=std::string::npos)detected++;
 if(level<=LOG_INFO)std::cout<<text<<'\n';
}
static const char* source_name(void*){return "Fixture";}
static void* create(obs_data_t*,obs_source_t*){return &sample;}
static void destroy(void*){}
static uint32_t get_width(void*){return mk::width;}
static uint32_t get_height(void*){return mk::height;}
static void draw(void*,gs_effect_t*) {
 if(!show)return;
 if(!texture){const uint8_t* p=sample.pixels.data();texture=gs_texture_create(sample.w,sample.h,GS_BGRA,1,&p,0);}
 gs_effect_t* effect=obs_get_base_effect(OBS_EFFECT_DEFAULT);
 gs_effect_set_texture(gs_effect_get_param_by_name(effect,"image"),texture);
 while(gs_effect_loop(effect,"Draw"))gs_draw_sprite(texture,0,0,0);
}
int wmain(int argc,wchar_t** argv){
 if(argc!=5&&argc!=6){std::cerr<<"obs-smoke OBS_DIR PLUGIN_DLL PLUGIN_DATA IMAGE [async]\n";return 1;}
 bool async=argc==6&&std::wstring(argv[5])==L"async";
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
 auto utf8=[](const std::wstring& w){int n=WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr);std::string r(n,0);WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),r.data(),n,nullptr,nullptr);return r;};
 base_set_log_handler(logger,nullptr);
 sample=mk::resize(mk::read_image(argv[4]),1920,1080);
 if(!obs_startup("en-US",nullptr,nullptr))return 2;
 obs_add_data_path(utf8(std::wstring(argv[1])+L"/data/libobs/").c_str());
 obs_video_info video{};video.adapter=0;video.graphics_module="libobs-d3d11";video.fps_num=30;video.fps_den=1;video.base_width=1920;video.base_height=1080;video.output_width=1920;video.output_height=1080;video.output_format=VIDEO_FORMAT_NV12;video.colorspace=VIDEO_CS_709;video.range=VIDEO_RANGE_PARTIAL;video.scale_type=OBS_SCALE_BILINEAR;
 if(obs_reset_video(&video)!=OBS_VIDEO_SUCCESS){obs_shutdown();return 3;}
 obs_module_t* module=nullptr;
 if(obs_open_module(&module,utf8(argv[2]).c_str(),utf8(argv[3]).c_str())!=MODULE_SUCCESS||!obs_init_module(module)){obs_shutdown();return 4;}
 obs_source_info info{};info.id="mk_fixture";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=async?OBS_SOURCE_ASYNC_VIDEO:(OBS_SOURCE_VIDEO|OBS_SOURCE_CUSTOM_DRAW);info.get_name=source_name;info.create=create;info.destroy=destroy;if(!async){info.get_width=get_width;info.get_height=get_height;info.video_render=draw;}obs_register_source(&info);
 auto source=obs_source_create_private("mk_fixture","Fixture",nullptr);
 auto filter=obs_source_create_private("mk_rank_sender","Ranks",nullptr);
 if(!source||!filter){obs_source_release(filter);obs_source_release(source);obs_shutdown();return 5;}
 obs_source_filter_add(source,filter);obs_set_output_source(0,source);
 auto settings=obs_data_create();obs_data_set_bool(settings,"send",false);obs_source_update(filter,settings);obs_data_release(settings);
 auto module_handle=GetModuleHandleW(L"mk-rank-sender.dll");auto begin=reinterpret_cast<void(*)(obs_source_t*)>(GetProcAddress(module_handle,"mk_test_start"));if(!begin)return 7;begin(filter);
 mk::Image blank(1920,1080);
 auto start=std::chrono::steady_clock::now();
 for(;;){
  auto time=std::chrono::steady_clock::now();auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(time-start).count();if(ms>=6700)break;
  show=ms>=4500;
  if(async){obs_source_frame frame{};frame.data[0]=show?sample.pixels.data():blank.pixels.data();frame.linesize[0]=1920*4;frame.width=1920;frame.height=1080;frame.format=VIDEO_FORMAT_BGRA;frame.timestamp=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());obs_source_output_video(source,&frame);}
  std::this_thread::sleep_for(std::chrono::milliseconds(33));
 }
 obs_set_output_source(0,nullptr);obs_source_filter_remove(source,filter);obs_source_release(filter);obs_source_release(source);
 obs_enter_graphics();if(texture)gs_texture_destroy(texture);obs_leave_graphics();obs_shutdown();
 std::cout<<"SMOKE detections="<<detected<<" expected=1\n";return detected==1?0:6;
}
