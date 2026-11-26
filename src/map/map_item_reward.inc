// Included by script.cpp to use the NPC array helpers.
struct MapItemReward {
	std::shared_ptr<item_data> data;
	int32 amount;
};

struct MapItemRewardAdd {
	int16 slot;
	t_itemid id;
	int32 amount;
};

// Plan the whole bundle before adding anything to the inventory.
static bool map_item_reward_plan(map_session_data& sd, const std::vector<MapItemReward>& rewards,
	std::vector<MapItemRewardAdd>& plan) {
	const auto& items = sd.inventory.u.items_inventory;
	const int16 slots = sd.status.inventory_slots;
	uint64 weight = sd.weight;
	int16 next_free = 0;

	for (const auto& reward : rewards) {
		const auto& data = *reward.data;
		weight += static_cast<uint64>(data.weight) * reward.amount;
		if (weight > sd.max_weight)
			return false;

		if (data.type == IT_CHARM && pc_checkadditem(&sd, data.nameid, reward.amount) == CHKADDITEM_OVERAMOUNT)
			return false;

		const bool stackable = itemdb_isstackable2(reward.data.get());
		const int32 amount = stackable ? reward.amount : 1;
		if (data.stack.inventory && amount > data.stack.amount)
			return false;

		if (stackable && !data.flag.guid) {
			const item empty{};
			int16 stack = 0;
			for (; stack < MAX_INVENTORY; ++stack) {
				const auto& held = items[stack];
				if (held.nameid == data.nameid && held.bound == 0 && held.expire_time == 0 &&
					held.unique_id == 0 && memcmp(held.card, empty.card, sizeof(held.card)) == 0)
					break;
			}
			if (stack < MAX_INVENTORY) {
				if (stack >= slots || amount > MAX_AMOUNT - items[stack].amount ||
					(data.stack.inventory && amount > data.stack.amount - items[stack].amount))
					return false;
				plan.push_back({stack, data.nameid, amount});
				continue;
			}
		}

		for (int32 remaining = reward.amount; remaining > 0; remaining -= amount) {
			while (next_free < slots && items[next_free].nameid != 0)
				++next_free;
			if (next_free == slots)
				return false;
			plan.push_back({next_free++, data.nameid, amount});
		}
	}
	return true;
}

static bool map_item_reward_grant(map_session_data& sd, const std::vector<MapItemReward>& rewards) {
	std::vector<MapItemRewardAdd> plan;
	if (!map_item_reward_plan(sd, rewards, plan))
		return false;

	for (auto it = plan.begin(); it != plan.end(); ++it) {
		item reward{};
		reward.nameid = it->id;
		reward.identify = 1;
		if (pc_additem(&sd, &reward, it->amount, LOG_TYPE_NPC) == ADDITEM_SUCCESS)
			continue;

		ShowError("map_item_reward: Inventory changed during grant to character %d. Rolling back bundle.\n",
			sd.status.char_id);
		while (it != plan.begin()) {
			--it;
			pc_delitem(&sd, it->slot, it->amount, 0, 0, LOG_TYPE_NPC);
		}
		return false;
	}
	return true;
}

// map_item_reward(map, minimum_base_level, require_chat_owner, item_ids, amounts)
// Returns the number of recipients, or -1 if the round could not start.
BUILDIN_FUNC(map_item_reward) {
	const char* map_name = script_getstr(st, 2);
	const int16 map_id = map_mapname2mapid(map_name);
	const int64 min_level = script_getnum64(st, 3);
	const bool require_chat = script_getnum(st, 4) != 0;
	auto* ids = script_getdata(st, 5);
	auto* amounts = script_getdata(st, 6);
	const auto fail = [st](const char* message) {
		ShowWarning("map_item_reward: %s\n", message);
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	};
	if (map_id < 0 || min_level < 1 || min_level > MAX_LEVEL)
		return fail("Invalid reward map or minimum Base Level.");
	if (!data_isreference(ids) || !data_isreference(amounts))
		return fail("Rewards must use two NPC arrays.");
	const char* id_name = reference_getname(ids);
	const char* amount_name = reference_getname(amounts);
	if (id_name[0] != '.' || id_name[1] == '@' || amount_name[0] != '.' || amount_name[1] == '@' ||
		is_string_variable(id_name) || is_string_variable(amount_name) ||
		reference_getindex(ids) != 0 || reference_getindex(amounts) != 0)
		return fail("Use numeric NPC arrays starting at index zero.");

	const uint32 count = script_array_highest_key(st, nullptr, id_name, reference_getref(ids));
	if (count == 0 || count > 32 || count != script_array_highest_key(st, nullptr, amount_name, reference_getref(amounts)))
		return fail("Configure 1 to 32 matching reward IDs and amounts.");

	std::vector<MapItemReward> rewards;
	std::unordered_set<t_itemid> configured_ids;
	for (uint32 i = 0; i < count; ++i) {
		const int64 id = get_val2_num(st, reference_uid(reference_getid(ids), i), reference_getref(ids));
		const int64 amount = get_val2_num(st, reference_uid(reference_getid(amounts), i), reference_getref(amounts));
		if (id <= 0 || id > UINT32_MAX || amount <= 0 || amount > MAX_AMOUNT)
			return fail("Invalid item ID or amount.");
		const auto data = item_db.find(static_cast<t_itemid>(id));
		if (!data || data->type == IT_PETEGG || (data->type == IT_CHARM && amount != 1))
			return fail("Unknown item, pet egg, or invalid Charm quantity.");
		if (!configured_ids.insert(data->nameid).second)
			return fail("Enter each item ID only once.");
		rewards.push_back({data, static_cast<int32>(amount)});
	}

	std::vector<map_session_data*> candidates;
	auto* iter = mapit_getallusers();
	for (auto* bl = mapit_first(iter); mapit_exists(iter); bl = mapit_next(iter)) {
		auto* sd = static_cast<map_session_data*>(bl);
		if (!sd->state.active || sd->state.autotrade || sd->state.trading || sd->m != map_id ||
			sd->status.base_level < min_level)
			continue;
		if (require_chat) {
			const auto* chat = map_id2cd(sd->chatID);
			if (!chat || chat->owner != sd)
				continue;
		}
		candidates.push_back(sd);
	}
	mapit_free(iter);

	if (candidates.empty()) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	// Query only eligible accounts. Load all results before modifying any inventory.
	std::string sql = "SELECT account_id, LOWER(last_mac) FROM `login` WHERE last_mac_status = 1 "
		"AND LENGTH(last_mac) = 64 AND last_mac REGEXP '^[0-9A-Fa-f]{64}$' AND account_id IN (";
	for (const auto* sd : candidates) {
		sql += std::to_string(sd->status.account_id);
		sql += ',';
	}
	sql.back() = ')';
	if (Sql_QueryStr(qsmysql_handle, sql.c_str()) != SQL_SUCCESS) {
		Sql_ShowDebug(qsmysql_handle);
		return fail("Could not read login MAC hashes; no rewards were given.");
	}
	std::unordered_map<int32, std::string> devices;
	int32 row;
	while ((row = Sql_NextRow(qsmysql_handle)) == SQL_SUCCESS) {
		char* account = nullptr;
		char* token = nullptr;
		size_t length = 0;
		Sql_GetData(qsmysql_handle, 0, &account, nullptr);
		Sql_GetData(qsmysql_handle, 1, &token, &length);
		if (account && token && length == 64)
			devices.emplace(atoi(account), std::string(token, length));
	}
	Sql_FreeResult(qsmysql_handle);
	if (row != SQL_NO_DATA)
		return fail("Could not read all MAC results; no rewards were given.");

	std::sort(candidates.begin(), candidates.end(), [](const auto* first, const auto* second) {
		return first->status.char_id < second->status.char_id;
	});
	std::unordered_set<std::string> rewarded;
	int32 recipients = 0;
	for (auto* sd : candidates) {
		const auto device = devices.find(sd->status.account_id);
		if (device == devices.end() || rewarded.count(device->second) != 0)
			continue;
		if (map_item_reward_grant(*sd, rewards)) {
			rewarded.insert(device->second);
			++recipients;
		}
	}
	script_pushint(st, recipients);
	return SCRIPT_CMD_SUCCESS;
}
