#pragma once
#include "image.hpp"
#include <array>
#include <optional>
namespace mk {
constexpr int width=1920,height=1080;
struct Result {
 std::vector<int> ranks;
 std::array<double,12> tag{},tag_initial{},anchor{},plus{};
 std::array<double,12> tag_middle{},tag_final{},opponent{};
 int anchors=0,pluses=0,ambiguous=0;
 int self_rank=0;
 bool visible=false,valid=false,twelfth_finished=false,deduced_by_enemy_cluster=false;
 std::string text() const;
 std::optional<std::string> message() const;
};
int detect_self_rank(const Image& image);
struct Pattern { int w=0,h=0; std::vector<float> data; };
struct TagSlices {
 size_t index = 0;
 int pad = 0;
 int base_x = 1020;
 Pattern initial, middle, final;
};
class Recognizer {
 std::vector<Pattern> tags_;
 std::vector<TagSlices> tag_slices_;
 std::vector<Pattern> opponents_;
 Pattern tag_,plus_;
 std::array<Pattern,12> ranks_;
 void build_tag_slices();
public:
 static Recognizer calibrate(const Image& source);
 void save(const std::wstring& path) const;
 void save(const std::string& path) const;
 static Recognizer load(const std::wstring& path);
 static Recognizer load(const std::string& path);
 Result read(const Image& image) const;
 void add_opponent(const Image& image,int row);
};
// Startup must first observe a non-result scene, avoiding re-posts after OBS restarts.
class Gate {
 bool armed_=false,locked_=false;
 int count_=0;
 uint64_t absent_=0,first_=0,last_=0;
 std::string candidate_;
public:
 std::optional<std::string> observe(const Result& r,uint64_t now,bool allow=true);
 std::optional<std::string> manual(const Result& r) {
  if(locked_)return {};
  auto msg=r.message();
  if(!msg && r.anchors>=8 && r.ranks.size()!=6) msg="6人見つかりません";
  if(!msg)return {};
  locked_=true;
  return msg;
 }
 void pause() {armed_=false;count_=0;candidate_.clear();absent_=0;last_=0;}
 void reset() { *this=Gate{}; }
 bool armed() const {return armed_&&!locked_;}
 bool locked() const {return locked_;}
};
}
