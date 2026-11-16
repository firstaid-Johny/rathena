// Native Collection UI; account storage remains the source of truth.
#ifndef COLLECTION_UI_HPP
#define COLLECTION_UI_HPP
#include <map>
#include <string>
#include <vector>
#include <common/cbasetypes.hpp>
class map_session_data;
using CollectionBonusMap = std::map<std::vector<int32>,int64>;
std::vector<std::string> collection_bonus_lines(const CollectionBonusMap& input);
std::vector<std::string> collection_ui_describe(const std::string& source);
bool collection_ui_open(map_session_data& sd);
void collection_ui_loaded(map_session_data& sd);
void collection_ui_closed(map_session_data& sd);
void collection_ui_reload();
bool collection_ui_request(map_session_data& sd,uint64 token,uint16 command,uint32 argument);
#endif
