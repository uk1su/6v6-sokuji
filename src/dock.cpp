#include "control.hpp"
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QClipboard>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QComboBox>
#include <QLabel>
#include <QTimer>
#include <QPointer>
#include <QLineEdit>
#include <QSettings>
#include <filesystem>
namespace {
constexpr char dock_id[]="mk-rank-sender-dock";

class RankDock:public QWidget {
 QComboBox* sources;
 QLineEdit* user_id_edit;
 QPushButton *begin,*end;
 QLabel *state,*rank,*count,*course;
 QTimer* timer;
 obs_weak_source_t* current=nullptr;
 QString last_copied_rank;
 QString last_copied_course;
 QString saved_source_uuid;
 bool has_last_snapshot = false;
 bool last_exists = false, last_running = false;
 std::string last_status, last_ranks, last_course;
 unsigned last_sent = 0;
 obs_source_t* current_filter()const{return current?obs_weak_source_get_source(current):nullptr;}
 void release_current(){if(current){obs_weak_source_release(current);current=nullptr;}}
 void stop_current(){auto f=current_filter();if(f){mk::stop(f);obs_source_release(f);}}
 static QString sanitize_user_id(QString raw) {
  raw = raw.trimmed();
  if(raw.startsWith("<@") && raw.endsWith('>')){
   raw = raw.mid(2, raw.size() - 3);
   if(raw.startsWith('!')) raw = raw.mid(1);
   raw = raw.trimmed();
  }
  while(raw.startsWith('@')) raw.remove(0, 1);
  raw = raw.trimmed();
  if(raw.isEmpty() || raw.size() > 64) return {};
  for(const QChar ch : raw){ if(ch.isSpace()) return {}; }
  return raw;
 }
 QString cleaned_user_id() const {
  return user_id_edit ? sanitize_user_id(user_id_edit->text()) : QString{};
 }
 QString load_lounge_user_id() const {
  char* path = obs_module_config_path("dock.json");
  if(!path) return {};
  std::filesystem::path ini_path;
  try {
   ini_path = std::filesystem::u8path(path).parent_path().parent_path() / "mk8dx-quickscore" / "settings.ini";
  } catch(...) {
   bfree(path);
   return {};
  }
  bfree(path);
  std::error_code ec;
  if(!std::filesystem::exists(ini_path, ec)) return {};
  QSettings s(QString::fromStdString(ini_path.u8string()), QSettings::IniFormat);
  return sanitize_user_id(s.value("discordUserId", "").toString());
 }
 QString effective_user_id() const {
  const QString own = cleaned_user_id();
  return own.isEmpty() ? load_lounge_user_id() : own;
 }
 void update_user_id_placeholder() {
  if(!user_id_edit) return;
  const QString lounge_uid = load_lounge_user_id();
  if(!lounge_uid.isEmpty()) {
   user_id_edit->setPlaceholderText(QString("ラウンジ設定を自動参照: %1").arg(lounge_uid));
  } else {
   user_id_edit->setPlaceholderText("Discordユーザー名 (例: uk.i) または数字ID");
  }
 }
 void push_user_id(){
  update_user_id_placeholder();
  auto f=current_filter();
  if(f){mk::set_user_id(f, effective_user_id().toStdString());obs_source_release(f);}
 }
 void load_dock_settings(){
  char* path=obs_module_config_path("dock.json");if(!path)return;
  auto settings=obs_data_create_from_json_file(path);
  if(settings){
   const QString uid=sanitize_user_id(QString::fromUtf8(obs_data_get_string(settings,"user_id")));
   if(!uid.isEmpty()&&user_id_edit) user_id_edit->setText(uid);
   const QString src=QString::fromUtf8(obs_data_get_string(settings,"source_uuid"));
   if(!src.isEmpty()) saved_source_uuid=src;
   obs_data_release(settings);
  }
  bfree(path);
  update_user_id_placeholder();
 }
 void store_selection(){
  char* path=obs_module_config_path("dock.json");if(!path)return;
  std::filesystem::create_directories(std::filesystem::u8path(path).parent_path());
  auto settings=obs_data_create();
  obs_data_set_string(settings,"source_uuid",sources->currentData().toString().toUtf8().constData());
  obs_data_set_string(settings,"user_id",cleaned_user_id().toUtf8().constData());
  obs_data_save_json_safe(settings,path,"tmp",nullptr);obs_data_release(settings);bfree(path);
 }
 obs_source_t* prepare(){
  auto uuid=sources->currentData().toString().toUtf8();auto source=obs_get_source_by_uuid(uuid.constData());
  if(!source){state->setText("映像ソースを選んでください。");return nullptr;}
  obs_source_t* filter=nullptr;
  obs_source_enum_filters(source,[](obs_source_t*,obs_source_t* f,void* ptr){if(std::string(obs_source_get_id(f))=="mk_rank_sender"&&!*static_cast<obs_source_t**>(ptr))*static_cast<obs_source_t**>(ptr)=obs_source_get_ref(f);},&filter);
  if(!filter){filter=obs_source_create("mk_rank_sender","即時集計",nullptr,nullptr);if(filter){obs_source_filter_add(source,filter);obs_source_filter_set_order(source,filter,OBS_ORDER_MOVE_BOTTOM);}}
  obs_source_release(source);
  if(!filter){state->setText("読み取りフィルターを作成できません。OBSログを確認してください。");return nullptr;}
  auto old=current_filter();if(old!=filter){if(old)mk::stop(old);release_current();current=obs_source_get_weak_source(filter);}obs_source_release(old);
  update_user_id_placeholder();
  mk::set_user_id(filter, effective_user_id().toStdString());
  try{store_selection();}catch(...){}
  return filter;
 }
 void refresh_sources(){
  const QSignalBlocker block_signals(sources);
  QString keep = !saved_source_uuid.isEmpty() ? saved_source_uuid : sources->currentData().toString();
  if(keep.isEmpty()){char* path=obs_module_config_path("dock.json");if(path){auto settings=obs_data_create_from_json_file(path);if(settings){keep=QString::fromUtf8(obs_data_get_string(settings,"source_uuid"));obs_data_release(settings);}bfree(path);}}
  if(!keep.isEmpty()) saved_source_uuid = keep;
  sources->clear();sources->addItem("映像ソースを選択",QString());
  obs_enum_sources([](void* ptr,obs_source_t* s){
   auto combo=static_cast<QComboBox*>(ptr);
   if(obs_source_get_type(s)==OBS_SOURCE_TYPE_INPUT&&(obs_source_get_output_flags(s)&OBS_SOURCE_VIDEO))combo->addItem(QString::fromUtf8(obs_source_get_name(s)),QString::fromUtf8(obs_source_get_uuid(s)));
   return true;
  },sources);
  int i=sources->findData(keep);if(i>=0)sources->setCurrentIndex(i);
 }
 void refresh(){
  auto f=current_filter();auto s=mk::snapshot(f);obs_source_release(f);
  if(s.exists){
   if(!s.ranks.empty()&&s.ranks!=last_copied_rank.toStdString()&&s.ranks!="6人見つかりません"){
    last_copied_rank=QString::fromUtf8(s.ranks);
    QApplication::clipboard()->setText(last_copied_rank);
   }
   if(!s.course.empty()&&s.course!=last_copied_course.toStdString()){
    last_copied_course=QString::fromUtf8(s.course);
    QApplication::clipboard()->setText(last_copied_course);
   }
  }
  if(!isVisible()) return;
  if(s.exists){
   if(!has_last_snapshot || !last_exists || s.status != last_status){
    state->setText(QString::fromUtf8(s.status));
    last_status = s.status;
   }
   if(!has_last_snapshot || !last_exists || s.ranks != last_ranks){
    rank->setText(s.ranks.empty()?"—":QString::fromUtf8(s.ranks));
    last_ranks = s.ranks;
   }
   if(!has_last_snapshot || !last_exists || s.sent != last_sent){
    count->setText(QString("送信数：%1").arg(s.sent));
    last_sent = s.sent;
   }
   if(!has_last_snapshot || !last_exists || s.course != last_course){
    course->setText(QString("コース：%1").arg(s.course.empty() ? "—" : QString::fromUtf8(s.course)));
    last_course = s.course;
   }
   if(!has_last_snapshot || !last_exists || s.running != last_running){
    begin->setEnabled(!s.running);end->setEnabled(s.running);
    sources->setEnabled(!s.running);
    last_running = s.running;
   }
  }else if(!has_last_snapshot || last_exists){
   begin->setEnabled(true);end->setEnabled(false);sources->setEnabled(true);
  }
  has_last_snapshot = true;
  last_exists = s.exists;
 }
public:
 explicit RankDock(QWidget* parent=nullptr):QWidget(parent){
  setObjectName("mkRankDock");setWindowTitle("即時集計 (v1.3.2)");setMinimumWidth(240);
  auto layout=new QVBoxLayout(this);layout->setContentsMargins(8,8,8,8);layout->setSpacing(6);
  auto source_row=new QHBoxLayout;sources=new QComboBox(this);sources->setObjectName("sourceSelect");sources->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);sources->setMinimumContentsLength(15);source_row->addWidget(sources,1);
  auto reload=new QPushButton("更新",this);reload->setObjectName("sourceReload");source_row->addWidget(reload);layout->addLayout(source_row);
  auto uid_row=new QHBoxLayout;uid_row->addWidget(new QLabel("自分ID:",this));
  user_id_edit=new QLineEdit(this);user_id_edit->setObjectName("discordUserId");user_id_edit->setPlaceholderText("Discordユーザー名 (例: uk.i) または数字ID");user_id_edit->setToolTip("個人成績ダッシュボードに交流戦の自分順位を記録するためのDiscordユーザー名（例: uk.i）または数字ID");uid_row->addWidget(user_id_edit,1);layout->addLayout(uid_row);
  auto buttons=new QHBoxLayout;begin=new QPushButton("開始",this);end=new QPushButton("終了",this);begin->setObjectName("startButton");end->setObjectName("stopButton");begin->setMinimumHeight(34);end->setMinimumHeight(34);buttons->addWidget(begin);buttons->addWidget(end);layout->addLayout(buttons);
  state=new QLabel("停止中：映像ソースを選択してください。",this);state->setObjectName("statusLabel");state->setWordWrap(true);layout->addWidget(state);
  course=new QLabel("コース：—",this);course->setObjectName("courseLabel");auto cfont=course->font();cfont.setPointSize(11);cfont.setBold(true);course->setFont(cfont);layout->addWidget(course);
  rank=new QLabel("—",this);rank->setObjectName("rankLabel");auto font=rank->font();font.setPointSize(22);font.setBold(true);rank->setFont(font);rank->setTextInteractionFlags(Qt::TextSelectableByMouse);rank->setToolTip("検出した順位（自動クリップボードコピー）");layout->addWidget(rank);
  count=new QLabel("送信数：0",this);layout->addWidget(count);
  layout->addStretch();
  connect(sources, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int){
   saved_source_uuid = sources->currentData().toString();
   try{store_selection();}catch(...){}
  });
  connect(user_id_edit, &QLineEdit::editingFinished, this, [this]{
   const QString cleaned = cleaned_user_id();
   if(!cleaned.isEmpty() && cleaned != user_id_edit->text().trimmed()){
    const QSignalBlocker blocker(user_id_edit);
    user_id_edit->setText(cleaned);
   }
   push_user_id();
   try{store_selection();}catch(...){}
  });
  connect(reload,&QPushButton::clicked,this,[this]{refresh_sources();});
  connect(begin,&QPushButton::clicked,this,[this]{auto f=prepare();if(f){mk::start(f);obs_source_release(f);refresh();}});
  connect(end,&QPushButton::clicked,this,[this]{stop_current();refresh();});
  timer=new QTimer(this);connect(timer,&QTimer::timeout,this,[this]{refresh();});timer->start(100);
  load_dock_settings();refresh_sources();refresh();
 }
 ~RankDock() override{timer->stop();stop_current();release_current();}
};
QPointer<RankDock> dock;
bool registered=false;
void event(obs_frontend_event e,void*){
 if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING&&dock){auto button=dock->findChild<QPushButton*>("sourceReload");if(button)button->click();}
 if(e==OBS_FRONTEND_EVENT_EXIT){registered=false;mk::shutdown_dock();}
 if(e==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING&&dock){auto button=dock->findChild<QPushButton*>("stopButton");if(button)button->click();}
}
}
namespace mk {
void setup_dock(){
 blog(LOG_INFO,"[mk-rank-sender] dock setup begin; Qt runtime=%s compiled=%s",qVersion(),QT_VERSION_STR);
 if(dock){blog(LOG_WARNING,"[mk-rank-sender] dock already exists");return;}
 if(!QApplication::instance()){blog(LOG_ERROR,"[mk-rank-sender] dock failed: QApplication unavailable");return;}
 auto parent=static_cast<QWidget*>(obs_frontend_get_main_window());if(!parent){blog(LOG_ERROR,"[mk-rank-sender] dock failed: main window unavailable");return;}
 auto widget=new RankDock(parent);
 if(!obs_frontend_add_dock_by_id(dock_id,"即時集計 (v1.3.2)",widget)){blog(LOG_ERROR,"[mk-rank-sender] dock registration failed: duplicate dock ID or frontend unavailable");delete widget;return;}
 dock=widget;registered=true;obs_frontend_add_event_callback(event,nullptr);
 blog(LOG_INFO,"[mk-rank-sender] dock registered successfully: mk-rank-sender-dock (see Docks menu)");
}
void shutdown_dock(){
 if(registered){obs_frontend_remove_event_callback(event,nullptr);obs_frontend_remove_dock(dock_id);registered=false;}
 if(dock){delete dock;dock=nullptr;}
}
}
// Offscreen verification entrypoint; not used by normal OBS operation.
MODULE_EXPORT QWidget* mk_test_dock(){return new RankDock;}
