// RFC 9180 appendix A.1.3 (DHKEM(X25519, HKDF-SHA256), HKDF-SHA256, AES-128-GCM, mode Auth) and RFC 7748 X25519.
#include "cf_core/cf_hpke.h"
#include "test_util.hpp"

namespace {

const char *INFO = "4f6465206f6e2061204772656369616e2055726e";
const char *IKM_E = "6e6d8f200ea2fb20c30b003a8b4f433d2f4ed4c2658d5bc8ce2fef718059c9f7";
const char *PK_EM = "23fb952571a14a25e3d678140cd0e5eb47a0961bb18afcf85896e5453c312e76";
const char *SK_EM = "ff4442ef24fbc3c1ff86375b0be1e77e88a0de1e79b30896d73411c5ff4c3518";
const char *IKM_R = "f1d4a30a4cef8d6d4e3b016e6fd3799ea057db4f345472ed302a67ce1c20cdec";
const char *PK_RM = "1632d5c2f71c2b38d0a8fcc359355200caa8b1ffdf28618080466c909cb69b2e";
const char *SK_RM = "fdea67cf831f1ca98d8e27b1f6abeb5b7745e9d35348b80fa407ff6958f9137e";
const char *IKM_S = "94b020ce91d73fca4649006c7e7329a67b40c55e9e93cc907d282bbbff386f58";
const char *PK_SM = "8b0c70873dc5aecb7f9ee4e62406a397b350e57012be45cf53b7105ae731790b";
const char *SK_SM = "dc4a146313cce60a278a5323d321f051c5707e9c45ba21a3479fecdf76fc69dd";
const char *SHARED_SECRET = "2d6db4cf719dc7293fcbf3fa64690708e44e2bebc81f84608677958c0d4448a7";
const char *KEY = "b062cb2c4dd4bca0ad7c7a12bbc341e6";
const char *BASE_NONCE = "a1bc314c1942ade7051ffed0";
const char *EXPORTER_SECRET = "ee1a093e6e1c393c162ea98fdf20560c75909653550540a2700511b65c88c6f1";
const char *PT = "4265617574792069732074727574682c20747275746820626561757479";
const char *AAD0 = "436f756e742d30";
const char *CT0 = "5fd92cc9d46dbf8943e72a07e42f363ed5f721212cd90bcfd072bfd9f44e06b80fd17824947496e21b680c141b";

void derive_key_pairs()
{
    const struct {
        const char *ikm, *sk, *pk;
    } pairs[] = {{IKM_E, SK_EM, PK_EM}, {IKM_R, SK_RM, PK_RM}, {IKM_S, SK_SM, PK_SM}};
    for (const auto &p : pairs) {
        const auto ikm = t::hex(p.ikm);
        uint8_t sk[32], pk[32];
        CHECK(cf_hpke_derive_keypair(ikm.data(), ikm.size(), sk, pk, t::test_rng, nullptr));
        CHECK_HEX(sk, 32, p.sk);
        CHECK_HEX(pk, 32, p.pk);
    }
}

void key_schedule_and_open()
{
    const auto info = t::hex(INFO), ikmE = t::hex(IKM_E), pkR = t::hex(PK_RM), skR = t::hex(SK_RM),
               skS = t::hex(SK_SM), pkS = t::hex(PK_SM), enc = t::hex(PK_EM), aad = t::hex(AAD0), pt = t::hex(PT),
               ct = t::hex(CT0);

    cf_hpke_context_t s;
    uint8_t s_enc[32];
    CHECK(cf_hpke_setup_auth_sender(pkR.data(), skS.data(), info.data(), info.size(), ikmE.data(), ikmE.size(), s_enc,
                                    &s, t::test_rng, nullptr));
    CHECK_HEX(s_enc, 32, PK_EM);
    CHECK_HEX(s.shared_secret, 32, SHARED_SECRET);
    CHECK_HEX(s.key, 16, KEY);
    CHECK_HEX(s.base_nonce, 12, BASE_NONCE);
    CHECK_HEX(s.exporter_secret, 32, EXPORTER_SECRET);

    // Receiver, with and without the receiver's public key supplied.
    for (const uint8_t *own_pk : {static_cast<const uint8_t *>(nullptr), pkR.data()}) {
        cf_hpke_context_t r;
        CHECK(cf_hpke_setup_auth_receiver(enc.data(), skR.data(), own_pk, pkS.data(), info.data(), info.size(), &r,
                                          t::test_rng, nullptr));
        CHECK_HEX(r.shared_secret, 32, SHARED_SECRET);
        CHECK_HEX(r.key, 16, KEY);
        CHECK_HEX(r.base_nonce, 12, BASE_NONCE);
        CHECK_HEX(r.exporter_secret, 32, EXPORTER_SECRET);
    }

    std::vector<uint8_t> envelope(enc);
    envelope.insert(envelope.end(), ct.begin(), ct.end());
    uint8_t out[64];
    size_t out_len = 0;
    CHECK(cf_hpke_open_auth(envelope.data(), envelope.size(), skR.data(), nullptr, pkS.data(), info.data(),
                            info.size(), aad.data(), aad.size(), out, sizeof out, &out_len, t::test_rng, nullptr));
    CHECK(t::same(out, pt, out_len));

    uint8_t sealed[128];
    size_t sealed_len = 0;
    CHECK(cf_hpke_seal_auth(pkR.data(), skS.data(), info.data(), info.size(), aad.data(), aad.size(), pt.data(),
                            pt.size(), ikmE.data(), ikmE.size(), sealed, sizeof sealed, &sealed_len, t::test_rng,
                            nullptr));
    CHECK(t::same(sealed, envelope, sealed_len));

    // Anything else must not open.
    auto opens = [&](const std::vector<uint8_t> &env, const std::vector<uint8_t> &sk, const std::vector<uint8_t> &pks,
                     const std::vector<uint8_t> &inf, const std::vector<uint8_t> &ad) {
        uint8_t buf[128];
        size_t n = 0;
        return cf_hpke_open_auth(env.data(), env.size(), sk.data(), nullptr, pks.data(), inf.data(), inf.size(),
                                 ad.data(), ad.size(), buf, sizeof buf, &n, t::test_rng, nullptr);
    };
    for (size_t i = 0; i < envelope.size(); i += 7) {
        auto bad = envelope;
        bad[i] ^= 0x01;
        CHECK(!opens(bad, skR, pkS, info, aad));
    }
    CHECK(!opens(envelope, skR, pkR, info, aad));  // wrong sender key
    CHECK(!opens(envelope, skS, pkS, info, aad));  // wrong recipient
    CHECK(!opens(envelope, skR, pkS, t::hex("00"), aad));
    CHECK(!opens(envelope, skR, pkS, info, {}));
    CHECK(!opens(std::vector<uint8_t>(envelope.begin(), envelope.begin() + 47), skR, pkS, info, aad));
    auto longer = envelope;
    longer.push_back(0);
    CHECK(!opens(longer, skR, pkS, info, aad));
}

void x25519_rfc7748()
{
    struct {
        const char *sk, *pk, *out;
    } const cases[] = {
        // RFC 7748 §5.2 (the second u has its top bit set, which must be ignored).
        {"a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4",
         "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c",
         "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"},
        {"4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d",
         "e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493",
         "95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957"},
        // RFC 7748 §6.1 (Alice's key with Bob's public key).
        {"77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a",
         "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f",
         "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742"},
    };
    for (const auto &c : cases) {
        const auto sk = t::hex(c.sk), pk = t::hex(c.pk);
        uint8_t out[32];
        CHECK(cf_x25519(sk.data(), pk.data(), out, t::test_rng, nullptr));
        CHECK_HEX(out, 32, c.out);
    }
    const auto alice = t::hex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
    uint8_t pk[32];
    CHECK(cf_x25519_public(alice.data(), pk, t::test_rng, nullptr));
    CHECK_HEX(pk, 32, "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");

    // Small-order and non-canonical small-order u-coordinates: no shared secret, never an all-zero one.
    const char *bad_points[] = {
        "0000000000000000000000000000000000000000000000000000000000000000",
        "0100000000000000000000000000000000000000000000000000000000000000",
        "e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800",
        "5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157",
        "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        "eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        "0000000000000000000000000000000000000000000000000000000000000080",
        "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
    };
    for (const char *p : bad_points) {
        const auto pt = t::hex(p);
        uint8_t out[32] = {1};
        CHECK(!cf_x25519(alice.data(), pt.data(), out, t::test_rng, nullptr));
        uint8_t any = 0;
        for (uint8_t b : out) any |= b;
        CHECK(any == 0);
    }
}

void hkdf_rfc5869()
{
    // RFC 5869 A.1 (SHA-256).
    const auto ikm = t::hex("0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b");
    const auto salt = t::hex("000102030405060708090a0b0c");
    const auto info = t::hex("f0f1f2f3f4f5f6f7f8f9");
    uint8_t prk[32], okm[42];
    CHECK(cf_hkdf_extract(salt.data(), salt.size(), ikm.data(), ikm.size(), prk));
    CHECK_HEX(prk, 32, "077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5");
    CHECK(cf_hkdf_expand(prk, info.data(), info.size(), okm, sizeof okm));
    CHECK_HEX(okm, 42, "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
    // RFC 5869 A.3: empty salt and info.
    CHECK(cf_hkdf_extract(nullptr, 0, ikm.data(), ikm.size(), prk));
    CHECK_HEX(prk, 32, "19ef24a32c717b167f33a91d6f648bdf96596776afdb6377ac434c1c293ccb04");
    CHECK(cf_hkdf_expand(prk, nullptr, 0, okm, sizeof okm));
    CHECK_HEX(okm, 42, "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d9d201395faa4b61a96c8");
}

}  // namespace

void test_rfc9180()
{
    hkdf_rfc5869();
    x25519_rfc7748();
    derive_key_pairs();
    key_schedule_and_open();
}
