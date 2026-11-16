// Included by storage.cpp so all transfers reuse the original validated storage paths.
#include "collection_ui.hpp"
#include "item_craft.hpp"
#include "skill.hpp"
#include <common/random.hpp>
#include <common/socket.hpp>
#include <common/timer.hpp>
#include <regex>
#include <set>
#include <sstream>
#include <limits>
static uint32 collection_ui_db_revision=1;
namespace collection_native {
enum : uint16 { BEGIN=0xfb10,TOKEN_HIGH,REVISION,ITEM,STATE,ZENY,FEE_PUT,FEE_GET,END,DETAIL,TEXT,RESULT,CLOSE,TOTAL_BEGIN,TOTAL_TEXT,TOTAL_END,PICK_BEGIN,PICK_ITEM,PICK_TEXT,PICK_END,ACTIVE,DETAIL_END };
static void wire(map_session_data& sd,uint16 tag,uint32 low=0,uint16 extra=0){
 PACKET_ZC_ITEM_CRAFT p{};p.packetType=HEADER_ZC_ITEM_CRAFT;p.version=1;p.data=uint64{low}|(uint64{extra}<<32)|(uint64{tag}<<48);clif_send(&p,sizeof(p),&sd,SELF);
}
static void text(map_session_data& sd,uint16 tag,const std::string& value,size_t cap){
 const size_t n=std::min(value.size(),cap-1);
 for(size_t at=0;at<=n;at+=4){uint32 low=0;const size_t take=std::min(size_t{4},n-at);if(take)memcpy(&low,value.data()+at,take);wire(sd,tag,low,static_cast<uint16>(at));}
}
static std::string joined(const std::vector<std::string>& lines,size_t first=0,size_t count=8){
 std::string out;for(size_t i=first;i<lines.size()&&i<first+count;++i){if(!out.empty())out+='\n';out+=lines[i];}return out;
}
static bool eligible(map_session_data& sd,int32 index,t_itemid id){
 if(index<0||index>=sd.status.inventory_slots||index>=MAX_INVENTORY||!sd.inventory_data[index])return false;
 const item& it=sd.inventory.u.items_inventory[index];
 return it.nameid==id&&it.amount>0&&!it.equip&&!it.expire_time&&!itemdb_ishatched_egg(&it);
}
static int32 stored(map_session_data& sd,t_itemid id){
 const auto& stor=sd.premiumStorage;
 for(int32 i=0;i<stor.max_amount&&i<MAX_STORAGE;++i)if(stor.u.items_storage[i].nameid==id&&stor.u.items_storage[i].amount>0)return i;
 return -1;
}
static bool available(map_session_data& sd){
 return chrif_isconnected()&&!pc_isdead(&sd)&&!sd.item_craft_transaction&&!pc_cant_act2(&sd,true)&&
  (!sd.npc_id||sd.npc_id==sd.collection_ui_npc)&&!sd.chatID;
}
static void snapshot(map_session_data& sd,bool opening){
 sd.collection_ui_token=(uint64{static_cast<uint32>(rnd())}<<32)|static_cast<uint32>(rnd());if(!sd.collection_ui_token)sd.collection_ui_token=1;
 sd.collection_ui_revision=collection_ui_db_revision;sd.collection_ui_expire=gettick()+1800000;
 sd.collection_ui_candidates.clear();sd.collection_ui_pick_id=0;
 wire(sd,BEGIN,static_cast<uint32>(sd.collection_ui_token),opening?1:0);
 wire(sd,TOKEN_HIGH,static_cast<uint32>(sd.collection_ui_token>>32));wire(sd,REVISION,collection_ui_db_revision);
 std::vector<t_itemid> ids;for(const auto& row:collection_db)ids.push_back(row.first);
 // Keep already-owned retired entries visible so DB edits cannot trap an item.
 for(int32 i=0;i<sd.premiumStorage.max_amount&&i<MAX_STORAGE;++i){const auto& it=sd.premiumStorage.u.items_storage[i];if(it.nameid&&it.amount>0)ids.push_back(it.nameid);}
 std::sort(ids.begin(),ids.end());ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
 std::map<t_itemid,uint32> counts;
 for(int32 i=0;i<sd.status.inventory_slots&&i<MAX_INVENTORY;++i){const item& it=sd.inventory.u.items_inventory[i];if(eligible(sd,i,it.nameid))counts[it.nameid]+=it.amount;}
 uint16 index=0;for(t_itemid id:ids){if(index>=4096)break;auto data=item_db.find(id);if(!data)continue;
  wire(sd,ITEM,id,index);uint32 state=(stored(sd,id)>=0?1u:0u)|(collection_db.find(id)?0u:128u)|(uint32{data->type==IT_CARD?1u:data->type==IT_WEAPON?2u:data->type==IT_ARMOR?3u:4u}<<1)|(std::min(counts[id],uint32{65535})<<8);wire(sd,STATE,state,index);++index;
 }
 wire(sd,ZENY,sd.status.zeny);wire(sd,FEE_PUT,battle_config.collection_deposit_fee);wire(sd,FEE_GET,battle_config.collection_withdraw_fee);wire(sd,END,index);
}
static void detail(map_session_data& sd,t_itemid id){
 auto row=collection_db.find(id);if(!row&&stored(sd,id)<0)return;
 wire(sd,DETAIL,id);text(sd,TEXT,row?joined(row->display_bonuses,0,32):std::string("\xE4\xC1\xE8\xC1\xD5\xE2\xBA\xB9\xD1\xCA\xE1\xC5\xE9\xC7\x20\xCA\xD2\xC1\xD2\xC3\xB6\xB6\xCD\xB9\xA4\xD7\xB9\xE4\xCD\xE0\xB7\xE7\xC1\xE4\xB4\xE9"),1024);wire(sd,DETAIL_END,id);
}
static void candidates(map_session_data& sd,t_itemid id,uint32 page){
 sd.collection_ui_pick_id=id;sd.collection_ui_candidates.clear();
 if(collection_db.find(id)&&stored(sd,id)<0)for(int16 i=0;i<sd.status.inventory_slots&&i<MAX_INVENTORY;++i)if(eligible(sd,i,id))sd.collection_ui_candidates.emplace(i,sd.inventory.u.items_inventory[i]);
 const uint32 count=static_cast<uint32>(sd.collection_ui_candidates.size());if(page>=(count+7)/8)page=0;
 wire(sd,PICK_BEGIN,count,static_cast<uint16>(page));uint32 at=0;
 for(const auto& row:sd.collection_ui_candidates){if(at<page*8||at>=(page+1)*8){++at;continue;}
  const item& it=row.second;wire(sd,PICK_ITEM,id,static_cast<uint16>(row.first));
  std::string desc="Refine +"+std::to_string(it.refine)+" | Qty "+std::to_string(it.amount);
  if(it.enchantgrade)desc+=" | Grade "+std::to_string(it.enchantgrade);
  for(int i=0;i<MAX_SLOTS;++i)if(it.card[i])desc+="\nCard "+std::to_string(i+1)+": "+std::to_string(it.card[i]);
  for(int i=0;i<MAX_ITEM_RDM_OPT;++i)if(it.option[i].id)desc+="\nOption "+std::to_string(it.option[i].id)+": "+std::to_string(it.option[i].value)+" / "+std::to_string(it.option[i].param);
  if(it.bound)desc+="\nBound: "+std::to_string(it.bound);
  if(!it.identify)desc+="\nUnidentified";
  text(sd,PICK_TEXT,desc,512);++at;
 }
 wire(sd,PICK_END,count,static_cast<uint16>(page));
}
} // namespace collection_native

// Read only constant bonus statements. Previewing an unowned item never runs its Script.
std::vector<std::string> collection_ui_describe(const std::string& source){
 std::string rest=std::regex_replace(source,std::regex(R"(/\*[\s\S]*?\*/|//[^\r\n]*)"),"");CollectionBonusMap totals;
 static const std::regex statement(R"(^\s*bonus([2-5]?)\s+([^;]+);)");std::smatch match;
 bool valid=true;
 while(rest.find_first_not_of(" \t\r\n")!=std::string::npos){
  if(!std::regex_search(rest,match,statement)){valid=false;break;}
  const int count=match[1].str().empty()?1:match[1].str()[0]-'0';std::vector<int32> args;std::stringstream parts(match[2].str());std::string part;
  while(std::getline(parts,part,',')){
   const auto a=part.find_first_not_of(" \t\r\n"),b=part.find_last_not_of(" \t\r\n");if(a==std::string::npos){valid=false;break;}part=part.substr(a,b-a+1);int64 value=0;
   if(part.size()>2&&part.front()=='"'&&part.back()=='"'){value=skill_name2id(part.substr(1,part.size()-2).c_str());if(!value)valid=false;}
   else {char* end=nullptr;value=strtoll(part.c_str(),&end,10);if(!end||*end){if(!script_get_constant(part.c_str(),&value))valid=false;}}
   if(value<INT32_MIN||value>INT32_MAX)valid=false;args.push_back(static_cast<int32>(value));
  }
  if(!valid||args.size()!=static_cast<size_t>(count+1)){valid=false;break;}
  const int32 value=args.back();args.pop_back();totals[args]+=value;rest.erase(0,match.length());
 }
 if(!valid)return {"Bonus description requires a constant bonus script."};
 return collection_bonus_lines(totals);
}

bool collection_ui_open(map_session_data& sd){
 if(sd.collection_ui_requested||pc_isdead(&sd)||pc_cant_act2(&sd)||!chrif_isconnected()||(sd.state.collection_flag&PCCOLLECTION_LOAD)||collection_db.empty()||collection_db.size()>4096)return false;
 sd.collection_ui_map=sd.m;sd.collection_ui_npc=sd.npc_id;sd.collection_ui_requested=true;
 if(!storage_premiumStorage_load(&sd,COLLECTION_STORAGE,STOR_MODE_ALL)){sd.collection_ui_requested=false;return false;}
 return true;
}
void collection_ui_loaded(map_session_data& sd){
 sd.collection_ui_requested=false;
 if(sd.premiumStorage.stor_id!=COLLECTION_STORAGE||!collection_native::available(sd))return;
 collection_native::snapshot(sd,true);
}
void collection_ui_closed(map_session_data& sd){
 const bool notify=sd.collection_ui_token!=0;if(sd.collection_ui_active)sd.premiumStorage.status=false;sd.collection_ui_active=false;sd.collection_ui_requested=false;sd.collection_ui_token=0;sd.collection_ui_candidates.clear();sd.collection_ui_pick_id=0;
 if(notify)collection_native::wire(sd,collection_native::CLOSE);
}
void collection_ui_reload(){
 if(++collection_ui_db_revision==0)++collection_ui_db_revision;
 auto* it=mapit_getallusers();for(auto* sd=static_cast<map_session_data*>(mapit_first(it));mapit_exists(it);sd=static_cast<map_session_data*>(mapit_next(it)))if(sd->collection_ui_active)collection_native::snapshot(*sd,false);mapit_free(it);
}
bool collection_ui_request(map_session_data& sd,uint64 token,uint16 command,uint32 argument){
 using namespace collection_native;
 if(!token||token!=sd.collection_ui_token)return false;
 if(command==0){if(sd.collection_ui_active)storage_premiumStorage_close(&sd);else collection_ui_closed(sd);return true;}
 if(DIFF_TICK(gettick(),sd.collection_ui_expire)>0||sd.m!=sd.collection_ui_map||sd.premiumStorage.stor_id!=COLLECTION_STORAGE||!available(sd)){
  if(sd.collection_ui_active)storage_premiumStorage_close(&sd);else collection_ui_closed(sd);return false;
 }
 if(command==2){
  if(sd.state.storage_flag&&!sd.collection_ui_active){collection_ui_closed(sd);return false;}
  sd.collection_ui_active=true;sd.state.storage_flag=3;sd.premiumStorage.status=true;sd.premiumStorage.state.get=sd.premiumStorage.state.put=1;wire(sd,ACTIVE);return true;
 }
 if(!sd.collection_ui_active)return false;
 if(sd.collection_ui_revision!=collection_ui_db_revision){snapshot(sd,false);return false;}
 if(command==1){snapshot(sd,false);return true;}
 if(command==3){detail(sd,argument);return true;}
 if(command==4){candidates(sd,argument,0);return true;}
 if(command==5){candidates(sd,sd.collection_ui_pick_id,argument);return true;}
 if(command==8){
  const auto lines=collection_bonus_lines(sd.collection_bonus_totals);size_t start=std::min(size_t{argument},lines.size());
  wire(sd,TOTAL_BEGIN,static_cast<uint32>(lines.size()),static_cast<uint16>(start));text(sd,TOTAL_TEXT,joined(lines,start,8),4096);wire(sd,TOTAL_END,static_cast<uint32>(lines.size()),static_cast<uint16>(start));return true;
 }
 if(command!=6&&command!=7)return false;
 bool success=false;
 if(command==6){
  if(argument<MAX_INVENTORY){auto chosen=sd.collection_ui_candidates.find(static_cast<int16>(argument));
   if(chosen!=sd.collection_ui_candidates.end()&&eligible(sd,argument,sd.collection_ui_pick_id)&&collection_db.find(sd.collection_ui_pick_id)&&stored(sd,sd.collection_ui_pick_id)<0&&
    !memcmp(&chosen->second,&sd.inventory.u.items_inventory[argument],sizeof(item))){
    t_itemid id=sd.collection_ui_pick_id;storage_storageadd(&sd,&sd.premiumStorage,argument,1);success=stored(sd,id)>=0;
   }
  }
 }else {int32 index=stored(sd,argument);if(index>=0){int32 before=sd.premiumStorage.u.items_storage[index].amount;storage_storageget(&sd,&sd.premiumStorage,index,1,false);success=sd.premiumStorage.u.items_storage[index].amount<before;}}
 wire(sd,RESULT,success?0:1,command);snapshot(sd,false);return success;
}
