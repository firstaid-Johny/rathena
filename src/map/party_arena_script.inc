
// Arena-only rental stock uses the existing Market Shop window. Stock resets per round.
BUILDIN_FUNC(arenashop) {
#if PACKETVER >= 20131223
	auto* nd = npc_name2id(script_getstr(st, 2));
	const int32 party = script_getnum(st, 3);
	const int32 count = script_hasdata(st, 4) ? script_getnum(st, 4) : 0;
	if (!nd || nd->subtype != NPCTYPE_MARKETSHOP || nd->master_nd || party < 0 || count < 0 || count > MAX_AMOUNT) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
	nd->u.shop.arena_supply = true;
	nd->u.shop.arena_party_id = party;
	nd->u.shop.timed_single_sale = true;
	nd->u.shop.timed_sale_deadline = party ? INT64_MAX : 0;
	if (script_hasdata(st, 4)) {
		for (uint16 i = 0; i < nd->u.shop.count; ++i) {
			auto& row = nd->u.shop.shop_item[i];
			if (itemdb_is_arena_potion(row.nameid)) {
				row.qty = count;
				row.value = 0;
			}
		}
	}
	script_pushint(st, 1);
#else
	script_pushint(st, 0);
#endif
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(arenagatezone) {
	const auto m = map_mapname2mapid(script_getstr(st, 2));
	auto* mapdata = map_getmapdata(m);
	const int32 left = script_getnum(st, 3);
	const int32 right = script_getnum(st, 4);
	if (!mapdata || !mapdata->getMapFlag(MF_PARTYARENA) ||
		((left != 0 || right != 0) && (left <= 0 || right <= left || right >= mapdata->xs))) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
	mapdata->party_arena_left_gate = static_cast<int16>(left);
	mapdata->party_arena_right_gate = static_cast<int16>(right);
	map_setmapflag(m, MF_PARTYARENAPREP, left != 0);
	script_pushint(st, 1);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(arenaclearpotions) {
	map_session_data* sd;
	if (!script_rid2sd(sd))
		return SCRIPT_CMD_SUCCESS;
	for (int32 i = 0; i < MAX_INVENTORY; ++i) {
		const auto& held = sd->inventory.u.items_inventory[i];
		if (held.amount > 0 && itemdb_is_arena_potion(held.nameid))
			pc_delitem(sd, i, held.amount, 0, 0, LOG_TYPE_SCRIPT);
	}
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(arenaresetplayer) {
	map_session_data* sd;
	if (script_rid2sd(sd) && map_getmapflag(sd->m, MF_PARTYARENA)) {
		skill_clear_unitgroup(sd);
		if (pc_isdead(sd))
			status_revive(sd, 100, 100, 0, true);
		else
			status_percent_heal(sd, 100, 100);
	}
	return SCRIPT_CMD_SUCCESS;
}
