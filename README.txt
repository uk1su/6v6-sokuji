mk-rank-sender v1.3.0 — 共通ソース（Windows / macOS向け）

収録した変更：
・文字順を考慮したコース照合へ変更。小書き文字・濁点のOCR誤差を考慮し、低一致・僅差は保留。
・ベビィパークのOCR誤り例からデイジークルーザーへの誤変換を修正。
・ウォーターパークのDiscord出力を「ウォタパ」に変更。
・通常の「スカイガーデン」と「GBAスカイガーデン」を区別する辞書・照合修正。
・3DSレインボーロードのDiscord出力を「3ds虹」に変更。
・ITF.botへの直接入力を追加。Discordへコース名・順位を投稿せずに即時を更新できます。
  OBSにはDiscord Botトークンを保存せず、権限を即時入力だけに限定した専用キーを使用します。
・ITF全体とI/T/F各文字を同じ位置で照合し、IsK/INE/HKgの見本と比較。
・「判定保留」のリザルトも -held.png として自動保存（最低5秒間隔）。

Windows：別配布のWindows用ZIPを展開し、OBS終了後にinstall.batを実行してください。
ソースからはbuild.ps1にOBSソース・インストール先・Qt SDKを指定してビルドします。

macOS：この配布にはビルド済みMac用.pluginは含まれていません。
Mac上のビルド・OBS動作は未検証です。ビルド成功と扱わないでください。
OBS本体と同じアーキテクチャのXcode/CMake、対象OBSのソースとライブラリ、
対象OBSのQtに合うQt6開発SDKが必要です。OBS.appだけでは足りません。

Macでターミナルから、パスを自分の環境に置き換えて実行します。
export OBS_SOURCE_DIR="/absolute/path/to/obs-studio-source"
export OBS_INSTALL_DIR="/Applications/OBS.app"
export QT_SDK="/absolute/path/to/matching-qt6-sdk"
bash build-macos.sh

ビルドと基本テストが通った後、OBSを完全終了して次を実行します。
bash install.sh

install.shはビルド・基本テスト後に配置し、既存.pluginはバックアップします。
SDK取得・OBS本体やHomebrewパッケージの更新は自動では行いません。
Intel/Apple Silicon相互の互換性、全OBSバージョンの動作を保証していません。

起動後は「ドック」→「即時集計」。初回はAPI設定で送信先・認証情報を設定します。
「Discord投稿」は従来どおりDiscordへコース名・順位を投稿します。
「ITF.botへ直接」はDiscordにテキストを投稿せず、ITF.botの即時集計だけを更新します。
直接入力にはITF.botが発行した専用URL・チャンネルID・即時送信用キーを使います。Discord Botトークンは入力しません。
まず送信OFFで元の16:9映像ソースを確認してください。
通常のWindows保存先：%APPDATA%/obs-studio/plugin_config/mk-rank-sender/captures
Macの保存先：OBSが指定するplugin_config/mk-rank-sender/captures配下。
保留画像も撮影ボタンと同じ場所に残ります。

HTTの実画像は未取得のため、HTT戦の実戦確認はまだありません。
スカイガーデンの区別は実際の照合関数への文字列入力で検証しています。
GBA文字自体をOCRが読み落とす画像での区別は、別途その画像での検証が必要です。
