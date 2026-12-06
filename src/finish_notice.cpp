#include "finish_notice.hpp"
#include <string_view>

#ifdef _WIN32
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

using namespace winrt;
using namespace Windows::Globalization;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Media::Ocr;
using namespace Windows::Storage::Streams;
#elif defined(__APPLE__)
namespace mk { std::string perform_mac_ocr(const Image& area); }
#endif

namespace mk {
namespace {
std::string without_whitespace(std::string_view text) {
 std::string result;
 for (size_t i = 0; i < text.size(); ++i) {
  const unsigned char c = static_cast<unsigned char>(text[i]);
  if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
  // U+3000 IDEOGRAPHIC SPACE, encoded as E3 80 80.
  if (c == 0xe3 && i + 2 < text.size() &&
      static_cast<unsigned char>(text[i + 1]) == 0x80 &&
      static_cast<unsigned char>(text[i + 2]) == 0x80) { i += 2; continue; }
  result.push_back(static_cast<char>(c));
 }
 return result;
}
}

bool is_twelfth_finish_notice_text(const std::string& text) {
 if (text == twelfth_finish_notice) return true;
 return without_whitespace(text) == without_whitespace(twelfth_finish_notice);
}

bool has_twelfth_finish_notice(const Image& source) {
 const Image* image = &source;
 Image normalized;
 if (source.w != 1920 || source.h != 1080) {
  normalized = resize(source, 1920, 1080);
  image = &normalized;
 }
 // The notification is centred along the very bottom of the 16:9 game frame.
 const auto notice_area = crop(*image, 350, 965, 1220, 115);
 std::string text;
#ifdef _WIN32
 try {
  static thread_local OcrEngine engine = [] {
   try { return OcrEngine::TryCreateFromLanguage(Language(L"ja")); }
   catch (...) { return OcrEngine{nullptr}; }
  }();
  if (!engine) return false;
  DataWriter writer;
  writer.WriteBytes(array_view<const uint8_t>(notice_area.pixels.data(), notice_area.pixels.data() + notice_area.pixels.size()));
  const auto buffer = writer.DetachBuffer();
  const auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(
      buffer, BitmapPixelFormat::Bgra8, notice_area.w, notice_area.h, BitmapAlphaMode::Premultiplied);
  text = to_string(engine.RecognizeAsync(bitmap).get().Text());
 } catch (...) { return false; }
#elif defined(__APPLE__)
 text = perform_mac_ocr(notice_area);
#else
 return false;
#endif
 return is_twelfth_finish_notice_text(text);
}

}
