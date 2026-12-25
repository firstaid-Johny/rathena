// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
#include "item_craft.hpp"
#include <common/fa_perf.hpp>
#include "collection_ui.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <common/random.hpp>
#include <common/showmsg.hpp>
#include <common/socket.hpp>
#include <common/timer.hpp>
#include "achievement.hpp"
#include "clif.hpp"
#include "itemdb.hpp"
#include "log.hpp"
#include "pc.hpp"
#include "status.hpp"

ItemCraftDatabase item_craft_db;
static uint32 craft_revision = 0;
static uint32 craft_nonce = 0;
// Private Craft protocol messages. Native Enchant packets are never used.
static constexpr uint16 CRAFT_BEGIN = 0xfa10, CRAFT_COUNT = 0xfa11;
static constexpr uint16 CRAFT_ZENY = 0xfa12, CRAFT_CASH = 0xfa13;
static constexpr uint16 CRAFT_RESULT = 0xfa14, CRAFT_END = 0xfa15;
static constexpr uint16 CRAFT_CLOSE = 0xfa16, CRAFT_RECIPE_HASH = 0xfa17;
static constexpr uint16 CRAFT_RECIPE_CHANCE = 0xfa18, CRAFT_BOOSTER_CHANCE = 0xfa19;
static constexpr uint32 CRAFT_TIMEOUT_MS = 300000;

const std::string ItemCraftDatabase::getDefaultLocation() {
    return std::string(db_path) + "/item_craft.yml";
}
uint64 ItemCraftDatabase::parseBodyNode(const ryml::NodeRef& node) {
    auto fail = [this, &node](const char* text) {
        this->valid = false;
        this->invalidWarning(node, "%s\n", text);
        return uint64{0};
    };
    auto row = std::make_shared<s_item_craft_recipe>();
    std::string name;
    if (!this->asUInt16(node, "Id", row->id) || row->id == 0 || row->id > 255)
        return fail("Craft Id must be in 1..255.");
    if (!this->asString(node, "Category", row->category)) return fail("Missing craft Category.");
    // Preserve existing recipes while presenting all remaining groups as Other.
    if (row->category == "Accessory" || row->category == "General") row->category = "Other";
    if (row->category != "Weapon" && row->category != "Armor" &&
        row->category != "Costume" && row->category != "Other")
        return fail("Craft Category must be Weapon, Armor, Costume or Other.");
    if (!this->asString(node, "Result", name)) return fail("Missing craft Result.");
    auto result = item_db.search_aegisname(name.c_str());
    if (!result || result->flag.autoequip)
        return fail("Craft Result is unknown or has Autoequip.");
    if (row->category == "Other") {
        // Pet eggs require a pet SQL record; never create an orphan egg here.
        switch (result->type) {
            case IT_HEALING: case IT_USABLE: case IT_ETC: case IT_CARD:
            case IT_ARMOR: case IT_WEAPON: case IT_SHADOWGEAR:
            case IT_PETARMOR: case IT_AMMO: case IT_DELAYCONSUME:
            case IT_CASH: case IT_CHARM: break;
            default: return fail("Other Result has an unsupported item type; pet eggs are unsupported.");
        }
    } else if (result->type != IT_ARMOR && result->type != IT_WEAPON && result->type != IT_SHADOWGEAR)
        return fail("Equipment categories require an equipment Result.");
    row->result = result->nameid;
    if (this->nodeExists(node, "Chance") && !this->asUInt16(node, "Chance", row->chance)) return fail("Invalid Chance.");
    if (row->chance > 10000) return fail("Chance must be in 0..10000 (10000 = 100%).");
    if (this->nodeExists(node, "Zeny") && !this->asUInt32(node, "Zeny", row->zeny)) return fail("Invalid Zeny.");
    if (row->zeny > MAX_ZENY) return fail("Zeny exceeds MAX_ZENY.");
    if (this->nodeExists(node, "CashPoints") && !this->asUInt32(node, "CashPoints", row->cash_points)) return fail("Invalid CashPoints.");
    if (row->cash_points > MAX_CASHPOINT) return fail("CashPoints exceeds MAX_CASHPOINT.");
    if (!this->nodeExists(node, "Materials") || !node["Materials"].is_seq() ||
        node["Materials"].num_children() == 0 || node["Materials"].num_children() > 6)
        return fail("Craft Materials must contain 1..6 distinct items.");
    std::set<t_itemid> used;
    for (const auto& mat : node["Materials"]) {
        s_item_craft_material material;
        if (!this->asString(mat, "Item", name)) return fail("Missing Material Item.");
        auto item = item_db.search_aegisname(name.c_str());
        if (!item || item->nameid > 0xffffff || item->nameid == row->result || !used.insert(item->nameid).second)
            return fail("Unknown/duplicate Material, invalid ID, or Material equals Result.");
        material.item = item->nameid;
        if (this->nodeExists(mat, "Amount") && !this->asUInt16(mat, "Amount", material.amount)) return fail("Invalid Material Amount.");
        if (!material.amount || material.amount > MAX_AMOUNT) return fail("Material Amount must be in 1..MAX_AMOUNT.");
        if (this->nodeExists(mat, "ConsumeOnFailure") && !this->asBool(mat, "ConsumeOnFailure", material.consume_on_failure))
            return fail("Invalid ConsumeOnFailure.");
        row->materials.push_back(material);
    }
    if (this->nodeExists(node, "Boosters")) {
        if (!node["Boosters"].is_seq() || node["Boosters"].num_children() > 4) return fail("At most 4 optional Boosters are supported.");
        for (const auto& extra : node["Boosters"]) {
            s_item_craft_booster booster;
            if (!this->asString(extra, "Item", name)) return fail("Missing Booster Item.");
            auto item = item_db.search_aegisname(name.c_str());
            if (!item || item->nameid > 0xffffff || item->nameid == row->result || !used.insert(item->nameid).second)
                return fail("Unknown/duplicate Booster or Booster overlaps Materials/Result.");
            booster.item = item->nameid;
            if (this->nodeExists(extra, "Amount") && !this->asUInt16(extra, "Amount", booster.amount)) return fail("Invalid Booster Amount.");
            if (!booster.amount || booster.amount > MAX_AMOUNT || !this->asUInt16(extra, "ChanceBonus", booster.chance_bonus) || booster.chance_bonus > 10000)
                return fail("Invalid Booster Amount or ChanceBonus.");
            row->boosters.push_back(booster);
        }
    }
    this->put(row->id, row);
    return 1;
}

void item_craft_reload() {
    ++craft_revision; // An open window cannot submit a recipe from an older DB.
    item_craft_db.clear();
    if (!item_craft_db.load() || !item_craft_db.valid) {
        ShowError("Item Craft database is invalid; crafting is unavailable until fixed and reloaded.\n");
        item_craft_db.clear();
        item_craft_db.valid = false;
    }
}

static void craft_ui(map_session_data& sd, uint16 tag, uint64 value) {
    PACKET_ZC_ITEM_CRAFT p = {};
    p.packetType = HEADER_ZC_ITEM_CRAFT;
    p.version = 1;
    p.data = (uint64{tag} << 48) | (value & 0x0000ffffffffffffULL);
    clif_send(&p, sizeof(p), &sd, SELF);
}
static bool craft_eligible(const item& item) {
    return item.nameid != 0 && item.amount > 0 && item.equip == 0 && item.equipSwitch == 0 && item.expire_time == 0;
}
static bool craft_busy(map_session_data& sd) {
    return sd.item_craft_transaction || pc_isdead(&sd) || pc_cant_act2(&sd) || sd.state.autotrade;
}
static uint32 craft_hash(const s_item_craft_recipe& row) {
    uint32 hash = 2166136261u;
    auto value = [&hash](uint32 number) {
        for (int i = 0; i < 4; ++i) { hash ^= number & 255; hash *= 16777619u; number >>= 8; }
    };
    value(row.id); value(row.result);
    value(row.category == "Weapon" ? 1 : row.category == "Armor" ? 2 : row.category == "Costume" ? 4 : 5);
    value(row.chance); value(row.zeny); value(row.cash_points); value(static_cast<uint32>(row.materials.size()));
    for (const auto& mat : row.materials) { value(mat.item); value(mat.amount); value(mat.consume_on_failure ? 1 : 0); }
    value(static_cast<uint32>(row.boosters.size()));
    for (const auto& extra : row.boosters) { value(extra.item); value(extra.amount); value(extra.chance_bonus); }
    return hash;
}
static void craft_snapshot(map_session_data& sd, bool first) {
    if (!craft_nonce) craft_nonce = static_cast<uint32>(rnd());
    if (++craft_nonce == 0) ++craft_nonce;
    const uint32 nonce = craft_nonce;
    sd.item_craft_token = (uint64{CRAFT_BEGIN} << 48) | nonce;
    craft_ui(sd, CRAFT_BEGIN, uint64{nonce} | (uint64{first ? 1u : 0u} << 32));
    std::map<t_itemid, uint32> counts;
    for (const auto& pair : item_craft_db) {
        craft_ui(sd, CRAFT_RECIPE_HASH, (uint64{pair.first} << 32) | craft_hash(*pair.second));
        // Rates are server-owned even when the Client catalog has older values.
        craft_ui(sd, CRAFT_RECIPE_CHANCE, (uint64{pair.first} << 32) | pair.second->chance);
        for (size_t slot = 0; slot < pair.second->boosters.size(); ++slot)
            craft_ui(sd, CRAFT_BOOSTER_CHANCE,
                (uint64{(uint32{pair.first} << 8) | static_cast<uint32>(slot)} << 32) |
                pair.second->boosters[slot].chance_bonus);
        for (const auto& mat : pair.second->materials) counts.emplace(mat.item, 0);
        for (const auto& booster : pair.second->boosters) counts.emplace(booster.item, 0);
    }
    for (int32 idx = 0; idx < sd.status.inventory_slots; ++idx) {
        const auto& item = sd.inventory.u.items_inventory[idx];
        auto found = counts.find(item.nameid);
        if (found != counts.end() && sd.inventory_data[idx] != nullptr && craft_eligible(item)) found->second += item.amount;
    }
    for (const auto& count : counts)
        craft_ui(sd, CRAFT_COUNT, (uint64{count.first} << 24) | std::min(count.second, uint32{0xffffff}));
    craft_ui(sd, CRAFT_ZENY, sd.status.zeny);
    craft_ui(sd, CRAFT_CASH, sd.cashPoints);
    craft_ui(sd, CRAFT_END, nonce);
}

bool item_craft_open(map_session_data& sd) {
    if (!item_craft_db.valid || item_craft_db.empty() || craft_busy(sd)) return false;
    sd.item_craft_revision = craft_revision;
    sd.item_craft_map = sd.m;
    sd.item_craft_x = sd.x;
    sd.item_craft_y = sd.y;
    sd.item_craft_expire = gettick() + CRAFT_TIMEOUT_MS;
    craft_snapshot(sd, true);
    return true;
}

struct s_craft_take { int16 index; int32 amount; bool on_failure; };
static bool craft_plan(map_session_data& sd, t_itemid id, uint16 need, bool on_failure, std::vector<s_craft_take>& plan) {
    int32 remaining = need;
    for (int16 idx = 0; idx < sd.status.inventory_slots && remaining; ++idx) {
        const auto& item = sd.inventory.u.items_inventory[idx];
        if (item.nameid != id || sd.inventory_data[idx] == nullptr || !craft_eligible(item)) continue;
        int32 take = std::min(remaining, int32{item.amount});
        plan.push_back({idx, take, on_failure});
        remaining -= take;
    }
    return remaining == 0;
}

bool item_craft_request(map_session_data& sd, uint64 token, uint16 recipe_id, t_itemid selected_booster) {
    if ((token >> 48) != CRAFT_BEGIN) return false;
    if (!sd.item_craft_token || token != sd.item_craft_token) return true;
    sd.item_craft_token = 0; // Consume the authorization before any charge or roll.
    if (recipe_id == 0 && selected_booster == 0xffffffffu) {
        craft_ui(sd, CRAFT_CLOSE, 0); return true;
    }
    if (craft_busy(sd) || sd.npc_id || sd.chatID || !item_craft_db.valid || sd.item_craft_revision != craft_revision ||
        sd.m != sd.item_craft_map || std::abs(sd.x - sd.item_craft_x) > 7 ||
        std::abs(sd.y - sd.item_craft_y) > 7 || DIFF_TICK(gettick(), sd.item_craft_expire) >= 0) {
        craft_ui(sd, CRAFT_CLOSE, 0); return true;
    }
    if (recipe_id == 0 && selected_booster == 0) { craft_snapshot(sd, false); return true; }
    auto finish = [&sd, recipe_id](uint32 result) {
        craft_ui(sd, CRAFT_RESULT, (uint64{result} << 32) | recipe_id);
        craft_snapshot(sd, false);
        return true;
    };
    const auto recipe = item_craft_db.find(recipe_id);
    if (!recipe) return finish(2);
    uint32 chance = recipe->chance;
    std::vector<s_craft_take> plan;
    for (const auto& material : recipe->materials)
        if (!craft_plan(sd, material.item, material.amount, material.consume_on_failure, plan)) return finish(3);
    if (selected_booster) {
        auto found = std::find_if(recipe->boosters.begin(), recipe->boosters.end(),
            [selected_booster](const auto& value) { return value.item == selected_booster; });
        if (found == recipe->boosters.end() || !craft_plan(sd, found->item, found->amount, true, plan)) return finish(3);
        chance = std::min(uint32{10000}, chance + found->chance_bonus);
    }
    if (sd.status.zeny < recipe->zeny || sd.cashPoints < recipe->cash_points) return finish(4);
    auto data = item_db.find(recipe->result);
    int16 free_slot = pc_search_inventory(&sd, 0);
    if (!data || free_slot < 0 || free_slot >= sd.status.inventory_slots || static_cast<uint64>(sd.weight) + data->weight > sd.max_weight)
        return finish(5);
    bool success = rnd_value(0, 9999) < chance;
    item output = {};
    output.nameid = recipe->result;
    output.identify = 1;
    // Binding is an ownership restriction, never a transferred bonus. Do not unbind materials through crafting.
    for (const auto& take : plan) output.bound = std::max(output.bound, sd.inventory.u.items_inventory[take.index].bound);
    bool recalc = false;
    for (const auto& take : plan)
        if ((success || take.on_failure) && sd.inventory_data[take.index]->type == IT_CHARM) recalc = true;
    {
        struct CommitGuard {
            map_session_data& sd;
            explicit CommitGuard(map_session_data& value) : sd(value) { sd.item_craft_transaction = true; }
            ~CommitGuard() { sd.item_craft_transaction = false; }
        } guard(sd);
        if (success && pc_additem(&sd, &output, 1, LOG_TYPE_PRODUCE) != ADDITEM_SUCCESS) return finish(5);
        // No scripts/yields between the complete preflight and these deterministic debits.
        if (recipe->cash_points) pc_paycash(&sd, recipe->cash_points, 0, LOG_TYPE_PRODUCE);
        if (recipe->zeny) pc_payzeny(&sd, recipe->zeny, LOG_TYPE_PRODUCE);
        for (const auto& take : plan) {
            if (success || take.on_failure) {
                if (pc_delitem(&sd, take.index, take.amount, 0, 0, LOG_TYPE_PRODUCE) != 0)
                    ShowError("Craft preflight invariant failed: account=%d char=%d recipe=%u slot=%d.\n", sd.status.account_id, sd.status.char_id, recipe_id, take.index);
            }
        }
    }
    if (recalc) status_calc_pc(&sd, SCO_NONE);
    if (success) achievement_update_objective(&sd, AG_GET_ITEM, 1, data->value_sell);
    pc_show_questinfo(&sd);
    return finish(success ? 0 : 1);
}

#include "monster_info.inc"

void clif_parse_item_craft(int32 fd, map_session_data* sd) {
    if (!sd) return;
    const auto* packet = reinterpret_cast<const PACKET_CZ_ITEM_CRAFT*>(RFIFOP(fd, 0));
    if(packet->recipe==0xfe01){monster_info::request(*sd,packet->booster,packet->token);return;}
    if((packet->recipe&0xff00)==0xff00){collection_ui_request(*sd,packet->token,packet->recipe&0xff,packet->booster);return;}
    item_craft_request(*sd, packet->token, packet->recipe, packet->booster);
}
