#include "recognizer.hpp"
#include "finish_notice.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <vector>
namespace mk {
static int row_y(int r) { return int(std::lround(112.0+78.0*r)); }
static float luminance(const uint8_t* p) {return .114f*p[0]+.587f*p[1]+.299f*p[2];}
static bool yellow(const Image& im,int row) {
 int cols_yellow=0;
 for(int x : {1010,1130,1550}) {
  int n=0;
  for(int y=row_y(row)-25;y<row_y(row)+25;y+=5) {auto p=im.at(x,y); if(p[2]>160&&p[1]>150&&p[0]<100) n++;}
  if(n>=6) cols_yellow++;
 }
 return cols_yellow>=2;
}
static Pattern pattern(const Image& im,int x,int y,int w,int h,bool invert=false) {
 Pattern p{w,h,{}}; p.data.reserve(size_t(w)*h); double mean=0;
 for(int j=0;j<h;j++)for(int i=0;i<w;i++){float v=luminance(im.at(x+i,y+j)); if(invert)v=255-v;p.data.push_back(v);mean+=v;}
 mean/=p.data.size(); double norm=0;for(auto& v:p.data){v-=float(mean);norm+=v*v;}
 norm=std::sqrt(norm); if(norm<1)norm=1;for(auto& v:p.data)v/=float(norm);return p;
}
static Pattern glyph_crop(const Pattern& tag,int begin,int end) {
 const int w=std::min(end,tag.w)-begin; Pattern glyph{w,tag.h,{}};glyph.data.reserve(size_t(w)*tag.h);
 for(int y=0;y<tag.h;y++) for(int x=begin;x<begin+w;x++) glyph.data.push_back(tag.data[size_t(y)*tag.w+x]);
 return glyph;
}
static double match_roi_buf(const float* roi, int roiW, int offsetX, int offsetY, const Pattern& p,
                            bool inv, bool both=false, int radius_y=0, int min_dx=0, int max_dx=0,
                            int* found_dx=nullptr, int* found_dy=nullptr) {
 double psum=0, psq=0;
 int n=0;
 const int step=p.w>30?2:1;
 for(int j=0;j<p.h;j+=step)
  for(int i=0;i<p.w;i+=step){
   const float v=p.data[size_t(j)*p.w+i];
   psum+=v;
   psq+=v*v;
   ++n;
  }
 const double pvariance=psq-psum*psum/n;
 if(pvariance<=.001) return -1.0;
 double best=-1.0;
 auto eval_pos = [&](int dy, int dx) -> double {
  float sum=0.0f, sq=0.0f, dot=0.0f;
  const int baseY=offsetY+dy;
  const int baseX=offsetX+dx;
  for(int j=0;j<p.h;j+=step){
   const float* rRow=roi+size_t(baseY+j)*size_t(roiW)+baseX;
   const float* pRow=p.data.data()+size_t(j)*size_t(p.w);
   for(int i=0;i<p.w;i+=step){
    const float v=rRow[i];
    sum+=v;
    sq+=v*v;
    dot+=v*pRow[i];
   }
  }
  const double variance=double(sq)-double(sum)*double(sum)/n;
  if(variance<=100.0) return -1.0;
  const double corr=(double(dot)-double(sum)*psum/n)/std::sqrt(variance*pvariance);
  return both?std::abs(corr):(inv?-corr:corr);
 };

 if((max_dx-min_dx)>=8 || radius_y>=4){
  double top1=-1.0, top2=-1.0;
  int dx1=min_dx, dy1=-radius_y, dx2=min_dx, dy2=-radius_y;
  for(int dy=-radius_y; dy<=radius_y; dy+=2){
   for(int dx=min_dx; dx<=max_dx; dx+=2){
    const double score=eval_pos(dy, dx);
    if(score>top1){
     top2=top1; dx2=dx1; dy2=dy1;
     top1=score; dx1=dx; dy1=dy;
    } else if(score>top2){
     top2=score; dx2=dx; dy2=dy;
    }
    if(score>best){
     best=score;
     if(found_dx)*found_dx=dx;
     if(found_dy)*found_dy=dy;
    }
   }
  }
  auto refine_around = [&](int cx, int cy){
   const int y0=std::max(-radius_y, cy-1), y1=std::min(radius_y, cy+1);
   const int x0=std::max(min_dx, cx-1), x1=std::min(max_dx, cx+1);
   for(int dy=y0; dy<=y1; ++dy){
    for(int dx=x0; dx<=x1; ++dx){
     if(((dy - (-radius_y)) % 2 == 0) && ((dx - min_dx) % 2 == 0)) continue;
     const double score=eval_pos(dy, dx);
     if(score>best){
      best=score;
      if(found_dx)*found_dx=dx;
      if(found_dy)*found_dy=dy;
     }
    }
   }
  };
  if(top1>-1.0) refine_around(dx1, dy1);
  if(top2>-1.0) refine_around(dx2, dy2);
 } else {
  for(int dy=-radius_y;dy<=radius_y;++dy){
   for(int dx=min_dx;dx<=max_dx;++dx){
    const double score=eval_pos(dy, dx);
    if(score>best){
     best=score;
     if(found_dx)*found_dx=dx;
     if(found_dy)*found_dy=dy;
    }
   }
  }
 }
 return best;
}
static void fill_roi_gray(const Image& source, int roiX, int roiY, int roiW, int roiH, float* roi) {
 for(int j=0;j<roiH;++j){
  const uint8_t* rowPtr=source.at(roiX, roiY+j);
  float* dst=roi+size_t(j)*size_t(roiW);
  for(int i=0;i<roiW;++i){
   const uint8_t* px=rowPtr+size_t(i)*4;
   dst[i]=.114f*px[0]+.587f*px[1]+.299f*px[2];
  }
 }
}
static double match_roi(const Image& source, const Pattern& p, int x, int y,
                        bool inv, bool both=false, int radius_y=3, int min_dx=-3, int max_dx=3,
                        int* found_dx=nullptr, int* found_dy=nullptr) {
 const int roiX=x+min_dx;
 const int roiY=y-radius_y;
 const int roiW=p.w+(max_dx-min_dx);
 const int roiH=p.h+2*radius_y;
 if(roiX<0||roiY<0||roiX+roiW>width||roiY+roiH>height||p.w<=0||p.h<=0)
  return -1.0;
 float stackBuf[192*128];
 std::vector<float> heapBuf;
 float* roi=stackBuf;
 if(roiW*roiH>int(std::size(stackBuf))){
  heapBuf.resize(size_t(roiW)*size_t(roiH));
  roi=heapBuf.data();
 }
 fill_roi_gray(source, roiX, roiY, roiW, roiH, roi);
 return match_roi_buf(roi, roiW, -min_dx, radius_y, p, inv, both, radius_y, min_dx, max_dx, found_dx, found_dy);
}
static int find_name_start_x(const Image& source, int row, bool inv) {
 constexpr int kScanMinX = 1018, kScanMaxX = 1100, kBgMaxX = 1160;
 const int y0 = row_y(row) - 13;
 const int y1 = row_y(row) + 13;
 if (y0 < 0 || y1 >= height) return -1;
 std::vector<float> bg_samples;
 bg_samples.reserve(size_t((kBgMaxX - kScanMinX + 1) / 2) * 14);
 for (int y = y0; y <= y1; y += 2) {
  for (int x = kScanMinX; x <= kBgMaxX; x += 2) {
   float v = luminance(source.at(x, y));
   if (inv) v = 255.0f - v;
   bg_samples.push_back(v);
  }
 }
 if (bg_samples.empty()) return -1;
 const size_t p20 = bg_samples.size() / 5;
 std::nth_element(bg_samples.begin(), bg_samples.begin() + p20, bg_samples.end());
 const float bg = bg_samples[p20];

 bool prev_hit = false;
 int prev_x = -1;
 for (int x = kScanMinX; x <= kScanMaxX; ++x) {
  int strong_px = 0;
  int weak_px = 0;
  for (int y = y0; y <= y1; ++y) {
   float v = luminance(source.at(x, y));
   if (inv) v = 255.0f - v;
   const float diff = v - bg;
   if (diff >= 55.0f) ++strong_px;
   if (diff >= 32.0f) ++weak_px;
  }
  // Require multiple pixels vertically so a single icon-edge pixel cannot trigger early.
  if (strong_px >= 3) return x;
  const bool hit = (weak_px >= 3);
  if (hit && prev_hit) return prev_x;
  prev_hit = hit;
  prev_x = x;
 }
 return -1;
}
static bool try_deduce_from_enemy_cluster(const Image& source, Result& r, const std::array<bool, 12>& is_ambiguous) {
 if (r.twelfth_finished) return false;
 if (r.anchors != 12 || r.pluses < 10) return false;
 if (r.ranks.size() != 5 && r.ranks.size() != 4) return false;

 std::vector<int> candidates;
 candidates.reserve(8);
 for (int i = 0; i < 12; ++i) {
  if (std::find(r.ranks.begin(), r.ranks.end(), i + 1) == r.ranks.end()) {
   candidates.push_back(i);
  }
 }
 const int n = static_cast<int>(candidates.size());
 if (n != 7 && n != 8) return false;

 constexpr int kClusterRoiX = 1005, kClusterRoiW = 180, kClusterRoiH = 40;
 constexpr int kPrefixH = 27;
 std::array<bool, 8> inv{};
 std::array<int, 8> sx{};
 std::vector<std::vector<float>> rois(size_t(n), std::vector<float>(size_t(kClusterRoiW) * kClusterRoiH));
 for (int k = 0; k < n; ++k) {
  const int row = candidates[k];
  inv[k] = yellow(source, row);
  sx[k] = find_name_start_x(source, row, inv[k]);
  const int roiY = row_y(row) - 20;
  if (roiY < 0 || roiY + kClusterRoiH > height) return false;
  fill_roi_gray(source, kClusterRoiX, roiY, kClusterRoiW, kClusterRoiH, rois[k].data());
 }

 const double min_intra = (n == 7) ? 0.78 : 0.80;
 const double max_outlier = (n == 7) ? 0.62 : 0.60;
 const double min_gap = (n == 7) ? 0.16 : 0.20;

 for (int pw : {54, 42, 32}) {
  std::array<bool, 8> valid_pat{};
  std::array<int, 8> px{};
  std::array<Pattern, 8> pats;
  for (int k = 0; k < n; ++k) {
   if (sx[k] < 0) continue;
   const int row = candidates[k];
   const int x0 = std::clamp(sx[k] - 2, 1012, 1180 - pw);
   const int y0 = row_y(row) - 13;
   px[k] = x0;
   pats[k] = pattern(source, x0, y0, pw, kPrefixH, inv[k]);
   valid_pat[k] = true;
  }

  double sim[8][8]{};
  for (int a = 0; a < n; ++a) {
   sim[a][a] = 1.0;
   for (int b = a + 1; b < n; ++b) {
    double s = -1.0;
    if (valid_pat[a] && valid_pat[b]) {
     const double s_ab = match_roi_buf(rois[b].data(), kClusterRoiW, px[b] - kClusterRoiX, 7,
                                       pats[a], inv[b], false, 2, -10, 10, nullptr, nullptr);
     const double s_ba = match_roi_buf(rois[a].data(), kClusterRoiW, px[a] - kClusterRoiX, 7,
                                       pats[b], inv[a], false, 2, -10, 10, nullptr, nullptr);
     s = std::min(s_ab, s_ba);
    }
    sim[a][b] = sim[b][a] = s;
   }
  }

  for (int mask = 0; mask < (1 << n); ++mask) {
   int bits = 0;
   for (int k = 0; k < n; ++k) if (mask & (1 << k)) ++bits;
   if (bits != 6) continue;

   double intra_min = 1.0;
   for (int a = 0; a < n; ++a) {
    if (!(mask & (1 << a))) continue;
    for (int b = a + 1; b < n; ++b) {
     if (!(mask & (1 << b))) continue;
     intra_min = std::min(intra_min, sim[a][b]);
    }
   }
   if (intra_min < min_intra) continue;

   double outlier_max = -1.0;
   for (int o = 0; o < n; ++o) {
    if (mask & (1 << o)) continue;
    for (int u = 0; u < n; ++u) {
     if (!(mask & (1 << u))) continue;
     outlier_max = std::max(outlier_max, sim[o][u]);
    }
   }
   if (outlier_max <= max_outlier && (intra_min - outlier_max) >= min_gap) {
    for (int o = 0; o < n; ++o) {
     if (mask & (1 << o)) continue;
     const int row = candidates[o];
     r.ranks.push_back(row + 1);
     if (is_ambiguous[row] && r.ambiguous > 0) --r.ambiguous;
    }
    std::sort(r.ranks.begin(), r.ranks.end());
    r.deduced_by_enemy_cluster = true;
    return true;
   }
  }
 }
 return false;
}
void Recognizer::build_tag_slices() {
 tag_slices_.clear();
 tag_slices_.reserve(tags_.size());
 for (size_t idx = 0; idx < tags_.size(); ++idx) {
  const auto& t = tags_[idx];
  const int pad = (t.h == 27) ? 0 : 4;
  tag_slices_.push_back({
   idx,
   pad,
   (t.h == 27) ? 1024 : 1020,
   glyph_crop(t, pad, pad + 8),
   glyph_crop(t, pad + 8, pad + 37),
   glyph_crop(t, pad + 37, pad + 58)
  });
 }
}
Recognizer Recognizer::calibrate(const Image& source) {
 auto im=resize(source,width,height); Recognizer r;
 // Only the Latin prefix ITF. is stored, never the player's full name.
 r.tag_=pattern(im,1020,row_y(1)-22,72,40);
 r.tags_.push_back(r.tag_);
 r.plus_=pattern(im,1585,row_y(0)-10,23,28);
 for(int i=0;i<12;i++) r.ranks_[i]=pattern(im,837,row_y(i)-30,64,64); // rank outline retained for selected row
 r.build_tag_slices();
 return r;
}
void Recognizer::save(const std::wstring& path) const {
 std::ofstream f(std::filesystem::path(path),std::ios::binary);f.write("MKR3",4);
 auto write=[&](const Pattern& p){f.write(reinterpret_cast<const char*>(&p.w),4);f.write(reinterpret_cast<const char*>(&p.h),4);f.write(reinterpret_cast<const char*>(p.data.data()),std::streamsize(p.data.size()*4));};
 uint32_t count = static_cast<uint32_t>(tags_.empty() ? 1 : tags_.size());
 f.write(reinterpret_cast<const char*>(&count), 4);
 if(tags_.empty()) write(tag_);
 else for(const auto& t : tags_) write(t);
 uint32_t negatives=static_cast<uint32_t>(opponents_.size());f.write(reinterpret_cast<const char*>(&negatives),4);for(const auto& p:opponents_)write(p);
 write(plus_);for(auto& p:ranks_)write(p);if(!f)throw std::runtime_error("Cannot save templates");
}
void Recognizer::save(const std::string& path) const {
 save(std::filesystem::u8path(path).wstring());
}
Recognizer Recognizer::load(const std::wstring& path) {
 std::ifstream f(std::filesystem::path(path),std::ios::binary);char magic[4]{};f.read(magic,4);
 std::string m(magic,4);
 auto read=[&](Pattern& p){f.read(reinterpret_cast<char*>(&p.w),4);f.read(reinterpret_cast<char*>(&p.h),4);if(p.w<1||p.h<1||p.w>128||p.h>128)throw std::runtime_error("Invalid template dimensions");p.data.resize(size_t(p.w)*p.h);f.read(reinterpret_cast<char*>(p.data.data()),std::streamsize(p.data.size()*4));};
 Recognizer r;
 if (m == "MKR2" || m == "MKR3") {
  uint32_t count = 0;
  f.read(reinterpret_cast<char*>(&count), 4);
  if (count < 1 || count > 10) throw std::runtime_error("Invalid template tag count");
  r.tags_.resize(count);
  for (uint32_t i = 0; i < count; i++) read(r.tags_[i]);
  if (!r.tags_.empty()) r.tag_ = r.tags_[0];
 } else if (m == "MKR1") {
  read(r.tag_);
  r.tags_.push_back(r.tag_);
 } else {
  throw std::runtime_error("Invalid template file format");
 }
 if(m=="MKR3"){uint32_t count=0;f.read(reinterpret_cast<char*>(&count),4);if(count>32)throw std::runtime_error("Too many opponent templates");r.opponents_.resize(count);for(auto& p:r.opponents_)read(p);}
 read(r.plus_);for(auto& p:r.ranks_)read(p);if(!f)throw std::runtime_error("Truncated templates");
 for(const auto& t:r.tags_)if(t.w<58||(t.h!=27&&t.h!=40))throw std::runtime_error("Unsupported ITF glyph template dimensions");
 r.build_tag_slices();
 return r;
}
Recognizer Recognizer::load(const std::string& path) {
 return load(std::filesystem::u8path(path).wstring());
}
Result Recognizer::read(const Image& source) const {
 if(source.w!=width||source.h!=height) return read(resize(source,width,height));
 Result r;
 // Phase 1: Check rank anchors first with ROI-only grayscale and early exit.
 // On non-result gameplay frames (~95% of match time), this exits after 5 rows
 // without allocating a full-frame gray buffer or running any tag/plus templates.
 for(int i=0;i<12;++i) {
  r.anchor[i]=match_roi(source,ranks_[i],837,row_y(i)-30,false,true,4,-4,4);
  if(r.anchor[i]>=.60) r.anchors++;
  if(r.anchors+(11-i)<8) break;
 }
 if(r.anchors<8) {
  r.visible=false;
  r.valid=false;
  return r;
 }

 // Phase 2: Result screen candidate (anchors >= 8). Match plus, ITF tags, and opponents via row ROIs.
 constexpr int kTagRoiX=1005, kTagRoiW=180, kTagRoiH=64;
 float tagRoi[kTagRoiW*kTagRoiH];
 std::array<bool, 12> is_ambiguous{};
 for(int i=0;i<12;++i) {
  const bool inv=yellow(source,i);
  const int tagRoiY=row_y(i)-32;
  const bool tagRoiValid=(tagRoiY>=0 && tagRoiY+kTagRoiH<=height);
  if(tagRoiValid)
   fill_roi_gray(source,kTagRoiX,tagRoiY,kTagRoiW,kTagRoiH,tagRoi);

  auto matchTagArea=[&](const Pattern& p,int bx,int by,int ry,int minDx,int maxDx,int* outDx,int* outDy) {
   if(tagRoiValid && bx+minDx>=kTagRoiX && bx+maxDx+p.w<=kTagRoiX+kTagRoiW &&
      by-ry>=tagRoiY && by+ry+p.h<=tagRoiY+kTagRoiH) {
    return match_roi_buf(tagRoi,kTagRoiW,bx-kTagRoiX,by-tagRoiY,p,inv,false,ry,minDx,maxDx,outDx,outDy);
   }
   return match_roi(source,p,bx,by,inv,false,ry,minDx,maxDx,outDx,outDy);
  };

  double best_tag=-1.0, best_initial=-1.0, best_middle=-1.0, best_final=-1.0;
  for(const auto& ts : tag_slices_) {
   const auto& t = tags_[ts.index];
   const int base_y=row_y(i)-t.h/2;
   const int base_x=ts.base_x;
   int dx=0, dy=0;
   const double s=matchTagArea(t,base_x,base_y,4,-15,30,&dx,&dy);
   if(s>best_tag) {
    best_tag=s;
    // All letters use exactly the translation selected by the whole prefix.
    // The narrow I crop includes its right-hand gap to reject a shifted H stem.
    best_initial=matchTagArea(ts.initial,base_x+dx+ts.pad,base_y+dy,0,0,0,nullptr,nullptr);
    best_middle=matchTagArea(ts.middle,base_x+dx+ts.pad+8,base_y+dy,0,0,0,nullptr,nullptr);
    best_final=matchTagArea(ts.final,base_x+dx+ts.pad+37,base_y+dy,0,0,0,nullptr,nullptr);
   }
  }
  r.tag[i]=best_tag; r.tag_initial[i]=best_initial; r.tag_middle[i]=best_middle; r.tag_final[i]=best_final;
  r.opponent[i]=-1;
  if(best_tag>=.55) {
   for(const auto& t : opponents_)
    r.opponent[i]=std::max(r.opponent[i],matchTagArea(t,1024,row_y(i)-t.h/2,4,-15,30,nullptr,nullptr));
  }
  r.plus[i]=match_roi(source,plus_,1585,row_y(i)-10,inv,true,4,-4,4);
  const double weakest=std::min({best_initial,best_middle,best_final});
  const bool opponent_wins=r.opponent[i]>=.78&&r.opponent[i]-best_tag>=.08;
  const bool opponent_close=r.opponent[i]>=.70&&best_tag-r.opponent[i]<.08;
  if(best_tag>=.78&&weakest>=.65&&!opponent_close) r.ranks.push_back(i+1);
  else if(best_tag>=.55&&weakest>=.50&&!opponent_wins) { r.ambiguous++; is_ambiguous[i]=true; }
  if(r.plus[i]>=.62) r.pluses++;
 }
 // The finish notice obscures the last row.  If five ITF. entries remain
 // visible, it proves the hidden local player is 12th rather than missing.
 const bool finished_in_twelfth =
     r.ranks.size() == 5 && std::find(r.ranks.begin(), r.ranks.end(), 12) == r.ranks.end() &&
     has_twelfth_finish_notice(source);
 if (finished_in_twelfth) {
  r.twelfth_finished = true;
  r.ranks.push_back(12);
  // Ignore a borderline match only on the obscured final row; ambiguity in any
  // of the five visible entries still prevents sending.
  const double weakest=std::min({r.tag_initial[11],r.tag_middle[11],r.tag_final[11]});
  const bool opponent_wins=r.opponent[11]>=.78&&r.opponent[11]-r.tag[11]>=.08;
  if(r.tag[11]>=.55&&weakest>=.50&&!opponent_wins&&r.ambiguous>0)--r.ambiguous;
 }
 try_deduce_from_enemy_cluster(source, r, is_ambiguous);
 r.self_rank = detect_self_rank(source);
 if (r.self_rank == 0 && r.twelfth_finished) r.self_rank = 12;
 if (r.self_rank >= 1 && r.self_rank <= 12 &&
     r.ranks.size() == 5 && r.anchors >= 11 && r.pluses >= 2 &&
     std::find(r.ranks.begin(), r.ranks.end(), r.self_rank) == r.ranks.end() &&
     r.opponent[r.self_rank - 1] < 0.78) {
  r.ranks.push_back(r.self_rank);
  std::sort(r.ranks.begin(), r.ranks.end());
  if (is_ambiguous[r.self_rank - 1] && r.ambiguous > 0) --r.ambiguous;
 }
 r.visible=r.anchors>=9;
 r.valid=(r.anchors==12 || (finished_in_twelfth && r.anchors>=11)) &&
         r.pluses>=1 && r.ranks.size()==6 && r.ambiguous==0;
 return r;
}
int detect_self_rank(const Image& source) {
 if (source.w < 100 || source.h < 100 || source.pixels.empty()) return 0;
 Image im = (source.w == width && source.h == height) ? source : resize(source, width, height);
 int best_row = -1;
 double best_yellow = -1e9;
 double second_yellow = -1e9;
 double best_r = 0.0, best_g = 0.0, best_b = 0.0;
 for (int row = 0; row < 12; ++row) {
  const int base_y = 85 + 78 * row;
  double r_sum = 0.0, g_sum = 0.0, b_sum = 0.0;
  int count = 0;
  for (int y = base_y + 2; y <= base_y + 5; ++y) {
   for (int x = 1013; x < 1250; x += 6) {
    const uint8_t* px = im.at(x, y); // BGRA
    b_sum += px[0];
    g_sum += px[1];
    r_sum += px[2];
    ++count;
   }
  }
  if (count == 0) continue;
  const double ar = r_sum / count;
  const double ag = g_sum / count;
  const double ab = b_sum / count;
  const double yel = 0.5 * (ar + ag) - ab;
  if (yel > best_yellow) {
   second_yellow = best_yellow;
   best_yellow = yel;
   best_row = row;
   best_r = ar;
   best_g = ag;
   best_b = ab;
  } else if (yel > second_yellow) {
   second_yellow = yel;
  }
 }
 if (best_row >= 0 && best_yellow >= 95.0 && (best_yellow - second_yellow) >= 35.0 &&
     best_r >= 150.0 && best_g >= 130.0 && best_b <= 130.0) {
  return best_row + 1;
 }
 return 0;
}
std::string Result::text() const {std::string s;for(int v:ranks)s+=std::to_string(v);return s;}
void Recognizer::add_opponent(const Image& source,int row){
 if(row<1||row>12||opponents_.size()>=32)throw std::runtime_error("Invalid opponent sample");
 auto im=resize(source,width,height);opponents_.push_back(pattern(im,1024,row_y(row-1)-13,63,27,yellow(im,row-1)));
}
std::optional<std::string> Result::message() const {
 if(valid)return text();
 if(anchors>=10&&pluses>=5&&ranks.size()!=6)return "6人見つかりません";
 return {};
}
std::optional<std::string> Gate::observe(const Result& r,uint64_t now,bool allow) {
 // Long gaps cannot count as consecutive frames or prove that a result disappeared.
 if(last_&&now-last_>1000){count_=0;candidate_.clear();absent_=0;}
 last_=now;
 if(!r.visible){
  count_=0;candidate_.clear();if(!absent_)absent_=now;
  if(now-absent_>=3000){armed_=true;locked_=false;}
  return {};
 }
 absent_=0;
 auto msg=r.message();
 if(!allow||!armed_||locked_||!msg){count_=0;candidate_.clear();return {};}
 // The in-game notice lasts for about one second.  Its exact OCR match plus
 // five visible ITF. rows is already a stronger signal than frame repetition,
 // so send on the first captured frame before the notice disappears.
 if(r.twelfth_finished){locked_=true;return msg;}
 auto text=*msg;if(candidate_!=text){candidate_=text;first_=now;count_=1;return {};}
 const int required_count=r.valid?2:3;
 const uint64_t required_ms=r.valid?(r.deduced_by_enemy_cluster?120ULL:50ULL):750ULL;
 if(++count_>=required_count&&now-first_>=required_ms){locked_=true;return text;}
 return {};
}
}
