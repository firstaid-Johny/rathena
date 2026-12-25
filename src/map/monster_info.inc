// Read-only Monster Info, carried by the FirstAid UI envelope.
// The client supplies only the monster ID and a request sequence number.
#include <common/utils.hpp>
#include "mob.hpp"
#include "battle.hpp"
#include "../config/const.hpp"
namespace monster_info {
enum : uint16 { Begin=0xfc10, Value, Item, Rates, End, Retry };
static void request(map_session_data& sd, uint32 id, uint64 token) {
	fa_perf::Scope perf_scope(fa_perf::Info);
    if(!sd.state.active || token == 0 || token > UINT32_MAX || !id || id > UINT16_MAX)
        return;
    auto send = [&](uint16 tag, uint32 data, uint16 extra=0) {
        PACKET_ZC_ITEM_CRAFT packet{};
        packet.packetType=HEADER_ZC_ITEM_CRAFT;
        packet.version=1;
        packet.data=uint64(data)|(uint64(extra)<<32)|(uint64(tag)<<48);
        clif_send(&packet,sizeof(packet),&sd,SELF);
    };
    auto now=gettick();
    if(DIFF_TICK(now,sd.monster_info_next)<0) {
        send(Retry,static_cast<uint32>(token),1);
        return;
    }
    sd.monster_info_next=now+150;
    const auto mob=mob_db.find(static_cast<uint16>(id));
    if(!mob || mob_spawn_data.find(static_cast<uint16>(id))==mob_spawn_data.end()){
        send(Retry,static_cast<uint32>(token),2);
        return;
    }
    const auto& s=mob->status;
    t_exp base=mob->base_exp, job=mob->job_exp;
    if(pc_isvip(&sd)){
        base+=base*battle_config.vip_base_exp_increase/100;
        job+=job*battle_config.vip_job_exp_increase/100;
    }
    int32 modifier=100;
#ifdef RENEWAL_EXP
    if(battle_config.atcommand_mobinfo_type){
        int32 penalty=pc_level_penalty_mod(&sd,PENALTY_EXP,mob);
        base=base*penalty/100; job=job*penalty/100;
    }
#endif
#ifdef RENEWAL_DROP
    if(battle_config.atcommand_mobinfo_type)
        modifier=pc_level_penalty_mod(&sd,PENALTY_DROP,mob);
#endif
    send(Begin,static_cast<uint32>(token),static_cast<uint16>(id));
    uint16 index=0;
    auto stat=[&](int64 x){send(Value,static_cast<uint32>(x),index++);};
    auto big=[&](uint64 x){stat(static_cast<uint32>(x));stat(x>>32);};
    stat(mob->lv);stat(s.max_hp);big(base);big(job);
    stat(MOB_HIT(mob));stat(MOB_FLEE(mob));stat(s.def);stat(s.mdef);
    stat(s.str);stat(s.agi);stat(s.vit);stat(s.int_);stat(s.dex);stat(s.luk);
    stat(s.batk+s.rhw.atk);stat(s.batk+s.rhw.atk2);
    stat(s.rhw.range);stat(mob->range2);stat(mob->range3);
    stat(s.size);stat(s.race);stat(s.def_ele);stat(s.ele_lv);big(mob->mexp);
    uint16 count=0;
    auto drop=[&](t_itemid item,int32 normal,int32 buffed,bool mvp){
        if(count>=256)return;
        send(Item,item,count|(mvp?0x8000:0));
        send(Rates,uint32(cap_value(normal,0,10000)) | (uint32(cap_value(buffed,0,10000))<<16),count++);
    };
    for(const auto& d:mob->dropitem){
        if(!d || !d->nameid || d->rate<1 || !item_db.find(d->nameid))continue;
        drop(d->nameid,d->rate,mob_getdroprate(&sd,mob,d->rate,modifier),false);
    }
    if(mob->get_bosstype()==BOSSTYPE_MVP){
        float remaining=100.f;
        for(const auto& d:mob->mvpitem){
            if(!d || !d->nameid || !item_db.find(d->nameid))continue;
            float chance=float(d->rate)*remaining/10000.f;
            if(battle_config.item_drop_mvp_mode==0)remaining-=chance;
            int32 rate=static_cast<int32>(chance*100.f+.5f);
            if(chance>0)drop(d->nameid,rate,rate,true);
        }
    }
    send(End,static_cast<uint32>(token),count);
}
}

