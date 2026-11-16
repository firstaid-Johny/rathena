// Login device audit: untrusted MAC reported by the client, never authentication proof.
#ifndef LOGINMAC_HPP
#define LOGINMAC_HPP
#include <cstddef>
#include <cstdint>
#include <cstring>
struct LoginMac {
 char address[18]{}; // Canonical AA:BB:CC:DD:EE:FF, or empty when unavailable.
 uint8_t status=0;   // 0=missing, 1=valid format, 2=invalid format/address.
 uint16_t packet=0;
};
inline int login_mac_hex(unsigned char c){
 if(c>='0'&&c<='9')return c-'0';
 if(c>='a'&&c<='f')return c-'a'+10;
 if(c>='A'&&c<='F')return c-'A'+10;
 return -1;
}
inline LoginMac login_mac_parse(const char* raw,std::size_t bound,uint16_t packet=0){
 LoginMac out;out.packet=packet;
 if(!raw||!bound)return out;
 std::size_t n=0;while(n<bound&&raw[n])++n;
 if(n==0)return out;
 out.status=2;
 if(n!=12&&n!=17)return out;
 uint8_t bytes[6]{};
 for(std::size_t i=0;i<6;++i){
  std::size_t at=i*(n==12?2:3);
  int a=login_mac_hex(static_cast<unsigned char>(raw[at]));
  int b=login_mac_hex(static_cast<unsigned char>(raw[at+1]));
  if(a<0||b<0)return out;
  if(n==17&&i<5&&(raw[at+2]!=raw[2]||(raw[2]!=':'&&raw[2]!='-')))return out;
  bytes[i]=static_cast<uint8_t>((a<<4)|b);
 }
 bool any=false;for(auto b:bytes)any|=b!=0;
 if(!any){out.status=0;return out;}
 if(bytes[0]&1)return out; // multicast/broadcast cannot identify an adapter.
 static const char hex[]="0123456789ABCDEF";
 for(std::size_t i=0;i<6;++i){out.address[i*3]=hex[bytes[i]>>4];out.address[i*3+1]=hex[bytes[i]&15];if(i<5)out.address[i*3+2]=':';}
 out.status=1;return out;
}
// Missing MAC fields in older login packets must clear the previous attempt's value.
template<class P> auto login_mac_capture(const P& p,int)->decltype((void)p.mac,LoginMac{}){
 return login_mac_parse(p.mac,sizeof(p.mac),static_cast<uint16_t>(p.packetType));
}
template<class P> LoginMac login_mac_capture(const P& p,long){LoginMac out;out.packet=static_cast<uint16_t>(p.packetType);return out;}
#endif
