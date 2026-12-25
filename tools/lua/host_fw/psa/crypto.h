#pragma once
// الجزء المستعمل من PSA Crypto فوق OpenSSL
#include <openssl/evp.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/obj_mac.h>
#include <cstdint>
#include <cstring>
typedef int psa_status_t;typedef int psa_key_id_t;struct psa_key_attributes_t{int x;};
#define PSA_SUCCESS 0
#define PSA_ALG_SHA_256 1
#define PSA_ALG_ECDSA(x) 2
#define PSA_KEY_ATTRIBUTES_INIT {0}
#define PSA_KEY_TYPE_ECC_PUBLIC_KEY(x) 0
#define PSA_ECC_FAMILY_SECP_R1 0
#define PSA_KEY_USAGE_VERIFY_HASH 0
inline int psa_crypto_init(){return 0;}inline int psa_hash_compute(int,const uint8_t*d,size_t n,uint8_t*o,size_t,size_t*l){unsigned k=0;int r=EVP_Digest(d,n,o,&k,EVP_sha256(),0);*l=k;return r?0:-1;}
inline void psa_set_key_type(psa_key_attributes_t*,int){}inline void psa_set_key_bits(psa_key_attributes_t*,int){}inline void psa_set_key_usage_flags(psa_key_attributes_t*,int){}inline void psa_set_key_algorithm(psa_key_attributes_t*,int){}inline void psa_reset_key_attributes(psa_key_attributes_t*){}
inline EC_KEY*&psaKey(){static EC_KEY*k=nullptr;return k;}
inline int psa_import_key(psa_key_attributes_t*,const uint8_t*d,size_t n,psa_key_id_t*id){EC_KEY*k=EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);if(!EC_KEY_oct2key(k,d,n,0)){EC_KEY_free(k);return -1;}psaKey()=k;*id=1;return 0;}
inline int psa_verify_hash(int,int,const uint8_t*h,size_t hn,const uint8_t*s,size_t n){ECDSA_SIG*g=ECDSA_SIG_new();ECDSA_SIG_set0(g,BN_bin2bn(s,n/2,0),BN_bin2bn(s+n/2,n/2,0));int r=ECDSA_do_verify(h,hn,g,psaKey());ECDSA_SIG_free(g);return r==1?0:-1;}
inline void psa_destroy_key(int){EC_KEY_free(psaKey());psaKey()=nullptr;}
