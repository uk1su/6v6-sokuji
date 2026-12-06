#include "image.hpp"
#include <windows.h>
#include <objbase.h>
#include <obs.h>
#include <QApplication>
#include <QWidget>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QPixmap>
#include <QPalette>
#include <chrono>
#include <thread>
#include <iostream>
#include <filesystem>
#include <stdexcept>
static const char* name(void*){return "映像キャプチャデバイス（テスト）";}
static void* create(obs_data_t*,obs_source_t* s){return s;}
static void destroy(void*){}
static void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
static void logger(int,const char* fmt,va_list args,void*){char text[8192];vsnprintf(text,sizeof(text),fmt,args);if(std::string(text).find("mk-rank-sender")!=std::string::npos)std::cout<<text<<'\n';}
// Default is offline. Passing --send exercises one real Discord POST.
int main(int argc,char** argv){
 if(argc!=7&&argc!=8){std::cerr<<"dock-check OBS_DIR PLUGIN_DLL DATA IMAGE TEST_CONFIG PREVIEW_PNG [--send]\n";return 1;}
 bool send=argc==8&&std::string(argv[7])=="--send";
 QApplication app(argc,argv);app.setStyle("Fusion");
 QPalette palette;palette.setColor(QPalette::Window,QColor(43,46,56));palette.setColor(QPalette::WindowText,Qt::white);palette.setColor(QPalette::Base,QColor(30,33,40));palette.setColor(QPalette::Text,Qt::white);palette.setColor(QPalette::Button,QColor(60,64,77));palette.setColor(QPalette::ButtonText,Qt::white);palette.setColor(QPalette::Highlight,QColor(50,100,170));palette.setColor(QPalette::Disabled,QPalette::ButtonText,QColor(130,135,145));app.setPalette(palette);
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);base_set_log_handler(logger,nullptr);
 try{
  auto image=mk::resize(mk::read_image(mk::wide(argv[4])),1920,1080);mk::Image blank(1920,1080);
  std::filesystem::create_directories(std::filesystem::u8path(argv[5]));require(obs_startup("ja-JP",argv[5],nullptr),"OBS startup");
  obs_add_data_path((std::string(argv[1])+"/data/libobs/").c_str());
  obs_video_info v{};v.graphics_module="libobs-d3d11";v.fps_num=30;v.fps_den=1;v.base_width=v.output_width=1920;v.base_height=v.output_height=1080;v.output_format=VIDEO_FORMAT_NV12;v.colorspace=VIDEO_CS_709;v.range=VIDEO_RANGE_PARTIAL;v.scale_type=OBS_SCALE_BILINEAR;require(obs_reset_video(&v)==OBS_VIDEO_SUCCESS,"D3D video startup");
  auto dll=std::filesystem::u8path(argv[2]).generic_u8string(),data=std::filesystem::u8path(argv[3]).generic_u8string();
  obs_module_t* module=nullptr;require(obs_open_module(&module,dll.c_str(),data.c_str())==MODULE_SUCCESS&&obs_init_module(module),"Plugin load");
  if(!send){auto offline=reinterpret_cast<void(*)()>(GetProcAddress(GetModuleHandleW(L"mk-rank-sender.dll"),"mk_test_offline"));require(offline!=nullptr,"Offline test switch");offline();}
  obs_source_info info{};info.id="mk_ui_fixture";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=OBS_SOURCE_ASYNC_VIDEO;info.get_name=name;info.create=create;info.destroy=destroy;obs_register_source(&info);
  auto source=obs_source_create("mk_ui_fixture",name(nullptr),nullptr,nullptr);obs_set_output_source(0,source);
  auto make=reinterpret_cast<QWidget*(*)()>(GetProcAddress(GetModuleHandleW(L"mk-rank-sender.dll"),"mk_test_dock"));require(make!=nullptr,"Dock factory");
  auto widget=make();widget->resize(360,660);widget->ensurePolished();
  auto select=widget->findChild<QComboBox*>("sourceSelect");auto start=widget->findChild<QPushButton*>("startButton");auto stop=widget->findChild<QPushButton*>("stopButton");auto capture=widget->findChild<QPushButton*>("captureButton");auto state=widget->findChild<QLabel*>("statusLabel");auto ranks=widget->findChild<QLabel*>("rankLabel");
  require(select&&start&&stop&&capture&&state&&ranks,"All dock controls present");select->setCurrentIndex(1);
  auto pump=[&](const mk::Image& pixels,int milliseconds){auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(milliseconds);while(std::chrono::steady_clock::now()<end){obs_source_frame frame{};frame.data[0]=const_cast<uint8_t*>(pixels.pixels.data());frame.linesize[0]=1920*4;frame.width=1920;frame.height=1080;frame.format=VIDEO_FORMAT_BGRA;frame.timestamp=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());obs_source_output_video(source,&frame);app.processEvents();std::this_thread::sleep_for(std::chrono::milliseconds(20));}};
  start->click();pump(blank,500);require(!start->isEnabled()&&stop->isEnabled(),"Start control");
  stop->click();pump(blank,300);require(start->isEnabled()&&!stop->isEnabled(),"Stop control");
  pump(image,300);capture->click();pump(image,6000);
  std::cout<<"Dock status: "<<state->text().toStdString()<<'\n';
  require(ranks->text()=="24561112","Capture classification");
  bool accepted=state->text().contains(send?"送信済み":"テスト検出");
  auto capture_dir=std::filesystem::u8path(argv[5])/"mk-rank-sender"/"captures";
  require(std::filesystem::exists(capture_dir)&&!std::filesystem::is_empty(capture_dir),"Captured image saved");
  require(widget->grab().save(QString::fromUtf8(argv[6])),"Dock screenshot");
  capture->click();pump(image,1000);require(state->text().contains("再送信しません"),"Duplicate manual capture suppressed");
  delete widget;obs_set_output_source(0,nullptr);obs_source_release(source);obs_shutdown();
  require(accepted,"Discord did not confirm delivery; inspect status above before retrying");
  std::cout<<"PASS: dock controls, start, stop, manual capture while stopped, PNG save, "<<(send?"Discord delivery":"offline delivery")<<", duplicate suppression\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
