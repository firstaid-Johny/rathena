// Server-only keyed pseudonym for SQL audit. Raw MACs are never SQL values.
#ifndef LOGINMAC_HASH_HPP
#define LOGINMAC_HASH_HPP
#include "loginmac.hpp"
#include <array>
#include <fstream>
#include <string>
#ifdef _WIN32
#include <common/winapi.hpp>
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
#else
#include <openssl/hmac.h>
#include <openssl/evp.h>
#endif
struct LoginMacHashKey {
 std::array<unsigned char,32> bytes{};bool ready=false;
#ifdef _WIN32
 BCRYPT_ALG_HANDLE algorithm=nullptr;
 ~LoginMacHashKey(){if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);}
#endif
};
inline LoginMacHashKey& login_mac_hash_key(){static LoginMacHashKey key;return key;}
inline bool login_mac_hash_init(const char* path){
 std::ifstream file(path,std::ios::binary);char text[67]{};if(!file)return false;file.read(text,sizeof(text));const auto n=file.gcount();if(n<64||n>66)return false;
 if((n==65&&text[64]!='\n')||(n==66&&(text[64]!='\r'||text[65]!='\n')))return false;
 std::array<unsigned char,32> bytes{};for(int i=0;i<32;++i){int a=login_mac_hex(text[i*2]),b=login_mac_hex(text[i*2+1]);if(a<0||b<0)return false;bytes[i]=(unsigned char)((a<<4)|b);}
 auto& key=login_mac_hash_key();
#ifdef _WIN32
 if(!key.algorithm&&BCryptOpenAlgorithmProvider(&key.algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)<0)return false;
#endif
 key.bytes=bytes;key.ready=true;return true;
}
inline bool login_mac_hash_token(const LoginMac& mac,char (&out)[65]){
 memset(out,0,sizeof(out));if(mac.status!=1)return true;auto& key=login_mac_hash_key();if(!key.ready)return false;
 const auto canonical=login_mac_parse(mac.address,sizeof(mac.address));if(canonical.status!=1)return false;
 std::string message="fa-rathena/login-mac/v1:";message+=canonical.address;unsigned char digest[32]{};bool ok=false;
#ifdef _WIN32
 BCRYPT_HASH_HANDLE hash=nullptr;
 if(BCryptCreateHash(key.algorithm,&hash,nullptr,0,key.bytes.data(),(ULONG)key.bytes.size(),0)>=0){ok=BCryptHashData(hash,(PUCHAR)message.data(),(ULONG)message.size(),0)>=0&&BCryptFinishHash(hash,digest,sizeof(digest),0)>=0;BCryptDestroyHash(hash);}
#else
 unsigned int length=0;ok=HMAC(EVP_sha256(),key.bytes.data(),(int)key.bytes.size(),(const unsigned char*)message.data(),message.size(),digest,&length)!=nullptr&&length==sizeof(digest);
#endif
 if(ok){static const char hex[]="0123456789abcdef";for(int i=0;i<32;++i){out[i*2]=hex[digest[i]>>4];out[i*2+1]=hex[digest[i]&15];}}
 volatile unsigned char* clear=digest;for(size_t i=0;i<sizeof(digest);++i)clear[i]=0;return ok;
}
#endif
