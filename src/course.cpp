#include "course.hpp"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <string_view>

#ifdef _WIN32
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Globalization.h>

using namespace winrt;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Media::Ocr;
using namespace Windows::Storage::Streams;
using namespace Windows::Globalization;
#elif defined(__APPLE__)
namespace mk {
std::string perform_mac_ocr(const Image& title_area);
}
#endif

namespace mk {

const std::vector<std::string> COURSE_NAMES = {
    "マリオカートスタジアム", "ウォーターパーク", "スイーツキャニオン", "ドッスンいせき",
    "マリオサーキット", "キノピオハーバー", "ねじれマンション", "ヘイホーこうざん",
    "サンシャインくうこう", "ドルフィンみさき", "エレクトロドリーム", "ワリオスノーマウンテン",
    "スカイガーデン", "ホネホネさばく", "クッパキャッスル", "レインボーロード",
    "モーモーカントリー", "GBAマリオサーキット", "プクプクビーチ", "キノピオハイウェイ",
    "カラカラさばく", "ドーナツへいや3", "ピーチサーキット", "DKジャングル",
    "ワリオスタジアム", "シャーベットランド", "ミュージックパーク", "ヨッシーバレー",
    "チクタクロック", "パックンスライダー", "グラグラかざん", "64レインボーロード",
    "ヨッシーサーキット", "エキサイトバイク", "ドラゴンロード", "ミュートシティ",
    "ワリオこうざん", "SFCレインボーロード", "ツルツルツイスター", "ハイラルサーキット",
    "ベビィパーク", "チーズランド", "ネイチャーロード", "どうぶつの森",
    "ネオクッパシティ", "リボンロード", "リンリンメトロ", "ビッグブルー",
    "パリプロムナード", "キノピオサーキット", "チョコマウンテン", "ココナッツモール",
    "トーキョースクランブル", "キノコリッジウェイ", "GBAスカイガーデン", "ニンニンドージョー",
    "ニューヨークドリーム", "SFCマリオサーキット3", "64カラカラさばく", "ワルイージピンボール",
    "シドニーサンシャイン", "スノーランド", "キノコキャニオン", "アイスビルディング",
    "ロンドンアベニュー", "テレサレイク", "ロックロックマウンテン", "メイプルツリーハウス",
    "ベルリンシュトラーセ", "ピーチガーデン", "メリーメリーマウンテン", "3DSレインボーロード",
    "アムステルダムブルーム", "リバーサイドパーク", "DKスノーボードクロス", "ヨッシーアイランド",
    "バンコクラッシュ", "DSマリオサーキット", "ワルイージスタジアム", "シンガポールスプラッシュ",
    "アテネポリス", "デイジークルーザー", "ムーンリッジ&ハイウェイ", "シャボンロード",
    "ロサンゼルスコースト", "サンセットこうや", "ノコノコみさき", "バンクーバーバレー",
    "ローマアバンティ", "DKマウンテン", "デイジーサーキット", "パックンしんでん",
    "マドリードグランデ", "ロゼッタプラネット", "クッパじょう3", "Wiiレインボーロード"
};

std::string course_discord_name(const std::string& course) {
    if (course == "3DSレインボーロード") return "3ds虹";
    if (course == "ウォーターパーク") return "ウォタパ";
    if (course == "ドーナツへいや3") return "へいや";
    if (course == "ムーンリッジ&ハイウェイ") return "ムーンリッジ";
    return course;
}

struct CourseEntry {
    std::string canonical;
    std::string in_game;
};

static const std::vector<CourseEntry> COURSE_DEFINITIONS = {
    {"マリオカートスタジアム", "マリオカートスタジアム"},
    {"ウォーターパーク", "ウォーターパーク"},
    {"スイーツキャニオン", "スイーツキャニオン"},
    {"ドッスンいせき", "ドッスンいせき"},
    {"マリオサーキット", "マリオサーキット"},
    {"キノピオハーバー", "キノピオハーバー"},
    {"ねじれマンション", "ねじれマンション"},
    {"ヘイホーこうざん", "ヘイホーこうざん"},
    {"サンシャインくうこう", "サンシャインくうこう"},
    {"ドルフィンみさき", "ドルフィンみさき"},
    {"エレクトロドリーム", "エレクトロドリーム"},
    {"ワリオスノーマウンテン", "ワリオスノーマウンテン"},
    {"スカイガーデン", "スカイガーデン"},
    {"ホネホネさばく", "ホネホネさばく"},
    {"クッパキャッスル", "クッパキャッスル"},
    {"レインボーロード", "レインボーロード"},
    {"モーモーカントリー", "Wiiモーモーカントリー"},
    {"GBAマリオサーキット", "GBAマリオサーキット"},
    {"プクプクビーチ", "DSプクプクビーチ"},
    {"キノピオハイウェイ", "N64キノピオハイウェイ"},
    {"カラカラさばく", "GCカラカラさばく"},
    {"ドーナツへいや3", "SFCドーナツへいや3"},
    {"ピーチサーキット", "N64ピーチサーキット"},
    {"DKジャングル", "3DSDKジャングル"},
    {"ワリオスタジアム", "DSワリオスタジアム"},
    {"シャーベットランド", "GCシャーベットランド"},
    {"ミュージックパーク", "3DSミュージックパーク"},
    {"ヨッシーバレー", "N64ヨッシーバレー"},
    {"チクタクロック", "DSチクタクロック"},
    {"パックンスライダー", "3DSパックンスライダー"},
    {"グラグラかざん", "Wiiグラグラかざん"},
    {"64レインボーロード", "N64レインボーロード"},
    {"ヨッシーサーキット", "GCヨッシーサーキット"},
    {"エキサイトバイク", "エキサイトバイク"},
    {"ドラゴンロード", "ドラゴンロード"},
    {"ミュートシティ", "ミュートシティ"},
    {"ワリオこうざん", "Wiiワリオこうざん"},
    {"SFCレインボーロード", "SFCレインボーロード"},
    {"ツルツルツイスター", "ツルツルツイスター"},
    {"ハイラルサーキット", "ハイラルサーキット"},
    {"ベビィパーク", "GCベビィパーク"},
    {"チーズランド", "GBAチーズランド"},
    {"ネイチャーロード", "ネイチャーロード"},
    {"どうぶつの森", "どうぶつの森"},
    {"ネオクッパシティ", "3DSネオクッパシティ"},
    {"リボンロード", "GBAリボンロード"},
    {"リンリンメトロ", "リンリンメトロ"},
    {"ビッグブルー", "ビッグブルー"},
    {"パリプロムナード", "Tourパリプロムナード"},
    {"キノピオサーキット", "3DSキノピオサーキット"},
    {"チョコマウンテン", "N64チョコマウンテン"},
    {"ココナッツモール", "Wiiココナッツモール"},
    {"トーキョースクランブル", "Tourトーキョースクランブル"},
    {"キノコリッジウェイ", "DSキノコリッジウェイ"},
    {"GBAスカイガーデン", "GBAスカイガーデン"},
    {"ニンニンドージョー", "Tourニンニンドージョー"},
    {"ニューヨークドリーム", "Tourニューヨークドリーム"},
    {"SFCマリオサーキット3", "SFCマリオサーキット3"},
    {"64カラカラさばく", "N64カラカラさばく"},
    {"ワルイージピンボール", "DSワルイージピンボール"},
    {"シドニーサンシャイン", "Tourシドニーサンシャイン"},
    {"スノーランド", "GBAスノーランド"},
    {"キノコキャニオン", "Wiiキノコキャニオン"},
    {"アイスビルディング", "アイスビルディング"},
    {"ロンドンアベニュー", "Tourロンドンアベニュー"},
    {"テレサレイク", "GBAテレサレイク"},
    {"ロックロックマウンテン", "3DSロックロックマウンテン"},
    {"メイプルツリーハウス", "Wiiメイプルツリーハウス"},
    {"ベルリンシュトラーセ", "Tourベルリンシュトラーセ"},
    {"ピーチガーデン", "DSピーチガーデン"},
    {"メリーメリーマウンテン", "Tourメリーメリーマウンテン"},
    {"3DSレインボーロード", "3DSレインボーロード"},
    {"アムステルダムブルーム", "Tourアムステルダムブルーム"},
    {"リバーサイドパーク", "GBAリバーサイドパーク"},
    {"DKスノーボードクロス", "WiiDKスノーボードクロス"},
    {"ヨッシーアイランド", "ヨッシーアイランド"},
    {"バンコクラッシュ", "Tourバンコクラッシュ"},
    {"DSマリオサーキット", "DSマリオサーキット"},
    {"ワルイージスタジアム", "GCワルイージスタジアム"},
    {"シンガポールスプラッシュ", "Tourシンガポールスプラッシュ"},
    {"アテネポリス", "Tourアテネポリス"},
    {"デイジークルーザー", "GCデイジークルーザー"},
    {"ムーンリッジ&ハイウェイ", "Wiiムーンリッジ&ハイウェイ"},
    {"シャボンロード", "シャボンロード"},
    {"ロサンゼルスコースト", "Tourロサンゼルスコースト"},
    {"サンセットこうや", "GBAサンセットこうや"},
    {"ノコノコみさき", "Wiiノコノコみさき"},
    {"バンクーバーバレー", "Tourバンクーバーバレー"},
    {"ローマアバンティ", "Tourローマアバンティ"},
    {"DKマウンテン", "GCDKマウンテン"},
    {"デイジーサーキット", "Wiiデイジーサーキット"},
    {"パックンしんでん", "Tourパックンしんでん"},
    {"マドリードグランデ", "Tourマドリードグランデ"},
    {"ロゼッタプラネット", "3DSロゼッタプラネット"},
    {"クッパじょう3", "SFCクッパじょう3"},
    {"Wiiレインボーロード", "Wiiレインボーロード"}
};

struct CourseRecognizer::Impl {
#ifdef _WIN32
    OcrEngine engine{nullptr};
    Impl() {
        try {
            Language lang(L"ja");
            engine = OcrEngine::TryCreateFromLanguage(lang);
        } catch (...) {}
    }
#elif defined(__APPLE__)
    Impl() {}
#endif
};

CourseRecognizer::CourseRecognizer() : impl_(std::make_unique<Impl>()) {}
CourseRecognizer::~CourseRecognizer() = default;

bool CourseRecognizer::is_japanese_ocr_available() {
#ifdef _WIN32
    try {
        Language lang(L"ja");
        return OcrEngine::IsLanguageSupported(lang);
    } catch (...) {
        return false;
    }
#else
    return true;
#endif
}

bool CourseRecognizer::is_course_screen(const Image& source) const {
    if (source.w <= 0 || source.h <= 0 || source.pixels.empty()) return false;

    auto sample_avg_rgb = [&](int x1920, int y1080) -> std::array<int, 3> {
        const int cx = std::clamp(int(std::lround(x1920 * double(source.w) / 1920.0)), 0, source.w - 1);
        const int cy = std::clamp(int(std::lround(y1080 * double(source.h) / 1080.0)), 0, source.h - 1);
        int b_sum = 0, g_sum = 0, r_sum = 0, count = 0;
        for (int dy = -1; dy <= 1; ++dy) {
            const int sy = std::clamp(cy + dy, 0, source.h - 1);
            for (int dx = -1; dx <= 1; ++dx) {
                const int sx = std::clamp(cx + dx, 0, source.w - 1);
                const uint8_t* p = source.at(sx, sy);
                b_sum += p[0];
                g_sum += p[1];
                r_sum += p[2];
                ++count;
            }
        }
        return {r_sum / count, g_sum / count, b_sum / count};
    };

    // Top/bottom outer background must be dark (y=900 and y=1060)
    for (int x : {600, 960, 1300}) {
        const auto pt = sample_avg_rgb(x, 900);
        if (pt[0] > 55 || pt[1] > 55 || pt[2] > 55) return false;
        const auto pb = sample_avg_rgb(x, 1060);
        if (pb[0] > 55 || pb[1] > 55 || pb[2] > 55) return false;
    }

    // The strip top margin (y=956) and bottom margin (y=1024) must be uniform gray
    int gray_count = 0;
    for (int y : {956, 1024}) {
        for (int x : {600, 750, 900, 1050, 1200}) {
            const auto p = sample_avg_rgb(x, y);
            const int minv = std::min({p[0], p[1], p[2]});
            const int maxv = std::max({p[0], p[1], p[2]});
            if (minv >= 120 && maxv <= 220 && (maxv - minv) <= 28) {
                gray_count++;
            }
        }
    }
    return gray_count >= 8;
}

static std::string normalize_text(const std::string& str) {
    std::string out;
    for (size_t i = 0; i < str.size(); i++) {
        unsigned char c = static_cast<unsigned char>(str[i]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        // Fullwidth space in UTF-8: E3 80 80
        if (c == 0xE3 && i + 2 < str.size() && static_cast<unsigned char>(str[i+1]) == 0x80 && static_cast<unsigned char>(str[i+2]) == 0x80) {
            i += 2;
            continue;
        }
        out.push_back(str[i]);
    }
    return out;
}

static std::u32string codepoints(const std::string& text) {
    std::u32string out;
    for(size_t i=0;i<text.size();){
        const auto c=static_cast<unsigned char>(text[i++]);
        char32_t cp=c;int remaining=0;
        if(c>=0xc2&&c<=0xdf){cp=c&0x1f;remaining=1;}
        else if(c>=0xe0&&c<=0xef){cp=c&0x0f;remaining=2;}
        else if(c>=0xf0&&c<=0xf4){cp=c&0x07;remaining=3;}
        else if(c>=0x80)return {};
        if(i+remaining>text.size())return {};
        for(int k=0;k<remaining;k++){auto b=static_cast<unsigned char>(text[i++]);if((b&0xc0)!=0x80)return {};cp=(cp<<6)|(b&0x3f);}
        if((remaining==1&&cp<0x80)||(remaining==2&&cp<0x800)||(remaining==3&&cp<0x10000)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return {};
        if(cp==U' '||cp==U'\t'||cp==U'\r'||cp==U'\n'||cp==0x3000)continue;
        if(cp>=0xff01&&cp<=0xff5e)cp-=0xfee0;
        if(cp>=U'a'&&cp<=U'z')cp-=32;
        // Small kana often become their full-size equivalents in OCR.
        constexpr std::u32string_view small=U"ァィゥェォッャュョヮヵヶ";
        constexpr std::u32string_view large=U"アイウエオツヤユヨワカケ";
        auto pos=small.find(cp);if(pos!=std::u32string_view::npos)cp=large[pos];
        out.push_back(cp);
    }
    return out;
}

struct CourseTitle {std::u32string prefix,body;};
static CourseTitle split_title(const std::string& text){
    auto clean=codepoints(text);
    for(const auto* prefix:{U"3DS",U"N64",U"64",U"GBA",U"WII",U"SFC",U"5FC",U"SEC",U"GC",U"DS",U"TOUR"}){
        const std::u32string p=prefix;
        if(clean.rfind(p,0)==0){
            std::u32string norm=p;
            if(p==U"64")norm=U"N64";
            else if(p==U"5FC"||p==U"SEC")norm=U"SFC";
            return {norm,clean.substr(p.size())};
        }
    }
    return {{},clean};
}

static char32_t unvoiced(char32_t c){
    constexpr std::u32string_view marked=U"ガギグゲゴザジズゼゾダヂヅデドバビブベボパピプペポヴ";
    constexpr std::u32string_view plain =U"カキクケコサシスセソタチツテトハヒフヘホハヒフヘホウ";
    auto pos=marked.find(c);return pos==std::u32string_view::npos?c:plain[pos];
}

static int ordered_score(const std::u32string& a,const std::u32string& b){
    // Count ordered edits, not character-set overlap. One observed long vowel
    // can match only one position; extra long vowels incur insertion costs.
    if(a.size()<4||b.empty()||std::min(a.size(),b.size())*100<std::max(a.size(),b.size())*65)return 0;
    std::vector<double> previous(b.size()+1),current(b.size()+1);
    for(size_t j=0;j<=b.size();j++)previous[j]=double(j);
    for(size_t i=1;i<=a.size();i++){
        current[0]=double(i);
        for(size_t j=1;j<=b.size();j++){
            double substitution=a[i-1]==b[j-1]?0.0:(unvoiced(a[i-1])==unvoiced(b[j-1])?.25:1.0);
            current[j]=std::min({previous[j]+1,current[j-1]+1,previous[j-1]+substitution});
        }
        previous.swap(current);
    }
    return int(std::lround(10000.0*(1.0-previous.back()/std::max(a.size(),b.size()))));
}

struct PreparedCourseEntry {
    std::string canonical;
    CourseTitle game;
    CourseTitle canon;
    bool is_sfc_mc3 = false;
};

static const std::vector<PreparedCourseEntry>& prepared_courses() {
    static const std::vector<PreparedCourseEntry> entries = [] {
        std::vector<PreparedCourseEntry> out;
        out.reserve(COURSE_DEFINITIONS.size());
        for (const auto& entry : COURSE_DEFINITIONS) {
            out.push_back({
                entry.canonical,
                split_title(entry.in_game),
                split_title(entry.canonical),
                entry.canonical == "SFCマリオサーキット3"
            });
        }
        return out;
    }();
    return entries;
}

static int score_entry(const CourseTitle& input, const PreparedCourseEntry& entry) {
    if (!input.prefix.empty() && input.prefix != entry.game.prefix) return 0;
    const bool gba = input.prefix == U"GBA";
    if (entry.canonical == "GBAスカイガーデン" && !gba) return 0;
    if (entry.canonical == "スカイガーデン" && gba) return 0;
    int best = std::max(ordered_score(input.body, entry.game.body), ordered_score(input.body, entry.canon.body));
    // Preserve explicit canonical prefixes (e.g. N64/Wii Rainbow Road) instead
    // of letting their identical bodies compete equally with the base track.
    // Exception: "SFCマリオサーキット3" has a unique trailing '3' in its body,
    // and Windows OCR frequently drops the far-left "SFC" badge.
    if (input.prefix.empty() && !entry.canon.prefix.empty() && !entry.is_sfc_mc3) best = std::max(0, best - 1200);
    return best;
}

std::optional<std::string> course_from_ocr(const std::string& text) {
    const std::string clean = normalize_text(text);
    if (clean.empty()) return std::nullopt;
    const CourseTitle input = split_title(clean);
    int best_score = 0, second_score = 0;
    std::string best_course;
    for (const auto& entry : prepared_courses()) {
        int sc = score_entry(input, entry);
        if (sc > best_score) { second_score = best_score; best_score = sc; best_course = entry.canonical; }
        else second_score = std::max(second_score, sc);
    }
    if (best_score >= 7800 && best_score - second_score >= 800) return best_course;
    return std::nullopt;
}

std::optional<std::string> CourseRecognizer::recognize(const Image& source) {
#ifdef _WIN32
    if (!impl_ || !impl_->engine) return std::nullopt;
#endif

    const Image* im = &source;
    Image resized_buf;
    if (source.w != 1920 || source.h != 1080) {
        resized_buf = resize(source, 1920, 1080);
        im = &resized_buf;
    }

    auto run_ocr = [&](const Image& img) -> std::string {
        std::string raw_text;
#ifdef _WIN32
        try {
            DataWriter writer;
            writer.WriteBytes(array_view<const uint8_t>(img.pixels.data(), img.pixels.data() + img.pixels.size()));
            IBuffer buffer = writer.DetachBuffer();
            auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(buffer, BitmapPixelFormat::Bgra8, img.w, img.h, BitmapAlphaMode::Premultiplied);
            auto ocrResult = impl_->engine.RecognizeAsync(bitmap).get();
            raw_text = to_string(ocrResult.Text());
        } catch (...) {}
#elif defined(__APPLE__)
        raw_text = perform_mac_ocr(img);
#endif
        return raw_text;
    };

    // Pass 1: fast OCR on standard banner area
    auto title_area = crop(*im, 450, 945, 1000, 90);
    if (auto matched = course_from_ocr(run_ocr(title_area)))
        return matched;

    // Pass 2: 2x upscaled strip with adaptive background luminance estimation & contrast stretch
    auto up_strip = resize(crop(*im, 470, 950, 930, 80), 1860, 160);
    const int strip_w = up_strip.w;
    const int strip_h = up_strip.h;
    int bg_sum = 0, bg_count = 0;
    for (int y = 0; y < strip_h; ++y) {
        if (y >= 10 && y < strip_h - 10) continue;
        for (int x = 0; x < strip_w; ++x) {
            const uint8_t* p = up_strip.at(x, y);
            const int minv = std::min({p[0], p[1], p[2]});
            const int maxv = std::max({p[0], p[1], p[2]});
            const int luma = (int(p[0]) + int(p[1]) + int(p[2])) / 3;
            if (maxv - minv <= 35 && luma >= 115 && luma <= 230) {
                bg_sum += luma;
                ++bg_count;
            }
        }
    }
    const int bg_luma = bg_count > 0 ? (bg_sum / bg_count) : 175;

    auto build_stretched = [&](const std::vector<int>* sharpened_luma, int low_off, int high_off) {
        Image out(strip_w, strip_h);
        const int low_bound = std::max(0, bg_luma - low_off);
        const int denom = std::max(16, (bg_luma - high_off) - low_bound);
        for (int y = 0; y < strip_h; ++y) {
            for (int x = 0; x < strip_w; ++x) {
                const uint8_t* sp = up_strip.at(x, y);
                const int minv = std::min({sp[0], sp[1], sp[2]});
                const int maxv = std::max({sp[0], sp[1], sp[2]});
                int v = 255;
                if (maxv - minv <= 55) {
                    const int luma = sharpened_luma
                        ? (*sharpened_luma)[size_t(y * strip_w + x)]
                        : (int(sp[0]) + int(sp[1]) + int(sp[2])) / 3;
                    v = std::clamp((luma - low_bound) * 255 / denom, 0, 255);
                }
                uint8_t* dp = out.at(x, y);
                dp[0] = dp[1] = dp[2] = static_cast<uint8_t>(v);
                dp[3] = 255;
            }
        }
        return out;
    };

    if (auto matched = course_from_ocr(run_ocr(build_stretched(nullptr, 105, 30))))
        return matched;

    // Pass 3: 3x3 unsharp mask + contrast stretch for blurry 720p / compressed streams
    std::vector<int> raw_luma(size_t(strip_w * strip_h));
    for (int y = 0; y < strip_h; ++y) {
        for (int x = 0; x < strip_w; ++x) {
            const uint8_t* p = up_strip.at(x, y);
            raw_luma[size_t(y * strip_w + x)] = (int(p[0]) + int(p[1]) + int(p[2])) / 3;
        }
    }
    std::vector<int> sharp_luma(size_t(strip_w * strip_h));
    for (int y = 0; y < strip_h; ++y) {
        for (int x = 0; x < strip_w; ++x) {
            int blur_sum = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                const int sy = std::clamp(y + dy, 0, strip_h - 1);
                for (int dx = -1; dx <= 1; ++dx) {
                    const int sx = std::clamp(x + dx, 0, strip_w - 1);
                    blur_sum += raw_luma[size_t(sy * strip_w + sx)];
                }
            }
            const int center = raw_luma[size_t(y * strip_w + x)];
            sharp_luma[size_t(y * strip_w + x)] = std::clamp(center * 2 - blur_sum / 9, 0, 255);
        }
    }
    return course_from_ocr(run_ocr(build_stretched(&sharp_luma, 95, 22)));
}


std::string CourseRecognizer::ocr_raw(const Image& source) {
#ifdef _WIN32
    if (!impl_ || !impl_->engine) return "";
#endif
    const Image* im = &source;
    Image resized_buf;
    if (source.w != 1920 || source.h != 1080) {
        resized_buf = resize(source, 1920, 1080);
        im = &resized_buf;
    }
    auto title_area = crop(*im, 450, 945, 1000, 90);
    std::string raw_text;
#ifdef _WIN32
    try {
        DataWriter writer;
        writer.WriteBytes(array_view<const uint8_t>(title_area.pixels.data(), title_area.pixels.data() + title_area.pixels.size()));
        IBuffer buffer = writer.DetachBuffer();
        auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(buffer, BitmapPixelFormat::Bgra8, title_area.w, title_area.h, BitmapAlphaMode::Premultiplied);
        auto ocrResult = impl_->engine.RecognizeAsync(bitmap).get();
        raw_text = to_string(ocrResult.Text());
    } catch (...) {}
#elif defined(__APPLE__)
    raw_text = perform_mac_ocr(title_area);
#endif
    return raw_text;
}

std::optional<std::string> CourseGate::observe(const std::optional<std::string>& detected_course, uint64_t now, bool allow) {
    if (last_time_ && (now - last_time_ > 1500)) {
        stable_count_ = 0;
        candidate_.clear();
    }
    last_time_ = now;

    if (!detected_course.has_value()) {
        stable_count_ = 0;
        candidate_.clear();
        return std::nullopt;
    }

    const std::string& course = *detected_course;
    if (candidate_ != course) {
        candidate_ = course;
        stable_count_ = 1;
        return std::nullopt;
    }

    stable_count_++;
    // A disconnect may select another course before a rank screen appears.
    // Send that different, stable course too, while suppressing repeats of the
    // already sent course on the same selection screen.
    if (stable_count_ >= 2 && (!locked_ || course != sent_course_)) {
        locked_ = true;
        if (allow) {
            sent_course_ = course;
            return course;
        }
    }
    return std::nullopt;
}

std::optional<std::string> CourseGate::manual(const std::optional<std::string>& detected_course) {
    if (!detected_course.has_value() || (locked_ && *detected_course == sent_course_)) return std::nullopt;
    candidate_ = *detected_course;
    locked_ = true;
    sent_course_ = candidate_;
    return candidate_;
}

void CourseGate::reset() {
    locked_ = false;
    candidate_.clear();
    sent_course_.clear();
    stable_count_ = 0;
    last_time_ = 0;
}

}
