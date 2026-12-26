#include "trusted_keys.hpp"

#include <cstring>

#include "cf_core/cf_bytes.h"
#include "esp_log.h"
#include "sdkconfig.h"

namespace trusted_keys {
namespace {

// Public development key (platform: node tools/bus-display-seal-key.mjs --dev). Its secret is published.
constexpr char kDevKey[] = "w6eOYPx9YLWDi_9GFbtW8iEsgvTaR73L3Qo6DutLdU8";
constexpr char kKey1[] = CONFIG_CF_SERVER_SEAL_PUBKEY;
constexpr char kKey2[] = CONFIG_CF_SERVER_SEAL_PUBKEY_2;

constexpr int b64url_value(char c)
{
    return (c >= 'A' && c <= 'Z')   ? c - 'A'
           : (c >= 'a' && c <= 'z') ? c - 'a' + 26
           : (c >= '0' && c <= '9') ? c - '0' + 52
           : c == '-'               ? 62
           : c == '_'               ? 63
                                    : -1;
}

constexpr size_t length(const char *s)
{
    size_t n = 0;
    while (s[n] != '\0') n++;
    return n;
}

// 43 base64url characters carry 258 bits: 32 bytes and two bits that must be zero (canonical encoding).
constexpr bool valid_key(const char *s)
{
    if (length(s) != 43) return false;
    for (size_t i = 0; i < 43; i++) {
        if (b64url_value(s[i]) < 0) return false;
    }
    return (b64url_value(s[42]) & 0x3) == 0;
}

constexpr bool same(const char *a, const char *b)
{
    size_t i = 0;
    while (a[i] != '\0' && a[i] == b[i]) i++;
    return a[i] == b[i];
}

static_assert(valid_key(kKey1), "CONFIG_CF_SERVER_SEAL_PUBKEY must be a 43-character base64url X25519 public key");
static_assert(length(kKey2) == 0 || valid_key(kKey2),
              "CONFIG_CF_SERVER_SEAL_PUBKEY_2 must be empty or a 43-character base64url X25519 public key");
static_assert(!same(kKey1, kKey2), "CONFIG_CF_SERVER_SEAL_PUBKEY_2 repeats CONFIG_CF_SERVER_SEAL_PUBKEY");

constexpr bool kDevBuild = same(kKey1, kDevKey) || same(kKey2, kDevKey);

uint8_t s_keys[2 * 32];
cf_trusted_keys_t s_trusted = {s_keys, 0};

void add(const char *text)
{
    size_t n = 0;
    if (cf_b64url_decode(text, std::strlen(text), s_keys + 32 * s_trusted.count, 32, &n) && n == 32) {
        s_trusted.count++;
    }
}

}  // namespace

void init()
{
    s_trusted.count = 0;
    add(kKey1);
    if (length(kKey2) > 0) add(kKey2);
    if (kDevBuild) {
        ESP_LOGW("cf_keys", "This firmware trusts the public DEVELOPMENT key. Do not use it in a bus.");
    }
}

const cf_trusted_keys_t &get()
{
    return s_trusted;
}

bool dev_build()
{
    return kDevBuild;
}

}  // namespace trusted_keys
