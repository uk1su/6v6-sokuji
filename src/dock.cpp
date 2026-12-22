#include "control.hpp"
#include "discord.hpp"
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
#include <QDesktopServices>
#include <QUrl>
#include <QDialog>
#include <QTabWidget>
#include <QRadioButton>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPixmap>
#include <QDateTime>
#include <QFrame>
#include <QSettings>
#include <filesystem>
namespace {
constexpr char dock_id[]="mk-rank-sender-dock";

class DestinationDialog : public QDialog {
public:
 QLineEdit* channel_edit;

 explicit DestinationDialog(QWidget* parent=nullptr) : QDialog(parent) {
  setWindowTitle("送信先チャンネル設定");
  setMinimumWidth(380);
  auto main_layout = new QVBoxLayout(this);
  main_layout->setSpacing(12);

  auto desc = new QLabel("ITF.bot 経由で即時集計チャンネルへ送信します。\nBotトークンやAPIキーの入力は不要です。", this);
  desc->setWordWrap(true);
  main_layout->addWidget(desc);

  main_layout->addWidget(new QLabel("送信先チャンネル（URL または チャンネルID）：", this));
  channel_edit = new QLineEdit(this);
  channel_edit->setPlaceholderText(QString::fromStdString(mk::default_itf_channel));
  main_layout->addWidget(channel_edit);

  auto btn_box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  main_layout->addWidget(btn_box);
  connect(btn_box, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(btn_box, &QDialogButtonBox::rejected, this, &QDialog::reject);

  std::string ch = mk::default_itf_channel;
  try {
   std::string current = mk::load_webhook_utf8();
   std::string ep, cid, k;
   if (mk::parse_itf_destination(current, ep, cid, k)) {
    ch = cid;
   }
  } catch (...) {}
  channel_edit->setText(QString::fromStdString(ch));
 }

 std::string get_destination() const {
  QString ch = channel_edit->text().trimmed();
  if (ch.startsWith("https://discord.com/channels/")) {
   int last_slash = ch.lastIndexOf('/');
   if (last_slash != -1) ch = ch.mid(last_slash + 1);
  }
  if (ch.isEmpty()) {
   ch = QString::fromStdString(mk::default_itf_channel);
  }
  return mk::make_itf_destination(ch.toStdString());
 }
};

class RankDock:public QWidget {
 QComboBox* sources;
 QLineEdit* user_id_edit;
 QPushButton *begin,*end,*shoot,*open;
 QLabel *state,*rank,*count,*preview,*credential,*course;
 QTimer* timer;
 obs_weak_source_t* current=nullptr;
 QString last_image;
 QString last_copied_rank;
 QString last_copied_course;
 QString saved_source_uuid;
 bool has_last_snapshot = false;
 bool last_exists = false, last_running = false, last_busy = false;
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
   if(!has_last_snapshot || !last_exists || s.running != last_running || s.busy != last_busy){
    begin->setEnabled(!s.running&&!s.busy);end->setEnabled(s.running||s.busy);shoot->setEnabled(!s.busy);
    sources->setEnabled(!s.running&&!s.busy);
    last_running = s.running; last_busy = s.busy;
   }
   QString path=QString::fromUtf8(s.image);
   if(!path.isEmpty()&&path!=last_image){last_image=path;QPixmap pix(path);preview->setPixmap(pix.scaled(320,180,Qt::KeepAspectRatio,Qt::SmoothTransformation));open->setEnabled(true);}
  }else if(!has_last_snapshot || last_exists){
   begin->setEnabled(true);end->setEnabled(false);shoot->setEnabled(true);sources->setEnabled(true);
  }
  has_last_snapshot = true;
  last_exists = s.exists;
 }
public:
 explicit RankDock(QWidget* parent=nullptr):QWidget(parent){
  setObjectName("mkRankDock");setWindowTitle("即時集計 (v1.3.2)");setMinimumWidth(280);
  auto layout=new QVBoxLayout(this);layout->setContentsMargins(12,12,12,12);layout->setSpacing(10);
   auto hint=new QLabel("ITF. のコース・順位をITF.botへ自動送信",this);hint->setWordWrap(true);layout->addWidget(hint);
  auto source_row=new QHBoxLayout;sources=new QComboBox(this);sources->setObjectName("sourceSelect");sources->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);sources->setMinimumContentsLength(15);source_row->addWidget(sources,1);
  auto reload=new QPushButton("更新",this);reload->setObjectName("sourceReload");source_row->addWidget(reload);layout->addLayout(source_row);
  auto uid_row=new QHBoxLayout;uid_row->addWidget(new QLabel("自分ID:",this));
  user_id_edit=new QLineEdit(this);user_id_edit->setObjectName("discordUserId");user_id_edit->setPlaceholderText("Discordユーザー名 (例: uk.i) または数字ID");user_id_edit->setToolTip("個人成績ダッシュボードに交流戦の自分順位を記録するためのDiscordユーザー名（例: uk.i）または数字ID");uid_row->addWidget(user_id_edit,1);layout->addLayout(uid_row);
  auto buttons=new QHBoxLayout;begin=new QPushButton("開始",this);end=new QPushButton("終了",this);begin->setObjectName("startButton");end->setObjectName("stopButton");begin->setMinimumHeight(38);end->setMinimumHeight(38);buttons->addWidget(begin);buttons->addWidget(end);layout->addLayout(buttons);
  shoot=new QPushButton("撮影",this);shoot->setObjectName("captureButton");shoot->setMinimumHeight(36);shoot->setToolTip("今の映像を保存・判定してDiscordへ送信します。停止中も使用できます。");layout->addWidget(shoot);
  state=new QLabel("停止中：映像ソースを選択してください。",this);state->setObjectName("statusLabel");state->setWordWrap(true);state->setMinimumHeight(48);layout->addWidget(state);
  course=new QLabel("コース：—",this);course->setObjectName("courseLabel");auto cfont=course->font();cfont.setPointSize(11);cfont.setBold(true);course->setFont(cfont);layout->addWidget(course);
  auto caption=new QLabel("検出した順位（自動でクリップボードにもコピー）",this);layout->addWidget(caption);
  rank=new QLabel("—",this);rank->setObjectName("rankLabel");auto font=rank->font();font.setPointSize(24);font.setBold(true);rank->setFont(font);rank->setTextInteractionFlags(Qt::TextSelectableByMouse);layout->addWidget(rank);
  count=new QLabel("送信数：0",this);layout->addWidget(count);
  preview=new QLabel("撮影した画像がここに表示されます",this);preview->setAlignment(Qt::AlignCenter);preview->setMinimumHeight(100);preview->setWordWrap(true);layout->addWidget(preview);
  open=new QPushButton("保存画像を開く",this);open->setEnabled(false);layout->addWidget(open);
  auto foot=new QLabel("6人そろわない場合は「6人見つかりません」と通知します。同じリザルトは1回だけ送信します。",this);foot->setWordWrap(true);layout->addWidget(foot);
  auto config_row=new QHBoxLayout;credential=new QLabel(this);config_row->addWidget(credential,1);auto settings=new QPushButton("チャンネル設定",this);config_row->addWidget(settings);layout->addLayout(config_row);layout->addStretch();
  auto update_cred = [this]{
   try{
    auto c=mk::load_webhook_utf8();
    std::string ep, cid, k;
    if(mk::parse_itf_destination(c, ep, cid, k)){
     credential->setText(QString("連携中 (#%1)").arg(QString::fromStdString(cid)));
    } else {
     credential->setText("ITF.bot 連携中");
    }
   }catch(...){credential->setText("ITF.bot 連携中");}
  };
  update_cred();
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
  connect(shoot,&QPushButton::clicked,this,[this]{auto f=prepare();if(f){mk::capture(f);obs_source_release(f);refresh();}});
  connect(open,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(QUrl::fromLocalFile(last_image));});
  connect(settings,&QPushButton::clicked,this,[this,update_cred]{
   DestinationDialog dlg(this);
   if(dlg.exec()==QDialog::Accepted){
    auto dest=dlg.get_destination();
    if(!dest.empty()){
     try{mk::store_webhook(dest);update_cred();}
     catch(const std::exception&){credential->setText("入力内容を確認してください");}
    }
   }
  });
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
