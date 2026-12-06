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

void store_webhook(const std::wstring& url) {
 if(!valid_webhook(url))throw std::runtime_error("Invalid Discord destination");
 CREDENTIALW c{};c.Type=CRED_TYPE_GENERIC;c.TargetName=const_cast<wchar_t*>(credential_name);
 c.CredentialBlobSize=DWORD(url.size()*sizeof(wchar_t));c.CredentialBlob=reinterpret_cast<BYTE*>(const_cast<wchar_t*>(url.data()));
 c.Persist=CRED_PERSIST_LOCAL_MACHINE;
 if(!CredWriteW(&c,0))throw std::runtime_error("Could not save Windows credential");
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

std::string load_webhook_utf8() {
 auto w=load_webhook();
 int n=WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr);
 std::string s(n,0);WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),s.data(),n,nullptr,nullptr);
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
  std::ifstream f(p, std::ios::binary);
  if (!f) return {};
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
 } catch (...) { return {}; }
}

Delivery post_ranks(const std::string& ranks, const std::string& image_path) {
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

  Handle session(WinHttpOpen(L"MKRankSender/0.1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
  if(!session)return {false,0,"WinHTTP initialization failed"};
  WinHttpSetTimeouts(session.get(),5000,5000,5000,10000);
  Handle conn(WinHttpConnect(session.get(),host.c_str(),port,0));
  if(!conn)return {false,0,"Connection initialization failed"};
  Handle req(WinHttpOpenRequest(conn.get(),L"POST",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
  if(!req)return {false,0,"Request initialization failed"};
  DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;WinHttpSetOption(req.get(),WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects));

  std::string body;
  if(is_direct) {
   std::string img_b64;
   if (!image_path.empty()) {
    auto bytes = read_file_bytes(image_path);
    if (!bytes.empty()) img_b64 = base64_encode(bytes);
   }
   body = "{\"channel_id\":\"" + escape_json(direct_channel) + "\",\"text\":\"" + escape_json(ranks) + "\"";
   if (!img_b64.empty()) {
    body += ",\"image_base64\":\"" + img_b64 + "\"";
   }
   body += "}";
  } else {
   body = "{\"content\":\"" + escape_json(ranks) + "\",\"allowed_mentions\":{\"parse\":[]}}";
  }
  if(!WinHttpSendRequest(req.get(),headers.c_str(),DWORD(-1),body.data(),DWORD(body.size()),DWORD(body.size()),0)||!WinHttpReceiveResponse(req.get(),nullptr))
   return {false,0,"Delivery unconfirmed (network error); check Discord before retrying"};
  DWORD status=0,n=sizeof(status);if(!WinHttpQueryHeaders(req.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&n,WINHTTP_NO_HEADER_INDEX))
   return {false,0,"Could not confirm response status"};
   if(status==200||status==201||status==204)return {true,status,is_direct?"ITF.bot accepted the update":"Discord accepted the message"};
   if(status==401)return {false,status,is_direct?"ITF.bot 401 Unauthorized (即時送信用キーが無効です)":"Discord 401 Unauthorized (トークンが無効です)"};
  if(status==403)return {false,status,"Discord 403 Forbidden (チャンネルへの投稿権限がありません)"};
  if(status==404)return {false,status,"Discord 404 Not Found (チャンネルIDが見つかりません)"};
  return {false,status,"Discord HTTP "+std::to_string(status)+"; no automatic retry"};
 } catch(const std::exception& e){return {false,0,e.what()};}
}
}
#endif
