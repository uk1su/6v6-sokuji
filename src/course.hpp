#pragma once
#include "image.hpp"
#include <string>
#include <vector>
#include <optional>
#include <memory>

namespace mk {

extern const std::vector<std::string> COURSE_NAMES;

// Keeps recognition names intact while applying the abbreviations used in
// Discord race reports.
std::string course_discord_name(const std::string& course);
std::optional<std::string> course_from_ocr(const std::string& text);

class CourseRecognizer {
public:
    CourseRecognizer();
    ~CourseRecognizer();

    static bool is_japanese_ocr_available();
    bool is_course_screen(const Image& im) const;
    std::optional<std::string> recognize(const Image& im);
    std::string ocr_raw(const Image& im); // raw OCR text for diagnostic use

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class CourseGate {
    bool locked_ = false;
    std::string candidate_;
    std::string sent_course_;
    int stable_count_ = 0;
    uint64_t last_time_ = 0;
public:
    std::optional<std::string> observe(const std::optional<std::string>& detected_course, uint64_t now, bool allow = true);
    std::optional<std::string> manual(const std::optional<std::string>& detected_course);
    void reset();
    void unlock() { locked_ = false; sent_course_.clear(); }
    bool locked() const { return locked_; }
    std::string last_course() const { return candidate_; }
};

}
