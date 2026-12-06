#include "image.hpp"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Globalization.h>
#include <fstream>
#include <iostream>
#include <vector>
#include <string>
#include <filesystem>
#include <algorithm>

using namespace winrt;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Media::Ocr;
using namespace Windows::Storage::Streams;
using namespace Windows::Globalization;

SoftwareBitmap create_bitmap(const mk::Image& im) {
    DataWriter writer;
    writer.WriteBytes(array_view<const uint8_t>(im.pixels.data(), im.pixels.data() + im.pixels.size()));
    IBuffer buffer = writer.DetachBuffer();
    return SoftwareBitmap::CreateCopyFromBuffer(buffer, BitmapPixelFormat::Bgra8, im.w, im.h, BitmapAlphaMode::Premultiplied);
}

// フォント画像をグレースケール白背景に変換 (alpha>50 && R<100 がテキスト)
mk::Image to_white_bg(const mk::Image& src) {
    mk::Image out(src.w, src.h);
    for (int y = 0; y < src.h; y++) {
        for (int x = 0; x < src.w; x++) {
            const uint8_t* p = src.at(x, y);
            uint8_t b = p[0]; // BGRA
            uint8_t g = p[1];
            uint8_t r = p[2];
            uint8_t a = p[3];
            bool is_text = (a > 50) && (r < 100);
            uint8_t val = is_text ? 0 : 255;
            uint8_t* q = out.at(x, y);
            q[0] = val; q[1] = val; q[2] = val; q[3] = 255;
        }
    }
    return out;
}

int main() {
    init_apartment();
    Language lang(L"ja");
    auto engine = OcrEngine::TryCreateFromLanguage(lang);
    if (!engine) { std::cerr << "OCR engine not available\n"; return 1; }

    std::filesystem::path font_dir = L"C:\\Users\\koto\\OneDrive\\\u753B\u50CF\\\u30CB\u30E5\u30FC\u30ED\u30C0\u30F3\u30D5\u30A9\u30F3\u30C8";
    std::string out_path = "C:\\Users\\koto\\Documents\\Codex\\2026-09-05\\cod\\work\\image_labels_all.txt";
    std::ofstream out(out_path);
    if (!out) { std::cerr << "Cannot open output file: " << out_path << "\n"; return 1; }

    // 画像N.png を番号順に処理
    std::vector<std::pair<int,std::filesystem::path>> files;
    for (auto& entry : std::filesystem::directory_iterator(font_dir)) {
        std::wstring name = entry.path().filename().wstring();
        // "画像" = U+753B U+50CF (2 UTF-16 chars = 4 bytes in wstring on Windows)
        if (name.size() > 4 && name[0] == L'\u753B' && name[1] == L'\u50CF'
            && entry.path().extension() == L".png") {
            std::wstring numstr;
            for (size_t i = 2; i < name.size() - 4; i++) {
                if (name[i] >= L'0' && name[i] <= L'9') numstr += name[i];
            }
            if (!numstr.empty()) {
                int n = std::stoi(numstr);
                files.push_back({n, entry.path()});
            }
        }
    }
    std::sort(files.begin(), files.end());

    std::cout << "Processing " << files.size() << " files...\n";
    for (auto& [n, p] : files) {
        try {
            auto im = mk::read_image(p.wstring());
            auto wb = to_white_bg(im);
            auto bmp = create_bitmap(wb);
            auto res = engine.RecognizeAsync(bmp).get();
            std::string txt = winrt::to_string(res.Text());
            // スペース除去
            std::string clean;
            for (unsigned char c : txt) {
                if (c != ' ' && c != '\t' && c != '\r' && c != '\n') clean += (char)c;
            }
            out << n << ": " << clean << "\n";
            out.flush();
            std::cout << n << ": " << clean << "\n";
        } catch (const std::exception& e) {
            out << n << ": ERROR " << e.what() << "\n";
            std::cerr << n << ": ERROR " << e.what() << "\n";
        }
    }
    std::cout << "Done: " << out_path << "\n";
    return 0;
}
