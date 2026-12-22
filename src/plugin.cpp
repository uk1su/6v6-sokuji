#include "recognizer.hpp"
#include "course.hpp"
#include "discord.hpp"
#include "control.hpp"
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#endif
#include <memory>
#include <stdexcept>
#include <cmath>
#include <obs-module.h>
#include <graphics/vec4.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <map>
#include <vector>
OBS_DECLARE_MODULE()
MODULE_EXPORT const char* obs_module_description(void){return "Mario Kart ITF. rank detection and Discord delivery";}
namespace {
void prune_captures(const std::filesystem::path& dir, size_t max_keep = 60){
 std::error_code ec;
 std::vector<std::filesystem::path> pngs;
 for(const auto& entry : std::filesystem::directory_iterator(dir, ec)){
  if(ec) break;
  if(entry.is_regular_file(ec) && entry.path().extension() == ".png")
   pngs.push_back(entry.path());
 }
 if(pngs.size() <= max_keep) return;
 std::sort(pngs.begin(), pngs.end());
 const size_t remove_count = pngs.size() - max_keep;
 for(size_t i = 0; i < remove_count; ++i)
  std::filesystem::remove(pngs[i], ec);
}
uint64_t now_ms(){return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
struct Filter;
std::mutex registry_mutex;
std::map<obs_source_t*,Filter*> registry;
std::atomic<bool> test_offline{false};
struct Filter {
 enum class CaptureStage { Wait, Rendered, Staged };
 obs_source_t* source=nullptr;
 gs_texrender_t* render=nullptr;
 gs_stagesurf_t* staging=nullptr;
 CaptureStage stage=CaptureStage::Wait;
 uint64_t staged_time=0;
 unsigned staged_gen=0;
 bool staged_manual=false;
 std::mutex mutex;
 std::condition_variable cv;
 std::thread worker;
 std::atomic<bool> busy{false},enabled{false},send{true},manual_requested{false},monitor{false};
 std::atomic<unsigned> generation{0};
 std::atomic<uint64_t> capture_interval_ms{180};
 bool stop=false,pending=false,pending_manual=false;
 mk::Image frame,recycle_buf;
 uint64_t frame_time=0,last_capture=0;
 std::string status="停止中",ranks,image_path,current_course,user_id;
 unsigned sent=0;
 unsigned pending_generation=0;
 void set_status(const std::string& s){std::lock_guard<std::mutex> guard(mutex);status=s;}
 void run(std::wstring template_path){
#ifdef _WIN32
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  CoInitializeEx(nullptr,COINIT_MULTITHREADED);
#endif
  try {
   auto recognizer=mk::Recognizer::load(template_path);mk::Gate gate;
   mk::CourseRecognizer course_rec;mk::CourseGate course_gate;
   if(!mk::CourseRecognizer::is_japanese_ocr_available()){
    blog(LOG_WARNING,"[mk-rank-sender] Windows Japanese OCR language pack is not installed; course auto-recognition is unavailable.");
    std::lock_guard<std::mutex> guard(mutex);
    if(current_course.empty()) current_course="（日本語OCR未導入）";
   }
   uint64_t last_held_capture=0;
   uint64_t first_result_ms=0, first_valid_ms=0;
   unsigned active_generation=generation.load();
   for(;;){
    mk::Image im;uint64_t timestamp;unsigned gen;bool manual;
    {
     std::unique_lock<std::mutex> lock(mutex);cv.wait(lock,[&]{return stop||pending;});if(stop)break;
     im=std::move(frame);timestamp=frame_time;gen=pending_generation;manual=pending_manual;pending=false;
    }
    auto recycle_and_finish=[&]{
     {
      std::lock_guard<std::mutex> lock(mutex);
      if(recycle_buf.pixels.empty() && !im.pixels.empty())
       recycle_buf=std::move(im);
     }
     busy=false;
    };
    if(gen!=active_generation){gate.pause();course_gate.reset();first_result_ms=0;first_valid_ms=0;capture_interval_ms.store(180,std::memory_order_relaxed);active_generation=gen;}
    if(generation.load()!=gen){recycle_and_finish();continue;}

    bool is_course=course_rec.is_course_screen(im);
    if(is_course){
     auto detected_course=course_rec.recognize(im);
     auto course_payload=course_gate.observe(detected_course,timestamp,enabled.load()&&!manual);
     if(manual)course_payload=course_gate.manual(detected_course);
     if(detected_course.has_value()){
      std::lock_guard<std::mutex> guard(mutex);
      current_course=*detected_course;
     }
     if(course_payload){
      const auto discord_course=mk::course_discord_name(*course_payload);
      if((send.load()||manual)&&!test_offline.load()){
       auto d=mk::post_ranks(discord_course);
       set_status((d.ok?"コース送信済み：":"コース送信を確認できません：")+discord_course+" / "+d.detail);
       blog(d.ok?LOG_INFO:LOG_WARNING,"[mk-rank-sender] course %s: %s",discord_course.c_str(),d.detail.c_str());
       if(d.ok){std::lock_guard<std::mutex> guard(mutex);++sent;}
      }else{
       set_status("コース検出："+discord_course+"（Discord送信OFF）");
       blog(LOG_INFO,"[mk-rank-sender] dry-run course=%s",discord_course.c_str());
      }
     }
    }

    mk::Result result=is_course ? mk::Result{} : recognizer.read(im);
    if(result.valid || (result.visible && result.anchors>=10 && result.pluses>=1)){course_gate.reset();}
    if(!result.visible && result.anchors<3){
     first_result_ms=0;
     first_valid_ms=0;
    }else{
     if(first_result_ms==0) first_result_ms=timestamp;
     if(result.valid && first_valid_ms==0) first_valid_ms=timestamp;
     if(enabled.load() && send.load() && !test_offline.load()) mk::prewarm_connection();
    }
    const uint64_t next_interval=
     ((is_course && !course_gate.locked()) || result.anchors>=3 || result.visible) ? 50ULL :
     (is_course ? 500ULL : 180ULL);
    capture_interval_ms.store(next_interval, std::memory_order_relaxed);
    auto payload=gate.observe(result,timestamp,enabled.load()&&!manual);
    if(manual&&!is_course)payload=gate.manual(result);
    monitor=gate.locked()||course_gate.locked();
    const bool held_capture=!manual&&!payload&&!is_course&&result.visible&&gate.armed()&&!result.valid&&enabled.load();
    // Save the first held frame immediately, then at most one per five seconds.
    // This only controls PNG output; it never changes the recognition/send gate.
    const bool save_held=held_capture&&(!last_held_capture||timestamp-last_held_capture>=5000);
    auto save_capture_png=[&](bool is_held)->std::string{
     std::string saved;
     try {
      char* config=obs_module_config_path("captures");
      if(config){
       std::filesystem::path dir=std::filesystem::u8path(config);bfree(config);std::filesystem::create_directories(dir);
       auto now_sc=std::chrono::system_clock::now();
       auto tt=std::chrono::system_clock::to_time_t(now_sc);
       auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now_sc.time_since_epoch())%1000;
       std::tm tm_buf{};
#ifdef _WIN32
       localtime_s(&tm_buf,&tt);
#else
       localtime_r(&tt,&tm_buf);
#endif
       char file[128];
       std::snprintf(file,sizeof(file),"%04d%02d%02d-%02d%02d%02d-%03d%s.png",
           tm_buf.tm_year+1900,tm_buf.tm_mon+1,tm_buf.tm_mday,
           tm_buf.tm_hour,tm_buf.tm_min,tm_buf.tm_sec,int(ms.count()),is_held?"-held":"");
       auto path=dir/file;mk::save_image(im,path.wstring());saved=path.u8string();
       prune_captures(dir, 60);
       if(is_held)blog(LOG_INFO,"[mk-rank-sender] held capture saved: %s",saved.c_str());
      }
     }catch(const std::exception& e){blog(LOG_WARNING,"[mk-rank-sender] capture save failed: %s",e.what());}
     return saved;
    };

    const bool needs_image_upload = payload && !result.valid;
    std::string saved_frame_path;
    if(needs_image_upload || (!payload && (manual||save_held))){
     if(save_held)last_held_capture=timestamp;
     saved_frame_path = save_capture_png(save_held);
     std::lock_guard<std::mutex> guard(mutex);
     if (payload) ranks = *payload;
     else if (manual && result.valid) ranks = result.text();
     if (!saved_frame_path.empty()) image_path = saved_frame_path;
    }

    if(payload){
     const int self_rank = result.valid ? result.self_rank : 0;
     std::string uid;
     const bool will_send = (send.load()||manual)&&!test_offline.load();
     {
      std::lock_guard<std::mutex> guard(mutex);
      uid = user_id;
      ranks = *payload;
      if (will_send) status = "送信中：" + *payload;
     }
     if(will_send){
      // Valid 6-player results do not need the ~2.5MB Base64 PNG upload; send text immediately.
      const uint64_t post_start = now_ms();
      auto d=mk::post_ranks(*payload, needs_image_upload ? saved_frame_path : std::string{}, self_rank, uid);
      const uint64_t post_end = now_ms();
      const uint64_t seen_to_send = first_result_ms ? (post_start - first_result_ms) : 0;
      const uint64_t valid_to_send = first_valid_ms ? (post_start - first_valid_ms) : 0;
      set_status((d.ok?"送信済み：":"送信を確認できません：")+*payload+" / "+d.detail);
      blog(d.ok?LOG_INFO:LOG_WARNING,"[mk-rank-sender] %s (self_rank=%d, user_id=%s): %s",payload->c_str(),self_rank,uid.c_str(),d.detail.c_str());
      blog(LOG_INFO,"[mk-rank-sender] timing: seen->send=%llums valid->send=%llums http=%llums",
           static_cast<unsigned long long>(seen_to_send),
           static_cast<unsigned long long>(valid_to_send),
           static_cast<unsigned long long>(post_end - post_start));
      if(d.ok){std::lock_guard<std::mutex> guard(mutex);++sent;}
     }else{
      set_status("テスト検出："+*payload+"（Discord送信OFF）");
      blog(LOG_INFO,"[mk-rank-sender] dry-run ranks=%s self_rank=%d user_id=%s",payload->c_str(),self_rank,uid.c_str());
     }
     if(!needs_image_upload){
      saved_frame_path = save_capture_png(false);
      std::lock_guard<std::mutex> guard(mutex);
      ranks = *payload;
      if(!saved_frame_path.empty()) image_path = saved_frame_path;
     }
    }else if(manual&&!is_course&&result.message()){set_status("撮影完了（同じリザルトのため再送信しません）");
    }else if(manual||(result.visible&&gate.armed()&&!result.valid&&enabled.load())){
     set_status("判定保留：ITF="+std::to_string(result.ranks.size())+"人 / 順位="+std::to_string(result.anchors)+"行 / 加算記号="+std::to_string(result.pluses)+"行");
    }
    recycle_and_finish();
   }
  }catch(const std::exception& e){set_status(std::string("エラー：")+e.what());blog(LOG_ERROR,"[mk-rank-sender] worker failed: %s",e.what());enabled=false;busy=false;}
#ifdef _WIN32
  CoUninitialize();
#endif
 }
};
const char* name(void*){return "マリカ順位送信（ITF.）";}
void update(void* data,obs_data_t* s){
 auto f=static_cast<Filter*>(data);
 bool send=obs_data_get_bool(s,"send");
 bool changed=f->send.exchange(send)!=send;
 if(changed){++f->generation;f->set_status("設定変更：リザルト以外の画面を3秒映してください");}
}
void defaults(obs_data_t* s){obs_data_set_default_bool(s,"send",true);}
bool refresh(obs_properties_t*,obs_property_t*,void*){return true;}
bool reset(obs_properties_t*,obs_property_t*,void* data){auto f=static_cast<Filter*>(data);++f->generation;f->set_status("再待機：リザルト以外の画面を3秒映してください");return true;}
obs_properties_t* properties(void* data){
 auto p=obs_properties_create();
 obs_properties_add_text(p,"help","16:9の元ゲーム映像に追加。タグは ITF. 固定。黄色い行にも対応。まず送信OFFで確認してください。",OBS_TEXT_INFO);
 obs_properties_add_bool(p,"send","自動検出の順位をDiscordへ送信（撮影ボタンは常に送信）");
 std::string state="未作成";if(data){auto f=static_cast<Filter*>(data);std::lock_guard<std::mutex> lock(f->mutex);state=f->status;}
 obs_properties_add_text(p,"status",state.c_str(),OBS_TEXT_INFO);
 obs_properties_add_button(p,"refresh","状態を更新",refresh);
 obs_properties_add_button(p,"reset","読み取りを再待機",reset);
 obs_properties_add_text(p,"note","同じ結果は1回だけ送信。起動・設定変更後は結果以外の画面が3秒必要です。通信失敗時はDiscordを確認してください。",OBS_TEXT_INFO);
 return p;
}
void* create(obs_data_t* s,obs_source_t* source){
 try {
  auto f=std::make_unique<Filter>();f->source=source;update(f.get(),s);
  char* path=obs_module_file("templates.mkr");if(!path){blog(LOG_ERROR,"[mk-rank-sender] templates.mkr not found");return nullptr;}
  auto wpath=mk::wide(path);bfree(path);
  f->worker=std::thread([ptr=f.get(),wpath]{ptr->run(wpath);});{std::lock_guard<std::mutex> lock(registry_mutex);registry[source]=f.get();}return f.release();
 }catch(const std::exception& e){blog(LOG_ERROR,"[mk-rank-sender] create failed: %s",e.what());return nullptr;}
}
void destroy(void* data){
 auto f=static_cast<Filter*>(data);{std::lock_guard<std::mutex> lock(registry_mutex);registry.erase(f->source);}{std::lock_guard<std::mutex> lock(f->mutex);f->stop=true;}f->cv.notify_all();
 if(f->worker.joinable())f->worker.join();
 obs_enter_graphics();if(f->staging)gs_stagesurface_destroy(f->staging);if(f->render)gs_texrender_destroy(f->render);obs_leave_graphics();delete f;
}
void render(void* data,gs_effect_t*){
 auto f=static_cast<Filter*>(data);auto parent=obs_filter_get_parent(f->source);auto target=obs_filter_get_target(f->source);
 if(!parent||!target)return;
 auto t=now_ms();uint32_t w=obs_source_get_base_width(target),h=obs_source_get_base_height(target);
 try {
  if(f->stage==Filter::CaptureStage::Rendered){
   if(f->staging&&f->render){
    gs_stage_texture(f->staging,gs_texrender_get_texture(f->render));
    f->stage=Filter::CaptureStage::Staged;
   }else{
    f->stage=Filter::CaptureStage::Wait;
    f->busy=false;
   }
  }else if(f->stage==Filter::CaptureStage::Staged){
   f->stage=Filter::CaptureStage::Wait;
   uint8_t* pixels=nullptr;uint32_t stride=0;
   if(f->staging&&gs_stagesurface_map(f->staging,&pixels,&stride)){
    mk::Image im;
    {
     std::lock_guard<std::mutex> lock(f->mutex);
     if(!f->recycle_buf.pixels.empty()){
      im=std::move(f->recycle_buf);
     }
    }
    const size_t totalBytes=size_t(mk::width)*size_t(mk::height)*4;
    if(im.w!=mk::width||im.h!=mk::height||im.pixels.size()!=totalBytes){
     im.w=mk::width;im.h=mk::height;im.pixels.resize(totalBytes);
    }
    if(stride==uint32_t(mk::width*4)){
     std::memcpy(im.pixels.data(),pixels,totalBytes);
    }else{
     for(int y=0;y<mk::height;y++)std::memcpy(im.at(0,y),pixels+size_t(y)*stride,mk::width*4);
    }
    gs_stagesurface_unmap(f->staging);
    {std::lock_guard<std::mutex> lock(f->mutex);f->frame=std::move(im);f->frame_time=f->staged_time;f->pending_generation=f->staged_gen;f->pending_manual=f->staged_manual;f->pending=true;}
    f->cv.notify_one();
   }else{
    f->busy=false;
   }
  }else{
   const uint64_t interval=f->capture_interval_ms.load(std::memory_order_relaxed);
   if((f->enabled.load(std::memory_order_relaxed)||f->monitor.load(std::memory_order_relaxed)||f->manual_requested.load(std::memory_order_relaxed))&&w&&h&&(f->manual_requested.load(std::memory_order_relaxed)||t-f->last_capture>=interval)&&!f->busy.exchange(true)){
    f->last_capture=t;
    bool manual=f->manual_requested.exchange(false);unsigned gen=f->generation.load();
    // Calibration uses the uncropped 16:9 source, irrespective of OBS canvas/preview size.
    if(std::abs(double(w)/h-16.0/9.0)>.03){f->set_status("元映像が16:9ではありません。クロップより前に配置してください。");f->busy=false;}
    else{
     if(!f->render)f->render=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
     if(!f->staging)f->staging=gs_stagesurface_create(mk::width,mk::height,GS_BGRA);
     if(!f->render||!f->staging)throw std::runtime_error("GPU staging creation failed");
     gs_texrender_reset(f->render);
     if(gs_texrender_begin(f->render,mk::width,mk::height)){
      gs_blend_state_push();gs_blend_function(GS_BLEND_ONE,GS_BLEND_ZERO);
      vec4 clear{};gs_clear(GS_CLEAR_COLOR,&clear,0,0);gs_ortho(0,float(w),0,float(h),-100,100);
      obs_source_skip_video_filter(f->source);
      gs_blend_state_pop();gs_texrender_end(f->render);
      f->staged_time=t;f->staged_gen=gen;f->staged_manual=manual;
      f->stage=Filter::CaptureStage::Rendered;
     }else f->busy=false;
    }
   }
  }
 }catch(const std::exception& e){f->stage=Filter::CaptureStage::Wait;f->set_status(std::string("映像取得エラー：")+e.what());f->busy=false;}
 obs_source_skip_video_filter(f->source);
}
}
namespace mk {
Snapshot snapshot(obs_source_t* source){
 std::lock_guard<std::mutex> lock(registry_mutex);auto it=registry.find(source);if(it==registry.end())return {};
 auto f=it->second;std::lock_guard<std::mutex> guard(f->mutex);return {true,f->enabled.load(),f->busy.load()||f->manual_requested.load(),f->status,f->ranks,f->image_path,f->current_course,f->sent};
}
void start(obs_source_t* source){std::lock_guard<std::mutex> lock(registry_mutex);auto it=registry.find(source);if(it!=registry.end()){auto f=it->second;++f->generation;f->enabled=true;f->set_status("読み取り中：リザルト以外の画面を3秒映してください");}}
void stop(obs_source_t* source){std::lock_guard<std::mutex> lock(registry_mutex);auto it=registry.find(source);if(it!=registry.end()){auto f=it->second;++f->generation;f->enabled=false;f->manual_requested=false;f->set_status("停止中（送信処理中の場合は完了を待ちます）");}}
bool capture(obs_source_t* source){std::lock_guard<std::mutex> lock(registry_mutex);auto it=registry.find(source);if(it==registry.end())return false;auto f=it->second;if(f->manual_requested.exchange(true))return false;f->set_status("撮影待ち：対象の映像をOBSに表示してください");return true;}
void set_user_id(obs_source_t* source, const std::string& uid){std::lock_guard<std::mutex> lock(registry_mutex);auto it=registry.find(source);if(it==registry.end())return;auto f=it->second;std::lock_guard<std::mutex> guard(f->mutex);f->user_id=uid;}
}
MODULE_EXPORT void mk_test_start(obs_source_t* source){mk::start(source);}
MODULE_EXPORT void mk_test_offline(void){test_offline=true;}
MODULE_EXPORT void obs_module_post_load(void){blog(LOG_INFO,"[mk-rank-sender] v1.3.2 post_load begin; OBS=%s",obs_get_version_string()); try {mk::setup_dock();} catch(const std::exception& e){blog(LOG_ERROR,"[mk-rank-sender] dock exception: %s",e.what());}}
MODULE_EXPORT void obs_module_unload(void){mk::shutdown_dock();}
bool obs_module_load(void){
 obs_source_info info{};info.id="mk_rank_sender";info.type=OBS_SOURCE_TYPE_FILTER;info.output_flags=OBS_SOURCE_VIDEO;
 info.get_name=name;info.create=create;info.destroy=destroy;info.update=update;info.get_defaults=defaults;info.get_properties=properties;info.video_render=render;
 obs_register_source(&info);blog(LOG_INFO,"[mk-rank-sender] loaded v1.3.2");return true;
}

