#ifdef _WIN32
#include "discord.hpp"
#include <windows.h>
#include <wincred.h>
#include <winhttp.h>
#include <regex>
#include <memory>
#include <stdexcept>
#include <fstream>
#include <vector>
#include <filesystem>
#include <mutex>
#include <atomic>
#include <thread>
#include <chrono>

namespace mk {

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

bool valid_webhook(const std::string& url) {
 return valid_destination(url);
}

bool valid_webhook(const std::wstring& url) {
 int n = WideCharToMultiByte(CP_UTF8, 0, url.data(), int(url.size()), nullptr, 0, nullptr, nullptr);
 std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, url.data(), int(url.size()), s.data(), n, nullptr, nullptr);
 return valid_destination(s);
}

static std::mutex& webhook_cache_mutex() {
 static std::mutex m;
 return m;
}
static std::string& webhook_cache_value() {
 static std::string v;
 return v;
}
static bool& webhook_cache_valid() {
 static bool ok = false;
 return ok;
}

void store_webhook(const std::wstring& url) {
 if(!valid_webhook(url))throw std::runtime_error("Invalid Discord destination");
 CREDENTIALW c{};c.Type=CRED_TYPE_GENERIC;c.TargetName=const_cast<wchar_t*>(credential_name);
 c.CredentialBlobSize=DWORD(url.size()*sizeof(wchar_t));c.CredentialBlob=reinterpret_cast<BYTE*>(const_cast<wchar_t*>(url.data()));
 c.Persist=CRED_PERSIST_LOCAL_MACHINE;
 if(!CredWriteW(&c,0))throw std::runtime_error("Could not save Windows credential");
 std::lock_guard<std::mutex> lock(webhook_cache_mutex());
 webhook_cache_valid() = false;
 webhook_cache_value().clear();
}

void store_webhook(const std::string& url) {
 int n=MultiByteToWideChar(CP_UTF8,0,url.data(),int(url.size()),nullptr,0);
 std::wstring w(n,0);MultiByteToWideChar(CP_UTF8,0,url.data(),int(url.size()),w.data(),n);
 store_webhook(w);
}

std::wstring load_webhook() {
 PCREDENTIALW c=nullptr;
 if(CredReadW(credential_name,CRED_TYPE_GENERIC,0,&c)) {
  std::wstring s(reinterpret_cast<wchar_t*>(c->CredentialBlob),c->CredentialBlobSize/sizeof(wchar_t));
  CredFree(c);
  if(valid_webhook(s)) return s;
 }
 auto def = make_itf_destination();
 int n = MultiByteToWideChar(CP_UTF8, 0, def.data(), int(def.size()), nullptr, 0);
 std::wstring w(n, 0);
 MultiByteToWideChar(CP_UTF8, 0, def.data(), int(def.size()), w.data(), n);
 return w;
}

static std::string load_webhook_utf8_uncached() {
 auto w=load_webhook();
 int n=WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr);
 std::string s(n,0);WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),s.data(),n,nullptr,nullptr);
 constexpr const char* kLegacyProxy = "itf:https://140-245-94-102.sslip.io/";
 constexpr const char* kDirectArm   = "itf:https://129-203-155-108.sslip.io/";
 if (s.rfind(kLegacyProxy, 0) == 0) {
  s.replace(0, std::char_traits<char>::length(kLegacyProxy), kDirectArm);
 }
 std::string ep, ch, k;
 if (parse_itf_destination(s, ep, ch, k)) {
  return s;
 }
 std::string old_ch, old_tk;
 if (parse_channel_config(s, old_ch, old_tk)) {
  return make_itf_destination(old_ch);
 }
 return make_itf_destination();
}

std::string load_webhook_utf8() {
 std::lock_guard<std::mutex> lock(webhook_cache_mutex());
 if (!webhook_cache_valid()) {
  webhook_cache_value() = load_webhook_utf8_uncached();
  webhook_cache_valid() = true;
 }
 return webhook_cache_value();
}

struct Close {void operator()(void* h)const{if(h)WinHttpCloseHandle(h);}};
using Handle=std::unique_ptr<void,Close>;

static std::string escape_json(const std::string& s) {
 std::string out;
 out.reserve(s.size()+8);
 for(char c:s){
  if(c=='"')out+="\\\"";
  else if(c=='\\')out+="\\\\";
  else if(c=='\n')out+="\\n";
  else if(c=='\r')out+="\\r";
  else if(c=='\t')out+="\\t";
  else out+=c;
 }
 return out;
}

static std::string base64_encode(const std::vector<uint8_t>& data) {
 static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
 std::string out;
 out.reserve(((data.size() + 2) / 3) * 4);
 for (size_t i = 0; i < data.size(); i += 3) {
  uint32_t val = (uint32_t(data[i]) << 16);
  if (i + 1 < data.size()) val |= (uint32_t(data[i + 1]) << 8);
  if (i + 2 < data.size()) val |= uint32_t(data[i + 2]);
  out.push_back(tbl[(val >> 18) & 0x3F]);
  out.push_back(tbl[(val >> 12) & 0x3F]);
  out.push_back((i + 1 < data.size()) ? tbl[(val >> 6) & 0x3F] : '=');
  out.push_back((i + 2 < data.size()) ? tbl[val & 0x3F] : '=');
 }
 return out;
}

static std::vector<uint8_t> read_file_bytes(const std::string& path_u8) {
 if (path_u8.empty()) return {};
 try {
  std::filesystem::path p = std::filesystem::u8path(path_u8);
  std::ifstream f(p, std::ios::binary | std::ios::ate);
  if (!f) return {};
  const auto sz = f.tellg();
  if (sz <= 0) return {};
  std::vector<uint8_t> buf(static_cast<size_t>(sz));
  f.seekg(0, std::ios::beg);
  if (!f.read(reinterpret_cast<char*>(buf.data()), sz)) return {};
  return buf;
 } catch (...) { return {}; }
}

static HINTERNET get_shared_winhttp_session() {
 static std::mutex session_mutex;
 static Handle shared_session;
 std::lock_guard<std::mutex> lock(session_mutex);
 if (!shared_session) {
  shared_session.reset(WinHttpOpen(L"MKRankSender/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (shared_session) {
   WinHttpSetTimeouts(shared_session.get(), 3000, 3000, 5000, 8000);
   DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
   WinHttpSetOption(shared_session.get(), WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
  }
 }
 return shared_session.get();
}

static uint64_t steady_ms() {
 return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
     std::chrono::steady_clock::now().time_since_epoch()).count());
}

static std::atomic<uint64_t>& last_activity_ms() {
 static std::atomic<uint64_t> ts{0};
 return ts;
}

static void drain_response(HINTERNET req) {
 char buf[1024];
 size_t total = 0;
 while (total < 4096) {
  DWORD avail = 0;
  if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
  DWORD to_read = (avail < sizeof(buf)) ? avail : DWORD(sizeof(buf));
  DWORD read = 0;
  if (!WinHttpReadData(req, buf, to_read, &read) || read == 0) break;
  total += read;
 }
}

void prewarm_connection() {
 static std::atomic<bool> prewarm_running{false};
 const uint64_t now = steady_ms();
 const uint64_t prev = last_activity_ms().load(std::memory_order_relaxed);
 if (prev != 0 && now >= prev && (now - prev) < 20000ULL) return;
 if (prewarm_running.exchange(true)) return;
 std::thread([] {
  try {
   auto conf = load_webhook_utf8();
   std::string direct_endpoint, direct_channel, direct_key;
   if (parse_itf_config(conf, direct_endpoint, direct_channel, direct_key)) {
    int nu = MultiByteToWideChar(CP_UTF8, 0, direct_endpoint.data(), int(direct_endpoint.size()), nullptr, 0);
    std::wstring url(nu, 0);
    MultiByteToWideChar(CP_UTF8, 0, direct_endpoint.data(), int(direct_endpoint.size()), url.data(), nu);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = DWORD(-1);
    parts.dwUrlPathLength = DWORD(-1);
    parts.dwExtraInfoLength = DWORD(-1);
    if (WinHttpCrackUrl(url.c_str(), DWORD(url.size()), 0, &parts)) {
     std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
     INTERNET_PORT port = parts.nPort;
     HINTERNET session = get_shared_winhttp_session();
     if (session) {
      Handle conn(WinHttpConnect(session, host.c_str(), port, 0));
      if (conn) {
       Handle req(WinHttpOpenRequest(conn.get(), L"GET", L"/health", nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
       if (req) {
        DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(req.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
        if (WinHttpSendRequest(req.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req.get(), nullptr)) {
         drain_response(req.get());
        }
       }
      }
     }
    }
   }
  } catch (...) {}
  last_activity_ms().store(steady_ms(), std::memory_order_relaxed);
  prewarm_running.store(false);
 }).detach();
}

Delivery post_ranks(const std::string& ranks, const std::string& image_path, int self_rank, const std::string& user_id) {
 try {
  if(ranks.empty()||ranks.size()>200||ranks.find_first_of("\r\n\t")!=std::string::npos)return {false,0,"Invalid message"};
  auto conf = load_webhook_utf8();
  if (conf.empty()) return {false,0,"Discord configuration is empty"};

  std::wstring path;
  std::wstring host=L"discord.com";
  INTERNET_PORT port=INTERNET_DEFAULT_HTTPS_PORT;
  std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\n";
  bool is_webhook = (conf.rfind("https://discord.com/api/webhooks/", 0) == 0);
  std::string direct_endpoint, direct_channel, direct_key;
  bool is_direct = parse_itf_config(conf, direct_endpoint, direct_channel, direct_key);

  if (is_direct) {
   int nu=MultiByteToWideChar(CP_UTF8,0,direct_endpoint.data(),int(direct_endpoint.size()),nullptr,0);
   std::wstring url(nu,0);MultiByteToWideChar(CP_UTF8,0,direct_endpoint.data(),int(direct_endpoint.size()),url.data(),nu);
   URL_COMPONENTS parts{};parts.dwStructSize=sizeof(parts);parts.dwHostNameLength=DWORD(-1);parts.dwUrlPathLength=DWORD(-1);parts.dwExtraInfoLength=DWORD(-1);
   if(!WinHttpCrackUrl(url.c_str(),DWORD(url.size()),0,&parts))return {false,0,"Invalid ITF endpoint URL"};
   host.assign(parts.lpszHostName,parts.dwHostNameLength);port=parts.nPort;
   path.assign(parts.lpszUrlPath,parts.dwUrlPathLength);if(parts.dwExtraInfoLength)path.append(parts.lpszExtraInfo,parts.dwExtraInfoLength);
   int nk=MultiByteToWideChar(CP_UTF8,0,direct_key.data(),int(direct_key.size()),nullptr,0);
   std::wstring wkey(nk,0);MultiByteToWideChar(CP_UTF8,0,direct_key.data(),int(direct_key.size()),wkey.data(),nk);
   headers += L"X-ITF-Sokuji-Key: " + wkey + L"\r\n";
  } else if (is_webhook) {
   int n = MultiByteToWideChar(CP_UTF8, 0, conf.data(), int(conf.size()), nullptr, 0);
   std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, conf.data(), int(conf.size()), w.data(), n);
   path = w.substr(std::wstring(L"https://discord.com").size()) + L"?wait=true";
  } else {
   std::string channel_id, token;
   if (!parse_channel_config(conf, channel_id, token)) return {false, 0, "Invalid channel API configuration"};
   int nc = MultiByteToWideChar(CP_UTF8, 0, channel_id.data(), int(channel_id.size()), nullptr, 0);
   std::wstring wch(nc, 0); MultiByteToWideChar(CP_UTF8, 0, channel_id.data(), int(channel_id.size()), wch.data(), nc);
   int nt = MultiByteToWideChar(CP_UTF8, 0, token.data(), int(token.size()), nullptr, 0);
   std::wstring wtk(nt, 0); MultiByteToWideChar(CP_UTF8, 0, token.data(), int(token.size()), wtk.data(), nt);
   path = L"/api/v10/channels/" + wch + L"/messages";
   headers += L"Authorization: " + wtk + L"\r\n";
  }

  HINTERNET session = get_shared_winhttp_session();
  if(!session)return {false,0,"WinHTTP initialization failed"};

  std::string body;
  if(is_direct) {
   std::string img_b64;
   if (!image_path.empty()) {
    auto bytes = read_file_bytes(image_path);
    if (!bytes.empty()) img_b64 = base64_encode(bytes);
   }
   body = "{\"channel_id\":\"" + escape_json(direct_channel) + "\",\"text\":\"" + escape_json(ranks) + "\"";
   if (self_rank >= 1 && self_rank <= 12) {
    body += ",\"self_rank\":" + std::to_string(self_rank);
   }
   if (!user_id.empty()) {
    body += ",\"user_id\":\"" + escape_json(user_id) + "\"";
   }
   if (!img_b64.empty()) {
    body += ",\"image_base64\":\"" + img_b64 + "\"";
   }
   body += "}";
  } else {
   body = "{\"content\":\"" + escape_json(ranks) + "\",\"allowed_mentions\":{\"parse\":[]}}";
  }

  const int max_attempts = is_direct ? 2 : 1;
  DWORD last_status = 0;
  bool confirmed_status = false;
  for (int attempt = 0; attempt < max_attempts; ++attempt) {
   if (attempt > 0) Sleep(400);
   Handle conn(WinHttpConnect(session, host.c_str(), port, 0));
   if (!conn) { confirmed_status = false; last_status = 0; continue; }
   Handle req(WinHttpOpenRequest(conn.get(), L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
   if (!req) { confirmed_status = false; last_status = 0; continue; }
   DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
   WinHttpSetOption(req.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));

   if (!WinHttpSendRequest(req.get(), headers.c_str(), DWORD(-1), body.data(), DWORD(body.size()), DWORD(body.size()), 0) ||
       !WinHttpReceiveResponse(req.get(), nullptr)) {
    confirmed_status = false;
    last_status = 0;
    continue;
   }
   DWORD status = 0, n = sizeof(status);
   if (!WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &n, WINHTTP_NO_HEADER_INDEX)) {
    confirmed_status = false;
    last_status = 0;
    continue;
   }
   confirmed_status = true;
   last_status = status;
   drain_response(req.get());
   last_activity_ms().store(steady_ms(), std::memory_order_relaxed);
   if (status == 200 || status == 201 || status == 204)
    return {true, status, is_direct ? "ITF.bot accepted the update" : "Discord accepted the message"};
   if (!is_direct || status < 500)
    break;
  }

  if (!confirmed_status)
   return {false, 0, "Delivery unconfirmed (network error); check Discord before retrying"};
  if (last_status == 401)
   return {false, last_status, is_direct ? "ITF.bot 401 Unauthorized (即時送信用キーが無効です)" : "Discord 401 Unauthorized (トークンが無効です)"};
  if (last_status == 403)
   return {false, last_status, "Discord 403 Forbidden (チャンネルへの投稿権限がありません)"};
  if (last_status == 404)
   return {false, last_status, "Discord 404 Not Found (チャンネルIDが見つかりません)"};
  return {false, last_status, "Discord HTTP " + std::to_string(last_status) + "; no automatic retry"};
 } catch(const std::exception& e){return {false,0,e.what()};}
}
}
#endif
