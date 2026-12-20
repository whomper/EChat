/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dc_perm.c - may the bot send in a channel? Discord's permission maths (its "Permission Overwrites" rules) for
 * the two bits EChat needs, so that a read-only channel shows read only before a 403 says so.
 *
 *   base  = @everyone's role (its id is the guild's) | the bot's roles; the guild's owner and ADMINISTRATOR can all
 *   then  the channel's overwrites: @everyone's, then all the bot's roles' together (deny, then allow), then the bot's own
 *   send  = VIEW_CHANNEL and SEND_MESSAGES left
 *
 * Permissions are 64-bit decimal strings, ids 64-bit snowflakes: a 68000 has no 64-bit numbers, and both bits are
 * in the low 32 (SEND_MESSAGES is bit 11), so a permission is its decimal value modulo 2^32, taken a digit at a
 * time. A role is told from another by that value of its id (the low 32 bits of a snowflake: a worker, a process,
 * a sequence number; two roles of one guild that agree there are not to be expected).
 */
#include <string.h>
#include "dc.h"

uint32_t dc_low32(const char *dec)
{
	uint32_t v = 0;
	if (!dec)
		return 0;
	for (; *dec >= '0' && *dec <= '9'; dec++)
		v = v * 10u + (uint32_t)(*dec - '0');		/* (unsigned: wraps modulo 2^32, as it should) */
	return v;
}

static int has_role(const DC_GP *g, uint32_t h)
{
	int i;
	for (i = 0; i < g->nroles; i++)
		if (g->role[i] == h)
			return 1;
	return 0;
}

/* a member object (a guild's members[], GET /guilds/{id}/members/{id}, GUILD_MEMBER_UPDATE's d) at j: when it is
   the bot's, its roles go into g->role and 1 is given */
int dc_member_roles(JS *j, const char *my_id, DC_GP *g)
{
	char key[16], uid[DC_SNOW];
	uint32_t roles[DC_MAXROLES];
	int n = 0, mine;
	uid[0] = 0;
	if (js_peek(j) != '{') {
		js_skip(j);
		return 0;
	}
	js_obj(j);
	while (js_key(j, key, sizeof key)) {
		if (!strcmp(key, "roles") && js_peek(j) == '[') {
			js_arr(j);
			while (js_item(j)) {
				char id[DC_SNOW];
				js_str(j, id, sizeof id);
				if (n < DC_MAXROLES && id[0])
					roles[n++] = dc_low32(id);
			}
		} else if (!strcmp(key, "user") && js_peek(j) == '{') {
			char k2[8];
			js_obj(j);
			while (js_key(j, k2, sizeof k2)) {
				if (!strcmp(k2, "id"))
					js_str(j, uid, sizeof uid);
				else
					js_skip(j);
			}
		} else
			js_skip(j);
	}
	mine = !j->bad && my_id && my_id[0] && !strcmp(uid, my_id);
	if (mine) {
		memcpy(g->role, roles, (size_t)n * sizeof roles[0]);
		g->nroles = n;
		g->have_member = 1;
	}
	return mine;
}

/* a roles array at j: g->base from @everyone's and the bot's roles (g->role must be known) */
void dc_roles_base(JS *j, DC_GP *g)
{
	uint32_t every = dc_low32(g->gid), base = 0;
	int have_every = 0;
	if (js_peek(j) != '[') {
		js_skip(j);
		return;
	}
	js_arr(j);
	while (js_item(j)) {
		char key[16], id[DC_SNOW], pm[24];
		id[0] = pm[0] = 0;
		if (js_peek(j) != '{') {
			js_skip(j);
			continue;
		}
		js_obj(j);
		while (js_key(j, key, sizeof key)) {
			if (!strcmp(key, "id"))
				js_str(j, id, sizeof id);
			else if (!strcmp(key, "permissions"))
				js_str(j, pm, sizeof pm);
			else
				js_skip(j);
		}
		if (j->bad || !id[0])
			continue;
		if (dc_low32(id) == every && !strcmp(id, g->gid)) {
			base |= dc_low32(pm);
			have_every = 1;
		} else if (has_role(g, dc_low32(id)))
			base |= dc_low32(pm);
	}
	if (!j->bad && have_every) {
		g->base = base;
		g->have_roles = 1;
	}
}

void dc_guild_perms(const JS *d, const char *my_id, DC_GP *g)
{
	JS j = *d;
	char key[16], owner[DC_SNOW];
	owner[0] = 0;
	memset(g, 0, sizeof *g);
	if (js_peek(&j) != '{')
		return;
	js_obj(&j);
	while (js_key(&j, key, sizeof key)) {
		if (!strcmp(key, "id"))
			js_str(&j, g->gid, sizeof g->gid);
		else if (!strcmp(key, "owner_id"))
			js_str(&j, owner, sizeof owner);
		else if (!strcmp(key, "members") && js_peek(&j) == '[') {
			js_arr(&j);
			while (js_item(&j))
				dc_member_roles(&j, my_id, g);
		} else
			js_skip(&j);
	}
	if (j.bad || !g->gid[0])
		return;
	g->owner = my_id && my_id[0] && !strcmp(owner, my_id);
	if (g->owner)
		g->have_roles = g->have_member = 1, g->base = 0xffffffffu;
	if (!g->have_member)
		return;			/* (the bot's own member not sent: its permissions are not known) */
	j = *d;
	js_obj(&j);
	while (js_key(&j, key, sizeof key)) {
		if (!strcmp(key, "roles")) {
			dc_roles_base(&j, g);
			break;
		}
		js_skip(&j);
	}
	dc_guild_done(g);
}

void dc_guild_done(DC_GP *g)
{
	g->known = g->have_member && g->have_roles;
	g->all = g->owner || (g->base & DC_P_ADMIN);
}

uint32_t dc_overwrites(JS *j, const DC_GP *g, const char *my_id)
{
	uint32_t perms = g->base, ev_allow = 0, ev_deny = 0, role_allow = 0, role_deny = 0, me_allow = 0, me_deny = 0;
	int ev = 0, me = 0;
	if (js_peek(j) != '[') {
		js_skip(j);
		return perms;
	}
	js_arr(j);
	while (js_item(j)) {
		char key[8], id[DC_SNOW], al[24], dn[24];
		int type = -1;
		id[0] = al[0] = dn[0] = 0;
		if (js_peek(j) != '{') {
			js_skip(j);
			continue;
		}
		js_obj(j);
		while (js_key(j, key, sizeof key)) {
			if (!strcmp(key, "id"))
				js_str(j, id, sizeof id);
			else if (!strcmp(key, "type"))
				type = (int)js_num(j, 0);	/* (a string "0" or "1" in older answers: not a number here) */
			else if (!strcmp(key, "allow"))
				js_str(j, al, sizeof al);
			else if (!strcmp(key, "deny"))
				js_str(j, dn, sizeof dn);
			else
				js_skip(j);
		}
		if (j->bad)
			break;
		if (type == 1) {
			if (my_id && !strcmp(id, my_id))
				me = 1, me_allow = dc_low32(al), me_deny = dc_low32(dn);
		} else if (!strcmp(id, g->gid)) {
			ev = 1, ev_allow = dc_low32(al), ev_deny = dc_low32(dn);
		} else if (has_role(g, dc_low32(id))) {
			role_allow |= dc_low32(al);
			role_deny |= dc_low32(dn);
		}
	}
	if (ev)
		perms = (perms & ~ev_deny) | ev_allow;
	perms = (perms & ~role_deny) | role_allow;
	if (me)
		perms = (perms & ~me_deny) | me_allow;
	return perms;
}

int dc_can_send(const DC_GP *g, uint32_t perms)
{
	if (g->all)
		return 1;
	return (perms & DC_P_VIEW) && (perms & DC_P_SEND);
}
