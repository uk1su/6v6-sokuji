#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include "discord.hpp"
#include <regex>
#include <string>
#include <stdexcept>
#include <atomic>
#include <chrono>

namespace mk {

static std::string wide_to_u8(const std::wstring& w) {
    if (w.empty()) return "";
    NSString* s = [[NSString alloc] initWithBytes:w.data() length:w.size() * sizeof(wchar_t) encoding:NSUTF32LittleEndianStringEncoding];
    if (!s) return "";
    const char* utf8 = [s UTF8String];
    return utf8 ? std::string(utf8) : "";
}

static std::wstring u8_to_wide(const std::string& u) {
    if (u.empty()) return L"";
    NSString* s = [NSString stringWithUTF8String:u.c_str()];
    if (!s) return L"";
    NSData* data = [s dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
    if (!data) return L"";
    size_t count = [data length] / sizeof(wchar_t);
    return std::wstring(reinterpret_cast<const wchar_t*>([data bytes]), count);
}

static bool parse_channel_config(const std::string& conf, std::string& channel_id, std::string& token) {
    if (conf.rfind("channel:", 0) == 0) {
        auto pos = conf.find(':', 8);
        if (pos == std::string::npos) return false;
        channel_id = conf.substr(8, pos - 8);
        token = conf.substr(pos + 1);
        return !channel_id.empty() && !token.empty();
    }
    if (conf.rfind("bot:", 0) == 0) {
        auto pos = conf.find(':', 4);
        if (pos == std::string::npos) return false;
        channel_id = conf.substr(4, pos - 4);
        token = conf.substr(pos + 1);
        if (token.rfind("Bot ", 0) != 0) token = "Bot " + token;
        return !channel_id.empty() && !token.empty();
    }
    if (conf.rfind("https://discord.com/channels/", 0) == 0) {
        auto hash = conf.find('#');
        if (hash == std::string::npos) return false;
        token = conf.substr(hash + 1);
        auto url_part = conf.substr(0, hash);
        auto last_slash = url_part.rfind('/');
        if (last_slash == std::string::npos) return false;
        channel_id = url_part.substr(last_slash + 1);
        return !channel_id.empty() && !token.empty();
    }
    return false;
}

static bool parse_itf_config(const std::string& conf, std::string& endpoint, std::string& channel_id, std::string& key) {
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

bool valid_destination(const std::string& s) {
    static const std::regex webhook_re(R"(^https://discord\.com/api/webhooks/[0-9]+/[A-Za-z0-9_-]+$)");
    if (std::regex_match(s, webhook_re)) return true;
    std::string ch, tk;
    if (parse_channel_config(s, ch, tk)) return true;
    std::string endpoint, key;
    return parse_itf_config(s, endpoint, ch, key);
}

bool valid_webhook(const std::wstring& url) {
    return valid_destination(wide_to_u8(url));
}

bool valid_webhook(const std::string& url) {
    return valid_destination(url);
}

void store_webhook(const std::wstring& url) {
    store_webhook(wide_to_u8(url));
}

void store_webhook(const std::string& url) {
    if (!valid_webhook(url)) throw std::runtime_error("Invalid Discord destination");
    @autoreleasepool {
        NSData* secret = [NSData dataWithBytes:url.data() length:url.size()];
        NSDictionary* query = @{
            (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService: @"MKRankSender/DiscordWebhook",
            (__bridge id)kSecAttrAccount: @"MKRankSender"
        };
        SecItemDelete((__bridge CFDictionaryRef)query);

        NSDictionary* attributes = @{
            (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService: @"MKRankSender/DiscordWebhook",
            (__bridge id)kSecAttrAccount: @"MKRankSender",
            (__bridge id)kSecValueData: secret
        };
        OSStatus status = SecItemAdd((__bridge CFDictionaryRef)attributes, NULL);
        if (status != errSecSuccess) {
            throw std::runtime_error("Could not save credential to macOS Keychain");
        }
    }
}

std::string load_webhook_utf8() {
    @autoreleasepool {
        NSDictionary* query = @{
            (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService: @"MKRankSender/DiscordWebhook",
            (__bridge id)kSecAttrAccount: @"MKRankSender",
            (__bridge id)kSecReturnData: @YES,
            (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne
        };
        CFTypeRef result = NULL;
        OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &result);
        if (status != errSecSuccess || !result) {
            throw std::runtime_error("Discord credential is not configured in Keychain");
        }
        NSData* data = (__bridge_transfer NSData*)result;
        std::string s(reinterpret_cast<const char*>([data bytes]), [data length]);
        if (!valid_webhook(s)) throw std::runtime_error("Stored credential in Keychain is invalid");
        return s;
    }
}

std::wstring load_webhook() {
    return u8_to_wide(load_webhook_utf8());
}

static std::string escape_json(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

void prewarm_connection() {
    static std::atomic<uint64_t> last_activity_ms{0};
    static std::atomic<bool> prewarm_running{false};
    const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    const uint64_t prev = last_activity_ms.load(std::memory_order_relaxed);
    if (prev != 0 && now >= prev && (now - prev) < 20000ULL) return;
    if (prewarm_running.exchange(true)) return;
    @autoreleasepool {
        try {
            std::string conf = load_webhook_utf8();
            std::string direct_endpoint, direct_channel, direct_key;
            if (parse_itf_config(conf, direct_endpoint, direct_channel, direct_key)) {
                NSURL* epUrl = [NSURL URLWithString:[NSString stringWithUTF8String:direct_endpoint.c_str()]];
                if (epUrl && epUrl.scheme && epUrl.host) {
                    NSURLComponents* comps = [[NSURLComponents alloc] init];
                    comps.scheme = epUrl.scheme;
                    comps.host = epUrl.host;
                    comps.port = epUrl.port;
                    comps.path = @"/health";
                    NSURL* healthUrl = comps.URL;
                    if (healthUrl) {
                        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:healthUrl];
                        req.HTTPMethod = @"GET";
                        req.timeoutInterval = 3.0;
                        NSURLSessionDataTask* task = [[NSURLSession sharedSession] dataTaskWithRequest:req completionHandler:^(NSData*, NSURLResponse*, NSError*) {
                            const uint64_t done = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count());
                            last_activity_ms.store(done, std::memory_order_relaxed);
                            prewarm_running.store(false);
                        }];
                        [task resume];
                        return;
                    }
                }
            }
        } catch (...) {}
    }
    prewarm_running.store(false);
}

Delivery post_ranks(const std::string& ranks, const std::string& image_path, int self_rank, const std::string& user_id) {
    (void)image_path;
    try {
        if (ranks.empty() || ranks.size() > 200 || ranks.find_first_of("\r\n\t") != std::string::npos) {
            return {false, 0, "Invalid message"};
        }
        std::string conf = load_webhook_utf8();
        if (conf.empty()) return {false, 0, "Discord configuration is empty"};

        std::string full_url;
        std::string auth_header;
        bool is_webhook = (conf.rfind("https://discord.com/api/webhooks/", 0) == 0);
        std::string direct_endpoint, direct_channel, direct_key;
        bool is_direct = parse_itf_config(conf, direct_endpoint, direct_channel, direct_key);

        if (is_direct) {
            full_url = direct_endpoint;
        } else if (is_webhook) {
            full_url = conf + "?wait=true";
        } else {
            std::string channel_id, token;
            if (!parse_channel_config(conf, channel_id, token)) return {false, 0, "Invalid channel API configuration"};
            full_url = "https://discord.com/api/v10/channels/" + channel_id + "/messages";
            auth_header = token;
        }

        @autoreleasepool {
            NSURL* nsUrl = [NSURL URLWithString:[NSString stringWithUTF8String:full_url.c_str()]];
            if (!nsUrl) return {false, 0, "Invalid URL"};

            NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:nsUrl];
            req.HTTPMethod = @"POST";
            [req setValue:@"application/json; charset=utf-8" forHTTPHeaderField:@"Content-Type"];
            if (!auth_header.empty()) {
                [req setValue:[NSString stringWithUTF8String:auth_header.c_str()] forHTTPHeaderField:@"Authorization"];
            }
            if (is_direct) {
                [req setValue:[NSString stringWithUTF8String:direct_key.c_str()] forHTTPHeaderField:@"X-ITF-Sokuji-Key"];
            }
            req.timeoutInterval = 5.0;

            std::string body;
            if (is_direct) {
                body = "{\"channel_id\":\"" + escape_json(direct_channel) + "\",\"text\":\"" + escape_json(ranks) + "\"";
                if (self_rank >= 1 && self_rank <= 12) {
                    body += ",\"self_rank\":" + std::to_string(self_rank);
                }
                if (!user_id.empty()) {
                    body += ",\"user_id\":\"" + escape_json(user_id) + "\"";
                }
                body += "}";
            }
            else body = "{\"content\":\"" + escape_json(ranks) + "\",\"allowed_mentions\":{\"parse\":[]}}";
            req.HTTPBody = [NSData dataWithBytes:body.data() length:body.size()];

            dispatch_semaphore_t sem = dispatch_semaphore_create(0);
            __block Delivery res{};
            NSURLSessionDataTask* task = [[NSURLSession sharedSession] dataTaskWithRequest:req completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                if (error) {
                    res = {false, 0, std::string("Network error: ") + [[error localizedDescription] UTF8String]};
                } else if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
                    NSHTTPURLResponse* httpRes = (NSHTTPURLResponse*)response;
                    long code = [httpRes statusCode];
                    if (code == 200 || code == 201 || code == 204) {
                        res = {true, (unsigned)code, is_direct ? "ITF.bot accepted the update" : "Discord accepted the message"};
                    } else if (code == 401) {
                        res = {false, (unsigned)code, is_direct ? "ITF.bot 401 Unauthorized (即時送信用キーが無効です)" : "Discord 401 Unauthorized (トークンが無効です)"};
                    } else if (code == 403) {
                        res = {false, (unsigned)code, "Discord 403 Forbidden (チャンネルへの投稿権限がありません)"};
                    } else if (code == 404) {
                        res = {false, (unsigned)code, "Discord 404 Not Found (チャンネルIDが見つかりません)"};
                    } else {
                        res = {false, (unsigned)code, "Discord HTTP " + std::to_string(code) + "; no automatic retry"};
                    }
                } else {
                    res = {false, 0, "Could not confirm response status"};
                }
                dispatch_semaphore_signal(sem);
            }];
            [task resume];
            dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC));
            return res;
        }
    } catch (const std::exception& e) {
        return {false, 0, e.what()};
    }
}

}
