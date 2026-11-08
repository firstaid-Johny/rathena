// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
#ifndef ITEM_CRAFT_HPP
#define ITEM_CRAFT_HPP
#include <common/database.hpp>
#include <common/mmo.hpp>
#include <vector>

class map_session_data;
struct s_item_craft_material {
    t_itemid item = 0;
    uint16 amount = 1;
    bool consume_on_failure = true;
};
struct s_item_craft_booster {
    t_itemid item = 0;
    uint16 amount = 1;
    uint16 chance_bonus = 0;
};
struct s_item_craft_recipe {
    uint16 id = 0;
    t_itemid result = 0;
    std::string category;
    uint16 chance = 10000;
    uint32 zeny = 0;
    uint32 cash_points = 0;
    std::vector<s_item_craft_material> materials;
    std::vector<s_item_craft_booster> boosters;
};
class ItemCraftDatabase : public TypesafeYamlDatabase<uint16, s_item_craft_recipe> {
public:
    ItemCraftDatabase() : TypesafeYamlDatabase("ITEM_CRAFT_DB", 1) {}
    const std::string getDefaultLocation() override;
    uint64 parseBodyNode(const ryml::NodeRef& node) override;
    bool valid = true;
    void clear() override { TypesafeYamlDatabase::clear(); valid = true; }
};
// Crafting protocol v1, independent of Enchant UI packets.
#pragma pack(push,1)
struct PACKET_ZC_ITEM_CRAFT { uint16 packetType; uint16 version; uint64 data; };
struct PACKET_CZ_ITEM_CRAFT { uint16 packetType; uint64 token; uint16 recipe; uint32 booster; };
#pragma pack(pop)
static_assert(sizeof(PACKET_ZC_ITEM_CRAFT) == 12, "Craft response ABI");
static_assert(sizeof(PACKET_CZ_ITEM_CRAFT) == 16, "Craft request ABI");
constexpr uint16 HEADER_ZC_ITEM_CRAFT = 0x0c50;
constexpr uint16 HEADER_CZ_ITEM_CRAFT = 0x0c51;
void clif_parse_item_craft(int32 fd, map_session_data* sd);

extern ItemCraftDatabase item_craft_db;
void item_craft_reload();
bool item_craft_open(map_session_data& sd);
// Returns true for the reserved crafting envelope, including rejected requests.
bool item_craft_request(map_session_data& sd, uint64 token, uint16 recipe, t_itemid booster);
#endif
