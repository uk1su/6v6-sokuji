#pragma once
#include <string>
#include <regex>

namespace mk {
constexpr wchar_t credential_name[]=L"MKRankSender/DiscordWebhook";
constexpr char default_itf_endpoint[] = "https://129-203-155-108.sslip.io/api/v1/sokuji/ingest";
constexpr char default_itf_channel[] = "778262385021550652";
#ifndef ITF_DEFAULT_INGEST_KEY
#define ITF_DEFAULT_INGEST_KEY ""
#endif
constexpr char default_itf_key[] = ITF_DEFAULT_INGEST_KEY;

inline std::string make_itf_destination(const std::string& channel_id = default_itf_channel,
                                        const std::string& endpoint = default_itf_endpoint,
                                        const std::string& key = default_itf_key) {
    return "itf:" + endpoint + "|" + channel_id + "|" + key;
}

inline bool parse_itf_destination(const std::string& conf, std::string& endpoint, std::string& channel_id, std::string& key) {
    if (conf.rfind("itf:", 0) != 0) return false;
    auto first = conf.find('|', 4);
    auto second = first == std::string::npos ? std::string::npos : conf.find('|', first + 1);
    if (first == std::string::npos || second == std::string::npos) return false;
    endpoint = conf.substr(4, first - 4);
    channel_id = conf.substr(first + 1, second - first - 1);
    key = conf.substr(second + 1);
    static const std::regex endpoint_re(R"(^https://[^/\s]+/[^\s|]*$)");
    static const std::regex channel_re(R"(^[0-9]{17,20}$)");
    return std::regex_match(endpoint, endpoint_re) && std::regex_match(channel_id, channel_re) && key.size() >= 16;
}

bool valid_webhook(const std::wstring& url);
bool valid_webhook(const std::string& url);
void store_webhook(const std::wstring& url);
void store_webhook(const std::string& url);
std::wstring load_webhook();
std::string load_webhook_utf8();
struct Delivery { bool ok=false; unsigned status=0; std::string detail; };
void prewarm_connection();
Delivery post_ranks(const std::string& ranks,
                    const std::string& image_path = "",
                    int self_rank = 0,
                    const std::string& user_id = "");
}

