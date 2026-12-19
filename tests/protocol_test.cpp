#include "EspNowTxCore.h"
#include "EspNowBotCore.h"
#include "BindPhrase.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>
using namespace espnowlink;
static int fails=0,checks=0;
#define CHECK(c) do{checks++; if(!(c)){fails++;printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c);}}while(0)
static double rnd(){return rand()/(double)RAND_MAX;}

struct Sim {
  TxCore tx; BotCore bot; uint32_t now; uint32_t ch[16]; bool arm=false; bool txOn=true; uint8_t wch=6; uint8_t rate=50; double loss=0; 
  uint32_t next; std::vector<std::vector<uint8_t>> log; int overlap=0; uint32_t rcSent=0,tlmSent=0;
  Sim(const char*p1,const char*p2,uint8_t m1,uint8_t m2,uint32_t t0=1000,uint8_t fixed=0){
    now=t0; next=t0; for(auto&c:ch)c=992; uint8_t u[6]; uidFromBindPhrase(p1,u); tx.begin(u,m1,0x1234); uidFromBindPhrase(p2,u); bot.begin(u,m2,fixed,300,now);}
  bool heard(){int d=abs((int)bot.currentWifiChannel()-(int)wch); return d==0||(d<=overlap&&rnd()<.5);}
  void step(){ now++;
    if(txOn&&(int32_t)(now-next)>=0){next+=1000/rate; RcPacket p; size_t n=tx.buildRc(p,ch,arm,wch,rate); rcSent++;
      log.emplace_back((uint8_t*)&p,(uint8_t*)&p+n);
      if(rnd()>=loss&&heard()) bot.onPacket((uint8_t*)&p,n,-50,now);}
    bot.update(now);
    TlmPacket t; size_t n=bot.buildTelemetry(t,now); if(n){tlmSent++; if(rnd()>=loss&&txOn&&bot.currentWifiChannel()==wch) tx.onPacket((uint8_t*)&t,n,-55,now);}
  }
  void run(uint32_t ms){while(ms--)step();}
};
int main(int argc,char**argv){
  // SipHash reference vectors (key 00..0f, message 00..n-1)
  {uint8_t k[16],m[64];for(int i=0;i<16;i++)k[i]=i;for(int i=0;i<64;i++)m[i]=i;
   CHECK(sipHash24(k,m,0)==0x726fdb47dd0e0e31ULL); CHECK(sipHash24(k,m,15)==0xa129ca6149be45e5ULL); CHECK(sipHash24(k,m,8)==0x93f5f5799a932462ULL);}
  // UIDs against python, passed in as phrase,hex
  for(int i=1;i+1<argc;i+=2){uint8_t u[6];uidFromBindPhrase(argv[i],u);char h[13];for(int j=0;j<6;j++)sprintf(h+2*j,"%02x",u[j]);CHECK(std::string(h)==argv[i+1]);}
  // links on every WiFi channel, every rate, quickly
  uint32_t worst=0;
  for(int r:{25,50,100})for(int c=1;c<=11;c++)for(int ov:{0,2}){Sim s("abc","abc",5,5);s.wch=c;s.rate=r;s.overlap=ov;uint32_t t=0;while(!s.bot.linked()&&t<10000){s.step();t++;}
    CHECK(s.bot.linked());CHECK(s.bot.currentWifiChannel()==c);if(t>worst)worst=t;s.run(1500);CHECK(s.bot.linked());CHECK(s.bot.currentWifiChannel()==c);CHECK(s.tx.linked(s.now));CHECK(s.bot.linkQuality()==100);CHECK(s.tx.getDownlinkLq()==100);}
  printf("worst connect time, no loss: %u ms\n",worst);
  // wrong phrase: never links, no reply
  {Sim s("abc","abd",5,5);s.run(20000);CHECK(!s.bot.linked());CHECK(!s.tx.linked(s.now));CHECK(!s.tx.wrongModel(s.now));CHECK(s.tlmSent==0);}
  // wrong model: never links, radio is told which ID
  {Sim s("abc","abc",5,7);s.run(8000);CHECK(!s.bot.linked());CHECK(!s.bot.armed());CHECK(!s.tx.linked(s.now));bool seen=false;for(int i=0;i<4000;i++){s.step();seen|=s.tx.wrongModel(s.now);}CHECK(seen);CHECK(s.tx.wrongModelId()==7);}
  // failsafe time, arm latch
  {Sim s("abc","abc",5,5);s.arm=true;s.run(4000);CHECK(s.bot.linked());CHECK(!s.bot.armed()); // was armed before connect
   s.arm=false;s.run(100);CHECK(!s.bot.armed());s.arm=true;s.run(100);CHECK(s.bot.armed());s.ch[1]=1811;s.run(50);CHECK(s.bot.raw(1)==1811);
   s.txOn=false;uint32_t t=0;while(s.bot.linked()){s.step();t++;}printf("failsafe after %u ms\n",t);CHECK(t<=325);CHECK(!s.bot.armed());
   s.txOn=true;s.next=s.now;s.run(2000);CHECK(s.bot.linked());CHECK(!s.bot.armed());s.arm=false;s.run(60);s.arm=true;s.run(60);CHECK(s.bot.armed());}
  // replay while linked and bit flips
  {Sim s("abc","abc",5,5);s.run(3000);s.arm=true;s.ch[0]=1500;s.run(100);auto old=s.log[20];uint16_t v=s.bot.raw(0);s.bot.onPacket(old.data(),old.size(),-50,s.now);CHECK(s.bot.raw(0)==v);
   int n=0;for(size_t b=0;b<old.size()*8;b++){BotCore c;uint8_t u[6];uidFromBindPhrase("abc",u);c.begin(u,5,6,300,0);for(int k=0;k<5;k++){auto p=s.log[s.log.size()-6+k];p[b/8]^=1<<(b%8);c.onPacket(p.data(),p.size(),-50,k*20);}n+=c.linked();}CHECK(n==0);
   for(size_t len=0;len<80;len++){std::vector<uint8_t>j(len);for(auto&x:j)x=rand();if(len>3){j[0]='E';j[1]='N';j[2]=1;j[3]=1+(rand()&1);}s.bot.onPacket(j.data(),len,0,s.now);s.tx.onPacket(j.data(),len,0,s.now);}CHECK(s.bot.linked());}
  // loss
  for(double L:{.1,.3,.5}){Sim s("abc","abc",5,5);s.loss=L;s.run(15000);int up=0,ok=0;double q=0;for(int i=0;i<60000;i++){s.step();up+=s.bot.linked();ok+=s.tx.linked(s.now);q+=s.bot.linkQuality();}printf("loss %.0f%%: bot linked %.1f%%, radio shows link %.1f%%, mean LQ %.0f\n",L*100,up/600.,ok/600.,q/60000);if(L<.4)CHECK(up>59500);}
  // millis() rollover
  {Sim s("abc","abc",5,5,0xFFFFFFFF-4000);s.run(3000);CHECK(s.bot.linked());s.run(5000);CHECK(s.bot.linked());CHECK(s.tx.linked(s.now));s.txOn=false;s.run(400);CHECK(!s.bot.linked());s.txOn=true;s.next=s.now;s.run(3000);CHECK(s.bot.linked());}
  // radio changes WiFi channel
  {Sim s("abc","abc",5,5);s.run(3000);s.wch=11;s.run(4500);CHECK(s.bot.linked());CHECK(s.bot.currentWifiChannel()==11);}
  // radio switches model away: bot stops; switching back works with a new session
  {Sim s("abc","abc",5,5);s.run(3000);uint8_t u[6];uidFromBindPhrase("abc",u);s.tx.begin(u,9,77);s.run(400);CHECK(!s.bot.linked());s.tx.begin(u,5,78);s.run(3000);CHECK(s.bot.linked());CHECK(s.tx.linked(s.now));}
  // telemetry content
  {Sim s("abc","abc",5,5);packText(s.bot.telemetry().status,15,"exactly15chars!");packText(s.bot.telemetry().name,12,"Rover;\x01");s.bot.telemetry().batteryMv=7412;s.bot.telemetry().flags|=TLM_BATTERY;s.run(3000);char b[17];unpackText(b,s.tx.telemetry().status,15);CHECK(std::string(b)=="exactly15chars!");unpackText(b,s.tx.telemetry().name,12);CHECK(std::string(b)=="Rover??");CHECK(s.tx.telemetry().batteryMv==7412);CHECK(s.tx.telemetry().flags==(TLM_BATTERY|TLM_LINKED));}
  printf("%d checks, %d failed\n",checks,fails);return fails!=0;}
